#include "p4_shadow.h"
#include <string.h>

#define SHADOW_EPOCH UINT64_C(1)
#define SHADOW_TICKS 30000U
#define SHADOW_US UINT64_C(30000000)
static int64_t (*shadow_clock)(void);
void p4_shadow_set_clock(int64_t (*clock_fn)(void)){shadow_clock=clock_fn;}
static void record_phase(P4Shadow *s,unsigned index,int64_t (*clock_fn)(void),int64_t *begin){
    if(!clock_fn)return;
    const int64_t end=clock_fn();
    const uint64_t elapsed=*begin>=0&&end>=*begin?(uint64_t)end-(uint64_t)*begin:0;
    const uint32_t us=elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
    s->status.phase_last_us[index]=us;
    if(us>s->status.phase_max_us[index])s->status.phase_max_us[index]=us;
    *begin=end;
}
static bool admission_result(P4Shadow *s,int64_t (*clock_fn)(void),int64_t *begin,bool result){
    record_phase(s,3,clock_fn,begin);return result;
}
static const char source[]=
    "G21 G90\nG61\nM5 M9\nG1 X-1 Y1 Z-1 F600\n"
    "G64 P0.002\nG91\nM98 P11 L120\nM98 P12 L120\nG90\nG61\n"
    "G17 G2 X-1 Y1 I-0.5 J0 F300\n"
    "G18 G3 X-1 Z-1 I-0.5 K0\n"
    "G19 G2 Y1 Z-1 J0 K-0.5\nG4 P0.01\nM0\nM5 M9\nM2\n"
    "O11\nG1 X-0.02 F600\nM99\nO12\nG1 X0.02 F600\nM99\n";
static P4Phase phase_name(unsigned phase){
    switch(phase){case P4_SHADOW_HOME:return P4_PHASE_HOME;case P4_SHADOW_PROGRAM:return P4_PHASE_PROGRAM;
    case P4_SHADOW_X:return P4_PHASE_PROBE_X;case P4_SHADOW_Y:return P4_PHASE_PROBE_Y;case P4_SHADOW_Z:return P4_PHASE_PROBE_Z;
    case P4_SHADOW_COMPLETE:return P4_PHASE_COMPLETE;case P4_SHADOW_FAILED:return P4_PHASE_FAILED;default:return P4_PHASE_IDLE;}
}
static void phase(P4Shadow *s,unsigned p){s->status.phase=p;s->status.phase_name=phase_name(p);}
void p4_shadow_abort(P4Shadow *s,P4Message reason){
    if(!s)return;
    s->status.active=s->status.passed=false;s->status.failed=true;phase(s,P4_SHADOW_FAILED);
    s->status.error=p4_message_present(reason)?reason:p4_message(P4_MSG_SHADOW_ABORTED);
    p4_control_abort(&s->control,p4_message(P4_MSG_SHADOW_ABORTED));s->output=s->control.output;
    for(unsigned a=0;a<3;a++){s->status.control[a]=0;s->status.velocity[a]=0;}
}
void p4_shadow_dispose(P4Shadow *s){
    if(!s||s->status.active)return;
    p4_control_abort(&s->control,p4_message(P4_MSG_SHADOW_DISPOSED));
    s->program.handed_off=false;p4_program_dispose(&s->program);memset(s,0,sizeof(*s));
}
bool p4_shadow_prepare(P4Shadow *s,const P4ControlConfig *cfg,const P4MachineSettings *machine){
    if(!s||s->status.active||!cfg||!machine)return false;
    p4_shadow_dispose(s);s->config=*cfg;s->config.work_enabled=false;
    if(!machine->motion_config_valid||!p4_control_config_valid(&s->config)){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_CONFIG));return false;}
    P4MachineSettings copy=*machine;copy.workspace.limits_enabled=copy.workspace.z_guard=false;
    copy.workspace.present=true;copy.workspace.present_keys=(1U<<11)-1U;
    copy.position[5].present=true;copy.position[5].present_keys=7;
    P4ControlSnapshot fake={.epoch=SHADOW_EPOCH,.limits_revision=1,.sample_us=1,.configured=true,.reference_mask=7,.enable_mask=7,.mode=P4_CONTROL_HOLD};
    for(unsigned a=0;a<3;a++){
        const double scale=cfg->counts_per_mm[a];
        s->config.trajectory.min[a]=(double)cfg->min_count[a]/scale;s->config.trajectory.max[a]=(double)cfg->max_count[a]/scale;s->config.trajectory.z_guard=false;
        fake.position_count[a]=cfg->home_count[a];copy.workspace.offset_count[a]=cfg->home_count[a];
        copy.position[5].requested_mm[a]=(double)cfg->home_count[a]/scale;copy.position[5].count[a]=cfg->home_count[a];
        copy.workspace.selected[a]=6;copy.workspace.min_slot[a]=copy.workspace.max_slot[a]=0;
        copy.workspace.min_count[a]=cfg->min_count[a];copy.workspace.max_count[a]=cfg->max_count[a];
        fake.output.control[a]=5;
        double start=(double)cfg->home_count[a]-8.*cfg->home[a].seek_sign*scale;
        if(start<cfg->min_count[a]||start>cfg->max_count[a]){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_EIGHT_MM_START_OUTSIDE));return false;}
    }
    if(!p4_program_prepare(&s->program,source,"Interner CPU1-Shadowtest",2,&copy,&s->config,&fake,true,100.)){
        P4Message error=s->program.message;
        error.child_id=p4_message_present(error)?error.id:P4_MSG_UNKNOWN;error.id=P4_MSG_SHADOW_PREPARE;
        p4_shadow_abort(s,error);return false;
    }
    if(s->program.motion_count!=244||!s->program.events||!s->program.stream){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_PLAN_COVERAGE));return false;}
    s->status.prepared=true;phase(s,P4_SHADOW_IDLE);return true;
}
int p4_shadow_produce_step(P4Shadow *s,unsigned budget){return s?p4_program_produce_step(&s->program,budget):-1;}
void p4_shadow_cancel(P4Shadow *s){if(s&&s->program.stream)p4_stream_cancel(s->program.stream);}
bool p4_shadow_begin(P4Shadow *s,uint64_t now,unsigned lag){
    if(!s||!s->status.prepared||s->status.active||s->status.failed||s->status.passed||!now||lag<1||lag>4)return false;
    if(!p4_control_init(&s->control,SHADOW_EPOCH,&s->config)){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_INIT));return false;}
    s->status.active=true;s->status.lag_cycles=lag;s->began_us=now;s->last_us=0;
    for(unsigned a=0;a<3;a++)s->physical_count[a]=(double)s->config.home_count[a]-8.*s->config.home[a].seek_sign*s->config.counts_per_mm[a];
    s->input.fresh=s->input.operational=true;phase(s,P4_SHADOW_HOME);return true;
}
static bool issue(P4Shadow *s,int mode,uint64_t id,int axis,int64_t target){
    P4ControlRequest r={.epoch=SHADOW_EPOCH,.sequence=s->control.sequence+1,.id=id,.mode=mode,.axis=axis,
        .deadline_us=s->last_us+200000U,.target_count=target};
    if(axis>=0){r.speed_mm_s=fmin(5.,s->config.motion[axis].max_speed);r.acceleration=s->config.motion[axis].acceleration;r.deceleration=s->config.motion[axis].deceleration;}
    if(p4_control_request(&s->control,&r)<0){p4_shadow_abort(s,s->control.error);return false;}
    s->request=r;return true;
}
static bool held(const P4Shadow *s){
    if(s->control.home.reference_mask!=7||s->control.mode!=P4_CONTROL_HOLD)return false;
    for(unsigned a=0;a<3;a++)if(s->input.actual_control[a]!=5||s->input.actual_velocity[a]||s->output.control[a]!=5||s->output.velocity[a])return false;
    return true;
}
static bool start_probe(P4Shadow *s,unsigned axis){
    int64_t current=s->control.raw_count[axis]-s->control.origin_count[axis];
    int64_t target=current-(int64_t)s->config.home[axis].seek_sign*s->config.counts_per_mm[axis];
    phase(s,P4_SHADOW_X+axis);return issue(s,P4_CONTROL_ABSOLUTE,3+axis,(int)axis,target);
}
bool p4_shadow_step(P4Shadow *s,uint64_t now){
    if(!s||!s->status.active)return false;
    if(!now||now<s->began_us||(s->last_us&&(now<=s->last_us||now-s->last_us>10000U))){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_TIME_GAP));return false;}
    if(s->status.cycles>=SHADOW_TICKS||now-s->began_us>=SHADOW_US){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_THIRTY_SECOND_LIMIT));return false;}
    int64_t (*clock_fn)(void)=shadow_clock;
    memset(s->status.phase_last_us,0,sizeof(s->status.phase_last_us));
    int64_t timing_begin=clock_fn?clock_fn():0;
    const double dt=s->last_us?(double)(now-s->last_us)/1e6:.001;s->last_us=now;s->input.sample_us=now;
    for(unsigned a=0;a<3;a++){
        s->input.counter[a]=(uint16_t)(int64_t)llround(s->physical_count[a]);
        s->input.actual_control[a]=s->output.control[a];s->input.actual_velocity[a]=s->output.velocity[a];
        s->input.status[a]=1U|((s->output.control[a]&1U)?2U:0U);
        const bool pressed=s->config.home[a].seek_sign>0?s->physical_count[a]>=s->config.home_count[a]:s->physical_count[a]<=s->config.home_count[a];
        if(pressed)s->input.status[a]|=1U<<11;
    }
    s->input.actual_aux_mask=s->output.aux_mask;
    record_phase(s,0,clock_fn,&timing_begin);
    int result=p4_control_step(&s->control,&s->input,&s->output);
    record_phase(s,1,clock_fn,&timing_begin);
    if(result<0){p4_shadow_abort(s,s->control.error);return false;}
    s->status.cycles++;s->status.modes_seen|=1U<<s->control.mode;
    const unsigned slot=(s->status.cycles-1)%s->status.lag_cycles;
    for(unsigned a=0;a<3;a++){
        /* Fractional counts remain in the physical accumulator. Only the PDO
         * observation is quantized; no velocity*dt rounding/drift each tick. */
        if(s->output.control[a]&1U){
            s->physical_count[a]+=s->delay[slot][a]*dt*s->config.counts_per_mm[a];
            s->delay[slot][a]=(double)s->output.velocity[a]/32767.*s->config.velocity_full_scale_mm_s[a];
        }else for(unsigned q=0;q<4;q++)s->delay[q][a]=0.;
        s->status.control[a]=s->output.control[a];s->status.velocity[a]=s->output.velocity[a];
        s->status.position_count[a]=s->control.raw_count[a]-s->control.origin_count[a];
        s->status.max_following_mm=fmax(s->status.max_following_mm,fabs(s->control.motion[a].error_mm));
    }
    s->status.reference_mask=s->control.home.reference_mask;
    record_phase(s,2,clock_fn,&timing_begin);
    if(s->status.phase==P4_SHADOW_HOME){
        if(!s->control.command_id){
            /* Exercise the same explicit native limits acknowledgement as
             * the real runtime, using only this private synthetic controller. */
            P4ControlLimits limits={.revision=s->program.limits_revision};
            for(unsigned a=0;a<3;a++){limits.min_count[a]=s->config.min_count[a];limits.max_count[a]=s->config.max_count[a];}
            if(p4_control_set_limits(&s->control,SHADOW_EPOCH,&limits)<0){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_LIMITS));return admission_result(s,clock_fn,&timing_begin,false);}
            if(!issue(s,P4_CONTROL_HOME,1,-1,0))return admission_result(s,clock_fn,&timing_begin,false);
        }
        else if(held(s)){
            if(p4_control_attach_program(&s->control,s->program.stream,s->program.events)<0){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_ATTACH));return admission_result(s,clock_fn,&timing_begin,false);}
            s->program.handed_off=true;phase(s,P4_SHADOW_PROGRAM);
            if(!issue(s,P4_CONTROL_PROGRAM,2,-1,0))return admission_result(s,clock_fn,&timing_begin,false);
        }
    }else if(s->status.phase==P4_SHADOW_PROGRAM){
        P4StreamSnapshot view;p4_stream_snapshot(s->program.stream,&view);
        s->status.window_handoffs=view.windows_consumed;
        if(view.ever_started&&view.source_line&&view.kind==2&&view.plane>=17&&view.plane<=19)s->status.planes_seen|=1U<<(view.plane-17);
        if(s->program.events->waiting){
            P4ControlRequest ack={.epoch=SHADOW_EPOCH,.sequence=s->control.sequence+1,.id=2,.mode=P4_CONTROL_EVENT_ACK,.axis=-1,
                .deadline_us=now+200000U,.event_index=s->program.events->index,.event_nonce=s->program.events->wait_nonce};
            if(p4_control_request(&s->control,&ack)<0){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_M0_ACK));return admission_result(s,clock_fn,&timing_begin,false);}s->status.event_acks++;
        }
        if(s->program.events->finished&&held(s)){
            if(s->status.planes_seen!=7||!s->status.event_acks||s->program.events->dwell_elapsed_seconds<.009999||s->status.window_handoffs<2){p4_shadow_abort(s,p4_message(P4_MSG_SHADOW_RUNTIME_COVERAGE));return admission_result(s,clock_fn,&timing_begin,false);}
            if(!start_probe(s,0))return admission_result(s,clock_fn,&timing_begin,false);
        }
    }else if(s->status.phase>=P4_SHADOW_X&&s->status.phase<=P4_SHADOW_Z&&s->control.finished&&held(s)){
        unsigned axis=s->status.phase-P4_SHADOW_X;
        if(axis<2){if(!start_probe(s,axis+1))return admission_result(s,clock_fn,&timing_begin,false);}
        else{s->status.active=false;s->status.passed=true;phase(s,P4_SHADOW_COMPLETE);return admission_result(s,clock_fn,&timing_begin,true);}
    }
    if((s->status.cycles%20)==0){
        s->request.sequence=s->control.sequence+1;s->request.deadline_us=now+200000U;
        if(p4_control_request(&s->control,&s->request)<0){p4_shadow_abort(s,s->control.error);return admission_result(s,clock_fn,&timing_begin,false);}
    }
    return admission_result(s,clock_fn,&timing_begin,true);
}
void p4_shadow_record_timing(P4Shadow *s,uint32_t us){if(s){s->status.last_step_us=us;if(us>s->status.max_step_us)s->status.max_step_us=us;}}
void p4_shadow_snapshot(const P4Shadow *s,P4ShadowSnapshot *out){if(out){if(s)*out=s->status;else memset(out,0,sizeof(*out));}}
