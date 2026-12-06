#include "p4_plan_benchmark.h"
#include "p4_program.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    P4MachineSettings machine;P4ControlConfig control;
    P4ControlSnapshot snapshot;P4Program program;
} LocalPlan;
static bool invalid(P4PlanBenchmarkResult *out,uint32_t id){out->error=pipnc_diagnostic(id);return false;}
static bool first_successor(P4PlanBenchmarkResult *out,P4Program *program){
    out->successor_checked=true;
    if(!program->stream)return true;
    P4StreamSnapshot view;p4_stream_snapshot(program->stream,&view);
    if(view.total_known&&view.generation==1)return true; /* The initial plan already covers EOF. */
    out->successor_required=true;
    if(view.published_generation){out->successor_ready=true;return true;}
    int64_t (*clock_fn)(void)=p4_program_clock();
    const int64_t begin=clock_fn?clock_fn():0;
    out->successor_clock_valid=clock_fn&&begin>=0;
    for(unsigned batch=0;batch<128;batch++){
        int result=p4_program_produce_step(program,32);out->successor_batches++;
        p4_stream_snapshot(program->stream,&view);
        if(result>=0&&!view.fault&&!view.cancelled&&!view.error.id&&!view.published_generation&&!view.producer_done)p4_program_cooperate();
        if(clock_fn){
            int64_t end=clock_fn();
            if(begin<0||end<begin){
                out->successor_clock_valid=false;out->successor_us=0;
                out->successor_message_id=PIPNC_DIAG_PLAN_SUCCESSOR_CLOCK;return false;
            }
            out->successor_us=(uint64_t)end-(uint64_t)begin;
        }
        if(result<0||view.fault||view.cancelled||view.error.id){
            out->successor_message_id=view.error.id?view.error.id:P4_MSG_STREAM_PREPARE;return false;
        }
        if(clock_fn&&out->successor_us>UINT64_C(10000000)){
            out->successor_message_id=PIPNC_DIAG_PLAN_SUCCESSOR_TIMEOUT;return false;
        }
        if(view.published_generation){out->successor_ready=true;return true;}
        if(view.producer_done){
            out->successor_message_id=PIPNC_DIAG_PLAN_SUCCESSOR_EOF;return false;
        }
    }
    out->successor_message_id=PIPNC_DIAG_PLAN_SUCCESSOR_BATCHES;return false;
}
bool p4_plan_benchmark_run(P4PlanBenchmarkResult *out,const char *source,
    const P4MachineSettings *machine,const P4ControlConfig *config){
    if(!out)return false;
    memset(out,0,sizeof(*out));
    if(!source||!source[0]||strlen(source)>P4_PROGRAM_SOURCE_MAX)return invalid(out,PIPNC_DIAG_PLAN_SOURCE);
    out->source_bytes=(uint32_t)strlen(source);
    if(!machine||!config||!p4_machine_settings_valid(machine)||!machine->motion_config_valid||!p4_control_config_valid(config))
        return invalid(out,PIPNC_DIAG_PLAN_CONFIGURATION);
    LocalPlan *local=calloc(1,sizeof(*local));
    if(!local)return invalid(out,PIPNC_DIAG_PLAN_MEMORY);
    local->machine=*machine;local->control=*config;
    P4MachineSettings *copy=&local->machine;P4ControlConfig *control=&local->control;
    const double center[3]={200.,200.,62.5};
    copy->workspace.present=true;copy->workspace.present_keys=(1U<<11)-1U;
    copy->workspace.limits_enabled=copy->workspace.z_guard=false;
    copy->position[5].present=true;copy->position[5].present_keys=7;
    local->snapshot=(P4ControlSnapshot){.configured=true,.epoch=1,.limits_revision=1,.sample_us=1,
        .reference_mask=7,.enable_mask=7,.mode=P4_CONTROL_HOLD};
    control->work_enabled=false;
    for(unsigned a=0;a<3;a++){
        double counts=center[a]*config->counts_per_mm[a];
        if(!isfinite(counts)||counts<(double)config->min_count[a]||counts>(double)config->max_count[a]||counts!=(double)llround(counts)){
            free(local);return invalid(out,PIPNC_DIAG_PLAN_CENTER);
        }
        copy->position[5].requested_mm[a]=center[a];copy->workspace.selected[a]=6;
        copy->workspace.min_slot[a]=copy->workspace.max_slot[a]=0;
        local->snapshot.position_count[a]=(int64_t)llround(counts);local->snapshot.output.control[a]=5;
        out->synthetic_start_count[a]=local->snapshot.position_count[a];
    }
    if(!p4_machine_settings_rederive(copy,&out->error)){free(local);return false;}
    P4Program *program=&local->program;
    bool ok=p4_program_prepare(program,source,"Lokaler Planungsbenchmark",1,copy,control,&local->snapshot,true,100.);
    out->ready=ok&&program->ready;out->motion_count=program->motion_count;out->event_count=program->event_count;
    out->rolling=true;out->window_segments=P4_STREAM_WINDOW_SEGMENTS;
    out->stream_bytes=program->stream?(uint32_t)p4_stream_size():0;
    out->event_bytes=program->events?(uint32_t)sizeof(*program->events):0;
    out->buffer_bytes=out->stream_bytes+out->event_bytes;
    if(program->stream){P4StreamSnapshot view;p4_stream_snapshot(program->stream,&view);out->total_known=view.total_known;out->buffered_seconds=view.buffered_seconds;}
    else out->total_known=program->ready;
    out->message_id=program->message.id;out->planned_seconds=program->estimated_seconds;out->timing=program->timing;
    snprintf(out->key,sizeof(out->key),"%s",program->key);out->error=program->error;
    bool successor=out->ready&&first_successor(out,program);
    p4_program_dispose(program);free(local);
    return out->ready&&successor;
}
