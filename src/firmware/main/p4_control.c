#include "p4_control.h"
#include "p4_portable_messages.h"
#include <limits.h>
#include <stdlib.h>

#define COUNT_LIMIT INT64_C(281474976710656) /* Exact double/count boundary. */
static bool count_ok(int64_t n){return n>=-COUNT_LIMIT&&n<=COUNT_LIMIT;}
static double raw_mm(const P4Control *c,unsigned a){return (double)c->raw_count[a]/c->config.counts_per_mm[a];}
static double machine_mm(const P4Control *c,unsigned a){return (double)(c->raw_count[a]-c->origin_count[a])/c->config.counts_per_mm[a];}
static bool stationary(const P4Control *c){
    for(unsigned a=0;a<3;a++)if(c->motion[a].ramp_velocity!=0.||c->motion[a].output_velocity!=0.||c->output.velocity[a])return false;
    return true;
}
static bool actual_off(const P4Control *c){
    if(c->input.actual_aux_mask)return false;
    for(unsigned a=0;a<3;a++)if(c->input.actual_control[a]||c->input.actual_velocity[a])return false;
    return true;
}
static bool actual_hold(const P4Control *c){
    if(c->home.reference_mask!=7||c->enable_mask!=7||!stationary(c))return false;
    for(unsigned a=0;a<3;a++)if(c->input.actual_control[a]!=5||c->input.actual_velocity[a])return false;
    return true;
}
static int sole_jog_axis(uint8_t mask){
    switch(mask){
        case 1:return 0;
        case 2:return 1;
        case 4:return 2;
        default:return -1;
    }
}
static unsigned active_axes(const P4Control *c){
    if(c->mode==P4_CONTROL_PROGRAM&&c->stream&&c->stream_state.active&&
       !c->stream_state.paused&&!c->stream_state.boundary_ready)return 7;
    if(c->home.active)return 1U<<c->home.axis;
    if(c->mode==P4_CONTROL_JOG)return c->jog_mask;
    return c->axis>=0&&(c->mode==P4_CONTROL_VELOCITY||c->mode==P4_CONTROL_ABSOLUTE)?1U<<c->axis:0;
}
static void off(P4Control *c,P4Message reason){
    double actual[3];for(unsigned a=0;a<3;a++)actual[a]=raw_mm(c,a);
    c->homing_error=c->fault?c->error:reason;
    homing_invalidate(&c->home,c->motion,actual,"external-stop",c->fault);
    for(unsigned a=0;a<3;a++){
        motion_stop(&c->motion[a],actual[a]);c->motion[a].config.limits_enabled=false;
        c->motion[a].config.work_limits_enabled=false;c->motion[a].config.block_negative=false;
        c->ready_active[a]=c->was_ready[a]=c->hold_valid[a]=false;
    }
    if(c->stream)p4_stream_abort(c->stream,reason);
    if(c->events)program_events_abort(c->events,"external-stop");
    c->stream=NULL;memset(&c->stream_state,0,sizeof(c->stream_state));c->events=NULL;
    if(c->recovery_active){c->recovery_phase=P4_RECOVERY_ABORTED;c->recovery_error=reason;}
    c->recovery_active=false;c->mode=P4_CONTROL_STOP;c->axis=-1;c->enable_mask=0;c->deadline_us=0;
    c->jog_mask=c->jog_touch_hold_pending=0;
    c->wheel=(P4Wheel){0};
    c->finished=false;c->stop_confirmed=false;c->stop_seen=false;
    memset(c->output.control,0,sizeof(c->output.control));memset(c->output.velocity,0,sizeof(c->output.velocity));
    c->output.aux_mask=0;c->output.reset_authorized=false;
}
static int trip(P4Control *c,P4Message reason,int axis){
    if(!c->fault){c->error=reason;if(axis>=0&&axis<3){c->error.axis=axis;c->error.fields|=P4_MSG_PARAM_AXIS;}c->fault_axis=axis;}c->fault=true;off(c,reason);return -1;
}
void p4_control_abort(P4Control *c,P4Message reason){if(c&&c->configured)off(c,reason.id?reason:p4_message(P4_MSG_CONTROL_EXTERNAL_STOP));}

bool p4_control_config_valid(const P4ControlConfig *p){
    if(!p)return false;
    double hard_min[3],hard_max[3];
    for(unsigned a=0;a<3;a++){
        if(!p->counts_per_mm[a]||p->counts_per_mm[a]>1000000||!count_ok(p->min_count[a])||!count_ok(p->max_count[a])||
           !count_ok(p->home_count[a])||p->min_count[a]>=p->max_count[a]||
           p->home_count[a]!=(p->home[a].seek_sign>0?p->max_count[a]:p->min_count[a]))return false;
        hard_min[a]=(double)p->min_count[a]/p->counts_per_mm[a];hard_max[a]=(double)p->max_count[a]/p->counts_per_mm[a];
        if(!motion_config_valid(p->motion[a])||!homing_config_valid(p->home[a],p->motion[a].max_speed)||
           p->home[a].di_bit!=a||p->home[a].min_mm!=hard_min[a]||p->home[a].max_mm!=hard_max[a]||
           p->home[a].home_mm!=(double)p->home_count[a]/p->counts_per_mm[a]||
           !isfinite(p->velocity_full_scale_mm_s[a])||p->velocity_full_scale_mm_s[a]<p->motion[a].max_speed||
           !isfinite(p->acceleration_cap[a])||!isfinite(p->deceleration_cap[a])||
           p->acceleration_cap[a]<p->motion[a].acceleration||p->deceleration_cap[a]<p->motion[a].deceleration||
           p->acceleration_cap[a]<p->home[a].acceleration||p->deceleration_cap[a]<p->home[a].acceleration||
           p->acceleration_cap[a]>250.||p->deceleration_cap[a]>250.)return false;
        if(p->trajectory.max_speed[a]>p->motion[a].max_speed||p->trajectory.acceleration[a]>p->acceleration_cap[a]||
           p->trajectory.deceleration[a]>p->deceleration_cap[a]||p->trajectory.max_error[a]>p->motion[a].max_error)return false;
        if(p->work_enabled&&p->work.epsilon[a]>2./p->counts_per_mm[a])return false;
        if(p->work_enabled){
            const double lo=p->work.min[a]*p->counts_per_mm[a],hi=p->work.max[a]*p->counts_per_mm[a];
            if(!isfinite(lo)||!isfinite(hi)||fabs(lo)>COUNT_LIMIT||fabs(hi)>COUNT_LIMIT||
               p->work.min[a]!=(double)llround(lo)/p->counts_per_mm[a]||p->work.max[a]!=(double)llround(hi)/p->counts_per_mm[a])return false;
        }
    }
    return !p->work_enabled||work_limits_valid(&p->work,hard_min,hard_max);
}
bool p4_control_init(P4Control *c,uint64_t epoch,const P4ControlConfig *p){
    if(!c||!epoch||!p4_control_config_valid(p))return false;
    if(c->configured&&(c->enable_mask||c->mode!=P4_CONTROL_STOP||epoch==c->epoch))return false;
    P4ControlConfig copy=*p;uint64_t output_sequence=c->output_sequence;
    memset(c,0,sizeof(*c));c->output_sequence=output_sequence;c->config=copy;c->epoch=epoch;c->configured=true;
    c->axis=c->fault_axis=-1;c->error=c->recovery_error=p4_message(P4_MSG_NONE);
    for(unsigned a=0;a<3;a++){motion_init(&c->motion[a],copy.motion[a]);c->motion[a].config.limits_enabled=false;c->motion[a].config.work_limits_enabled=false;c->motion[a].config.block_negative=false;}
    homing_init(&c->home,copy.home);
    if(copy.work_enabled)for(unsigned a=0;a<3;a++){
        c->work_min_count[a]=(int64_t)llround(copy.work.min[a]*copy.counts_per_mm[a]);
        c->work_max_count[a]=(int64_t)llround(copy.work.max[a]*copy.counts_per_mm[a]);
    }
    return true;
}
static bool usable(const P4Control *c){return c->configured&&c->have_sample&&c->input.fresh&&c->input.operational;}
static void bind_limits(P4Control *c){
    for(unsigned a=0;a<3;a++){
        MotionConfig *m=&c->motion[a].config;
        m->limit_epsilon=2./c->config.counts_per_mm[a];
        m->limits_enabled=!c->home.active&&(c->home.reference_mask&(1U<<a));
        if(m->limits_enabled){m->min_mm=(double)(c->origin_count[a]+c->config.min_count[a])/c->config.counts_per_mm[a];m->max_mm=(double)(c->origin_count[a]+c->config.max_count[a])/c->config.counts_per_mm[a];}
        m->work_limits_enabled=m->limits_enabled&&c->config.work_enabled;
        m->block_negative=false;
        if(m->work_limits_enabled&&a==2&&c->config.work.z_guard){
            /* This guard reads XY only; no pose conversion is otherwise
             * needed just to bind the unchanged machine/work limit flags. */
            double machine[3]={machine_mm(c,0),machine_mm(c,1),0.};
            m->block_negative=work_limits_zguard_blocked(&c->config.work,machine);
        }
        if(m->work_limits_enabled){m->work_min_mm=(double)(c->origin_count[a]+c->work_min_count[a])/c->config.counts_per_mm[a];m->work_max_mm=(double)(c->origin_count[a]+c->work_max_count[a])/c->config.counts_per_mm[a];m->work_epsilon=c->config.work.epsilon[a];}
    }
}
int p4_control_reconfigure(P4Control *c,uint64_t expected_epoch,uint64_t next_epoch,
                         const P4ControlConfig *p,bool preserve_reference){
    if(!c||!c->configured||!expected_epoch||expected_epoch!=c->epoch||!next_epoch||
       !p4_control_config_valid(p)||c->fault||!stationary(c)||c->home.active||c->recovery_active||
       c->stream||c->events||c->output.aux_mask||c->input.actual_aux_mask)return -1;
    bool held=c->mode==P4_CONTROL_HOLD&&usable(c)&&actual_hold(c);
    bool disabled=(c->mode==P4_CONTROL_STOP||c->mode==P4_CONTROL_AUX)&&
        !c->enable_mask&&!c->home.reference_mask&&actual_off(c);
    for(unsigned a=0;a<3;a++){
        held=held&&c->output.control[a]==5;
        disabled=disabled&&c->output.control[a]==0;
    }
    if(!held&&!disabled)return -1;
    if(preserve_reference){
        if(next_epoch!=expected_epoch)return -1;
        for(unsigned a=0;a<3;a++)if(p->counts_per_mm[a]!=c->config.counts_per_mm[a]||
            p->min_count[a]!=c->config.min_count[a]||p->max_count[a]!=c->config.max_count[a]||
            p->home_count[a]!=c->config.home_count[a]||p->velocity_full_scale_mm_s[a]!=c->config.velocity_full_scale_mm_s[a]||
            p->home[a].di_bit!=c->config.home[a].di_bit||p->home[a].seek_sign!=c->config.home[a].seek_sign)return -1;
    }else if(next_epoch==expected_epoch)return -1;
    P4ControlConfig copy=*p;
    if(!preserve_reference)off(c,p4_message(P4_MSG_CONTROL_CONFIGURATION_CHANGED));
    c->config=copy;c->epoch=next_epoch;c->limits_revision=0;
    if(!preserve_reference){
        homing_init(&c->home,copy.home);
        c->request=(P4ControlRequest){.epoch=next_epoch,.sequence=c->sequence,.mode=P4_CONTROL_STOP,.axis=-1};
    }else memcpy(c->home.config,copy.home,sizeof(c->home.config));
    for(unsigned a=0;a<3;a++){
        c->motion[a].config=copy.motion[a];
        if(!preserve_reference)motion_stop(&c->motion[a],raw_mm(c,a));
        c->work_min_count[a]=copy.work_enabled?(int64_t)llround(copy.work.min[a]*copy.counts_per_mm[a]):copy.min_count[a];
        c->work_max_count[a]=copy.work_enabled?(int64_t)llround(copy.work.max[a]*copy.counts_per_mm[a]):copy.max_count[a];
    }
    bind_limits(c);return 0;
}
static bool rates(const P4Control *c,const P4ControlRequest *r){
    return r->axis>=0&&r->axis<3&&motion_rates_valid(r->acceleration,r->deceleration)&&
        r->acceleration<=c->config.acceleration_cap[r->axis]&&r->deceleration<=c->config.deceleration_cap[r->axis];
}
static bool same_operation(const P4Control *c,const P4ControlRequest *r){
    return r->id==c->command_id&&r->mode==c->mode&&r->axis==c->axis;
}
static bool wheel_advance(P4Wheel *wheel,const MotionAxis *motion,double distance){
    double lo=motion->config.min_mm,hi=motion->config.max_mm;
    if(motion->config.work_limits_enabled){
        lo=fmin(wheel->target_mm,motion->config.work_min_mm);
        hi=fmax(wheel->target_mm,motion->config.work_max_mm);
    }
    if(motion->config.block_negative)lo=fmax(lo,wheel->target_mm);
    const double requested=wheel->target_mm+distance;
    wheel->target_mm=motion_clamp(requested,lo,hi);
    return distance!=0.&&(distance>0.?requested>=hi:requested<=lo);
}
static int wheel_request(P4Control *c,const P4ControlRequest *r,MotionAxis *motion,double actual){
    P4Wheel *wheel=&c->wheel;
    if(r->wheel_action==P4_WHEEL_BRAKE){
        *wheel=(P4Wheel){0};
        return motion_velocity(motion,r->id,0.,actual,r->acceleration,r->deceleration);
    }
    if(!r->wheel_update||!r->wheel_grip||r->wheel_action>P4_WHEEL_COAST||
       !isfinite(r->wheel_displacement_mm)||fabs(r->wheel_displacement_mm)>1e9||
       !isfinite(r->wheel_p)||r->wheel_p<0.||r->wheel_p>P4_WHEEL_P_MAX||
       !isfinite(r->wheel_v)||r->wheel_v<0.||r->wheel_v>P4_WHEEL_V_MAX||
       !isfinite(r->wheel_d)||r->wheel_d<0.||r->wheel_d>P4_WHEEL_D_MAX||
       !isfinite(r->wheel_filter_ms)||r->wheel_filter_ms<0.||r->wheel_filter_ms>P4_WHEEL_FILTER_MAX_MS||
       fabs(r->velocity_mm_s)>1e9)return -1;
    if(r->id!=c->command_id){
        if(r->wheel_action!=P4_WHEEL_TRACK||
           motion_velocity(motion,r->id,0.,actual,r->acceleration,r->deceleration)<0)return -1;
        *wheel=(P4Wheel){.target_mm=actual,.filter_ms=r->wheel_filter_ms};
        motion->mode=MOTION_HANDWHEEL;
        motion->wheel_gain=r->wheel_p;wheel->velocity_gain=r->wheel_v;
        motion->wheel_damping=r->wheel_d;
    }else if(motion->mode!=MOTION_HANDWHEEL||!wheel->action)return -1;
    if(r->wheel_p!=motion->wheel_gain||r->wheel_v!=wheel->velocity_gain||
       r->wheel_d!=motion->wheel_damping||r->wheel_filter_ms!=wheel->filter_ms)return -1;
    if(r->wheel_update==wheel->update)return 0;
    if(r->wheel_update<wheel->update||r->wheel_grip<wheel->grip)return -1;
    if(r->wheel_grip!=wheel->grip){
        if(r->wheel_action!=P4_WHEEL_TRACK)return -1;
        wheel->grip=r->wheel_grip;
        wheel->displacement_mm=0.;
        motion->wheel_reference_velocity=motion->target_velocity=0.;
    }else if(wheel->action==P4_WHEEL_COAST)return -1;
    wheel->update=r->wheel_update;
    if(r->wheel_action==P4_WHEEL_TRACK){
        const double delta=r->wheel_displacement_mm-wheel->displacement_mm;
        const bool at_limit=wheel_advance(wheel,motion,delta);
        wheel->displacement_mm=r->wheel_displacement_mm;
        wheel->feedforward_mm_s=at_limit?0.:r->velocity_mm_s;
        wheel->input_until_us=r->wheel_input_until_us;
        wheel->coast_initial_mm_s=0.;
    }else{
        const double delta=r->wheel_displacement_mm-wheel->displacement_mm;
        const double input=!wheel_advance(wheel,motion,delta)&&c->sample_us<r->wheel_input_until_us?
            r->velocity_mm_s:0.;
        const double delivered=motion->output_velocity;
        const double cap=r->deceleration*((double)P4_WHEEL_COAST_US/1e6);
        const double coast_limit=fabs(delivered)/fmax(1.,wheel->velocity_gain);
        wheel->coast_initial_mm_s=input*delivered>0.?copysign(fmin(cap,fmin(fabs(input),coast_limit)),input):0.;
        wheel->coast_started_us=c->sample_us;
    }
    wheel->action=r->wheel_action;
    return 0;
}
static double filter_wheel_velocity(double previous,double target,double alpha){
    /* Discard old-direction history when the operator reverses. */
    if(previous*target<=0.)return alpha*target;
    return previous+alpha*(target-previous);
}
static void wheel_sample(P4Control *c,MotionAxis *motion,uint64_t previous_us){
    P4Wheel *wheel=&c->wheel;
    double speed=0.;
    if(wheel->action==P4_WHEEL_TRACK&&c->sample_us<wheel->input_until_us)speed=wheel->feedforward_mm_s;
    if(wheel->action==P4_WHEEL_COAST&&wheel->coast_initial_mm_s!=0.){
        const uint64_t elapsed=c->sample_us-wheel->coast_started_us;
        const uint64_t before=previous_us-wheel->coast_started_us;
        const double first=fmin(1.,(double)before/P4_WHEEL_COAST_US);
        const double last=fmin(1.,(double)elapsed/P4_WHEEL_COAST_US);
        const double travel=wheel->coast_initial_mm_s*((double)P4_WHEEL_COAST_US/1e6)*(last-first)*(1.-.5*(first+last));
        if(wheel_advance(wheel,motion,travel))wheel->coast_initial_mm_s=0.;
        speed=wheel->coast_initial_mm_s*(1.-last);
    }
    motion->final_mm=wheel->target_mm;
    double reference=motion_clamp(speed,-motion->config.max_speed,motion->config.max_speed);
    double feedforward=motion_clamp(speed*wheel->velocity_gain,-motion->config.max_speed,motion->config.max_speed);
    /* Zero/expired input and runout follow the existing, unfiltered path. */
    if(wheel->action==P4_WHEEL_TRACK&&speed!=0.&&wheel->filter_ms>0.){
        const double dt_us=(double)(c->sample_us-previous_us);
        const double alpha=dt_us/(wheel->filter_ms*1000.+dt_us);
        reference=filter_wheel_velocity(motion->wheel_reference_velocity,reference,alpha);
        feedforward=filter_wheel_velocity(motion->target_velocity,feedforward,alpha);
    }
    motion->wheel_reference_velocity=reference;
    motion->target_velocity=feedforward;
}
static bool program_start_position(const P4Control *c,const P4Stream *p){
    if(!p)return true;
    double start[3];if(!p4_stream_start_position(p,start))return false;
    for(unsigned a=0;a<3;a++)if(!isfinite(start[a])||
        fabs(start[a]-machine_mm(c,a))*c->config.counts_per_mm[a]>2.+1e-8)return false;
    return true;
}
static int jog_request(P4Control *c,const P4ControlRequest *r){
    if(r->axis!=-1||!r->id||r->id<c->command_id||r->wheel_action!=P4_WHEEL_NONE||
       c->home.reference_mask!=7||c->enable_mask!=7||r->aux_mask!=c->output.aux_mask)
        return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),-1);
    if((c->mode==P4_CONTROL_JOG||r->id==c->command_id)&&r->jog_touch!=c->request.jog_touch)
        return trip(c,p4_message(P4_MSG_CONTROL_MOTION_ID),-1);
    uint8_t requested=0;
    for(unsigned a=0;a<3;a++){
        const double velocity=r->jog_velocity_mm_s[a];
        if(!isfinite(velocity)||fabs(velocity)>c->config.motion[a].max_speed)
            return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),(int)a);
        if(velocity!=0.)requested|=1U<<a;
    }
    if(r->id==c->command_id){
        if(c->request.mode!=P4_CONTROL_JOG||
           (c->mode!=P4_CONTROL_JOG&&!(c->mode==P4_CONTROL_HOLD&&c->finished&&!requested)))
            return trip(c,p4_message(P4_MSG_CONTROL_MOTION_ID),-1);
        for(unsigned a=0;a<3;a++)if(r->jog_velocity_mm_s[a]!=c->request.jog_velocity_mm_s[a])
            return trip(c,p4_message(P4_MSG_CONTROL_MOTION_ID),(int)a);
        return 0;
    }
    if(c->mode!=P4_CONTROL_JOG&&(c->mode!=P4_CONTROL_HOLD||!stationary(c)))
        return trip(c,p4_message(P4_MSG_CONTROL_MOTION_BUSY),-1);
    for(unsigned a=0;a<3;a++)if(requested&(1U<<a)){
        if(c->jog_mask&(1U<<a)){
            /* A held TOUCH gesture may steer a braking component again. A new
             * MAN contact still needs this axis to reach confirmed HOLD. */
            if(!r->jog_touch&&c->motion[a].target_velocity==0.)
                return trip(c,p4_message(P4_MSG_CONTROL_MOTION_BUSY),(int)a);
        }else{
            /* A continuous TOUCH input can arrive just after this axis settled
             * and requested HOLD, one PDO before that HOLD is confirmed. */
            const bool touch_hold_pending=r->jog_touch&&c->request.mode==P4_CONTROL_JOG&&c->request.jog_touch&&
                (c->jog_touch_hold_pending&(1U<<a))&&c->input.actual_control[a]==1;
            if(c->output.control[a]!=5||c->input.actual_velocity[a]||
               (c->input.actual_control[a]!=5&&!touch_hold_pending))
                return trip(c,p4_message(P4_MSG_CONTROL_MOTION_BUSY),(int)a);
        }
    }
    bind_limits(c);
    for(unsigned a=0;a<3;a++){
        const unsigned bit=1U<<a;
        if(!((requested|c->jog_mask)&bit))continue;
        MotionAxis *m=&c->motion[a];
        const bool active=(c->jog_mask&bit)!=0;
        const double velocity=r->jog_velocity_mm_s[a];
        if(active&&velocity==m->target_velocity)continue;
        const double acceleration=r->jog_touch?c->config.acceleration_cap[a]:c->config.motion[a].acceleration;
        const double deceleration=r->jog_touch?c->config.deceleration_cap[a]:c->config.motion[a].deceleration;
        if(motion_velocity(m,active?m->command_id:r->id,velocity,raw_mm(c,a),acceleration,deceleration)<0)
            return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),(int)a);
    }
    c->jog_mask|=requested;
    c->jog_touch_hold_pending&=~requested;
    c->command_id=r->id;c->axis=sole_jog_axis(c->jog_mask);
    c->mode=c->jog_mask?P4_CONTROL_JOG:P4_CONTROL_HOLD;c->finished=!c->jog_mask;
    c->manual_step=requested?P4_PHASE_MANUAL_DRIVING:P4_PHASE_MANUAL_BRAKING;
    return 0;
}
int p4_control_request(P4Control *c,const P4ControlRequest *r){
    if(!c||!c->configured||!r)return -1;
    if(r->epoch!=c->epoch||!r->sequence||r->sequence<=c->sequence)return -1;
    c->sequence=r->sequence;
    if(!isfinite(r->velocity_mm_s)||!isfinite(r->speed_mm_s)||!isfinite(r->acceleration)||!isfinite(r->deceleration))return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),-1);
    if(r->mode==P4_CONTROL_STOP){
        if(r->aux_mask||r->axis!=-1||r->id)return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),-1);
        off(c,p4_message(P4_MSG_CONTROL_EXTERNAL_STOP));c->stop_seen=true;c->request=*r;return 0;
    }
    if(!usable(c)||r->deadline_us<=c->sample_us||r->deadline_us-c->sample_us>P4_CONTROL_LEASE_US||r->aux_mask>3)
        return trip(c,p4_message(P4_MSG_CONTROL_DEADLINE),-1);
    if(c->fault&&r->mode!=P4_CONTROL_RECOVER)return -1;
    if(c->events&&(c->events->ready||c->events->active)&&r->mode!=P4_CONTROL_HOLD&&r->mode!=P4_CONTROL_PROGRAM&&r->mode!=P4_CONTROL_EVENT_ACK)
        return trip(c,p4_message(P4_MSG_CONTROL_PROGRAM_BUSY),-1);
    if(c->recovery_active&&r->mode!=P4_CONTROL_RECOVER)return trip(c,p4_message(P4_MSG_CONTROL_RECOVERY_BUSY),-1);
    if(c->home.active&&r->mode!=P4_CONTROL_HOME)return trip(c,p4_message(P4_MSG_CONTROL_HOME_BUSY),-1);
    if(c->mode==P4_CONTROL_PROGRAM&&r->mode!=P4_CONTROL_PROGRAM&&r->mode!=P4_CONTROL_EVENT_ACK)return trip(c,p4_message(P4_MSG_CONTROL_PROGRAM_BUSY),-1);
    if(c->mode==P4_CONTROL_JOG&&r->mode!=P4_CONTROL_JOG)return trip(c,p4_message(P4_MSG_CONTROL_MOTION_BUSY),-1);
    if(r->mode==P4_CONTROL_RECOVER){
        if(!r->id||r->axis!=-1||r->aux_mask)return trip(c,p4_message(P4_MSG_CONTROL_RECOVERY_INVALID),-1);
        if(r->id==c->recovery_id){
            if(!c->recovery_active){if(!actual_off(c)||c->enable_mask||c->home.reference_mask)return trip(c,p4_message(P4_MSG_CONTROL_RECOVERY_OFF),-1);}
        }else{
            if(r->id<=c->command_id||!c->stop_confirmed||!actual_off(c)||!stationary(c)||c->enable_mask||c->home.active)
                return trip(c,p4_message(P4_MSG_CONTROL_RECOVERY_OFF),-1);
            off(c,p4_message(P4_MSG_RUNTIME_RECOVER));c->command_id=c->recovery_id=r->id;c->recovery_active=true;
            c->recovery_phase=P4_RECOVERY_PREPARE;c->recovery_since=c->sample_us;c->recovery_cycles=c->recovery_healthy=0;c->recovery_error=p4_message(P4_MSG_NONE);
        }
        c->mode=P4_CONTROL_RECOVER;c->axis=-1;
    }else if(r->mode==P4_CONTROL_HOME){
        if(!r->id||r->axis!=-1||r->aux_mask)return trip(c,p4_message(P4_MSG_CONTROL_HOME_INVALID),-1);
        if(r->id==c->home.id){
            if(r->id!=c->command_id||(!c->home.active&&(c->home.phase!=HOME_COMPLETE||!stationary(c))))return trip(c,p4_message(P4_MSG_CONTROL_HOME_ID),-1);
            if(!c->home.active){c->deadline_us=r->deadline_us;return 0;}
        }
        else{
            if(r->id<=c->command_id||!stationary(c)||c->input.actual_aux_mask||c->output.aux_mask)return trip(c,p4_message(P4_MSG_CONTROL_HOME_BUSY),-1);
            double actual[3];for(unsigned a=0;a<3;a++){actual[a]=raw_mm(c,a);c->motion[a].config.work_limits_enabled=false;c->motion[a].config.block_negative=false;}
            if(homing_start(&c->home,c->motion,r->id,actual,(uint8_t)c->reference_inputs)<0)return trip(c,p4_message(P4_MSG_CONTROL_HOME_INVALID),-1);
            c->homing_error=p4_message(P4_MSG_NONE);c->command_id=r->id;c->enable_mask=1U<<c->home.axis;c->finished=false;
        }
        c->mode=P4_CONTROL_HOME;c->axis=-1;
    }else if(r->mode==P4_CONTROL_HOLD){
        if(r->id||r->axis!=-1||c->home.reference_mask!=7||c->enable_mask!=7||!stationary(c)||(c->events&&c->events->ready&&r->aux_mask))return trip(c,p4_message(P4_MSG_CONTROL_HOLD_INVALID),-1);
        c->mode=P4_CONTROL_HOLD;c->axis=-1;
    }else if(r->mode==P4_CONTROL_AUX){
        if(r->id||r->axis!=-1||!c->stop_confirmed||c->home.reference_mask||c->enable_mask||!stationary(c))return trip(c,p4_message(P4_MSG_CONTROL_AUX_INVALID),-1);
        for(unsigned a=0;a<3;a++)if(c->input.actual_control[a]||c->input.actual_velocity[a])return trip(c,p4_message(P4_MSG_CONTROL_AUX_OFF),-1);
        c->mode=P4_CONTROL_AUX;c->axis=-1;
    }else if(r->mode==P4_CONTROL_JOG){
        if(jog_request(c,r)<0)return -1;
    }else if(r->mode==P4_CONTROL_VELOCITY||r->mode==P4_CONTROL_ABSOLUTE){
        if(!rates(c,r)||!r->id||r->id<c->command_id||c->home.reference_mask!=7||c->enable_mask!=7)return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),r->axis);
        if(r->id!=c->command_id&&!stationary(c))return trip(c,p4_message(P4_MSG_CONTROL_MOTION_BUSY),r->axis);
        if(r->id==c->command_id&&!same_operation(c,r)){
            /* Terminal same-ID renewals are harmless but never re-arm. */
            const bool terminal_goal=r->mode==P4_CONTROL_ABSOLUTE?r->target_count==c->absolute_target:
                r->wheel_action!=P4_WHEEL_NONE?r->wheel_action==P4_WHEEL_BRAKE||
                    (r->wheel_action==P4_WHEEL_COAST&&r->wheel_update==c->request.wheel_update):
                    r->velocity_mm_s==0.&&c->request.velocity_mm_s==0.;
            if(c->mode==P4_CONTROL_HOLD&&c->finished&&c->request.mode==r->mode&&c->request.axis==r->axis&&terminal_goal&&
               r->acceleration==c->request.acceleration&&r->deceleration==c->request.deceleration&&r->speed_mm_s==c->request.speed_mm_s){c->deadline_us=r->deadline_us;return 0;}
            return trip(c,p4_message(P4_MSG_CONTROL_MOTION_ID),r->axis);
        }
        bind_limits(c);MotionAxis *m=&c->motion[r->axis];const double actual=raw_mm(c,(unsigned)r->axis);
        if(r->mode==P4_CONTROL_VELOCITY){
            const int result=r->wheel_action==P4_WHEEL_NONE?
                motion_velocity(m,r->id,r->velocity_mm_s,actual,r->acceleration,r->deceleration):wheel_request(c,r,m,actual);
            if(result<0)return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),r->axis);
        }else{
            unsigned a=(unsigned)r->axis;
            if(!count_ok(r->target_count)||r->target_count<c->config.min_count[a]||r->target_count>c->config.max_count[a]||
               (r->id==c->command_id&&r->target_count!=c->absolute_target))return trip(c,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),r->axis);
            const double target=(double)(r->target_count+c->origin_count[a])/c->config.counts_per_mm[a];
            const double distance=r->id==c->command_id?m->move_distance:target-actual;
            if(motion_relative_target(m,r->id,distance,r->speed_mm_s,actual,r->acceleration,r->deceleration,target)<0)return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),r->axis);
            c->absolute_target=r->target_count;
        }
        c->command_id=r->id;c->mode=r->mode;c->axis=r->axis;c->finished=false;
        c->manual_step=r->mode==P4_CONTROL_VELOCITY&&r->velocity_mm_s==0.?P4_PHASE_MANUAL_BRAKING:P4_PHASE_MANUAL_DRIVING;
    }else if(r->mode==P4_CONTROL_PROGRAM||r->mode==P4_CONTROL_EVENT_ACK){
        if(!c->events||!r->id||r->id!=c->events->id||r->aux_mask||r->axis!=-1||c->home.reference_mask!=7||c->enable_mask!=7)return trip(c,p4_message(P4_MSG_CONTROL_PROGRAM_ID),-1);
        if(r->mode==P4_CONTROL_EVENT_ACK){
            const bool current=c->events->waiting&&r->event_index==c->events->index&&r->event_nonce==c->events->wait_nonce;
            if(program_events_ack(c->events,r->id,r->event_index,r->event_nonce)<0)return -1;
            if(current)c->program_pause=false;
        }else{
            if(c->events->ready){if(!actual_hold(c)||!program_start_position(c,c->stream)||program_events_start(c->events,r->id,true,c->input.actual_aux_mask)<0)return trip(c,p4_message(P4_MSG_CONTROL_PROGRAM_START),-1);}
            else if(!c->events->active){if(c->events->finished){c->deadline_us=r->deadline_us;return 0;}return -1;}
            c->program_pause=r->pause;
        }
        c->command_id=r->id;c->mode=P4_CONTROL_PROGRAM;c->axis=-1;
    }else return trip(c,p4_message(P4_MSG_CONTROL_MOTION_INVALID),-1);
    if(r->mode!=P4_CONTROL_JOG)c->jog_touch_hold_pending=0;
    c->deadline_us=r->deadline_us;c->request=*r;return 0;
}

static int readiness(P4Control *c,unsigned a,bool enabled,uint64_t now){
    if(!enabled){c->ready_active[a]=c->was_ready[a]=false;return 0;}
    if(!c->ready_active[a]){c->ready_active[a]=true;c->ready_since[a]=now;}
    uint16_t s=c->input.status[a];
    if((s&8U)||(s&(1U<<13))||(c->input.encoder_status[a]&(1U<<13)))return -1;
    if(s&2U){c->was_ready[a]=true;return 1;}
    return c->was_ready[a]?-1:now-c->ready_since[a]>500000U?-2:0;
}
static unsigned boundary(const P4Control *c){
    return c->stream?c->stream_state.boundary:0;
}
static bool program_stream_failed(P4Control *c){
    P4Message error=c->stream_state.error;
    if(c->stream_state.cancelled&&(!error.id||error.id==P4_MSG_CONTROL_STREAM_CANCELLED)){
        /* Owner/STOP cancellation is a safe detach, not a new drive fault. */
        off(c,p4_message(P4_MSG_CONTROL_PROGRAM_CANCELLED));return true;
    }
    if(c->stream_state.fault||error.id){trip(c,error.id?error:p4_message(P4_MSG_CONTROL_STREAM_FAULT),c->stream_state.fault_axis);return true;}
    return false;
}
static void program_tick(P4Control *c,double dt,const bool ready[3]){
    ProgramEventsState *e=c->events;P4Stream *p=c->stream;
    if(p){
        p4_stream_snapshot(p,&c->stream_state);
        if(program_stream_failed(c))return;
    }
    const unsigned b=boundary(c);const bool at=!p||!c->stream_state.ever_started||c->stream_state.at_boundary||c->stream_state.finished;
    const bool settled=actual_hold(c)&&(at||(p&&c->stream_state.paused));
    if(program_events_step(e,e->id,b,dt,settled,c->input.actual_aux_mask,c->program_pause)<0){trip(c,p4_message_from_portable(e->error),-1);return;}
    if(p&&!c->stream_state.ever_started&&e->active&&!program_events_blocks_motion(e,0)&&actual_hold(c)){
        if(!program_start_position(c,p)){trip(c,p4_message(P4_MSG_CONTROL_PROGRAM_START),-1);return;}
        double actual[3];for(unsigned a=0;a<3;a++)actual[a]=machine_mm(c,a);
        if(p4_stream_start(p,e->id,actual)<0){p4_stream_snapshot(p,&c->stream_state);if(!program_stream_failed(c))trip(c,p4_message(P4_MSG_CONTROL_PROGRAM_START),-1);return;}
        p4_stream_snapshot(p,&c->stream_state);
    }
    if(p&&c->stream_state.active){
        p4_stream_set_boundary(p,program_events_next_boundary(e),e->active);
        p4_stream_request_pause(p,c->program_pause);
        double actual[3];for(unsigned a=0;a<3;a++)actual[a]=machine_mm(c,a);
        const int result=p4_stream_step(p,actual,dt,ready[0]&&ready[1]&&ready[2]);
        p4_stream_snapshot(p,&c->stream_state);
        if(program_stream_failed(c))return;
        if(result<0){trip(c,c->stream_state.error,c->stream_state.fault_axis);return;}
        for(unsigned a=0;a<3;a++){
            MotionAxis *m=&c->motion[a];m->target_mm=c->stream_state.target[a]+(double)c->origin_count[a]/c->config.counts_per_mm[a];
            m->ramp_velocity=c->stream_state.ff[a];m->output_velocity=c->stream_state.output[a];m->error_mm=c->stream_state.following[a];
            m->config.acceleration=c->stream_state.accel;m->config.deceleration=c->stream_state.decel;
            if(fabs(motion_limit_velocity(m,m->output_velocity,raw_mm(c,a),dt))+1e-8<fabs(m->output_velocity)){trip(c,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),(int)a);return;}
        }
    }
    if(e->finished&&(!p||c->stream_state.finished)){
        c->finished=true;c->mode=P4_CONTROL_HOLD;
        for(unsigned a=0;a<3;a++)motion_stop(&c->motion[a],raw_mm(c,a));
    }
}
static void recovery_tick(P4Control *c){
    c->recovery_cycles++;const uint64_t elapsed=c->sample_us-c->recovery_since;
    bool next=false;
    if(c->recovery_phase==P4_RECOVERY_PREPARE&&elapsed>=10000U&&c->recovery_cycles>=10){c->recovery_phase=P4_RECOVERY_PULSE;next=true;}
    else if(c->recovery_phase==P4_RECOVERY_PULSE&&elapsed>=20000U&&c->recovery_cycles>=20){c->recovery_phase=P4_RECOVERY_SETTLE;next=true;}
    else if(c->recovery_phase==P4_RECOVERY_SETTLE){
        bool healthy=true;for(unsigned a=0;a<3;a++)if((c->input.status[a]&(8U|(1U<<13)))||!(c->input.status[a]&1U)||(c->input.encoder_status[a]&(1U<<13)))healthy=false;
        c->recovery_healthy=healthy?c->recovery_healthy+1:0;
        if(elapsed>=10000U&&c->recovery_cycles>=10&&c->recovery_healthy>=5){c->recovery_active=false;c->recovery_phase=P4_RECOVERY_COMPLETE;c->recovery_error=p4_message(P4_MSG_NONE);c->fault=false;c->error=p4_message(P4_MSG_NONE);c->fault_axis=-1;}
        else if(elapsed>=500000U){c->recovery_active=false;c->recovery_phase=P4_RECOVERY_FAILED;c->recovery_error=p4_message(P4_MSG_CONTROL_DRIVE_NOT_READY);trip(c,p4_message(P4_MSG_CONTROL_DRIVE_NOT_READY),-1);return;}
    }
    if(next){c->recovery_since=c->sample_us;c->recovery_cycles=0;}
}

static bool axis_step(P4Control *c,unsigned axis,double dt,bool ready){
    MotionAxis *m=&c->motion[axis];
    motion_step(m,raw_mm(c,axis),dt,ready);
    if(!m->fault)return true;
    trip(c,m->fault_kind==MOTION_FAULT_FOLLOWING?p4_message(P4_MSG_CONTROL_FOLLOWING_ERROR):
           m->fault_kind==MOTION_FAULT_CYCLE?p4_message(P4_MSG_CONTROL_CYCLE_GAP):
           p4_message(P4_MSG_CONTROL_MOTION_INVALID),(int)axis);
    return false;
}
static bool jog_step(P4Control *c,double dt,const bool ready[3]){
    bool driving=false,braking=false;
    for(unsigned a=0;a<3;a++){
        const unsigned bit=1U<<a;
        if(!(c->jog_mask&bit))continue;
        MotionAxis *m=&c->motion[a];
        const double previous_speed=fabs(m->ramp_velocity);
        if(!axis_step(c,a,dt,ready[a]))return false;
        if(m->finished&&!c->input.actual_velocity[a]){
            /* Keep this axis driven until its deceleration and the returned
             * zero PDO are complete. The output stage can then assert HOLD. */
            c->jog_mask&=~bit;
            if(c->request.jog_touch&&c->input.actual_control[a]==1)c->jog_touch_hold_pending|=bit;
        }else if(m->target_velocity==0.||fabs(m->ramp_velocity)<previous_speed){
            braking=true;
        }else if(!m->limited||m->ramp_velocity!=0.||m->output_velocity!=0.){
            driving=true;
        }
    }
    c->axis=sole_jog_axis(c->jog_mask);
    if(!c->jog_mask){c->mode=P4_CONTROL_HOLD;c->finished=true;}
    c->manual_step=driving?P4_PHASE_MANUAL_DRIVING:braking?P4_PHASE_MANUAL_BRAKING:P4_PHASE_MANUAL_LIMIT;
    return true;
}

int p4_control_step(P4Control *c,const P4ControlInput *in,P4ControlOutput *out){
    if(!c||!in||!out||!c->configured){if(out)memset(out,0,sizeof(*out));return -1;}
    const uint64_t previous=c->sample_us;double dt=previous?(double)(in->sample_us-previous)/1e6:.001;
    c->input=*in;c->sample_us=in->sample_us;
    c->jog_touch_hold_pending=0;
    if(!in->fresh||!in->operational||!in->sample_us){trip(c,p4_message(P4_MSG_CONTROL_BUS_LOSS),-1);goto output;}
    if(previous&&(in->sample_us<=previous||in->sample_us-previous>10000U)){trip(c,p4_message(P4_MSG_CONTROL_CYCLE_GAP),-1);goto output;}
    const unsigned active=active_axes(c);unsigned pressed=0;
    for(unsigned a=0;a<3;a++){
        const unsigned diff=(uint16_t)(in->counter[a]-c->previous_raw[a]);const int delta=diff<32768U?(int)diff:(int)diff-65536;
        if(c->counter_valid[a]){
            c->phase_debt[a]=fmax(0.,c->phase_debt[a]+abs(delta)-c->config.motion[a].max_speed*c->config.counts_per_mm[a]*dt);
            if(c->phase_debt[a]>64.+1e-9||!count_ok(c->raw_count[a]+delta)){trip(c,p4_message(P4_MSG_CONTROL_COUNTER_JUMP),(int)a);goto output;}
            c->raw_count[a]+=delta;
            if((c->home.reference_mask&(1U<<a))&&!(active&(1U<<a))&&
               (abs(delta)>2||(c->hold_valid[a]&&llabs(c->raw_count[a]-c->hold_anchor[a])>2))){trip(c,p4_message(P4_MSG_CONTROL_HELD_COUNTER),(int)a);goto output;}
        }
        c->counter_valid[a]=true;c->previous_raw[a]=in->counter[a];
        if(in->status[a]&(1U<<11))pressed|=1U<<a;
    }
    if(c->have_sample&&(pressed&~c->previous_references)&&!c->home.active){trip(c,p4_message(P4_MSG_CONTROL_REFERENCE_EDGE),-1);goto output;}
    c->previous_references=c->reference_inputs=pressed;c->have_sample=true;
    if(c->stop_seen&&c->mode==P4_CONTROL_STOP&&actual_off(c)&&stationary(c))c->stop_confirmed=true;
    if(c->mode!=P4_CONTROL_STOP&&c->sample_us>=c->deadline_us){trip(c,p4_message(P4_MSG_CONTROL_DEADLINE),-1);goto output;}
    if(c->recovery_active){recovery_tick(c);goto output;}
    if(c->fault)goto output;
    bool ready[3]={false,false,false};
    for(unsigned a=0;a<3;a++){
        const bool enabled=(c->enable_mask&(1U<<a))!=0;int r=readiness(c,a,enabled,c->sample_us);ready[a]=r==1;
        const bool trusted=(c->home.reference_mask&(1U<<a))||enabled||c->output.aux_mask||c->input.actual_aux_mask;
        const bool drive_bad=(in->status[a]&(8U|(1U<<13)))||(in->encoder_status[a]&(1U<<13));
        if((enabled&&r<0)||(trusted&&drive_bad)){trip(c,r==-2?p4_message(P4_MSG_CONTROL_READY_TIMEOUT):p4_message(P4_MSG_CONTROL_DRIVE),(int)a);goto output;}
        if((c->home.reference_mask&(1U<<a))&&
           ((c->raw_count[a]-c->origin_count[a])<c->config.min_count[a]-2||(c->raw_count[a]-c->origin_count[a])>c->config.max_count[a]+2)){trip(c,p4_message(P4_MSG_CONTROL_SOFT_LIMIT),(int)a);goto output;}
    }
    bind_limits(c);
    if(c->home.active){
        double actual[3];for(unsigned a=0;a<3;a++)actual[a]=raw_mm(c,a);
        const unsigned before=c->home.reference_mask;int axis=c->home.axis;
        if(homing_step(&c->home,c->motion,actual,(uint8_t)pressed,dt,ready[axis])<0){trip(c,p4_message_from_portable(c->home.error),axis);goto output;}
        for(unsigned a=0;a<3;a++)if((c->home.reference_mask&~before)&(1U<<a)){
            c->origin_count[a]=c->raw_count[a]-c->config.home_count[a];c->home.origin_mm[a]=(double)c->origin_count[a]/c->config.counts_per_mm[a];
        }
        c->enable_mask=c->home.reference_mask|(c->home.active?(1U<<c->home.axis):0);
        for(unsigned a=0;a<3;a++){int r=readiness(c,a,(c->enable_mask&(1U<<a))!=0,c->sample_us);ready[a]=r==1;if(r<0){trip(c,r==-2?p4_message(P4_MSG_CONTROL_READY_TIMEOUT):p4_message(P4_MSG_CONTROL_DRIVE),(int)a);goto output;}}
        if(!c->home.active){c->mode=P4_CONTROL_HOLD;c->finished=true;}
    }
    if(c->mode==P4_CONTROL_PROGRAM)program_tick(c,dt,ready);
    else if(c->mode==P4_CONTROL_JOG){
        if(!jog_step(c,dt,ready))goto output;
    }else{
        int axis=c->home.active?c->home.axis:c->axis;
        if(axis>=0&&(c->enable_mask&(1U<<axis))){
            MotionAxis *m=&c->motion[axis];const double previous_speed=fabs(m->ramp_velocity);
            if(m->mode==MOTION_HANDWHEEL)wheel_sample(c,m,previous);
            if(!axis_step(c,(unsigned)axis,dt,ready[axis]))goto output;
            if(!c->home.active){
                const bool limited=m->limited&&m->ramp_velocity==0.&&m->output_velocity==0.;
                const bool braking=(m->mode==MOTION_VELOCITY&&m->target_velocity==0.)||fabs(m->ramp_velocity)<previous_speed;
                c->manual_step=limited?P4_PHASE_MANUAL_LIMIT:braking?P4_PHASE_MANUAL_BRAKING:P4_PHASE_MANUAL_DRIVING;
                if(m->finished&&c->wheel.action!=P4_WHEEL_TRACK){
                    c->wheel=(P4Wheel){0};c->mode=P4_CONTROL_HOLD;c->axis=-1;c->finished=true;
                }
            }
        }
    }
output:
    if(c->sample_us>UINT64_MAX-P4_CONTROL_FRAME_US||c->output_sequence==UINT64_MAX){trip(c,p4_message(P4_MSG_CONTROL_CLOCK_OVERFLOW),-1);c->output.valid_until_us=0;}
    else c->output.valid_until_us=c->sample_us+P4_CONTROL_FRAME_US;
    c->output.sequence=++c->output_sequence;
    const bool live=usable(c)&&c->mode!=P4_CONTROL_STOP&&c->sample_us<c->deadline_us;
    const unsigned moving=active_axes(c);
    c->output.aux_mask=live&&!c->fault&&!c->home.active&&!c->recovery_active?
        (c->mode==P4_CONTROL_PROGRAM&&c->events?c->events->aux_mask:c->request.aux_mask):0;
    c->output.reset_authorized=live&&c->recovery_active&&c->recovery_phase==P4_RECOVERY_PULSE;
    for(unsigned a=0;a<3;a++){
        bool enabled=live&&!c->fault&&!c->recovery_active&&(c->enable_mask&(1U<<a));
        bool held=enabled&&!(moving&(1U<<a));
        if(held&&!c->hold_valid[a])c->hold_anchor[a]=c->raw_count[a];
        c->hold_valid[a]=held;
        c->output.control[a]=c->output.reset_authorized?2:enabled?(held?5:1):0;
        double velocity=enabled&&!held?c->motion[a].output_velocity:0.;
        /* Exact integer zero needs no PDO scaling/rounding. Retain the legacy
         * path for invalid externally modified config, including its faults;
         * normal config was fully validated at init. Do not rewrite the
         * native velocity (its signed zero is part of the controller state). */
        if(velocity==0.&&isfinite(c->config.velocity_full_scale_mm_s[a])&&c->config.velocity_full_scale_mm_s[a]>0.&&
           isfinite(c->config.motion[a].max_speed)&&c->config.motion[a].max_speed>0.){
            c->output.velocity[a]=0;continue;
        }
        double scaled=velocity/c->config.velocity_full_scale_mm_s[a]*32767.;
        if(!isfinite(scaled)||fabs(velocity)>c->config.motion[a].max_speed+1e-9){trip(c,p4_message(P4_MSG_CONTROL_SPEED_LIMIT),(int)a);memset(c->output.control,0,sizeof(c->output.control));memset(c->output.velocity,0,sizeof(c->output.velocity));c->output.aux_mask=0;c->output.reset_authorized=false;break;}
        /* Rounding must not turn a configured speed cap into a larger actual
         * signed PDO velocity. Keep the explicit symmetric drive fullscale. */
        double raw_cap=floor(c->config.motion[a].max_speed/c->config.velocity_full_scale_mm_s[a]*32767.);
        c->output.velocity[a]=(int16_t)lrint(fmax(-raw_cap,fmin(raw_cap,scaled)));
    }
    *out=c->output;return c->fault?-1:0;
}

static TrajectoryConfig plan_config(const P4Control *c){
    TrajectoryConfig config=c->config.trajectory;
    for(unsigned a=0;a<3;a++){
        config.min[a]=c->config.work_enabled?c->config.work.min[a]:(double)c->config.min_count[a]/c->config.counts_per_mm[a];
        config.max[a]=c->config.work_enabled?c->config.work.max[a]:(double)c->config.max_count[a]/c->config.counts_per_mm[a];
        config.position_epsilon[a]=2./c->config.counts_per_mm[a];
    }
    config.z_guard=c->config.work_enabled&&c->config.work.z_guard;return config;
}
int p4_control_attach_program(P4Control *c,P4Stream *p,ProgramEventsState *e){
    if(!c||!usable(c)||c->fault||!actual_hold(c)||c->input.actual_aux_mask||c->output.aux_mask||c->home.active||c->recovery_active||
       c->mode!=P4_CONTROL_HOLD||!e||!e->ready||e->active||e->fault||e->id<=c->command_id||
       (c->events&&(c->events->ready||c->events->active)))return -1;
    TrajectoryConfig expected=plan_config(c);
    if(e->motion_count){
        if(!p||!p4_stream_binding_matches(p,e->id,c->epoch,c->limits_revision,&expected))return -1;
        p4_stream_snapshot(p,&c->stream_state);
        if(!c->stream_state.ready||!c->stream_state.preflight_complete||c->stream_state.active||c->stream_state.fault||c->stream_state.cancelled||
           c->stream_state.motion_count!=e->motion_count||
           trajectory_config_valid(&expected,c->stream_state.accel,c->stream_state.decel)||!program_start_position(c,p))return -1;
    }else if(p)return -1;
    c->stream=p;if(!p)memset(&c->stream_state,0,sizeof(c->stream_state));c->events=e;c->program_pause=false;return 0;
}
bool p4_control_detach_program(P4Control *c){
    if(!c||!usable(c)||c->fault||c->mode!=P4_CONTROL_HOLD||!actual_hold(c)||c->input.actual_aux_mask||c->output.aux_mask||
       c->home.active||c->recovery_active)return false;
    if(c->events&&(c->events->loading||c->events->ready||c->events->active||!c->events->finished))return false;
    if(c->stream&&(c->stream_state.active||!c->stream_state.finished))return false;
    c->stream=NULL;memset(&c->stream_state,0,sizeof(c->stream_state));c->events=NULL;c->program_pause=false;return true;
}
int p4_control_set_limits(P4Control *c,uint64_t epoch,const P4ControlLimits *l){
    if(!c||!l||epoch!=c->epoch||!usable(c)||!l->revision||l->revision<c->limits_revision||!stationary(c)||
       c->input.actual_aux_mask||c->output.aux_mask||c->home.active||c->recovery_active||
       (c->events&&(c->events->loading||c->events->ready||c->events->active))||
       (c->stream&&!c->stream_state.finished))return -1;
    if(l->revision==c->limits_revision){
        for(unsigned a=0;a<3;a++)if(l->min_count[a]!=c->work_min_count[a]||l->max_count[a]!=c->work_max_count[a])return -1;
        return l->z_guard==c->config.work.z_guard?0:-1;
    }
    WorkLimits next={.z_guard=l->z_guard};
    for(unsigned a=0;a<3;a++){
        if(l->min_count[a]<c->config.min_count[a]||l->max_count[a]>c->config.max_count[a]||l->min_count[a]>l->max_count[a])return -1;
        next.min[a]=(double)l->min_count[a]/c->config.counts_per_mm[a];next.max[a]=(double)l->max_count[a]/c->config.counts_per_mm[a];next.epsilon[a]=2./c->config.counts_per_mm[a];
    }
    c->config.work=next;c->config.work_enabled=true;c->limits_revision=l->revision;
    for(unsigned a=0;a<3;a++){c->work_min_count[a]=l->min_count[a];c->work_max_count[a]=l->max_count[a];}
    bind_limits(c);return 0;
}
bool p4_control_override_ready(const P4Control *c){
    if(!c||!usable(c)||c->fault||c->home.reference_mask!=7||c->enable_mask!=7||!c->stream||!c->events||
       c->events->event_started||c->events->waiting||!c->stream_state.can_override||
       (c->stream_state.boundary_wait&&c->stream_state.boundary_hold))return false;
    return (c->mode==P4_CONTROL_HOLD&&c->events->ready&&c->stream_state.ready&&!c->stream_state.ever_started&&actual_hold(c))||
        (c->mode==P4_CONTROL_PROGRAM&&c->events->active&&c->stream_state.active);
}
int p4_control_override_begin(P4Control *c,uint64_t epoch,uint64_t id,uint64_t revision,double percent){
    if(!c||epoch!=c->epoch||!p4_control_override_ready(c)||id!=c->stream_state.id||!revision||revision<=c->stream_state.override_revision||
       revision>TRAJECTORY_MAX_OVERRIDE_REVISION||!isfinite(percent)||percent<1.||percent>100.)return -1;
    if(p4_stream_override(c->stream,id,epoch,c->limits_revision,revision,percent)<0)return -1;
    p4_stream_snapshot(c->stream,&c->stream_state);
    return 0;
}
static P4Phase homing_phase(int phase){
    switch(phase){case HOME_PREPARE:return P4_PHASE_PREPARE;case HOME_SEEK:return P4_PHASE_SEEK;
    case HOME_SEEK_BRAKING:return P4_PHASE_SEEK_BRAKING;case HOME_RELEASE:return P4_PHASE_RELEASE;
    case HOME_RELEASE_BRAKING:return P4_PHASE_RELEASE_BRAKING;case HOME_COMPLETE:return P4_PHASE_COMPLETE;
    case HOME_ABORTED:return P4_PHASE_ABORTED;case HOME_FAULT:return P4_PHASE_FAULT;default:return P4_PHASE_IDLE;}
}
static P4Phase program_phase(const ProgramEventsState *p){
    if(p->fault)return P4_PHASE_FAILED;
    if(p->loading)return P4_PHASE_LOADING;
    if(p->ready)return P4_PHASE_READY;
    if(p->finished)return P4_PHASE_COMPLETE;
    if(!p->active)return P4_PHASE_IDLE;
    if(p->waiting)return P4_PHASE_M0;
    switch(p->phase){case PROGRAM_EVENTS_BOUNDARY:return P4_PHASE_BOUNDARY;case PROGRAM_EVENTS_AUX:return P4_PHASE_AUX;
    case PROGRAM_EVENTS_DWELL:return P4_PHASE_DWELL;case PROGRAM_EVENTS_HOLDING:return P4_PHASE_HOLDING;
    case PROGRAM_EVENTS_PAUSED:return P4_PHASE_PAUSED;case PROGRAM_EVENTS_ENDING:return P4_PHASE_ENDING;default:return P4_PHASE_RUNNING;}
}
void p4_control_snapshot(const P4Control *c,P4ControlSnapshot *s){
    if(!s)return;
    memset(s,0,sizeof(*s));if(!c)return;
    s->epoch=c->epoch;s->request_sequence=c->sequence;s->command_id=c->command_id;s->sample_us=c->sample_us;s->deadline_us=c->deadline_us;
    s->mode=c->mode;s->axis=c->home.active?c->home.axis:c->axis;s->fault_axis=c->fault_axis;s->recovery_phase=c->recovery_phase;s->configured=c->configured;s->fault=c->fault;s->finished=c->finished;
    s->stop_confirmed=c->stop_confirmed;s->recovery_active=c->recovery_active;s->program_attached=c->events!=NULL;s->error=c->error;
    s->homing_phase=homing_phase(c->home.phase);s->homing_error=c->homing_error;s->recovery_error=c->recovery_error;
    if(c->fault)s->status_step=P4_PHASE_FAULT;
    else if(c->home.active)s->status_step=s->homing_phase;
    else if(c->mode==P4_CONTROL_VELOCITY||c->mode==P4_CONTROL_ABSOLUTE||c->mode==P4_CONTROL_JOG)s->status_step=c->manual_step;
    s->jog_mask=c->jog_mask;s->jog_touch_hold_pending=c->jog_touch_hold_pending;
    s->jog_touch=c->mode==P4_CONTROL_JOG&&c->request.jog_touch;
    s->reference_mask=c->home.reference_mask;s->enable_mask=c->enable_mask;s->reference_inputs=c->reference_inputs;s->output=c->output;s->limits_revision=c->limits_revision;
    if(c->wheel.action&&c->axis>=0&&c->axis<3){
        s->wheel_target_mm=c->wheel.target_mm-(double)c->origin_count[c->axis]/c->config.counts_per_mm[c->axis];
        s->wheel_feedforward_mm_s=c->motion[c->axis].target_velocity;
        if(c->wheel.action==P4_WHEEL_COAST&&c->wheel.coast_initial_mm_s!=0.){
            s->wheel_coast_remaining_s=fmax(0.,((double)P4_WHEEL_COAST_US-(c->sample_us-c->wheel.coast_started_us))/1e6);
            s->wheel_coasting=s->wheel_coast_remaining_s>0.;
            s->wheel_coast_initial_mm_s=c->wheel.coast_initial_mm_s;
        }
    }
    s->work_enabled=c->config.work_enabled;s->work_limits.revision=c->limits_revision;s->work_limits.z_guard=c->config.work.z_guard;
    for(unsigned a=0;a<3;a++){s->work_limits.min_count[a]=c->work_min_count[a];s->work_limits.max_count[a]=c->work_max_count[a];}
    for(unsigned a=0;a<3;a++){
        s->raw_count[a]=c->raw_count[a];s->origin_count[a]=c->origin_count[a];s->position_count[a]=c->raw_count[a]-c->origin_count[a];
        double target=c->motion[a].target_mm*c->config.counts_per_mm[a]-(double)c->origin_count[a];
        s->target_count[a]=isfinite(target)&&fabs(target)<=COUNT_LIMIT?(int64_t)llround(target):s->position_count[a];
        s->planned_velocity[a]=c->motion[a].ramp_velocity;s->output_velocity[a]=c->motion[a].output_velocity;s->following_error_mm[a]=c->motion[a].error_mm;
    }
    const double dwell_elapsed=c->events?c->events->dwell_elapsed_seconds:0.;
    const double dwell_total=c->events?c->events->total_dwell_seconds:0.;
    double nominal_elapsed=dwell_elapsed,nominal_total=dwell_total;
    if(c->events){s->program_id=c->events->id;s->program_active=c->events->active;s->program_paused=c->events->paused||c->events->waiting||(c->stream&&c->stream_state.paused);
        s->program_finished=c->events->finished&&(!c->stream||c->stream_state.finished);s->program_boundary=boundary(c);s->event_index=c->events->index;s->event_nonce=c->events->wait_nonce;
        s->program_error=p4_message_from_portable(c->events->error);s->program_phase=program_phase(c->events);
        s->program_elapsed_seconds=dwell_elapsed;s->program_total_seconds=dwell_total;s->program_total_known=true;}
    s->can_override=p4_control_override_ready(c);
    if(c->stream){const P4StreamSnapshot *p=&c->stream_state;s->program_streaming=true;s->program_total_known=p->total_known;
        s->program_buffered_seconds=p->buffered_seconds;s->program_window_generation=p->generation;
        s->program_published_generation=p->published_generation;s->program_acknowledged_generation=p->acknowledged_generation;
        s->override_revision=p->override_revision;s->override_requested_percent=p->override_requested_percent;
        s->override_applied_revision=p->override_applied_revision;s->override_percent=p->override_percent;
        s->program_source_line=p->source_line;s->program_source_index=p->source_index;s->program_piece_index=p->piece_index;
        s->program_elapsed_seconds=p->elapsed+dwell_elapsed;
        s->program_total_seconds=p->total_known?p->total+dwell_total:NAN;
        nominal_elapsed+=p->nominal_elapsed;nominal_total+=p->nominal_total;
        s->program_progress_mm=p->progress;s->program_piece_progress_mm=p->piece_s;
        if(p->fault)s->program_error=p->error;}
    s->program_progress_fraction=s->program_total_known&&isfinite(nominal_elapsed)&&isfinite(nominal_total)&&nominal_total>0.?
        fmin(1.,fmax(0.,nominal_elapsed/nominal_total)):NAN;
    if(!s->status_step&&s->program_active)
        s->status_step=s->program_paused&&s->program_phase!=P4_PHASE_M0?P4_PHASE_PAUSED:s->program_phase;
}
