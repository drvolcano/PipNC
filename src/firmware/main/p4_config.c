#include "p4_config.h"
#include <string.h>
bool p4_config_control(const P4MachineSettings *m,P4ControlConfig *c){
    if(!m||!c)return false;
    memset(c,0,sizeof(*c));
    if(!p4_machine_settings_valid(m)||!m->motion_config_valid)return false;
    for(unsigned i=0;i<3;i++){
        const P4AxisSettings *a=&m->axis[i];const double counts=a->counts_per_mm;
        if(!counts)return false;
        c->counts_per_mm[i]=a->counts_per_mm;c->min_count[i]=a->min_count;c->max_count[i]=a->max_count;c->home_count[i]=a->home_count;
        c->velocity_full_scale_mm_s[i]=a->velocity_full_scale_mm_s;c->acceleration_cap[i]=a->acceleration_cap;c->deceleration_cap[i]=a->deceleration_cap;
        const double min=(double)a->min_count/counts,max=(double)a->max_count/counts;
        c->motion[i]=(MotionConfig){.max_speed=a->max_speed,.acceleration=a->acceleration,.deceleration=a->deceleration,
            .kv=a->kv,.max_error=a->max_error,.tolerance=a->tolerance,.min_mm=min,.max_mm=max,.limit_epsilon=2./counts};
        c->home[i]=(HomingConfig){.di_bit=i,.debounce_cycles=a->home_debounce,.seek_sign=a->home_seek_sign,
            .seek_speed=a->home_seek_mm_s,.release_speed=a->home_release_mm_s,.acceleration=a->home_acceleration,
            .search_mm=a->home_search_mm,.release_mm=a->home_release_mm,.home_mm=(double)a->home_count/counts,.min_mm=min,.max_mm=max};
        c->work.min[i]=(double)(m->workspace.limits_enabled?m->workspace.min_count[i]:a->min_count)/counts;
        c->work.max[i]=(double)(m->workspace.limits_enabled?m->workspace.max_count[i]:a->max_count)/counts;c->work.epsilon[i]=2./counts;
        c->trajectory.min[i]=c->work.min[i];c->trajectory.max[i]=c->work.max[i];c->trajectory.max_speed[i]=a->max_speed;
        c->trajectory.kv[i]=a->path_kv;c->trajectory.max_error[i]=a->max_error;
        c->trajectory.tracking_tolerance[i]=a->path_deadband;c->trajectory.tolerance[i]=a->path_tolerance;
        c->trajectory.acceleration[i]=a->acceleration_cap;c->trajectory.deceleration[i]=a->deceleration_cap;c->trajectory.position_epsilon[i]=2./counts;
    }
    c->work_enabled=m->workspace.limits_enabled;c->work.z_guard=m->workspace.z_guard;c->trajectory.z_guard=c->work_enabled&&c->work.z_guard;
    return p4_control_config_valid(c);
}
