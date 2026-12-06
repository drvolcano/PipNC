#ifndef PIPNC_P4_UI_POLICY_H
#define PIPNC_P4_UI_POLICY_H
/* Pure copied-snapshot facts. UI projection explicitly uses 250 ms, while
 * program admission keeps its independent 10 ms bound. Never an RT guard. */
#include "p4_runtime.h"
#include <math.h>
#include <string.h>

typedef struct {
    const P4RuntimeSnapshot *runtime;
    bool motion_supported,bus_live,sample_live,control_live,config_known,confirmed,drive_fault,fault,warning;
    bool referenced,stationary,aux_off,held,disabled,off,closed,transaction,service_busy;
    bool job,manual,busy,base_healthy,motion_ready;
} P4UiFacts;
typedef struct {bool ready,operator_session,owned,locked,manual,jog,touch;} P4UiAccess;
typedef struct {bool allowed;P4Message reason;} P4UiPermission;
typedef struct {P4Message message;const char *severity,*source,*state;const P4CoreEvent *event;} P4UiDiagnostic;
typedef enum {
#define P4_HMI_OFFSET(name, offset)
#define P4_HMI_PERMISSION(name, key) P4_UI_##name,
#include "p4_hmi_layout.def"
#undef P4_HMI_OFFSET
#undef P4_HMI_PERMISSION
    P4_UI_PERMISSION_COUNT
} P4UiOperation;
static inline const char *p4_ui_permission_name(P4UiOperation operation){
    static const char *const names[]={
#define P4_HMI_OFFSET(name, offset)
#define P4_HMI_PERMISSION(name, key) #key,
#include "p4_hmi_layout.def"
#undef P4_HMI_OFFSET
#undef P4_HMI_PERMISSION
    };
    return (unsigned)operation<P4_UI_PERMISSION_COUNT?names[operation]:NULL;
}
static inline bool p4_ui_z_guard_blocked(const P4MachineSettings *m,const P4RuntimeSnapshot *r){
    if(!m->workspace.limits_enabled||!m->workspace.z_guard)return false;
    for(unsigned a=0;a<2;a++)
        if(r->control.position_count[a]<m->workspace.min_count[a]||
           r->control.position_count[a]>m->workspace.max_count[a])return true;
    return false;
}
static inline bool p4_ui_direction_allowed(const P4MachineSettings *m,const P4RuntimeSnapshot *r,unsigned axis,int direction){
    const int64_t actual=r->control.position_count[axis];
    const bool positive=direction>0;
    /* Compare encoder counts to the corresponding face. The opposite
     * direction admits inward return from either side of the box. */
    if(positive?actual>=m->axis[axis].max_count:actual<=m->axis[axis].min_count)return false;
    if(m->workspace.limits_enabled){
        const int64_t minimum=m->workspace.min_count[axis],maximum=m->workspace.max_count[axis];
        /* The POS velocity envelope reserves one encoder count at each face
         * (motion_work_reference). Treat that measured stop as the boundary
         * while preserving recovery into a one-count interval or Fangpunkt. */
        const int64_t lead=maximum-minimum>1?1:0;
        if(positive?actual>=maximum-lead:actual<=minimum+lead)return false;
    }
    return axis!=2||positive||!p4_ui_z_guard_blocked(m,r);
}
static inline uint8_t p4_ui_direction_block_mask(const P4MachineSettings *m,const P4RuntimeSnapshot *r){
    uint8_t mask=0;
    for(unsigned a=0;a<3;a++){
        if(!(r->control.reference_mask&(1U<<a)))continue;
        if(!p4_ui_direction_allowed(m,r,a,-1))mask|=1U<<(2*a);
        if(!p4_ui_direction_allowed(m,r,a,1))mask|=1U<<(2*a+1);
    }
    return mask;
}
static inline uint16_t p4_ui_word(const uint8_t *p){return (uint16_t)p[0]|(uint16_t)((uint16_t)p[1]<<8);}
static inline bool p4_ui_recent(uint64_t sample,uint64_t now,uint64_t age){return sample&&sample<=now&&now-sample<=age;}
static inline bool p4_ui_bus_live(const P4RuntimeSnapshot *r,uint64_t now,uint64_t age){
    const P4MasterSnapshot *m=&r->master;
    return p4_ui_recent(m->sample_time_us,now,age)&&r->ethernet_ready&&m->opened&&m->mapped&&m->link_up&&m->inputs_valid&&
        m->state==P4_MASTER_OPERATIONAL&&!m->fault&&m->discovered_slaves==P4_MASTER_SLAVES&&m->last_wkc==P4_MASTER_EXPECTED_WKC&&m->aggregate_al_state==8;
}
static inline bool p4_ui_stationary(const P4RuntimeSnapshot *r){
    for(unsigned a=0;a<3;a++)if(p4_ui_word(r->master.outputs+7+8*a)||
        !isfinite(r->control.planned_velocity[a])||!isfinite(r->control.output_velocity[a])||
        r->control.planned_velocity[a]!=0.||r->control.output_velocity[a]!=0.)return false;
    return true;
}
static inline bool p4_ui_axis_held(const P4RuntimeSnapshot *r,unsigned axis){
    const P4ControlSnapshot *c=&r->control;
    const uint8_t *p=r->master.outputs+1+8*axis;
    return !p4_ui_word(p)&&!p4_ui_word(p+2)&&p4_ui_word(p+4)==5&&!p4_ui_word(p+6)&&
        c->output.control[axis]==5&&!c->output.velocity[axis]&&c->planned_velocity[axis]==0.&&c->output_velocity[axis]==0.;
}
static inline bool p4_ui_hold(const P4RuntimeSnapshot *r,bool aux_off){
    if(r->master.outputs[0]&~(P4_MASTER_ALIVE_MASK|P4_MASTER_AUX_MASK))return false;
    if(aux_off&&((r->master.outputs[0]&~P4_MASTER_ALIVE_MASK)||r->control.output.aux_mask))return false;
    for(unsigned a=0;a<3;a++)if(!p4_ui_axis_held(r,a))return false;
    return true;
}
static inline P4UiFacts p4_ui_facts(const P4RuntimeSnapshot *r,uint64_t now,uint64_t age,bool motion){
    const P4MasterSnapshot *m=&r->master;const P4ControlSnapshot *c=&r->control;P4UiFacts f={.runtime=r,.motion_supported=motion};
    f.bus_live=p4_ui_bus_live(r,now,age);
    f.config_known=motion&&r->machine_config_valid&&r->control_configured&&c->configured&&c->epoch==r->controller_epoch;
    f.sample_live=c->configured&&c->epoch==r->controller_epoch&&p4_ui_recent(c->sample_us,now,age);
    f.control_live=f.config_known&&f.sample_live;
    for(unsigned a=0;a<3;a++){
        f.drive_fault|=m->drives[a].error||m->drives[a].sync_error||(m->drives[a].status_word&(8U|8192U))||(m->drives[a].encoder_status&8192U);
        f.warning|=m->drives[a].warning||(m->drives[a].status_word&4U);
    }
    f.fault=r->mode==P4_FAULT||c->fault||c->error.id||m->fault||m->fault_reason.id||f.drive_fault||r->drive_recovery_required;
    f.confirmed=f.config_known&&!r->workspace_pending&&!r->workspace_message.id&&!r->workspace_error.id&&r->stored_limits_revision&&c->limits_revision==r->stored_limits_revision;
    f.referenced=f.control_live&&c->reference_mask==7&&c->enable_mask==7;
    f.stationary=p4_ui_stationary(r);f.aux_off=!(m->outputs[0]&~P4_MASTER_ALIVE_MASK)&&!c->output.aux_mask;
    f.held=f.referenced&&p4_ui_hold(r,true);
    f.disabled=!c->reference_mask&&!c->enable_mask&&f.stationary;
    for(unsigned a=0;a<3;a++){
        const uint8_t *p=m->outputs+1+8*a;
        if(p4_ui_word(p)||p4_ui_word(p+2)||p4_ui_word(p+4)||c->output.control[a]||c->output.velocity[a])f.disabled=false;
    }
    f.off=f.disabled&&f.aux_off;
    f.closed=m->state==P4_MASTER_STOPPED&&!m->opened&&f.off;
    for(unsigned i=0;i<P4_MASTER_OUTPUT_BYTES;i++)if(m->outputs[i])f.closed=false;
    f.transaction=r->files_saving||r->nc_config_saving||r->mode==P4_UPDATING||r->mode==P4_CONFIGURING;
    f.service_busy=r->shadow_active||r->benchmark_active||r->mode==P4_STARTING||r->mode==P4_SHADOW||r->mode==P4_STOPPING||r->mode==P4_BOOTCHECK||r->mode==P4_RECOVERING;
    f.job=r->program_preparing||r->program_ready||c->program_active||c->program_attached;
    f.manual=(c->mode==P4_CONTROL_HOME||c->mode==P4_CONTROL_ABSOLUTE||c->mode==P4_CONTROL_VELOCITY||c->mode==P4_CONTROL_JOG)&&!c->finished;
    f.busy=f.transaction||f.service_busy||f.job||f.manual||c->recovery_active||m->recovery_active;
    f.base_healthy=r->boot_verified&&r->mode==P4_RUNNING&&f.bus_live&&m->di_valid&&f.control_live&&f.confirmed&&!f.fault&&!r->nc_config_saving&&!c->recovery_active;
    f.motion_ready=f.base_healthy&&r->core_state==P4_CORE_RUN&&!f.transaction;
    return f;
}
static inline P4UiPermission p4_ui_permission(const P4UiFacts *f,P4UiAccess a,P4UiOperation op){
    const P4RuntimeSnapshot *r=f->runtime;const P4ControlSnapshot *c=&r->control;P4MessageId reason=P4_MSG_NONE;
    if((unsigned)op>=P4_UI_PERMISSION_COUNT)reason=P4_MSG_UI_UNSUPPORTED;
    else if(op==P4_UI_STOP||op==P4_UI_MASTER_STOP)reason=a.operator_session?P4_MSG_NONE:P4_MSG_UI_NOT_OWNER;
    else if(!a.ready)reason=P4_MSG_UI_NOT_READY;
    else if(op==P4_UI_PROGRAM_COMPILE)reason=f->transaction?P4_MSG_UI_BUSY:P4_MSG_NONE;
    else if(op==P4_UI_PARK||op==P4_UI_PROBE||op==P4_UI_PROBE_CHECK)reason=P4_MSG_UI_UNSUPPORTED;
    else if(op==P4_UI_TAKE_CONTROL)reason=!a.operator_session?P4_MSG_UI_NOT_OWNER:a.owned||r->maintenance_available?P4_MSG_NONE:P4_MSG_UI_NOT_READY;
    else if(op==P4_UI_NETWORK_SAVE)reason=!a.operator_session?P4_MSG_UI_NOT_OWNER:
        !r->boot_verified||!r->network_config_valid?P4_MSG_UI_NOT_READY:r->mode==P4_UPDATING?P4_MSG_UI_BUSY:P4_MSG_NONE;
    /* CARD writes use the operator session and the independent SD reservation. */
    else if(op==P4_UI_FILE_SAVE?!a.operator_session:!a.owned)reason=P4_MSG_UI_NOT_OWNER;
    else if(op==P4_UI_RELEASE_CONTROL||op==P4_UI_EDIT_MACHINE)reason=P4_MSG_NONE;
    else if(op==P4_UI_PROGRAM_ABORT)reason=f->job?P4_MSG_NONE:P4_MSG_UI_NOT_READY;
    else if(op==P4_UI_PROGRAM_PAUSE)reason=c->program_active&&!c->program_finished&&f->bus_live&&f->control_live&&!f->fault?P4_MSG_NONE:P4_MSG_UI_NOT_READY;
    else if(op==P4_UI_PROGRAM_OVERRIDE)reason=a.locked?P4_MSG_UI_MOTION_LOCKED:
        c->program_active&&c->program_attached&&c->can_override&&f->motion_ready?P4_MSG_NONE:P4_MSG_UI_NOT_READY;
    else if(op==P4_UI_EVENT_ACK){
        bool pending=false;for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++)pending|=r->core_events[i].pending&&r->core_events[i].requires_ack&&!r->core_events[i].recovering;
        reason=pending&&f->base_healthy&&!(r->core_status_bits&(P4_CORE_STATUS_NOT_READY|P4_CORE_STATUS_FAULT))?P4_MSG_NONE:P4_MSG_UI_NOT_READY;
    }else if(op==P4_UI_CONTROLLER_START||op==P4_UI_CONTROLLER_SHADOW){
        reason=f->busy?P4_MSG_UI_BUSY:!r->boot_verified||r->mode!=P4_IDLE||!r->ethernet_ready||!f->config_known||!f->closed?P4_MSG_UI_NOT_READY:P4_MSG_NONE;
    }else if(op==P4_UI_RECOVER){
        reason=f->transaction||f->service_busy||f->job||a.manual?P4_MSG_UI_BUSY:!r->boot_verified?P4_MSG_UI_NOT_READY:
            ((f->closed&&(r->mode==P4_IDLE||r->mode==P4_FAULT))||(f->bus_live&&f->off&&r->master.di_valid&&(r->master.digital_inputs&3U)==3U))?P4_MSG_NONE:P4_MSG_UI_HOLD_REQUIRED;
    }else if(op==P4_UI_SETTINGS_SAVE||op==P4_UI_TOOLS_SAVE||op==P4_UI_WORKSPACE_SAVE||op==P4_UI_FILE_SAVE){
        reason=f->busy||a.manual?P4_MSG_UI_BUSY:!f->aux_off?P4_MSG_UI_OUTPUTS_ON:
            op==P4_UI_SETTINGS_SAVE&&(!r->control_configured||!c->configured||c->fault||c->epoch!=r->controller_epoch)?P4_MSG_UI_NOT_READY:
            op==P4_UI_WORKSPACE_SAVE?(!f->base_healthy||!f->held?P4_MSG_UI_HOLD_REQUIRED:P4_MSG_NONE):
            (f->closed||(f->bus_live&&(!c->configured||f->sample_live)&&f->stationary&&(f->held||f->off)))?P4_MSG_NONE:P4_MSG_UI_HOLD_REQUIRED;
    }else if(op==P4_UI_SPINDLE_OFF||op==P4_UI_COOLANT_OFF){
        reason=f->transaction||f->service_busy||f->job||a.manual?P4_MSG_UI_BUSY:!f->bus_live||!f->control_live?P4_MSG_UI_NOT_READY:
            !f->stationary||!(f->disabled||p4_ui_hold(r,false))?P4_MSG_UI_HOLD_REQUIRED:P4_MSG_NONE;
    }else{
        reason=a.locked?P4_MSG_UI_MOTION_LOCKED:f->transaction||f->service_busy?P4_MSG_UI_BUSY:!f->motion_ready?(r->core_state!=P4_CORE_RUN?P4_MSG_UI_CORE_STOP:P4_MSG_UI_NOT_READY):
            (op==P4_UI_JOG&&a.jog&&!f->job&&f->aux_off&&((c->mode==P4_CONTROL_JOG&&!c->jog_touch)||f->held)?P4_MSG_NONE:
            op==P4_UI_TOUCH&&a.touch&&!f->job&&f->aux_off&&((c->mode==P4_CONTROL_JOG&&c->jog_touch)||f->held)?P4_MSG_NONE:
            op==P4_UI_PROGRAM_RESUME?(!c->program_attached||!c->program_paused||r->program_preparing||!p4_ui_hold(r,false)?P4_MSG_UI_HOLD_REQUIRED:P4_MSG_NONE):
            (op==P4_UI_SPINDLE_ON||op==P4_UI_COOLANT_ON)?(f->busy||a.manual?P4_MSG_UI_BUSY:!f->stationary||!(f->disabled||p4_ui_hold(r,false))?P4_MSG_UI_HOLD_REQUIRED:P4_MSG_NONE):
            f->busy||a.manual?P4_MSG_UI_BUSY:!f->aux_off?P4_MSG_UI_OUTPUTS_ON:
            op==P4_UI_HOME?(!f->off&&!f->held?P4_MSG_UI_HOLD_REQUIRED:P4_MSG_NONE):
            op==P4_UI_PROGRAM_START&&c->mode!=P4_CONTROL_HOLD?P4_MSG_UI_HOLD_REQUIRED:
            !f->referenced?P4_MSG_UI_REFERENCE_REQUIRED:!f->held?P4_MSG_UI_HOLD_REQUIRED:P4_MSG_NONE);
    }
    return (P4UiPermission){.allowed=reason==P4_MSG_NONE,.reason=p4_message(reason)};
}
static inline unsigned p4_ui_event_bit(unsigned kind){
    switch(kind){case P4_CORE_EVENT_BOOT:return P4_CORE_STATUS_BOOT;case P4_CORE_EVENT_BUS:return P4_CORE_STATUS_BUS;case P4_CORE_EVENT_DI1:return P4_CORE_STATUS_DI1;case P4_CORE_EVENT_DI2:return P4_CORE_STATUS_DI2;default:return 0;}
}
static inline unsigned p4_ui_event_priority(unsigned kind){
    switch(kind){
        case P4_CORE_EVENT_BUS:return 4;
        case P4_CORE_EVENT_DI1:return 3;
        case P4_CORE_EVENT_BOOT:return 2;
        case P4_CORE_EVENT_DI2:return 1;
        default:return 0;
    }
}
static inline P4UiDiagnostic p4_ui_diagnostic(const P4UiFacts *f,bool mismatch){
    const P4RuntimeSnapshot *r=f->runtime;const P4MasterSnapshot *m=&r->master;const P4ControlSnapshot *c=&r->control;
    P4UiDiagnostic d={.message=p4_message(P4_MSG_NONE),.severity="ready",.source="none",.state="ready"};
    if(f->fault){
        d.message=r->runtime_error.id?r->runtime_error:m->fault_reason.id?m->fault_reason:c->error.id?c->error:p4_message(f->drive_fault||r->drive_recovery_required?P4_MSG_CONTROL_DRIVE:P4_MSG_RUNTIME_FAULT);
        d.source=r->runtime_error.id?"runtime":m->fault_reason.id?"ethercat":"control";d.severity="critical";d.state="fault";
    }else if(mismatch){d.message=p4_message(P4_MSG_UI_VERSION);d.source="ui";d.severity="warning";d.state="warning";}
    if(d.message.id)return d;
    /* An open bus episode keeps priority until acknowledged. The shutdown
     * circuit precedes boot acknowledgement, while normal power-off follows it. */
    if(r->core_state==P4_CORE_STOP){
        unsigned best=0;
        for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++){
            const P4CoreEvent *event=&r->core_events[i];
            if(!event->pending||!(p4_ui_event_bit(event->kind)&r->core_status_bits&P4_CORE_MOTION_INHIBIT_MASK))continue;
            const unsigned rank=p4_ui_event_priority(event->kind);
            if(rank>best){best=rank;d.event=event;}
        }
        if(d.event){
            d.message=d.event->cause.id?d.event->cause:p4_message(P4_MSG_UI_CORE_STOP);
            d.source="core";d.severity="warning";d.state="warning";return d;
        }
    }
    if(r->runtime_error.id){d.message=r->runtime_error;d.source="runtime";d.severity="warning";d.state="warning";
    }else if(f->busy){d.message=p4_message(r->shadow_active?P4_MSG_SHADOW_ACTIVE:r->benchmark_active?P4_MSG_BENCHMARK_ACTIVE:P4_MSG_UI_BUSY);d.source=r->shadow_active?"shadow":r->benchmark_active?"benchmark":"runtime";d.severity="info";d.state="busy";}
    if(d.message.id)return d;
    if(!f->bus_live){d.message=p4_message(r->mode==P4_IDLE?P4_MSG_NONE:P4_MSG_PROCESS_DATA_MISSING);d.source="ethercat";d.severity=r->mode==P4_IDLE?"info":"error";d.state=r->mode==P4_IDLE?"stopped":"fault";
    }else if(!f->config_known){d.message=p4_message(f->motion_supported?P4_MSG_CONTROL_NOT_CONFIGURED:P4_MSG_MOTION_CONFIG_MISSING);d.source="config";d.severity="warning";d.state="warning";
    }else if(!f->confirmed){d.message=r->workspace_message.id?r->workspace_message:p4_message(P4_MSG_LIMITS_UNCONFIRMED);d.source="config";d.severity="warning";d.state="warning";
    }else if(r->core_state!=P4_CORE_RUN){d.message=p4_message(P4_MSG_UI_CORE_STOP);d.source="core";d.severity="warning";d.state="warning";
    }else if(f->warning){d.message=p4_message(P4_MSG_DRIVE_WARNING);d.source="ethercat";d.severity="warning";d.state="warning";}
    return d;
}
#endif
