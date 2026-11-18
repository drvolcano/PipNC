#include "p4_program.h"
#include "p4_portable_messages.h"
#include "../../backend/programs.h"
#include "../../backend/program_ir.h"
static void (*prepare_yield)(void);
void p4_program_set_yield(void (*yield)(void)){prepare_yield=yield;native_program_set_yield(yield);}
static int64_t (*prepare_clock)(void);
void p4_program_set_clock(int64_t (*clock_fn)(void)){prepare_clock=clock_fn;}
int64_t (*p4_program_clock(void))(void){return prepare_clock;}
void p4_program_cooperate(void){if(prepare_yield)prepare_yield();}
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/sha.h>

static const cJSON *field(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static const char *string(const cJSON *o,const char *key){const cJSON *v=field(o,key);return cJSON_IsString(v)?v->valuestring:"";}
static bool fail_message(P4Program *p,P4Message message){p->message=message;pipnc_diagnostic_clear(&p->error);return false;}
static bool fail(P4Program *p,uint32_t id){return pipnc_diagnostic_fail(&p->error,id);}
static uint64_t elapsed(P4Program *p,int64_t (*clock_fn)(void),int64_t begin){
    if(!clock_fn)return 0;
    int64_t end=clock_fn();
    if(begin<0||end<begin){p->timing.clock_valid=false;return 0;}
    return (uint64_t)end-(uint64_t)begin;
}
static bool preparation_done(P4Program *p,int64_t (*clock_fn)(void),int64_t begin,bool result){
    p->timing.total_us=elapsed(p,clock_fn,begin);return result;
}
cJSON *p4_program_profile(const P4MachineSettings *machine){
    if(!machine)return NULL;
    cJSON *profile=cJSON_CreateObject();
    if(profile&&cJSON_AddNumberToObject(profile,"max_speed",100)&&
       cJSON_AddNumberToObject(profile,"acceleration",machine->motion_config_valid?machine->axis[0].acceleration:20))return profile;
    cJSON_Delete(profile);return NULL;
}
cJSON *p4_program_preview_context(const cJSON *tools,const cJSON *profile){
    if(!cJSON_IsObject(profile)||(tools&&!cJSON_IsObject(tools)))return NULL;
    cJSON *out=cJSON_CreateObject(),*table=tools?cJSON_Duplicate(tools,true):cJSON_CreateNull(),
        *geometry=cJSON_Duplicate(profile,true);
    if(!out||!table||!geometry){cJSON_Delete(out);cJSON_Delete(table);cJSON_Delete(geometry);return NULL;}
    if(!cJSON_AddItemToObject(out,"tools",table)){cJSON_Delete(table);cJSON_Delete(geometry);cJSON_Delete(out);return NULL;}
    if(!cJSON_AddItemToObject(out,"profile",geometry)){cJSON_Delete(geometry);cJSON_Delete(out);return NULL;}
    return out;
}
/* A P4Program is moved by value at publication. Callback storage therefore
 * owns its IR and map independently of any stack/global P4Program address. */
struct P4ProgramSource {
    NativeProgramIR *ir;
    uint16_t *instruction;
    unsigned motion_count;
    double offset_mm[3];
};
const char *p4_program_source(const P4Program *p){
    if(p&&p->source&&p->source->ir)return native_program_ir_source(p->source->ir);
    return p&&p->document?string(p->document,"source"):"";
}
static bool segment_at(void *context,unsigned index,TrajectorySegment *out){
    P4ProgramSource *source=context;NativeProgramFrame frame;
    if(!source||!out||index>=source->motion_count||
       !native_program_ir_frame(source->ir,source->instruction[index]&0x7fffU,&frame)||
       (frame.kind!=NATIVE_IR_LINE&&frame.kind!=NATIVE_IR_ARC))return false;
    *out=(TrajectorySegment){.kind=frame.kind==NATIVE_IR_LINE?1:2,.plane=frame.plane,
        .source_line=frame.source_line,.rapid=frame.rapid,.barrier_after=(source->instruction[index]&0x8000U)!=0,
        .feed=frame.rapid?0.:frame.feed_mm_min/60.,.blend_tolerance_mm=frame.blend_tolerance_mm,
        .sweep=frame.kind==NATIVE_IR_ARC?frame.sweep_radians:0.};
    for(unsigned a=0;a<3;a++){
        out->start[a]=frame.start[a]+source->offset_mm[a];out->end[a]=frame.end[a]+source->offset_mm[a];
        out->center[a]=frame.kind==NATIVE_IR_ARC?frame.centre[a]+source->offset_mm[a]:0.;
    }
    return true;
}
int p4_program_produce_step(P4Program *p,unsigned budget){return p&&p->stream?p4_stream_prepare_step(p->stream,budget):-1;}
bool p4_program_segment(const P4Program *p,unsigned index,TrajectorySegment *segment){return p&&segment_at(p->source,index,segment);}
void p4_program_dispose(P4Program *p){
    if(!p||p->handed_off)return;
    /* Caller must hold the exclusive retired/unattached generation: never
     * race another producer or a CPU1 claim. Cancellation has no resume path. */
    if(p->stream){
        p4_stream_cancel(p->stream);(void)p4_stream_prepare_step(p->stream,1);
        if(!p4_stream_producer_done(p->stream))return;
        free(p->stream);
    }
    free(p->events);cJSON_Delete(p->document);
    if(p->source){native_program_ir_free(p->source->ir);free(p->source->instruction);free(p->source);}
    memset(p,0,sizeof(*p));
}
static bool configuration(P4StreamConfig *out,const P4Program *p,const P4MachineSettings *m,const P4ControlConfig *config,double percent){
    *out=(P4StreamConfig){.id=p->id,.epoch=p->epoch,.limits_revision=p->limits_revision,
        .motion_count=p->motion_count,.acceleration=250.,.deceleration=250.,.override_percent=percent,
        .override_revision=1,.get_segment=segment_at,.source=p->source};
    TrajectoryConfig *tc=&out->config;
    for(unsigned i=0;i<3;i++){
        const P4AxisSettings *a=&m->axis[i];const double counts=config->counts_per_mm[i];
        tc->min[i]=config->work_enabled?config->work.min[i]:(double)config->min_count[i]/counts;
        tc->max[i]=config->work_enabled?config->work.max[i]:(double)config->max_count[i]/counts;
        tc->max_speed[i]=a->max_speed;tc->kv[i]=a->path_kv;tc->max_error[i]=a->max_error;
        tc->tracking_tolerance[i]=a->path_deadband;tc->tolerance[i]=a->path_tolerance;
        tc->acceleration[i]=a->acceleration_cap;tc->deceleration[i]=a->deceleration_cap;tc->position_epsilon[i]=2./counts;
        out->acceleration=fmin(out->acceleration,a->acceleration);out->deceleration=fmin(out->deceleration,a->deceleration);
    }
    tc->z_guard=config->work_enabled&&config->work.z_guard;
    return trajectory_config_valid(tc,out->acceleration,out->deceleration)==NULL;
}
static bool resolved(P4Program *p,const P4MachineSettings *machine,const P4ControlConfig *config,double percent,int64_t (*clock_fn)(void)){
    int64_t begin=clock_fn?clock_fn():0;NativeProgramIRInfo info;
    if(!native_program_ir_info(p->source->ir,&info))return fail(p,PIPNC_DIAG_PROGRAM_21000);
    unsigned moves=0,events=0;
    NativeProgramFrame f;
    for(unsigned i=0;i<info.instruction_count;i++){
        if(prepare_yield)prepare_yield();
        if(!native_program_ir_frame(p->source->ir,i,&f))return fail(p,PIPNC_DIAG_PROGRAM_21001);
        if(f.kind==NATIVE_IR_LINE||f.kind==NATIVE_IR_ARC)moves++;
        else if(f.kind==NATIVE_IR_SPINDLE||f.kind==NATIVE_IR_COOLANT||f.kind==NATIVE_IR_DWELL||f.kind==NATIVE_IR_PROGRAM_STOP)events++;
        else if(f.kind==NATIVE_IR_TOOL_SELECT||f.kind==NATIVE_IR_COMPENSATION)continue;
        else return fail(p,f.kind==NATIVE_IR_TOOL_CHANGE?PIPNC_DIAG_PROGRAM_21002:PIPNC_DIAG_PROGRAM_21003);
    }
    if((!moves&&!events)||moves+events>PROGRAM_EVENTS_MAX)return fail(p,PIPNC_DIAG_PROGRAM_21004);
    p->motion_count=p->source->motion_count=moves;p->event_count=events;
    if(moves){p->source->instruction=calloc(moves,sizeof(*p->source->instruction));if(!p->source->instruction)return fail(p,PIPNC_DIAG_PROGRAM_21005);}
    p->events=calloc(1,sizeof(*p->events));if(!p->events)return fail(p,PIPNC_DIAG_PROGRAM_21006);
    if(program_events_begin(p->events,p->id,moves,events)<0)return fail_message(p,p4_message_from_portable(p->events->error));
    unsigned n=0,e=0,aux=0;
    for(unsigned i=0;i<info.instruction_count;i++){
        if(prepare_yield)prepare_yield();
        if(!native_program_ir_frame(p->source->ir,i,&f))return fail(p,PIPNC_DIAG_PROGRAM_21001);
        if(f.kind==NATIVE_IR_TOOL_SELECT||f.kind==NATIVE_IR_COMPENSATION)continue;
        if(!f.source_line||f.source_line>524288||!f.instruction_index||f.instruction_index>8192)return fail(p,PIPNC_DIAG_PROGRAM_21007);
        if(f.kind==NATIVE_IR_LINE||f.kind==NATIVE_IR_ARC){
            p->source->instruction[n]=(uint16_t)i;
            TrajectorySegment segment;if(!segment_at(p->source,n,&segment))return fail(p,PIPNC_DIAG_PROGRAM_21008);
            if(!n)for(unsigned a=0;a<3;a++)if(fabs(segment.start[a]-(double)p->start_count[a]/config->counts_per_mm[a])>2./config->counts_per_mm[a])return fail(p,PIPNC_DIAG_PROGRAM_21009);
            n++;continue;
        }
        ProgramEventSpec event={.boundary=n,.source_line=f.source_line,.instruction_index=f.instruction_index};
        if(f.kind==NATIVE_IR_SPINDLE||f.kind==NATIVE_IR_COOLANT){
            if(f.kind==NATIVE_IR_SPINDLE&&f.enabled&&isfinite(f.rpm))return fail(p,PIPNC_DIAG_PROGRAM_21010);
            const unsigned bit=f.kind==NATIVE_IR_SPINDLE?1U:2U;aux=(aux&~bit)|(f.enabled?bit:0U);event.kind=PROGRAM_EVENT_AUX;event.aux_mask=aux;
        }else if(f.kind==NATIVE_IR_DWELL){event.kind=PROGRAM_EVENT_DWELL;event.seconds=f.seconds;}
        else if(f.kind==NATIVE_IR_PROGRAM_STOP)event.kind=PROGRAM_EVENT_WAIT;
        else return fail(p,PIPNC_DIAG_PROGRAM_21011);
        if(program_events_append(p->events,p->id,e++,event)<0)return fail_message(p,p4_message_from_portable(p->events->error));
        if(n)p->source->instruction[n-1]|=0x8000U;
    }
    if(program_events_commit(p->events,p->id)<0)return fail_message(p,p4_message_from_portable(p->events->error));
    p->timing.resolved_us=elapsed(p,clock_fn,begin);begin=clock_fn?clock_fn():0;
    if(moves){
        P4StreamConfig sc;if(!configuration(&sc,p,machine,config,percent))return fail(p,PIPNC_DIAG_PROGRAM_21012);
        /* ESP-IDF alloc/calloc guarantee only 4-byte alignment; this opaque
         * double/atomic state explicitly requires its reported alignment. */
        const size_t alignment=p4_stream_alignment(),size=p4_stream_size();
        if(!alignment||(alignment&(alignment-1))||size>SIZE_MAX-(alignment-1))return fail(p,PIPNC_DIAG_PROGRAM_21013);
        const size_t bytes=(size+alignment-1)&~(alignment-1);
        void *memory=aligned_alloc(alignment,bytes);if(!memory)return fail(p,PIPNC_DIAG_PROGRAM_21014);
        p->stream=p4_stream_init(memory,bytes,&sc);
        if(!p->stream){
            p->error=pipnc_diagnostic(PIPNC_DIAG_PROGRAM_21022);
            p->error.fields=PIPNC_DIAG_HAS_REQUESTED|PIPNC_DIAG_HAS_ALIGNMENT|PIPNC_DIAG_HAS_REMAINDER|PIPNC_DIAG_HAS_ITEMS;
            p->error.payload=PIPNC_PAYLOAD_ALLOCATION;p->error.data.allocation.alignment=alignment;
            p->error.data.allocation.remainder=(uintptr_t)memory%alignment;p->error.data.allocation.requested=bytes;p->error.data.allocation.items=p->motion_count;
            free(memory);return false;
        }
        int prepared;while((prepared=p4_program_produce_step(p,32))==0)if(prepare_yield)prepare_yield();
        if(prepared<0){P4StreamSnapshot view;p4_stream_snapshot(p->stream,&view);p->timing.lookahead_us=elapsed(p,clock_fn,begin);return fail_message(p,view.error.id?view.error:p4_message(P4_MSG_STREAM_PREPARE));}
    }
    p->timing.lookahead_us=elapsed(p,clock_fn,begin);p->estimated_seconds=p->events->total_dwell_seconds;
    if(p->stream){P4StreamSnapshot view;p4_stream_snapshot(p->stream,&view);p->estimated_seconds=view.total_known?view.total+p->events->total_dwell_seconds:NAN;}
    p->ready=true;return true;
}
static bool stationary(const P4ControlSnapshot *s){
    if(!s->configured||!s->epoch||!s->sample_us||!s->limits_revision||s->reference_mask!=7||s->enable_mask!=7||s->fault||
       s->recovery_active||s->program_active||(s->program_attached&&!s->program_finished)||s->output.aux_mask)return false;
    for(unsigned a=0;a<3;a++)if(s->output.control[a]!=5||s->output.velocity[a]||
        !isfinite(s->planned_velocity[a])||s->planned_velocity[a]!=0.||
        !isfinite(s->output_velocity[a])||s->output_velocity[a]!=0.)return false;
    return true;
}
bool p4_program_binding_matches(const P4Program *p,const P4ControlSnapshot *s){
    if(!p||!s||!p->ready||p->handed_off||!p->id||p->id<=s->command_id||p->epoch!=s->epoch||
       p->limits_revision!=s->limits_revision||!stationary(s)||!p->events||!p->events->ready||
       p->events->active||p->events->fault||p->events->id!=p->id||p->events->motion_count!=p->motion_count)return false;
    if(p->motion_count){
        P4StreamSnapshot view;if(!p->stream)return false;p4_stream_snapshot(p->stream,&view);
        if(!view.ready||!view.preflight_complete||view.active||view.fault||view.cancelled||view.override_preparing||
           view.id!=p->id||view.epoch!=p->epoch||view.limits_revision!=p->limits_revision||view.motion_count!=p->motion_count)return false;
    }
    for(unsigned a=0;a<3;a++){
        if(p->origin_count[a]!=s->origin_count[a])return false;
        const int64_t x=p->start_count[a],y=s->position_count[a];
        const uint64_t delta=x>=y?(uint64_t)x-(uint64_t)y:(uint64_t)y-(uint64_t)x;
        if(delta>2)return false;
    }
    return true;
}
static bool compiler_context(cJSON *request,const cJSON *context){
    if(!cJSON_IsObject(context))return false;
    for(const cJSON *v=context->child;v;v=v->next){
        if(!v->string||(strcmp(v->string,"preview_tool_diameter")&&strcmp(v->string,"tool_number")&&strcmp(v->string,"tool_revision")))return false;
        for(const cJSON *other=v->next;other;other=other->next)if(other->string&&!strcmp(v->string,other->string))return false;
        cJSON *copy=cJSON_Duplicate(v,true);
        if(!copy)return false;
        if(!cJSON_AddItemToObject(request,v->string,copy)){cJSON_Delete(copy);return false;}
    }
    return true;
}
static cJSON *display_context(const cJSON *request){
    cJSON *out=cJSON_CreateObject();if(!out)return NULL;
    const char *const fields[]={"preview_tool_diameter","tool_number","tool_revision"};
    for(unsigned i=0;i<3;i++){
        const cJSON *value=field(request,fields[i]);if(!value)continue;
        cJSON *copy=cJSON_Duplicate(value,true);
        if(!copy||!cJSON_AddItemToObject(out,fields[i],copy)){cJSON_Delete(copy);cJSON_Delete(out);return NULL;}
    }
    return out;
}
bool p4_program_prepare_with_context(P4Program *p,const char *source,const char *name,uint64_t id,
    const P4MachineSettings *machine,const P4ControlConfig *config,const P4ControlSnapshot *snapshot,bool admit,double percent,
    const cJSON *tools,int initial_tool,const cJSON *context){
    if(!p||p->handed_off)return false;
    int64_t (*clock_fn)(void)=prepare_clock;
    int64_t total_begin=clock_fn?clock_fn():0;
    /* Own a source copy before disposing: callers may reprepare the currently
     * displayed source returned by p4_program_source(). */
    cJSON *request=cJSON_CreateObject(),*profile=p4_program_profile(machine);
    char selected_name[96];snprintf(selected_name,sizeof(selected_name),"%s",name&&*name?name:"");
    const bool inputs=source&&source[0]&&strlen(source)<=P4_PROGRAM_SOURCE_MAX&&id&&machine&&config&&snapshot&&initial_tool>=0&&initial_tool<=9999&&
        isfinite(percent)&&percent>=1.&&percent<=100.&&(!tools||strlen(string(tools,"revision"))<=64);
    bool json_ok=inputs&&request&&profile&&cJSON_AddStringToObject(request,"source",source);
    if(json_ok&&context)json_ok=compiler_context(request,context);
    if(json_ok&&!context&&initial_tool){
        const char *revision=string(tools,"revision");
        json_ok=*revision&&strlen(revision)<=64&&cJSON_AddNumberToObject(request,"tool_number",initial_tool)&&
            cJSON_AddStringToObject(request,"tool_revision",revision);
    }
    const cJSON *context_tool=context?field(request,"tool_number"):NULL;
    int selected_tool=context?(cJSON_IsNumber(context_tool)&&isfinite(context_tool->valuedouble)&&context_tool->valuedouble>=1&&context_tool->valuedouble<=9999&&floor(context_tool->valuedouble)==context_tool->valuedouble?context_tool->valueint:0):initial_tool;
    p4_program_dispose(p);
    p->timing.clock_valid=clock_fn!=NULL;
    if(!json_ok){cJSON_Delete(request);cJSON_Delete(profile);fail(p,PIPNC_DIAG_PROGRAM_21015);return preparation_done(p,clock_fn,total_begin,false);}
    p->id=id;p->epoch=snapshot->epoch;p->limits_revision=snapshot->limits_revision;
    snprintf(p->name,sizeof(p->name),"%s",selected_name);
    p->initial_tool=selected_tool;
    for(unsigned a=0;a<3;a++){p->origin_count[a]=snapshot->origin_count[a];p->start_count[a]=snapshot->position_count[a];p->offset_count[a]=machine->workspace.offset_count[a];}
    if(tools){
        snprintf(p->tools_revision,sizeof(p->tools_revision),"%s",string(tools,"revision"));
        char *raw=native_program_json_print(tools);unsigned char digest[32];
        if(!raw||!SHA256((const unsigned char*)raw,raw?strlen(raw):0,digest)){
            cJSON_free(raw);cJSON_Delete(request);cJSON_Delete(profile);fail(p,PIPNC_DIAG_PROGRAM_21016);return preparation_done(p,clock_fn,total_begin,false);
        }
        cJSON_free(raw);for(unsigned i=0;i<32;i++)snprintf(p->tools_key+i*2,3,"%02x",digest[i]);
    }
    int64_t compiler_begin=clock_fn?clock_fn():0;
    p->source=calloc(1,sizeof(*p->source));
    if(p->source)p->source->ir=native_program_ir_compile_diagnostic(request,tools,profile,&p->error);
    p->timing.compiler_us=elapsed(p,clock_fn,compiler_begin);
    cJSON *context_copy=p->source&&p->source->ir?display_context(request):NULL;
    cJSON *preview_context=p->source&&p->source->ir?p4_program_preview_context(tools,profile):NULL;
    cJSON_Delete(request);cJSON_Delete(profile);
    if(!p->source||!p->source->ir){cJSON_Delete(context_copy);cJSON_Delete(preview_context);if(!p->error.id)fail(p,PIPNC_DIAG_PROGRAM_21017);return preparation_done(p,clock_fn,total_begin,false);}
    NativeProgramIRInfo info;if(!native_program_ir_info(p->source->ir,&info)||info.version!=NATIVE_PROGRAM_IR_VERSION||info.instruction_count>PROGRAM_EVENTS_MAX){cJSON_Delete(context_copy);cJSON_Delete(preview_context);fail(p,PIPNC_DIAG_PROGRAM_21018);return preparation_done(p,clock_fn,total_begin,false);}
    snprintf(p->key,sizeof(p->key),"%s",info.document_key);
    for(unsigned a=0;a<3;a++)p->source->offset_mm[a]=config->counts_per_mm[a]?(double)p->offset_count[a]/config->counts_per_mm[a]:NAN;
    p->document=native_program_ir_document(p->source->ir);
    if(!p->document||!context_copy||!preview_context){cJSON_Delete(context_copy);cJSON_Delete(preview_context);fail(p,PIPNC_DIAG_PROGRAM_21019);return preparation_done(p,clock_fn,total_begin,false);}
    if(!cJSON_AddItemToObject(p->document,"compile_context",context_copy)){cJSON_Delete(context_copy);cJSON_Delete(preview_context);fail(p,PIPNC_DIAG_PROGRAM_21019);return preparation_done(p,clock_fn,total_begin,false);}
    if(!cJSON_AddItemToObject(p->document,"preview_context",preview_context)){cJSON_Delete(preview_context);fail(p,PIPNC_DIAG_PROGRAM_21020);return preparation_done(p,clock_fn,total_begin,false);}
    bool valid=false;
    if(!admit){(void)fail(p,PIPNC_DIAG_PROGRAM_21023);valid=true;}
    else if(!p4_machine_settings_valid(machine)||!machine->motion_config_valid||!p4_control_config_valid(config)||!stationary(snapshot)||id<=snapshot->command_id)fail(p,PIPNC_DIAG_PROGRAM_21021);
    else valid=resolved(p,machine,config,percent,clock_fn);
    return preparation_done(p,clock_fn,total_begin,valid);
}

bool p4_program_prepare_with_tools(P4Program *p,const char *source,const char *name,uint64_t id,
    const P4MachineSettings *machine,const P4ControlConfig *config,const P4ControlSnapshot *snapshot,bool admit,double percent,
    const cJSON *tools,int initial_tool){
    return p4_program_prepare_with_context(p,source,name,id,machine,config,snapshot,admit,percent,tools,initial_tool,NULL);
}
bool p4_program_prepare(P4Program *p,const char *source,const char *name,uint64_t id,
    const P4MachineSettings *machine,const P4ControlConfig *config,const P4ControlSnapshot *snapshot,bool admit,double percent){
    return p4_program_prepare_with_tools(p,source,name,id,machine,config,snapshot,admit,percent,NULL,0);
}
