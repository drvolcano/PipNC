/* Pure, allocation-free Z/Y/X homing. DI and real feedback are sampled by the
 * cyclic owner; no clocks, I/O, allocation, or invented feedback in this core. */
#ifndef PIPNC_ETHERCAT_HOMING_H
#define PIPNC_ETHERCAT_HOMING_H
#include "motion.h"

typedef struct {
    unsigned di_bit, debounce_cycles;
    int seek_sign;
    double seek_speed, release_speed, acceleration, search_mm, release_mm;
    double home_mm, min_mm, max_mm;
} HomingConfig;
enum { HOME_IDLE, HOME_PREPARE, HOME_SEEK, HOME_SEEK_BRAKING,
       HOME_RELEASE, HOME_RELEASE_BRAKING, HOME_COMPLETE, HOME_ABORTED, HOME_FAULT };
typedef struct {
    HomingConfig config[3];
    uint64_t id;
    bool active;
    unsigned reference_mask, initial_pressed;
    int axis, index, phase;
    const char *error;
    double origin_mm[3], phase_start_mm, phase_elapsed, phase_deadline;
    double axis_start_mm[3];
    unsigned active_samples, free_samples;
} HomingCycle;

static inline const char *homing_phase_name(int phase) {
    switch(phase) {
    case HOME_PREPARE:return "prepare";case HOME_SEEK:return "seek";
    case HOME_SEEK_BRAKING:return "seek_braking";case HOME_RELEASE:return "release";
    case HOME_RELEASE_BRAKING:return "release_braking";case HOME_COMPLETE:return "complete";
    case HOME_ABORTED:return "aborted";case HOME_FAULT:return "fault";default:return "idle";
    }
}
static inline bool homing_config_valid(HomingConfig c,double max_speed) {
    return c.di_bit<8 && c.debounce_cycles>=1 && c.debounce_cycles<=100 &&
        (c.seek_sign==1 || c.seek_sign==-1) && isfinite(c.seek_speed) && c.seek_speed>0. &&
        c.seek_speed<=max_speed && isfinite(c.release_speed) && c.release_speed>0. &&
        c.release_speed<=c.seek_speed && isfinite(c.acceleration) && c.acceleration>=1. &&
        c.acceleration<=250. && isfinite(c.search_mm) && c.search_mm>0. && c.search_mm<=2000. &&
        isfinite(c.release_mm) && c.release_mm>0. && c.release_mm<=100. &&
        isfinite(c.min_mm) && isfinite(c.max_mm) && c.min_mm<c.max_mm &&
        c.max_mm-c.min_mm<=2000. && isfinite(c.home_mm) &&
        c.home_mm==(c.seek_sign>0?c.max_mm:c.min_mm);
}
static inline void homing_init(HomingCycle *h,const HomingConfig config[3]) {
    memset(h,0,sizeof(*h));memcpy(h->config,config,sizeof(h->config));
    h->axis=-1;h->error="";
}
static inline unsigned homing_inputs(const HomingCycle *h,uint8_t di) {
    unsigned result=0;
    for(unsigned i=0;i<3;i++)if(di&(1U<<h->config[i].di_bit))result|=1U<<i;
    return result;
}
static inline void homing_invalidate(HomingCycle *h,MotionAxis motion[3],const double actual[3],
                                     const char *reason,bool fault) {
    if(h->id && (h->active || h->reference_mask)) {
        h->phase=fault?HOME_FAULT:HOME_ABORTED;h->error=reason;
    }
    h->active=false;h->axis=-1;h->reference_mask=0;
    for(unsigned i=0;i<3;i++) {motion_stop(&motion[i],actual[i]);motion[i].config.limits_enabled=false;}
}
static inline int homing_fail(HomingCycle *h,MotionAxis motion[3],const double actual[3],const char *reason) {
    h->phase=HOME_FAULT;h->error=reason;
    homing_invalidate(h,motion,actual,reason,true);return -1;
}
static inline int homing_prepare_axis(HomingCycle *h,MotionAxis motion[3],const double actual[3]) {
    static const int order[3]={2,1,0};
    h->axis=order[h->index];h->phase=HOME_PREPARE;
    h->phase_elapsed=0.;h->phase_deadline=.5;
    h->active_samples=h->free_samples=0;
    for(unsigned i=0;i<3;i++)h->axis_start_mm[i]=actual[i];
    const HomingConfig c=h->config[h->axis];
    return motion_velocity(&motion[h->axis],h->id,0.,actual[h->axis],c.acceleration,c.acceleration);
}
static inline int homing_start(HomingCycle *h,MotionAxis motion[3],uint64_t id,
                               const double actual[3],uint8_t di) {
    if(!id || h->active || id<=h->id)return -1;
    for(unsigned i=0;i<3;i++)if(!isfinite(actual[i]) || !homing_config_valid(h->config[i],motion[i].config.max_speed) ||
        id<=motion[i].command_id || fabs(motion[i].ramp_velocity)>1e-9 || fabs(motion[i].output_velocity)>1e-9)return -1;
    homing_invalidate(h,motion,actual,"",false);
    h->id=id;h->active=true;h->index=0;h->error="";
    h->initial_pressed=homing_inputs(h,di);
    return homing_prepare_axis(h,motion,actual);
}
static inline int homing_begin_phase(HomingCycle *h,MotionAxis motion[3],const double actual[3],bool release) {
    HomingConfig c=h->config[h->axis];
    h->phase=release?HOME_RELEASE:HOME_SEEK;
    h->phase_start_mm=actual[h->axis];h->phase_elapsed=0.;
    const double speed=release?c.release_speed:c.seek_speed, distance=release?c.release_mm:c.search_mm;
    h->phase_deadline=distance/speed+2.*speed/c.acceleration+3.;
    return motion_velocity(&motion[h->axis],h->id,(release?-1:1)*c.seek_sign*speed,
                           actual[h->axis],c.acceleration,c.acceleration);
}
/* Called every fresh bus cycle before the active axis motion_step. Ready may
 * initially be false; later Ready loss is handled by the cyclic drive guard. */
static inline int homing_step(HomingCycle *h,MotionAxis motion[3],const double actual[3],
                              uint8_t di,double dt,bool ready) {
    if(!h->active)return 0;
    if(!isfinite(dt) || dt<=0. || dt>.0100000001)return homing_fail(h,motion,actual,"cycle-gap");
    for(unsigned i=0;i<3;i++)if(!isfinite(actual[i]))return homing_fail(h,motion,actual,"feedback");
    const int axis=h->axis;const HomingConfig c=h->config[axis];
    const unsigned pressed=homing_inputs(h,di), others=7U&~(1U<<axis);
    if(pressed&others&~h->initial_pressed)return homing_fail(h,motion,actual,"foreign-reference");
    h->initial_pressed&=pressed|(1U<<axis);
    for(unsigned i=0;i<3;i++)if((int)i!=axis &&
        fabs(actual[i]-h->axis_start_mm[i])>fmax(1e-9,motion[i].config.limit_epsilon))
        return homing_fail(h,motion,actual,"foreign-motion");
    if(pressed&(1U<<axis)) {if(h->active_samples<c.debounce_cycles)h->active_samples++;h->free_samples=0;}
    else {if(h->free_samples<c.debounce_cycles)h->free_samples++;h->active_samples=0;}
    h->phase_elapsed+=dt;
    if(h->phase_elapsed>h->phase_deadline)return homing_fail(h,motion,actual,"phase-timeout");
    if(!ready)return 0;
    if(h->phase==HOME_PREPARE) {
        if(h->active_samples>=c.debounce_cycles)return homing_begin_phase(h,motion,actual,true);
        if(h->free_samples>=c.debounce_cycles)return homing_begin_phase(h,motion,actual,false);
        return 0;
    }
    const bool release=h->phase==HOME_RELEASE || h->phase==HOME_RELEASE_BRAKING;
    const int direction=c.seek_sign*(release?-1:1);
    const double distance=(actual[axis]-h->phase_start_mm)*direction;
    if(distance < -fmax(1e-9,motion[axis].config.limit_epsilon))return homing_fail(h,motion,actual,"wrong-direction");
    if(distance>(release?c.release_mm:c.search_mm))return homing_fail(h,motion,actual,release?"release-travel":"seek-travel");
    if(h->phase==HOME_SEEK && (pressed&(1U<<axis))) {
        h->phase=HOME_SEEK_BRAKING;
        if(motion_velocity(&motion[axis],h->id,0.,actual[axis],c.acceleration,c.acceleration)<0)
            return homing_fail(h,motion,actual,"motion");
    } else if(h->phase==HOME_RELEASE && !(pressed&(1U<<axis))) {
        h->phase=HOME_RELEASE_BRAKING;
        if(motion_velocity(&motion[axis],h->id,0.,actual[axis],c.acceleration,c.acceleration)<0)
            return homing_fail(h,motion,actual,"motion");
    }
    if(h->phase==HOME_SEEK_BRAKING) {
        if(h->free_samples>=c.debounce_cycles)return homing_fail(h,motion,actual,"unstable-press");
        if(motion[axis].finished && h->active_samples>=c.debounce_cycles)
            return homing_begin_phase(h,motion,actual,true);
    } else if(h->phase==HOME_RELEASE_BRAKING) {
        if(h->active_samples>=c.debounce_cycles)return homing_fail(h,motion,actual,"unstable-release");
        if(motion[axis].finished && h->free_samples>=c.debounce_cycles) {
            h->origin_mm[axis]=actual[axis]-c.home_mm;h->reference_mask|=1U<<axis;
            h->initial_pressed&=~(1U<<axis);
            motion_stop(&motion[axis],actual[axis]);
            motion[axis].config.limits_enabled=true;
            motion[axis].config.min_mm=h->origin_mm[axis]+c.min_mm;
            motion[axis].config.max_mm=h->origin_mm[axis]+c.max_mm;
            h->index++;
            if(h->index==3) {h->active=false;h->axis=-1;h->phase=HOME_COMPLETE;return 0;}
            return homing_prepare_axis(h,motion,actual);
        }
    }
    return 0;
}
#endif
