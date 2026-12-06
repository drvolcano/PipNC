#include "p4_ui_program.h"
#include "p4_message_json.h"
#include "p4_ui_state.h"
#include "p4_ui_policy.h"
#include "p4_program.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAFE_INTEGER UINT64_C(9007199254740991)
#define PREPARE_US UINT64_C(180000000)
#define START_ACK_US UINT64_C(250000)
#define FRESH_US UINT64_C(10000)
typedef struct {
    uint64_t generation,id,epoch,limits_revision,accepted_us,submitted_us;
    double requested_percent;
    int64_t start_count[3];
    bool bound,reserving,pending,awaiting_reply,submitting,sent,seen_native,completed,aborted;
    char owner[33],client[97],key[65];P4Message message;P4Phase end_phase;
} UiProgram;
typedef enum { END_RUN, CANCEL_PREPARATION, REJECT_START } ProgramEnd;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static UiProgram job;
static UiProgram copied(void){UiProgram value;portENTER_CRITICAL(&lock);value=job;portEXIT_CRITICAL(&lock);return value;}
static const cJSON *get(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static bool fail(PipNcDiagnostic *error,PipNcDiagnosticId id){return pipnc_diagnostic_fail(error,id);}
static bool fail_percent(PipNcDiagnostic *error,const cJSON *value){
    if(error&&!error->id){*error=pipnc_diagnostic(PIPNC_DIAG_UI_PROGRAM_OVERRIDE_PREREQUISITES);pipnc_diagnostic_token(error,"override_percent");
        error->payload=PIPNC_PAYLOAD_RANGE;error->fields|=PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM;error->data.range.minimum=1;error->data.range.maximum=100;
        if(cJSON_IsNumber(value)){error->fields|=PIPNC_DIAG_HAS_ACTUAL;error->data.range.actual=value->valuedouble;}}
    return false;
}
static const char *text(const char *s){return s?s:"";}
static bool equal(const char *a,const char *b){return !strcmp(text(a),text(b));}
static const char *string(const cJSON *o,const char *key,size_t maximum){
    const cJSON *v=get(o,key);return cJSON_IsString(v)&&v->valuestring&&strlen(v->valuestring)<=maximum?v->valuestring:NULL;
}
static bool token(const char *s){
    if(!s||strlen(s)<32||strlen(s)>96)return false;
    for(;*s;s++)if(!((*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')||(*s>='0'&&*s<='9')||*s=='-'||*s=='_'))return false;
    return true;
}
static bool key_valid(const char *s){
    if(!s||strlen(s)!=64)return false;
    for(;*s;s++)if(!((*s>='0'&&*s<='9')||(*s>='a'&&*s<='f')))return false;
    return true;
}
static bool keys(const cJSON *o,const char *allowed){
    if(!cJSON_IsObject(o))return false;
    for(const cJSON *a=o->child;a;a=a->next){
        if(!a->string)return false;
        bool found=false;const char *p=allowed;size_t n=strlen(a->string);
        while(*p){const char *end=strchr(p,',');size_t length=end?(size_t)(end-p):strlen(p);
            if(n==length&&!memcmp(a->string,p,n)){found=true;break;}
            if(!end)break;
            p=end+1;
        }
        if(!found)return false;
        for(const cJSON *b=a->next;b;b=b->next)if(b->string&&!strcmp(a->string,b->string))return false;
    }
    return true;
}
static bool number(const cJSON *o,const char *key,double low,double high,double *out){
    const cJSON *v=get(o,key);if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<low||v->valuedouble>high)return false;
    *out=v->valuedouble;return true;
}
static bool healthy(const P4RuntimeSnapshot *s,uint64_t now){
    /* An admission remains 10 ms even though cyclic UI permissions use 250 ms. */
    const P4UiFacts facts=p4_ui_facts(s,now,FRESH_US,s->machine_config_valid);
    return facts.motion_ready&&facts.referenced;
}
static bool hold(const P4RuntimeSnapshot *s,bool outputs_off){return p4_ui_hold(s,outputs_off);}
static bool owned(const P4UiSession *session,const P4RuntimeSnapshot *s){
    return session&&session->authenticated&&!session->observer&&session->ready&&session->epoch&&
        session->epoch==s->controller_epoch&&s->owner_active&&p4_ui_commands_owned(session);
}
static bool owner_bound(const UiProgram *p,const P4UiSession *session){
    return session&&session->authenticated&&!session->observer&&session->ready&&session->epoch==p->epoch&&
        (p->sent||(p->owner[0]&&equal(p->owner,session->owner_token)))&&p4_ui_commands_owned(session);
}
static bool run_client(const UiProgram *p,const P4UiSession *session,const char *client){
    return token(client)&&(equal(client,p->client)||(p->sent&&!equal(p->owner,session->owner_token)));
}
static void run_label(uint64_t id,char out[40]){snprintf(out,40,"p4-%"PRIu64,id);}
static void abort_job(const UiProgram *p,P4Message reason,ProgramEnd end){
    const bool cancel_preparation=end!=END_RUN;
    bool changed=false;
    portENTER_CRITICAL(&lock);
    if(job.generation==p->generation&&job.bound&&!job.completed&&!job.aborted&&
       (!cancel_preparation||(!job.submitting&&!job.sent))){
        job.pending=job.reserving=job.submitting=job.awaiting_reply=false;job.aborted=true;
        job.message=reason;job.end_phase=end==REJECT_START?P4_PHASE_START_REJECTED:P4_PHASE_ABORTED;changed=true;
    }
    portEXIT_CRITICAL(&lock);
    if(changed&&cancel_preparation&&p->id)
        p4_runtime_cancel_program_preparation(p->owner,p->epoch,p->id);
}
bool p4_ui_program_handles(const char *action){
    static const char *const names[]={"program_start","program_read","program_pause","program_resume","program_abort","program_override"};
    for(unsigned i=0;action&&i<sizeof(names)/sizeof(*names);i++)if(!strcmp(action,names[i]))return true;
    return false;
}
static bool replace(cJSON *o,const char *key,cJSON *v){
    if(!v)return false;
    cJSON_DeleteItemFromObjectCaseSensitive(o,key);
    if(!cJSON_AddItemToObject(o,key,v)){cJSON_Delete(v);return false;}
    return true;
}
bool p4_ui_program_project(cJSON *program,const P4UiSession *session){
    if(!cJSON_IsObject(program))return false;
    if(session&&session->input_locked&&(!replace(program,"can_resume",cJSON_CreateFalse())||
       !replace(program,"can_override",cJSON_CreateFalse())))return false;
    UiProgram p=copied();
    if(!p.bound||!p.id||!session||p.epoch!=session->epoch)return true;
    const cJSON *native=get(program,"native_id");
    const cJSON *phase_value=get(program,"native_phase");
    const int phase=cJSON_IsNumber(phase_value)?phase_value->valueint:P4_PHASE_UNKNOWN;
    /* A later external job is factual and must not be hidden by old history. */
    if(cJSON_IsNumber(native)&&native->valuedouble!=(double)p.id)return true;
    if((p.completed||p.aborted)&&(phase==P4_PHASE_PREPARING||phase==P4_PHASE_LOADING))return true;
    const bool metadata=cJSON_IsNumber(native)&&native->valuedouble==(double)p.id&&equal(string(program,"document_key",64),p.key);
    const bool native_bound=metadata&&phase!=P4_PHASE_UNKNOWN&&phase!=P4_PHASE_PREPARING&&phase!=P4_PHASE_LOADING&&phase!=P4_PHASE_READY&&phase!=P4_PHASE_IDLE;
    const bool pending=p.pending||p.reserving||p.submitting||
        ((!p.seen_native||!native_bound)&&!p.aborted&&!p.completed);
    char label[40];run_label(p.id,label);
    if(!replace(program,"run_id",cJSON_CreateString(label))||!replace(program,"document_key",cJSON_CreateString(p.key))||
       !replace(program,"source_key",cJSON_CreateString(p.key)))return false;
    if(pending||p.aborted){
        const char *const unknown[]={"native_id","source_line","instruction_index","native_motion_index","native_motion_source_line","position","target","motion_fraction","progress_percent","loaded_blocks"};
        for(unsigned i=0;i<sizeof(unknown)/sizeof(*unknown);i++)if(get(program,unknown[i])&&!replace(program,unknown[i],cJSON_CreateNull()))return false;
        if(!replace(program,"status",cJSON_CreateString(p.aborted?"aborted":"running"))||
           !replace(program,"native_phase",cJSON_CreateNumber(p.aborted?p.end_phase:P4_PHASE_PREPARING)))return false;
    }
    if(!metadata){
        const char *const unknown[]={"origin","total_blocks","motion_blocks","event_blocks","total_plan_seconds","remaining_seconds"};
        for(unsigned i=0;i<sizeof(unknown)/sizeof(*unknown);i++)if(get(program,unknown[i])&&!replace(program,unknown[i],cJSON_CreateNull()))return false;
        if(!replace(program,"name",cJSON_CreateString("")))return false;
    }
    if(pending&&!native_bound){
        if(!replace(program,"override_requested_percent",cJSON_CreateNumber(p.requested_percent))||
           !replace(program,"override_percent",cJSON_CreateNumber(100.))||
           !replace(program,"override_preparing",cJSON_CreateFalse()))return false;
    }
    if(p.aborted&&p.message.id&&!replace(program,"message",p4_message_json(p.message)))return false;
    const bool own=owner_bound(&p,session);
    if(pending||p.aborted||p.completed||!own){
        const char *const controls[]={"can_pause","can_resume"};
        for(unsigned i=0;i<sizeof(controls)/sizeof(*controls);i++)if(!replace(program,controls[i],cJSON_CreateFalse()))return false;
    }
    /* An inactive run's tempo selector configures the next explicit Start;
     * changing that local selection does not call program_override. */
    if((pending||(!p.aborted&&!p.completed&&!own))&&!replace(program,"can_override",cJSON_CreateFalse()))return false;
    return true;
}
static cJSON *reply(const P4UiSession *session,const char *client,bool preview,PipNcDiagnostic *error){
    P4RuntimeSnapshot *s=malloc(sizeof(*s));P4MachineSettings *m=malloc(sizeof(*m));
    if(!s||!m){free(s);free(m);fail(error,PIPNC_DIAG_UI_PROGRAM_STATUS_MEMORY);return NULL;}
    p4_runtime_snapshot(s);p4_runtime_machine(m);
    cJSON *program=p4_ui_state_program(s,m,session,(uint64_t)esp_timer_get_time());free(s);free(m);
    if(!program||!p4_ui_program_project(program,session)){cJSON_Delete(program);return NULL;}
    UiProgram p=copied();char label[40];run_label(p.id,label);
    const bool can=p.bound&&owner_bound(&p,session)&&run_client(&p,session,client)&&
        equal(string(program,"run_id",40),label)&&!p.aborted;
    cJSON *out=cJSON_CreateObject();if(!out){cJSON_Delete(program);return NULL;}
    if(!cJSON_AddItemToObject(out,"program",program)){cJSON_Delete(program);cJSON_Delete(out);return NULL;}
    if(!cJSON_AddBoolToObject(out,"can_control",can)){cJSON_Delete(out);return NULL;}
    if(preview){
        P4RuntimeSnapshot *bound=malloc(sizeof(*bound)),*current=malloc(sizeof(*current));
        if(!bound||!current){free(bound);free(current);cJSON_Delete(out);return NULL;}
        char *raw=p4_runtime_program_document_bound(bound);cJSON *document=NULL;
        if(raw){
            const char *end=NULL;document=cJSON_ParseWithOpts(raw,&end,true);
            p4_runtime_snapshot(current);
            const char *key=string(get(document,"preview"),"document_key",64);
            char bound_run[40];run_label(bound->program_id,bound_run);
            bool consistent=document&&key&&equal(key,bound->program_key)&&bound->controller_epoch==current->controller_epoch&&
                bound->program_id==current->program_id&&equal(bound->program_key,current->program_key)&&
                equal(string(program,"document_key",64),key)&&equal(string(program,"run_id",40),bound_run)&&
                cJSON_IsString(get(document,"source"));
            /* The pending job never borrows a previous cached document. */
            if(p.bound&&p.epoch==bound->controller_epoch&&p.id&&equal(string(program,"run_id",40),label))
                consistent=consistent&&bound->program_id==p.id&&equal(key,p.key);
            if(!consistent){cJSON_Delete(document);document=NULL;}
            free(raw);
        }
        free(bound);free(current);
        if(!document)document=cJSON_CreateNull();
        if(!document||!cJSON_AddItemToObject(out,"preview_result",document)){cJSON_Delete(document);cJSON_Delete(out);return NULL;}
    }
    return out;
}
static bool start(const P4UiSession *session,const cJSON *data,PipNcDiagnostic *error){
    if(!keys(data,"source,document_key,client_token,override_percent,preview_tool_diameter,tool_number,tool_revision"))return fail(error,PIPNC_DIAG_UI_PROGRAM_START_SCHEMA);
    const char *source=string(data,"source",P4_PROGRAM_SOURCE_MAX),*key=string(data,"document_key",64),*client=string(data,"client_token",96);
    double percent=100.;
    if(!source||!*source||!key_valid(key)||!token(client)||(get(data,"override_percent")&&!number(data,"override_percent",1.,100.,&percent)))
        return fail(error,PIPNC_DIAG_UI_PROGRAM_START_IDENTITY);
    const cJSON *diameter=get(data,"preview_tool_diameter");double value;
    if((diameter&&!cJSON_IsNull(diameter)&&!number(data,"preview_tool_diameter",.001,1000.,&value))||
       (!!get(data,"tool_number")!=!!get(data,"tool_revision"))||
       (get(data,"tool_number")&&(!number(data,"tool_number",1.,9999.,&value)||floor(value)!=value||!key_valid(string(data,"tool_revision",64)))))
        return fail(error,PIPNC_DIAG_UI_PROGRAM_TOOL_CONTEXT);
    cJSON *context=cJSON_CreateObject();if(!context)return fail(error,PIPNC_DIAG_UI_PROGRAM_CONTEXT_MEMORY);
    const char *const fields[]={"preview_tool_diameter","tool_number","tool_revision"};
    for(unsigned i=0;i<3;i++)if(get(data,fields[i])){
        cJSON *value=cJSON_Duplicate(get(data,fields[i]),true);
        if(!value||!cJSON_AddItemToObject(context,fields[i],value)){cJSON_Delete(value);cJSON_Delete(context);return fail(error,PIPNC_DIAG_UI_PROGRAM_CONTEXT_MEMORY);}
    }
    P4RuntimeSnapshot *s=malloc(sizeof(*s));if(!s){cJSON_Delete(context);return fail(error,PIPNC_DIAG_UI_PROGRAM_START_MEMORY);}
    uint64_t now=(uint64_t)esp_timer_get_time();p4_runtime_snapshot(s);
    bool ok=owned(session,s)&&!p4_ui_manual_busy(session)&&healthy(s,now)&&hold(s,true)&&s->control.mode==P4_CONTROL_HOLD&&
        !s->control.program_active&&!s->control.program_attached&&!s->program_preparing&&!s->program_ready;
    if(!ok){free(s);cJSON_Delete(context);return fail(error,PIPNC_DIAG_UI_PROGRAM_START_PREREQUISITES);}
    UiProgram next={.bound=true,.reserving=true,.pending=true,.awaiting_reply=true,.requested_percent=percent,.epoch=session->epoch,.limits_revision=s->control.limits_revision,.accepted_us=now};
    memcpy(next.start_count,s->control.position_count,sizeof(next.start_count));free(s);
    snprintf(next.owner,sizeof(next.owner),"%s",session->owner_token);snprintf(next.client,sizeof(next.client),"%s",client);snprintf(next.key,sizeof(next.key),"%s",key);
    portENTER_CRITICAL(&lock);
    ok=!job.bound||job.completed||job.aborted;
    if(ok){next.generation=job.generation+1;job=next;}
    portEXIT_CRITICAL(&lock);
    if(!ok){cJSON_Delete(context);return fail(error,PIPNC_DIAG_UI_PROGRAM_PREVIOUS_ACTIVE);}
    ok=p4_runtime_prepare_program_context(next.owner,source,"Programm",percent,context,error);cJSON_Delete(context);
    next.id=ok?p4_runtime_program_preparation_id(next.owner,next.epoch):0;
    if(!ok||!next.id||next.id>SAFE_INTEGER){abort_job(&next,p4_message(P4_MSG_PROGRAM_PREPARATION_INVALID),CANCEL_PREPARATION);return false;}
    portENTER_CRITICAL(&lock);
    ok=job.generation==next.generation&&job.pending&&!job.aborted;
    if(ok){job.id=next.id;job.reserving=false;}
    portEXIT_CRITICAL(&lock);
    if(!ok){p4_runtime_cancel_program_preparation(next.owner,next.epoch,next.id);return fail(error,PIPNC_DIAG_UI_PROGRAM_START_WITHDRAWN);}
    return true;
}
static bool bound_request(const P4UiSession *session,const cJSON *data,UiProgram *p,P4RuntimeSnapshot *s,PipNcDiagnostic *error){
    *p=copied();p4_runtime_snapshot(s);char label[40];run_label(p->id,label);
    const char *client=string(data,"client_token",96);
    if(!p->bound||!p->id||!owner_bound(p,session)||!owned(session,s)||!run_client(p,session,client)||
       !equal(string(data,"run_id",40),label)||s->controller_epoch!=p->epoch)
        return fail(error,PIPNC_DIAG_UI_PROGRAM_RUN_IDENTITY);
    return true;
}
cJSON *p4_ui_program_request(const P4UiSession *session,const char *action,const cJSON *data,P4UiSubmitFn submit,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    if(!p4_ui_program_handles(action)||!cJSON_IsObject(data))return fail(error,PIPNC_DIAG_UI_PROGRAM_REQUEST_SCHEMA),NULL;
    bool reading=equal(action,"program_read");const char *client=string(data,"client_token",96);
    if(reading){
        const cJSON *include=get(data,"include_preview");
        if(!keys(data,"client_token,include_preview")||(get(data,"client_token")&&!token(client))||(include&&!cJSON_IsBool(include)))return fail(error,PIPNC_DIAG_UI_PROGRAM_READ_SCHEMA),NULL;
        cJSON *out=reply(session,client,cJSON_IsTrue(include),error);if(!out)fail(error,PIPNC_DIAG_UI_PROGRAM_STATUS_MEMORY);return out;
    }
    if(session&&session->input_locked&&(equal(action,"program_start")||equal(action,"program_resume")||equal(action,"program_override")))
        return fail(error,PIPNC_DIAG_UI_PROGRAM_MOTION_LOCKED),NULL;
    if(equal(action,"program_start")){
        if(!submit)return fail(error,PIPNC_DIAG_UI_PROGRAM_PARAMETERS),NULL;
        if(!start(session,data,error))return NULL;
        cJSON *out=reply(session,client,false,error);
        if(!out){UiProgram p=copied();abort_job(&p,p4_message(P4_MSG_PROGRAM_RESPONSE_MEMORY),CANCEL_PREPARATION);fail(error,PIPNC_DIAG_UI_PROGRAM_START_REPLY_MEMORY);}
        return out;
    }
    bool resume=equal(action,"program_resume"),override=equal(action,"program_override"),aborting=equal(action,"program_abort");
    const char *allowed=override?"run_id,client_token,override_percent":resume?"run_id,client_token,wait_event_index,wait_nonce":"run_id,client_token";
    if(!keys(data,allowed))return fail(error,PIPNC_DIAG_UI_PROGRAM_PARAMETERS),NULL;
    P4RuntimeSnapshot *s=malloc(sizeof(*s));if(!s)return fail(error,PIPNC_DIAG_UI_PROGRAM_STATUS_MEMORY),NULL;UiProgram p;
    bool ok=bound_request(session,data,&p,s,error);
    if(ok&&aborting){
        if(p.completed||p.aborted){ok=false;fail(error,PIPNC_DIAG_UI_PROGRAM_FINISHED);}
        else if((ok=p4_runtime_abort_program(session->owner_token,p.epoch,p.id,error)))
            abort_job(&p,p4_message(P4_MSG_RUNTIME_OPERATOR_STOP),END_RUN);
    }else if(ok){
        const P4ControlSnapshot *c=&s->control;uint64_t now=(uint64_t)esp_timer_get_time();
        ok=p.sent&&!p.aborted&&!p.completed&&healthy(s,now)&&s->program_id==p.id&&c->program_id==p.id&&
            equal(s->program_key,p.key)&&c->program_active&&c->limits_revision==p.limits_revision;
        if(!ok)fail(error,PIPNC_DIAG_UI_PROGRAM_CURRENT_REQUIRED);
        else if(override){
            double percent;
            ok=c->can_override&&!s->program_preparing&&number(data,"override_percent",1.,100.,&percent);
            if(ok)ok=p4_runtime_override(session->owner_token,p.epoch,p.id,percent,error);
            else fail_percent(error,get(data,"override_percent"));
        }else{
            P4ControlRequest request={.epoch=p.epoch,.id=p.id,.mode=P4_CONTROL_PROGRAM,.axis=-1,.pause=!resume};
            if(resume){
                ok=c->program_paused&&hold(s,false)&&!s->program_preparing;
                if(ok&&c->program_phase==P4_PHASE_M0){
                    double index,nonce;ok=number(data,"wait_event_index",0.,s->program_event_count? s->program_event_count-1.:0.,&index)&&
                        number(data,"wait_nonce",1.,(double)SAFE_INTEGER,&nonce)&&floor(index)==index&&floor(nonce)==nonce&&
                        s->program_event_count&&index==c->event_index&&nonce==(double)c->event_nonce;
                    if(ok){request.mode=P4_CONTROL_EVENT_ACK;request.event_index=(unsigned)index;request.event_nonce=(uint64_t)nonce;}
                }else if(get(data,"wait_event_index")||get(data,"wait_nonce"))ok=false;
                if(!ok)fail(error,PIPNC_DIAG_UI_PROGRAM_PAUSE_UNCONFIRMED);
            }else if(c->program_paused||c->program_phase==P4_PHASE_M0){ok=false;fail(error,PIPNC_DIAG_UI_PROGRAM_ALREADY_PAUSED);}
            if(ok)ok=submit&&submit(session->owner_token,p.epoch,&request,error);
        }
    }
    free(s);if(!ok)return NULL;
    cJSON *out=reply(session,client,false,error);
    if(!out)fail(error,PIPNC_DIAG_UI_PROGRAM_REPLY_MEMORY);
    return out;
}
void p4_ui_program_tick(P4UiSubmitFn submit,uint64_t now){
    UiProgram p=copied();if(!p.bound||p.completed||p.aborted)return;
    P4RuntimeSnapshot *s=malloc(sizeof(*s));if(!s)return;
    p4_runtime_snapshot(s);
    if(p.reserving||p.submitting){free(s);return;}
    if(p.pending){
        bool valid=p.owner[0]&&p4_runtime_owned(p.owner)&&s->owner_active&&s->controller_epoch==p.epoch&&healthy(s,now)&&
            s->control.limits_revision==p.limits_revision;
        if(!valid){free(s);abort_job(&p,p4_message(P4_MSG_PROGRAM_PERMISSION_LOST),CANCEL_PREPARATION);return;}
        if(now<p.accepted_us||now-p.accepted_us>PREPARE_US||p4_runtime_program_preparation_id(p.owner,p.epoch)!=p.id){
            free(s);abort_job(&p,p4_message(P4_MSG_PROGRAM_PREPARATION_EXPIRED),REJECT_START);return;
        }
        if(p.awaiting_reply){free(s);return;}
        if(s->program_preparing){free(s);return;}
        valid=s->program_ready&&s->program_id==p.id&&equal(s->program_key,p.key)&&!s->program_message.id&&!s->program_error.id&&
            hold(s,true)&&s->control.mode==P4_CONTROL_HOLD&&!s->control.program_active&&!s->control.program_attached;
        for(unsigned a=0;a<3;a++){
            const int64_t x=p.start_count[a],y=s->control.position_count[a];
            uint64_t d=x>=y?(uint64_t)x-(uint64_t)y:(uint64_t)y-(uint64_t)x;valid=valid&&d<=2;
        }
        if(!valid){
            P4Message reason=p4_message(P4_MSG_PROGRAM_BINDING_INVALID);
            if(s->program_id==p.id&&(s->program_message.id||s->program_error.id))reason=s->program_message;
            free(s);abort_job(&p,reason,REJECT_START);return;
        }
        portENTER_CRITICAL(&lock);
        valid=job.generation==p.generation&&job.pending&&!job.submitting&&!job.aborted;
        if(valid){job.pending=false;job.submitting=true;}
        portEXIT_CRITICAL(&lock);
        free(s);if(!valid)return;
        P4ControlRequest request={.epoch=p.epoch,.id=p.id,.mode=P4_CONTROL_PROGRAM,.axis=-1};PipNcDiagnostic error={0};
        bool accepted=submit&&submit(p.owner,p.epoch,&request,&error);
        portENTER_CRITICAL(&lock);
        valid=job.generation==p.generation&&!job.aborted&&job.submitting;
        if(valid){job.submitting=false;if(accepted){job.sent=true;job.submitted_us=now;}}
        portEXIT_CRITICAL(&lock);
        if(!accepted)abort_job(&p,p4_message(P4_MSG_PROGRAM_START_REJECTED),REJECT_START);
        return;
    }
    if(p.sent){
        if(s->controller_epoch!=p.epoch||s->mode==P4_FAULT||s->control.limits_revision!=p.limits_revision){
            free(s);abort_job(&p,p4_message(P4_MSG_PROGRAM_TERMINATED),END_RUN);return;
        }
        bool native=s->program_id==p.id&&s->control.program_id==p.id&&equal(s->program_key,p.key);
        if(native){
            const P4ControlSnapshot *c=&s->control;
            if(c->program_error.id){free(s);abort_job(&p,p4_message(P4_MSG_RUNTIME_CONTROLLER_FAULT),END_RUN);return;}
            bool complete=c->program_finished&&!c->program_active&&c->mode==P4_CONTROL_HOLD&&hold(s,true);
            portENTER_CRITICAL(&lock);
            if(job.generation==p.generation&&!job.aborted){job.seen_native=true;if(complete)job.completed=true;}
            portEXIT_CRITICAL(&lock);
            if(!c->program_active&&!complete){free(s);abort_job(&p,p4_message(P4_MSG_PROGRAM_TERMINATED),END_RUN);return;}
        }else if(p.seen_native||now<p.submitted_us||now-p.submitted_us>START_ACK_US||s->program_id!=p.id){
            free(s);abort_job(&p,p4_message(P4_MSG_PROGRAM_START_UNCONFIRMED),END_RUN);return;
        }
    }
    free(s);
}
void p4_ui_program_reply(const char *owner,bool delivered){
    if(!owner||!*owner)return;
    UiProgram p=copied();
    if(!p.bound||!p.pending||p.aborted||!equal(p.owner,owner))return;
    if(!delivered){abort_job(&p,p4_message(P4_MSG_PROGRAM_REPLY_LOST),CANCEL_PREPARATION);return;}
    if(!p4_runtime_owned(owner))return;
    portENTER_CRITICAL(&lock);
    if(job.generation==p.generation&&job.pending&&!job.reserving&&!job.aborted&&job.id)job.awaiting_reply=false;
    portEXIT_CRITICAL(&lock);
}
void p4_ui_program_closed(const char *owner){
    if(!owner||!*owner)return;
    UiProgram p=copied();if(p.bound&&equal(p.owner,owner))abort_job(&p,p4_message(P4_MSG_PROGRAM_BROWSER_CLOSED),CANCEL_PREPARATION);
}
