/* Portable, allocation-free outer position loop for one native cyclic axis.
 * Positions and velocities are mm and mm/s. Feedback is supplied by the caller;
 * this core never invents an actual position or accesses hardware.
 */
#ifndef PIPNC_ETHERCAT_MOTION_H
#define PIPNC_ETHERCAT_MOTION_H

#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include <string.h>
#include "limits.h"

enum { MOTION_IDLE=0, MOTION_VELOCITY=1, MOTION_RELATIVE=2, MOTION_HANDWHEEL=3 };
enum { MOTION_FAULT_INVALID=1, MOTION_FAULT_FOLLOWING=2, MOTION_FAULT_CYCLE=3 };

typedef struct {
    double max_speed, acceleration, deceleration, kv, max_error, tolerance;
    bool limits_enabled;
    double min_mm, max_mm, limit_epsilon;
    bool work_limits_enabled,block_negative;
    double work_min_mm,work_max_mm,work_epsilon;
} MotionConfig;

typedef struct {
    MotionConfig config;
    bool enabled, fault, finished, limited, work_limited;
    int limit_direction;
    uint64_t command_id;
    int mode;
    double target_mm, target_velocity, ramp_velocity, output_velocity, error_mm, final_mm;
    double move_speed, move_distance, previous_actual_mm, wheel_gain;
    double wheel_damping, wheel_reference_velocity;
    unsigned settled_samples;
    bool previous_actual_valid;
    int fault_kind;
    double fault_actual_mm, fault_target_mm, fault_error_mm;
} MotionAxis;

static inline bool motion_config_valid(MotionConfig c) {
    return isfinite(c.max_speed) && c.max_speed>0. &&
           isfinite(c.acceleration) && c.acceleration>0. &&
           isfinite(c.deceleration) && c.deceleration>0. &&
           isfinite(c.kv) && c.kv>=0. &&
           isfinite(c.max_error) && c.max_error>0. &&
           isfinite(c.tolerance) && c.tolerance>0. && c.tolerance<=c.max_error &&
           (!c.limits_enabled || (isfinite(c.min_mm) && isfinite(c.max_mm) && c.min_mm<c.max_mm &&
                                 isfinite(c.limit_epsilon) && c.limit_epsilon>=0.)) &&
           (!c.work_limits_enabled || (c.limits_enabled && isfinite(c.work_min_mm) && isfinite(c.work_max_mm) &&
             c.work_min_mm<=c.work_max_mm && c.work_min_mm>=c.min_mm && c.work_max_mm<=c.max_mm &&
             isfinite(c.work_epsilon) && c.work_epsilon>=0.));
}

/* STOP preserves the accepted ID high-water mark. Old renewals cannot re-arm. */
static inline void motion_stop(MotionAxis *m, double actual) {
    const MotionConfig config=m->config;
    const uint64_t id=m->command_id;
    const double anchor=isfinite(actual)?actual:(isfinite(m->target_mm)?m->target_mm:0.);
    memset(m,0,sizeof(*m));
    m->config=config; m->command_id=id;
    m->target_mm=m->final_mm=m->previous_actual_mm=anchor;
    m->previous_actual_valid=isfinite(actual);
}

static inline void motion_init(MotionAxis *m, MotionConfig config) {
    memset(m,0,sizeof(*m));
    m->config=config;
    m->fault=!motion_config_valid(config);
}

static inline int motion_fail_kind(MotionAxis *m, double actual,int kind) {
    const double error=kind==MOTION_FAULT_FOLLOWING && isfinite(m->error_mm)?m->error_mm:0.;
    const double target=isfinite(m->target_mm)?m->target_mm:0.;
    motion_stop(m,actual); m->fault=true; m->error_mm=error;
    m->fault_kind=kind;m->fault_actual_mm=isfinite(actual)?actual:0.;
    m->fault_target_mm=target;m->fault_error_mm=error;
    return -1;
}
static inline int motion_fail(MotionAxis *m,double actual) {return motion_fail_kind(m,actual,MOTION_FAULT_INVALID);}

static inline bool motion_rates_valid(double acceleration,double deceleration) {
    return isfinite(acceleration) && acceleration>0. &&
           isfinite(deceleration) && deceleration>0.;
}

static inline int motion_velocity(MotionAxis *m,uint64_t id,double velocity,
                                  double actual,double accel,double decel) {
    if(m->fault || !motion_config_valid(m->config) || !isfinite(actual) ||
       !isfinite(velocity) || fabs(velocity)>m->config.max_speed ||
       !motion_rates_valid(accel,decel) || id==0 || id<m->command_id ||
       (id==m->command_id && (!m->enabled ||
        (m->mode!=MOTION_VELOCITY && !(m->mode==MOTION_HANDWHEEL && velocity==0.)))))
        return motion_fail(m,actual);
    const bool stopping=velocity==0. && (id!=m->command_id || m->mode==MOTION_HANDWHEEL || m->target_velocity!=0.);
    if(id!=m->command_id) {
        const double previous=m->enabled?m->ramp_velocity:0.;
        const double previous_output=m->enabled?m->output_velocity:0.;
        motion_stop(m,actual);
        m->command_id=id; m->enabled=true; m->mode=MOTION_VELOCITY;
        m->ramp_velocity=previous; m->output_velocity=previous_output;
    }
    m->mode=MOTION_VELOCITY;
    m->config.acceleration=accel; m->config.deceleration=decel;
    if(stopping) {
        m->target_mm=m->final_mm=actual;m->ramp_velocity=m->output_velocity;
        m->error_mm=0.;m->finished=false;m->settled_samples=0;
        m->previous_actual_mm=actual;m->previous_actual_valid=true;
    }
    m->target_velocity=velocity;
    if(velocity!=0.) {m->finished=false;m->settled_samples=0;}
    return 0;
}

/* The bridge may supply an endpoint calculated in machine coordinates and
 * translated once to raw coordinates. Keep the original displacement for
 * idempotent renewals; every ordinary motion/output guard still applies. */
static inline int motion_relative_target(MotionAxis *m,uint64_t id,double distance,
                                  double speed,double actual,double accel,double decel,double target) {
    if(m->fault || !motion_config_valid(m->config) || !isfinite(actual) ||
       !isfinite(distance) || !isfinite(actual+distance) || !isfinite(target) || !isfinite(speed) ||
       speed<=0. || speed>m->config.max_speed || !motion_rates_valid(accel,decel) ||
       id==0 || id<m->command_id)
        return motion_fail(m,actual);
    if(id==m->command_id) {
        if(m->mode!=MOTION_RELATIVE || !m->enabled ||
           distance!=m->move_distance || speed!=m->move_speed ||
           accel!=m->config.acceleration || decel!=m->config.deceleration)
            return motion_fail(m,actual);
        return 0; /* Idempotent lease renewal; neither goal nor progress changes. */
    }
    if(m->config.limits_enabled && (target<m->config.min_mm || target>m->config.max_mm))
        return motion_fail(m,actual);
    if((m->config.work_limits_enabled && !work_limits_target_allowed(m->config.work_min_mm,m->config.work_max_mm,actual,target)) ||
       (m->config.block_negative && distance<0.))return motion_fail(m,actual);
    /* A new finite move is admitted only at a stationary command boundary. */
    if(m->enabled && (fabs(m->ramp_velocity)>1e-9 || fabs(m->output_velocity)>1e-9))
        return motion_fail(m,actual);
    motion_stop(m,actual);
    m->command_id=id; m->enabled=true; m->mode=MOTION_RELATIVE;
    m->config.acceleration=accel; m->config.deceleration=decel;
    m->move_speed=speed; m->move_distance=distance; m->final_mm=target;
    return 0;
}
static inline int motion_relative(MotionAxis *m,uint64_t id,double distance,
                                  double speed,double actual,double accel,double decel) {
    double target=actual+distance;
    if(m->config.work_limits_enabled)target=work_limits_relative_target(actual,distance,m->config.work_min_mm,m->config.work_max_mm);
    else if(m->config.limits_enabled)target=work_limits_relative_target(actual,distance,m->config.min_mm,m->config.max_mm);
    return motion_relative_target(m,id,distance,speed,actual,accel,decel,target);
}

static inline double motion_clamp(double value,double low,double high) {
    return fmin(high,fmax(low,value));
}
static inline bool motion_position_goal(const MotionAxis *m) {
    return m->mode==MOTION_RELATIVE ||
           (m->mode==MOTION_HANDWHEEL && m->wheel_gain>0. && m->target_velocity==0. &&
            (m->wheel_damping==0. || m->wheel_reference_velocity==0.));
}

/* Distance includes one next sample of travel, then the full deceleration.
 * Both the reference and final P-corrected output use this envelope. */
static inline double motion_limit_velocity(MotionAxis *m,double velocity,double position,double dt) {
    if(!m->config.limits_enabled || velocity==0.)return velocity;
    double distance=velocity>0.?m->config.max_mm-position:position-m->config.min_mm;
    const double adt=m->config.deceleration*dt;
    const double allowed=fmax(0.,sqrt(adt*adt+2.*m->config.deceleration*fmax(0.,distance))-adt);
    if(fabs(velocity)>allowed) {
        m->limited=true;m->limit_direction=velocity>0.?1:-1;
        return copysign(allowed,velocity);
    }
    return velocity;
}
static inline double motion_work_velocity(MotionAxis *m,double velocity,double position,double dt) {
    double allowed=velocity;
    if(m->config.work_limits_enabled)allowed=work_limits_velocity(velocity,position,m->config.work_min_mm,
        m->config.work_max_mm,m->config.deceleration,.010+dt,m->config.block_negative);
    else if(m->config.block_negative&&velocity<0.)allowed=0.;
    if(allowed!=velocity) {m->limited=m->work_limited=true;m->limit_direction=velocity>0.?1:-1;}
    return allowed;
}
static inline double motion_work_reference(MotionAxis *m,double velocity,double position,double dt) {
    if(!m->config.work_limits_enabled)return motion_work_velocity(m,velocity,position,dt);
    /* Reserve half the physical deceleration for P and quantized feedback.
     * This reference envelope brakes early; the final output still observes
     * the full configured D and exact face. Never increase a V/A/D cap.
     */
    /* One count of phase lead (half the <=2-count feedback allowance) keeps a
     * quantized position transition from consuming the physical slew reserve.
     * These are reference braking faces, not a changed plan/operation box.
     */
    const double lead=m->config.work_epsilon*.5;
    const double allowed=work_limits_velocity(velocity,position,m->config.work_min_mm+lead,
        m->config.work_max_mm-lead,m->config.deceleration*.5,.010+dt,m->config.block_negative);
    if(allowed!=velocity){m->limited=m->work_limited=true;m->limit_direction=velocity>0.?1:-1;}
    return allowed;
}
static inline double motion_work_tolerance(const MotionAxis *m) {
    if(m->config.work_limits_enabled && m->config.work_min_mm==m->config.work_max_mm)return fmin(m->config.tolerance,m->config.work_epsilon);
    return m->config.tolerance;
}
static inline double motion_work_goal_velocity(const MotionAxis *m,double velocity,double position,double dt,bool reference) {
    const double displacement=m->mode==MOTION_HANDWHEEL?m->final_mm-position:m->move_distance;
    if(!m->config.work_limits_enabled || m->mode!=MOTION_RELATIVE || velocity*displacement<=0.)return velocity;
    const double direction=copysign(1.,displacement);
    const double distance=direction*(m->final_mm-position)-(reference?m->config.work_epsilon*.5:0.);
    const double allowed=work_limits_boundary_speed(distance,m->config.deceleration*(reference?.5:1.),.010+dt);
    return copysign(fmin(fabs(velocity),allowed),velocity);
}

static inline void motion_step(MotionAxis *m,double actual,double dt,bool ready) {
    if(!isfinite(actual) || !motion_config_valid(m->config)) {motion_fail(m,actual);return;}
    if(!isfinite(dt) || dt<=0. || dt>.0100000001) {motion_fail_kind(m,actual,MOTION_FAULT_CYCLE);return;}
    if(m->fault || !m->enabled) {m->output_velocity=0.;return;}
    m->limited=m->work_limited=false;m->limit_direction=0;
    if(m->config.limits_enabled &&
       (actual<m->config.min_mm-m->config.limit_epsilon || actual>m->config.max_mm+m->config.limit_epsilon)) {
        motion_fail(m,actual);return;
    }
    if(!ready) {
        m->target_mm=actual; m->ramp_velocity=m->output_velocity=m->error_mm=0.;
        m->finished=false; m->settled_samples=0; m->previous_actual_mm=actual; m->previous_actual_valid=true;
        return; /* Keep enable asserted for the drive's ready handshake. */
    }

    const bool wheel=m->mode==MOTION_HANDWHEEL;
    const bool position_goal=motion_position_goal(m);
    double desired=m->target_velocity;
    if(wheel){
        const double remaining=m->final_mm-m->target_mm;
        /* Differentiate the plan error using the wheel trajectory velocity,
         * without differentiating packet steps or quantized encoder counts. */
        const double error_rate=m->wheel_reference_velocity-m->ramp_velocity;
        desired=motion_clamp(desired+m->wheel_gain*remaining+m->wheel_damping*error_rate,
                             -m->config.max_speed,m->config.max_speed);
        if(position_goal)desired=copysign(fmin(fabs(desired),sqrt(2.*m->config.deceleration*fabs(remaining))),desired);
    }else if(position_goal) {
        const double remaining=m->final_mm-m->target_mm;
        desired=copysign(fmin(m->move_speed,sqrt(2.*m->config.deceleration*fabs(remaining))),remaining);
        if(fabs(remaining)<=1e-12) desired=0.;
    }
    desired=motion_work_reference(m,motion_limit_velocity(m,desired,m->target_mm,dt),m->target_mm,dt);
    desired=motion_work_reference(m,desired,actual,dt);
    desired=motion_work_goal_velocity(m,desired,actual,dt,true);
    const double previous=m->ramp_velocity;
    const bool reversing=previous*desired<0.;
    const double target=reversing?0.:desired;
    const double rate=(reversing || fabs(target)<fabs(previous))?
                      m->config.deceleration:m->config.acceleration;
    m->ramp_velocity+=motion_clamp(target-previous,-rate*dt,rate*dt);
    m->ramp_velocity=motion_work_reference(m,m->ramp_velocity,m->target_mm,dt);
    m->ramp_velocity=motion_work_reference(m,m->ramp_velocity,actual,dt);
    m->ramp_velocity=motion_work_goal_velocity(m,m->ramp_velocity,actual,dt,true);
    double travel=(previous+m->ramp_velocity)*.5*dt;
    if(position_goal) {
        const double remaining=m->final_mm-m->target_mm;
        const bool reached=(remaining>=0. && travel>=remaining) || (remaining<=0. && travel<=remaining);
        if(reached&&(!wheel||fabs(m->ramp_velocity)<=m->config.deceleration*dt)) {
            travel=remaining; m->ramp_velocity=0.;
        }
        if(wheel&&fabs(remaining)<=.25*m->config.limit_epsilon&&fabs(m->ramp_velocity)<=m->config.deceleration*dt){
            travel=remaining;m->ramp_velocity=0.;
        }
    }
    const double previous_target=m->target_mm;
    m->target_mm+=travel;
    if(m->config.limits_enabled)m->target_mm=motion_clamp(m->target_mm,m->config.min_mm,m->config.max_mm);
    if(m->config.work_limits_enabled)m->target_mm=motion_clamp(m->target_mm,
        fmin(previous_target,m->config.work_min_mm),fmax(previous_target,m->config.work_max_mm));
    if(m->config.work_limits_enabled && fabs(m->ramp_velocity)<=1e-9) {
        const double goal=position_goal?m->final_mm:
            m->target_velocity>0.?m->config.work_max_mm:m->config.work_min_mm;
        if((position_goal || m->target_velocity!=0.) &&
           fabs(actual-goal)<=m->config.work_epsilon)m->target_mm=goal;
    }
    m->error_mm=m->target_mm-actual;
    if(!isfinite(m->target_mm) || !isfinite(m->error_mm)) {motion_fail(m,actual);return;}
    if(fabs(m->error_mm)>m->config.max_error) {motion_fail_kind(m,actual,MOTION_FAULT_FOLLOWING);return;}

    const double correction=fabs(m->error_mm)<=motion_work_tolerance(m)?0.:m->config.kv*m->error_mm;
    const bool releasing=(m->mode==MOTION_VELOCITY || (wheel&&m->wheel_gain==0.&&
        (m->wheel_damping==0.||m->wheel_reference_velocity==0.)))&&m->target_velocity==0.;
    /* A velocity release is a stop, not a return to the integrated plan anchor. */
    double raw_output=releasing?0.:m->ramp_velocity+correction;
    if(m->work_limited && m->mode==MOTION_VELOCITY && raw_output*m->target_velocity<0.)raw_output=0.;
    if(!isfinite(raw_output)) {motion_fail(m,actual);return;}
    const double limited_output=motion_work_goal_velocity(m,motion_work_velocity(m,motion_limit_velocity(m,
        motion_clamp(raw_output,-m->config.max_speed,m->config.max_speed),actual,dt),actual,dt),actual,dt,false);
    /* The physical step-frequency output obeys the ramps too. A sudden
     * feedback correction must not bypass them or reverse through zero. */
    const bool output_reversing=m->output_velocity*limited_output<0.;
    const double output_target=output_reversing?0.:limited_output;
    const double output_rate=(output_reversing || fabs(output_target)<fabs(m->output_velocity))?
                              m->config.deceleration:m->config.acceleration;
    const double previous_output=m->output_velocity;
    m->output_velocity+=motion_clamp(output_target-m->output_velocity,
                                     -output_rate*dt,output_rate*dt);
    /* A quantized feedback step or displacement may shrink the available
     * envelope faster than a ramp can follow. Never emit outward velocity
     * beyond that boundary; actual overshoot is independently a fault. */
    m->output_velocity=motion_limit_velocity(m,m->output_velocity,actual,dt);
    m->output_velocity=motion_work_velocity(m,m->output_velocity,actual,dt);
    m->output_velocity=motion_work_goal_velocity(m,m->output_velocity,actual,dt,false);
    if((m->config.work_limits_enabled||m->config.block_negative) && fabs(m->output_velocity-previous_output)>output_rate*dt+1e-10) {
        motion_fail(m,actual);return; /* Incompatible boundary/slew constraints: fail closed. */
    }

    if(position_goal || releasing) {
        const double goal=position_goal?m->final_mm:m->target_mm;
        const bool reference_stopped=fabs(goal-m->target_mm)<=1e-12 &&
                                     fabs(m->ramp_velocity)<=1e-9 && fabs(m->output_velocity)<=1e-9;
        const bool feedback_settled=m->previous_actual_valid &&
            (releasing?actual==m->previous_actual_mm:
             fabs(goal-actual)<=motion_work_tolerance(m) &&
             (m->config.work_limits_enabled?actual==m->previous_actual_mm:fabs(actual-m->previous_actual_mm)<=m->config.tolerance));
        if(reference_stopped && feedback_settled) {
            if(m->settled_samples<5) m->settled_samples++;
        } else m->settled_samples=0;
        m->finished=m->settled_samples>=5;
        if(releasing && m->finished) {m->target_mm=m->final_mm=actual;m->error_mm=0.;}
        /* A normal velocity release stays enabled through the output ramp and
         * feedback correction. Only the caller's later STOP disables it. */
    } else {m->settled_samples=0;m->finished=false;}
    m->previous_actual_mm=actual; m->previous_actual_valid=true;
}

#endif
