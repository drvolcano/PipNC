#include "p4_ui_state.h"
#include "p4_assets.h"
#include "p4_message_json.h"
#include "p4_diagnostic_json.h"
#include "p4_ui_policy.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define UI_SAFE_INTEGER UINT64_C(9007199254740991)
#define UI_FRESH_US UINT64_C(250000)

_Static_assert(P4_HMI_REASONS+2*P4_UI_PERMISSION_COUNT==P4_HMI_FLAGS,"HMI permission layout changed");

static const char *const axes[3]={"X","Y","Z"};
static const char *const slot_names[6]={"A","B","C","D","E","F"};
typedef struct { bool ok; } Json;
static const char *text(const char *value){return value?value:"";}
static bool same(const char *a,const char *b){return !strcmp(text(a),b);}
static void put(Json *j,cJSON *parent,const char *key,cJSON *value){
    if(!j->ok||!value){cJSON_Delete(value);j->ok=false;return;}
    /* All keys have static lifetime; dynamic string values remain owned copies. */
    bool ok=key?cJSON_AddItemToObjectCS(parent,key,value):cJSON_AddItemToArray(parent,value);
    if(!ok){cJSON_Delete(value);j->ok=false;}
}
static cJSON *object(Json *j,cJSON *parent,const char *key){
    if(!j->ok)return NULL;
    cJSON *value=cJSON_CreateObject();put(j,parent,key,value);return j->ok?value:NULL;
}
static cJSON *array(Json *j,cJSON *parent,const char *key){
    if(!j->ok)return NULL;
    cJSON *value=cJSON_CreateArray();put(j,parent,key,value);return j->ok?value:NULL;
}
static void string(Json *j,cJSON *o,const char *k,const char *v){if(j->ok)put(j,o,k,cJSON_CreateString(text(v)));}
static void message(Json *j,cJSON *o,const char *k,P4Message value){if(j->ok)put(j,o,k,p4_message_json(value));}
static void diagnostic(Json *j,cJSON *o,const char *k,PipNcDiagnostic value){if(j->ok)put(j,o,k,p4_diagnostic_json(value));}
static void boolean(Json *j,cJSON *o,const char *k,bool v){if(j->ok)put(j,o,k,cJSON_CreateBool(v));}
static void null(Json *j,cJSON *o,const char *k){if(j->ok)put(j,o,k,cJSON_CreateNull());}
static void number(Json *j,cJSON *o,const char *k,double v){if(j->ok)put(j,o,k,isfinite(v)?cJSON_CreateNumber(v):cJSON_CreateNull());}
static void integer(Json *j,cJSON *o,const char *k,uint64_t v){if(v>UI_SAFE_INTEGER)null(j,o,k);else number(j,o,k,(double)v);}
static void point(Json *j,cJSON *parent,const char *key,const double value[3],bool known){
    cJSON *p=object(j,parent,key);for(unsigned a=0;a<3;a++)if(known)number(j,p,axes[a],value[a]);else null(j,p,axes[a]);
}
static void xyz_array(Json *j,cJSON *parent,const char *key,const double value[3],bool known){
    if(!known){null(j,parent,key);return;}
    cJSON *p=array(j,parent,key);for(unsigned a=0;a<3;a++)number(j,p,NULL,value[a]);
}
static void bounds(Json *j,cJSON *parent,const char *key,const double min[3],const double max[3],bool known){
    cJSON *p=object(j,parent,key);
    for(unsigned a=0;a<3;a++){cJSON *pair=array(j,p,axes[a]);if(known){number(j,pair,NULL,min[a]);number(j,pair,NULL,max[a]);}else{null(j,pair,NULL);null(j,pair,NULL);}}
}
static void bound_array(Json *j,cJSON *parent,const char *key,const double min[3],const double max[3],bool known){
    if(!known){null(j,parent,key);return;}
    cJSON *o=array(j,parent,key);for(unsigned a=0;a<3;a++){cJSON *pair=array(j,o,NULL);number(j,pair,NULL,min[a]);number(j,pair,NULL,max[a]);}
}
static uint16_t word(const uint8_t *p){return (uint16_t)p[0]|(uint16_t)((uint16_t)p[1]<<8);}
static double relative_mm(int64_t position,int64_t offset,uint32_t counts){
    if(!counts||(offset>0&&position<INT64_MIN+offset)||(offset<0&&position>INT64_MAX+offset))return NAN;
    return (double)(position-offset)/counts;
}
static bool recent(uint64_t sample,uint64_t now){return sample&&sample<=now&&now-sample<=UI_FRESH_US;}
static bool process_live(const P4RuntimeSnapshot *r,uint64_t now){return p4_ui_bus_live(r,now,UI_FRESH_US);}
static bool session_ready(const P4RuntimeSnapshot *r,const P4UiSession *s){
    return s&&s->authenticated&&!s->observer&&s->ready&&!s->ui_version_mismatch&&s->epoch&&s->epoch==r->controller_epoch;
}
static bool session_owned(const P4RuntimeSnapshot *r,const P4UiSession *s){
    return session_ready(r,s)&&p4_ui_commands_owned(s);
}
static bool events_pending(const P4RuntimeSnapshot *r){for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++)if(r->core_events[i].pending)return true;return false;}
static bool control_available(const P4RuntimeSnapshot *r,const P4UiSession *s){
    if(session_owned(r,s)&&s->input_locked)return true; /* Unlock, not acquire. */
    /* A stopped/faulted controller can still be owned for maintenance. This
     * offers no motion permission and never substitutes for native admission. */
    return session_ready(r,s)&&r->maintenance_available;
}
static bool stationary(const P4RuntimeSnapshot *r){return p4_ui_stationary(r);}
static P4Phase recovery_phase(int phase){
    static const P4Phase phases[]={P4_PHASE_IDLE,P4_PHASE_PREPARE,P4_PHASE_PULSE,P4_PHASE_SETTLE,P4_PHASE_COMPLETE,P4_PHASE_FAILED,P4_PHASE_ABORTED};
    return phase>=0&&(unsigned)phase<sizeof(phases)/sizeof(*phases)?phases[phase]:P4_PHASE_UNKNOWN;
}
static bool motion_source_known(const P4ControlSnapshot *c){
    /* This snapshot currently carries trajectory source_line only. Event
     * source lines and operator-vs-event paused distinctions are not exposed. */
    return c->program_phase==P4_PHASE_RUNNING||c->program_phase==P4_PHASE_BOUNDARY||c->program_phase==P4_PHASE_COMPLETE;
}
static const char *operation(const P4RuntimeSnapshot *r,const P4UiSession *s){
    if(r->control.recovery_active||r->master.recovery_active||r->mode==P4_RECOVERING)return "recover";
    if(r->control.mode==P4_CONTROL_HOME&&!r->control.finished)return "home";
    if(r->program_preparing||r->program_ready||r->control.program_active||r->control.program_attached)return "program";
    if(p4_ui_touch_busy(s)||
       (r->control.mode==P4_CONTROL_JOG&&r->control.jog_touch))return "touch";
    if(r->control.mode==P4_CONTROL_ABSOLUTE&&!r->control.finished)return "move";
    if((r->control.mode==P4_CONTROL_VELOCITY&&!r->control.finished)||
       r->control.mode==P4_CONTROL_JOG||p4_ui_jog_busy(s))return "jog";
    return NULL;
}

typedef struct {
    const char *axis;
    bool active,input_active,stationary,coasting,wheel;
    double velocity,target,remaining,filter_ms;
} TouchPad;
static TouchPad touch_pad(const P4RuntimeSnapshot *r,const P4UiManual *contact,
                          unsigned pad_mask,bool pose,uint64_t now){
    const P4ControlSnapshot *c=&r->control;
    unsigned mask=contact?p4_ui_touch_mask(contact):
        c->mode==P4_CONTROL_JOG&&c->jog_touch?c->jog_mask&pad_mask:0;
    TouchPad result={.active=contact||mask,.input_active=contact&&!contact->released,
        .stationary=pose,.velocity=pose?0.:NAN};
    for(unsigned a=0;a<3;a++)if((pad_mask&(1U<<a))&&
        (word(r->master.outputs+7+8*a)||c->planned_velocity[a]!=0.||c->output_velocity[a]!=0.))
        result.stationary=false;
    if(mask==3){
        result.axis="XY";
        if(pose)result.velocity=hypot(c->output_velocity[0],c->output_velocity[1]);
        if(contact)result.target=hypot(contact->desired_xy[0],contact->desired_xy[1]);
    }else for(unsigned a=0;a<3;a++)if(mask==(1U<<a)){
        result.axis=axes[a];
        if(pose)result.velocity=c->output_velocity[a];
        if(contact)result.target=contact->desired_velocity;
    }
    if(contact&&contact->handwheel){
        result.wheel=pose&&contact->native_id==c->command_id&&c->mode==P4_CONTROL_VELOCITY;
        if(result.wheel){
            result.coasting=c->wheel_coasting;
            result.target=c->wheel_feedforward_mm_s;
            result.remaining=c->wheel_coast_remaining_s;
            result.filter_ms=contact->wheel_filter_ms;
        }
    }else if(contact&&contact->coasting&&now<contact->coast_until_us){
        result.coasting=true;
        result.remaining=(double)(contact->coast_until_us-now)/1e6;
    }
    return result;
}
static void touch_values(Json *j,cJSON *out,const TouchPad *pad,const P4ControlSnapshot *c){
    boolean(j,out,"active",pad->active);
    boolean(j,out,"input_active",pad->input_active);
    if(pad->axis)string(j,out,"axis",pad->axis);
    else null(j,out,"axis");
    boolean(j,out,"stationary",pad->stationary);
    boolean(j,out,"coasting",pad->coasting);
    if(pad->coasting||pad->wheel)number(j,out,"coast_remaining_seconds",pad->remaining);
    number(j,out,"velocity_mm_s",pad->velocity);
    number(j,out,"target_velocity_mm_s",pad->target);
    if(pad->wheel){
        number(j,out,"target",c->wheel_target_mm);
        number(j,out,"filter_ms",pad->filter_ms);
    }
}

static void program(Json *j,cJSON *out,const P4RuntimeSnapshot *r,
                    const P4MachineSettings *m,bool supported,bool position_known,bool own,bool motion_locked,bool details){
    const P4ControlSnapshot *c=&r->control;
    cJSON *p=object(j,out,"program");char run[40];
    bool matched=r->program_id&&c->program_id==r->program_id&&c->epoch==r->controller_epoch;
    const bool loading=r->program_preparing&&!(matched&&c->program_active);
    if(loading)matched=false; /* Never adopt the preceding completed document. */
    bool terminal_hold=position_known&&
        c->reference_mask==7&&!c->fault&&(r->master.outputs[0]&~P4_MASTER_ALIVE_MASK)==0&&stationary(r);
    for(unsigned a=0;terminal_hold&&a<3;a++)terminal_hold=word(r->master.outputs+1+8*a+4)==5;
    /* A detached terminal result has already passed CPU1's actual-HOLD handoff;
     * subsequent MAN activity must not turn that completed job back to running. */
    bool complete=matched&&c->program_finished&&!c->program_active&&(!c->program_attached||terminal_hold);
    P4Phase phase=loading?P4_PHASE_PREPARING:matched?c->program_phase:r->program_ready?P4_PHASE_READY:P4_PHASE_IDLE;
    bool failed=(matched&&c->program_error.id)||r->program_message.id||r->program_error.id;
    bool waiting=matched&&c->program_phase==P4_PHASE_M0;
    const char *status=loading?"running":r->program_ready&&!matched?"running":
        failed?"aborted":complete?"completed":matched&&c->program_active?
        (c->program_paused||waiting?"paused":c->program_phase==P4_PHASE_HOLDING?"pausing":"running"):
        matched&&c->program_finished?"running":matched&&c->program_attached?"running":"idle";
    boolean(j,p,"supported",supported);message(j,p,"reason",p4_message(supported?P4_MSG_NONE:P4_MSG_MOTION_CONFIG_MISSING));
    if(r->program_id&&!loading){snprintf(run,sizeof(run),"p4-%"PRIu64,r->program_id);string(j,p,"run_id",run);}else null(j,p,"run_id");
    string(j,p,"status",status);integer(j,p,"revision",c->request_sequence);
    message(j,p,"message",r->program_message.id?r->program_message:matched&&c->program_error.id?c->program_error:r->program_override_message);
    diagnostic(j,p,"validation_error",r->program_error);
    message(j,p,"override_error",r->program_override_message);diagnostic(j,p,"override_validation_error",r->program_override_error);
    if(r->program_id&&!loading){integer(j,p,"native_id",r->program_id);string(j,p,"document_key",r->program_key);string(j,p,"source_key",r->program_key);}else{null(j,p,"native_id");null(j,p,"document_key");null(j,p,"source_key");}
    string(j,p,"name",loading?"":r->program_name);number(j,p,"native_phase",phase);null(j,p,"plan_hash");
    /* Control exposes a motion index, not the compiler instruction index. Do
     * not mis-highlight source that contains non-motion instructions. */
    if(details)null(j,p,"instruction_index");
    if(matched&&motion_source_known(c))integer(j,p,"source_line",c->program_source_line);else null(j,p,"source_line");
    if(details){
    if(matched){integer(j,p,"native_motion_index",c->program_source_index);integer(j,p,"native_motion_source_line",c->program_source_line);}
    else{null(j,p,"native_motion_index");null(j,p,"native_motion_source_line");}
    double origin[3],position[3];for(unsigned a=0;a<3;a++){
        origin[a]=m->axis[a].counts_per_mm?(double)r->program_offset_count[a]/m->axis[a].counts_per_mm:NAN;
        position[a]=relative_mm(r->control.position_count[a],r->program_offset_count[a],m->axis[a].counts_per_mm);
    }
    if(loading||!r->program_id)null(j,p,"origin");else point(j,p,"origin",origin,supported);
    xyz_array(j,p,"position",position,r->program_id&&!loading&&position_known);
    null(j,p,"target");if(complete)number(j,p,"motion_fraction",1.);else null(j,p,"motion_fraction");
    }
    double percent=matched&&c->override_percent>0.?c->override_percent:100.;
    number(j,p,"override_percent",percent);number(j,p,"override_requested_percent",matched&&c->override_requested_percent>0.?c->override_requested_percent:percent);
    number(j,p,"override_min",1);number(j,p,"override_max",100);
    integer(j,p,"override_revision",matched?c->override_revision:0);integer(j,p,"override_applied_revision",matched?c->override_applied_revision:0);
    boolean(j,p,"override_preparing",matched&&c->override_preparing);boolean(j,p,"can_override",own&&!motion_locked&&supported&&((matched&&c->can_override)||(!c->program_attached&&!r->program_preparing&&!r->program_ready)));
    if(details){if(matched)number(j,p,"elapsed_plan_seconds",c->program_elapsed_seconds);else number(j,p,"elapsed_plan_seconds",0);
    null(j,p,"elapsed_active_seconds");} /* No active-time clock in this snapshot. */
    const double total=matched?c->program_total_seconds:r->program_estimated_seconds;
    bool total_known=!loading&&r->program_id&&isfinite(total)&&total>=0.;
    double progress=NAN;
    if(complete)progress=100.;
    else if(matched&&!failed&&c->program_active&&c->program_total_known&&isfinite(c->program_progress_fraction))
        progress=fmin(99.,fmax(0.,floor(c->program_progress_fraction*100.)));
    number(j,p,"progress_percent",progress);
    if(details){boolean(j,p,"rolling",matched&&c->program_streaming);
    boolean(j,p,"total_plan_known",total_known);
    if(matched&&c->program_streaming)number(j,p,"buffered_seconds",c->program_buffered_seconds);else null(j,p,"buffered_seconds");
    if(total_known)number(j,p,"total_plan_seconds",total);else null(j,p,"total_plan_seconds");}
    if(total_known)number(j,p,"remaining_seconds",fmax(0.,total-(matched?c->program_elapsed_seconds:0.)));else null(j,p,"remaining_seconds");
    if(waiting)string(j,p,"wait_reason","m0");else if(matched&&c->program_phase==P4_PHASE_DWELL)string(j,p,"wait_reason","dwell");else if(matched&&c->program_paused)string(j,p,"wait_reason","operator");else null(j,p,"wait_reason");
    if(waiting){integer(j,p,"wait_event_index",c->event_index);integer(j,p,"wait_nonce",c->event_nonce);}else{null(j,p,"wait_event_index");null(j,p,"wait_nonce");}
    if(details)null(j,p,"dwell_remaining_seconds");
    number(j,p,"remaining_manual_tool_changes",0);
    boolean(j,p,"can_pause",own&&matched&&c->program_active&&!c->program_paused&&!waiting);
    boolean(j,p,"can_resume",own&&!motion_locked&&r->core_state==P4_CORE_RUN&&matched&&c->program_active&&c->program_paused&&!r->program_preparing&&
        (!waiting||(c->event_nonce>0&&c->event_nonce<=UI_SAFE_INTEGER)));
    if(details){if(loading){null(j,p,"total_blocks");null(j,p,"motion_blocks");null(j,p,"event_blocks");}
    else{integer(j,p,"total_blocks",(uint64_t)r->program_motion_count+r->program_event_count);integer(j,p,"motion_blocks",r->program_motion_count);integer(j,p,"event_blocks",r->program_event_count);}
    if(loading)null(j,p,"loaded_blocks");else integer(j,p,"loaded_blocks",r->program_id?(uint64_t)r->program_motion_count+r->program_event_count:0);
    }
    boolean(j,p,"spindle",(r->master.outputs[0]&(1U<<P4_MASTER_AUX_SHIFT))!=0);boolean(j,p,"coolant",(r->master.outputs[0]&(2U<<P4_MASTER_AUX_SHIFT))!=0);
}

cJSON *p4_ui_state_program(const P4RuntimeSnapshot *r,const P4MachineSettings *m,
                           const P4UiSession *session,uint64_t now){
    if(!r||!m)return NULL;
    const bool motion=p4_machine_settings_valid(m)&&m->motion_config_valid;
    const bool pose=motion&&r->control_configured&&r->control.configured&&
        r->control.epoch==r->controller_epoch&&recent(r->control.sample_us,now)&&process_live(r,now);
    cJSON *wrapper=cJSON_CreateObject();if(!wrapper)return NULL;Json j={true};
    program(&j,wrapper,r,m,motion&&r->control_configured,pose,session_owned(r,session),session&&session->input_locked,true);
    cJSON *result=j.ok?cJSON_DetachItemFromObjectCaseSensitive(wrapper,"program"):NULL;
    cJSON_Delete(wrapper);return result;
}

static void signed_count(Json *j,cJSON *o,const char *key,int64_t v,bool known){
    if(!known||v<-(int64_t)UI_SAFE_INTEGER||v>(int64_t)UI_SAFE_INTEGER)null(j,o,key);else number(j,o,key,(double)v);
}
static void receive_details(Json *j,cJSON *bus,const P4MasterReceiveTiming *trace){
    cJSON *receive=object(j,bus,"receive_timing");boolean(j,receive,"valid",trace->valid);integer(j,receive,"stage_mask",trace->stage_mask);
    if(trace->valid)integer(j,receive,"cycle",trace->cycle);else null(j,receive,"cycle");
    const struct {uint32_t bit;const char *last_key,*max_key;uint32_t last,maximum;} phases[]={
        {P4_MASTER_TRACE_LRW_SEND,"lrw_send_us","lrw_send_max_us",trace->lrw_send_us,trace->lrw_send_max_us},
        {P4_MASTER_TRACE_LRW_WAIT,"lrw_wait_us","lrw_wait_max_us",trace->lrw_wait_us,trace->lrw_wait_max_us},
        {P4_MASTER_TRACE_AL_SEND,"al_send_us","al_send_max_us",trace->al_send_us,trace->al_send_max_us},
        {P4_MASTER_TRACE_AL_WAIT,"al_wait_us","al_wait_max_us",trace->al_wait_us,trace->al_wait_max_us}
    };
    for(unsigned i=0;i<4;i++){
        const bool measured=trace->valid&&(trace->stage_mask&phases[i].bit)!=0;
        number(j,receive,phases[i].last_key,measured?(double)phases[i].last:NAN);
        /* A positive historical maximum proves an earlier measurement even
         * if this last cycle failed before that phase. An unmarked zero does
         * not prove a measured phase; no lifetime-validity mask is available. */
        number(j,receive,phases[i].max_key,trace->valid&&(measured||phases[i].maximum>0)?(double)phases[i].maximum:NAN);
    }
    number(j,receive,"pre_fault_us",trace->valid&&(trace->stage_mask&P4_MASTER_TRACE_PRE_FAULT)?(double)trace->pre_fault_us:NAN);
    number(j,receive,"al_wkc",trace->valid&&(trace->stage_mask&P4_MASTER_TRACE_AL_RESULT)?(double)trace->al_wkc:NAN);
}
static void cat_details(Json *j,cJSON *bus,const P4RuntimeSnapshot *r,const P4MachineSettings *m,bool machine,bool connected,bool warning){
    const P4MasterSnapshot *b=&r->master;
    number(j,bus,"state",b->state);
    receive_details(j,bus,&b->receive_timing);
    boolean(j,bus,"operational",connected);boolean(j,bus,"link_up",b->link_up);
    number(j,bus,"responding",b->discovered_slaves);number(j,bus,"working_counter",b->last_wkc);number(j,bus,"expected_working_counter",P4_MASTER_EXPECTED_WKC);boolean(j,bus,"wc_complete",b->last_wkc==P4_MASTER_EXPECTED_WKC&&b->inputs_valid);
    integer(j,bus,"cycles",b->cycles);
    integer(j,bus,"wc_incomplete_cycles",b->wc_incomplete_cycles);integer(j,bus,"receive_timeout_cycles",b->receive_timeout_cycles);integer(j,bus,"ethernet_rx_drops",r->ethernet_rx_drops);
    number(j,bus,"reference_inputs",b->reference_inputs);string(j,bus,"reference_input_source","el7041-input1");
    if(connected&&b->di_valid)number(j,bus,"di",b->digital_inputs);else null(j,bus,"di");boolean(j,bus,"di_valid",connected&&b->di_valid);
    boolean(j,bus,"bus_trip",b->fault!=P4_MASTER_FAULT_NONE);message(j,bus,"error",b->fault_reason);message(j,bus,"warning",p4_message(warning?P4_MSG_DRIVE_WARNING:P4_MSG_NONE));
    integer(j,bus,"sdo_writes_ok",b->sdo_writes_ok);integer(j,bus,"sdo_readbacks_ok",b->sdo_readbacks_ok);
    cJSON *slaves=array(j,bus,"slaves");
    for(unsigned p=0;p<P4_MASTER_SLAVES;p++){
        cJSON *slave=object(j,slaves,NULL);integer(j,slave,"position",p);number(j,slave,"vendor_id",b->slaves[p].vendor_id);number(j,slave,"product_code",b->slaves[p].product_code);number(j,slave,"revision",b->slaves[p].revision);
        number(j,slave,"al_state",b->slaves[p].al_state);number(j,slave,"al_status",b->slaves[p].al_status);if(p<3)continue;
        const unsigned a=p-3;const P4MasterDrive *drive=&b->drives[a];const uint8_t *pdo=b->outputs+1+8*a;
        number(j,slave,"encoder_status",drive->encoder_status);number(j,slave,"counter",drive->counter_raw);number(j,slave,"latch",drive->latch_raw);number(j,slave,"status",drive->status_word);
        number(j,slave,"encoder_control",word(pdo));number(j,slave,"set_counter",word(pdo+2));number(j,slave,"control",word(pdo+4));number(j,slave,"velocity",(int16_t)word(pdo+6));
        const bool startup=machine&&b->sdo_writes_ok>=30&&b->sdo_readbacks_ok>=30&&b->mapped;
        number(j,slave,"steps_per_rev",startup?m->full_steps_per_rev:NAN);number(j,slave,"run_current_ma",startup?m->run_current_ma:NAN);number(j,slave,"hold_current_ma",startup?m->hold_current_ma:NAN);number(j,slave,"nominal_supply_mV",startup?m->supply_voltage_mv:NAN);
        number(j,slave,"speed_range",startup?1.:NAN);if(startup)string(j,slave,"feedback","internal-counter");else null(j,slave,"feedback");
    }
}
static void connection_age(Json *j,cJSON *out,const char *key,uint64_t now,uint64_t stamp){
    if(!stamp||stamp>now)null(j,out,key);else number(j,out,key,(double)(now-stamp)/1000.);
}
static void connection_details(Json *j,cJSON *core,const P4UiConnections *connections,uint64_t now){
    if(!connections){null(j,core,"connections");return;}
    if(connections->count>P4_UI_CONNECTION_LIMIT){j->ok=false;return;}
    cJSON *items=array(j,core,"connections");
    for(unsigned n=0;n<connections->count;n++){
        const P4UiConnection *c=&connections->entries[n];
        if(!memchr(c->ip,0,sizeof(c->ip))||!memchr(c->user_agent,0,sizeof(c->user_agent))||!memchr(c->view,0,sizeof(c->view))){j->ok=false;return;}
        cJSON *item=object(j,items,NULL);number(j,item,"id",c->id);number(j,item,"generation",c->generation);
        if(*c->ip)string(j,item,"ip",c->ip);else null(j,item,"ip");
        string(j,item,"user_agent",c->user_agent);string(j,item,"role",c->observer?"observer":"operator");
        boolean(j,item,"owns_control",c->owns_control);boolean(j,item,"ready",c->ready);boolean(j,item,"ui_version_mismatch",c->ui_version_mismatch);
        if(c->requested_ui_version)number(j,item,"requested_ui_version",c->requested_ui_version);else null(j,item,"requested_ui_version");
        string(j,item,"view",c->view);connection_age(j,item,"last_heartbeat_age_ms",now,c->heartbeat_us);
        if(c->pending_sequence){integer(j,item,"pending_state_seq",c->pending_sequence);connection_age(j,item,"pending_state_age_ms",now,c->pending_since_us);}
        else{null(j,item,"pending_state_seq");null(j,item,"pending_state_age_ms");}
        if(c->ack_sequence){integer(j,item,"last_ack_seq",c->ack_sequence);connection_age(j,item,"last_ack_age_ms",now,c->ack_us);}
        else{null(j,item,"last_ack_seq");null(j,item,"last_ack_age_ms");}
    }
}
static void core_details(Json *j,cJSON *out,const P4RuntimeSnapshot *r,const P4MachineSettings *m,bool configured,bool pose,bool own,const double absolute[3],uint64_t now,const P4UiConnections *connections){
    const P4ControlSnapshot *c=&r->control;cJSON *core=object(j,out,"core");
    connection_details(j,core,connections,now);
    const P4UiFacts facts=p4_ui_facts(r,now,UI_FRESH_US,configured);
    const bool acknowledge=p4_ui_permission(&facts,(P4UiAccess){.ready=own,.owned=own},P4_UI_EVENT_ACK).allowed;
    cJSON *events=array(j,core,"events");
    for(unsigned i=0;i<P4_CORE_EVENT_SLOTS;i++){
        const P4CoreEvent *event=&r->core_events[i];cJSON *item=object(j,events,NULL);
        if(event->id)integer(j,item,"id",event->id);else null(j,item,"id");
        string(j,item,"kind",event->kind==P4_CORE_EVENT_BOOT?"boot":event->kind==P4_CORE_EVENT_BUS?"bus":
            event->kind==P4_CORE_EVENT_DI1?"shutdown":event->kind==P4_CORE_EVENT_DI2?"contactor":"unknown");
        number(j,item,"code",event->kind==P4_CORE_EVENT_BOOT?P4_CORE_STATUS_BOOT:event->kind==P4_CORE_EVENT_BUS?P4_CORE_STATUS_BUS:
            event->kind==P4_CORE_EVENT_DI1?P4_CORE_STATUS_DI1:event->kind==P4_CORE_EVENT_DI2?P4_CORE_STATUS_DI2:0);
        boolean(j,item,"pending",event->pending);boolean(j,item,"requires_ack",event->requires_ack);boolean(j,item,"recovering",event->recovering);
        message(j,item,"cause",event->cause);if(event->raised_us)integer(j,item,"raised_us",event->raised_us);else null(j,item,"raised_us");
        const bool resolved=(event->kind==P4_CORE_EVENT_BOOT||event->kind==P4_CORE_EVENT_BUS)&&acknowledge&&!event->recovering;
        boolean(j,item,"can_ack",own&&resolved&&event->pending&&event->requires_ack&&event->id&&event->id<=UI_SAFE_INTEGER);
    }
    boolean(j,core,"fresh",true);boolean(j,core,"process_data_valid",pose);boolean(j,core,"configured",configured);number(j,core,"runtime_mode",r->mode);number(j,core,"mode",c->mode);integer(j,core,"command_id",c->command_id);integer(j,core,"sample_us",c->sample_us);
    boolean(j,core,"fault",c->fault);boolean(j,core,"drive_recovery_required",r->drive_recovery_required);message(j,core,"error",c->error);message(j,core,"runtime_error",r->runtime_error);
    integer(j,core,"reference_mask",c->reference_mask);integer(j,core,"enable_mask",c->enable_mask);integer(j,core,"limits_revision",c->limits_revision);
    boolean(j,core,"shadow_passed",r->shadow_passed);boolean(j,core,"control_configured",r->control_configured&&c->configured);
    boolean(j,core,"homing_active",c->mode==P4_CONTROL_HOME&&!c->finished);number(j,core,"homing_phase",c->homing_phase);message(j,core,"homing_error",c->homing_error);
    bool master_recovery=r->master.recovery_active||r->mode==P4_RECOVERING;
    boolean(j,core,"recovery_active",c->recovery_active||master_recovery);number(j,core,"recovery_phase",master_recovery?r->master.recovery_phase:recovery_phase(c->recovery_phase));message(j,core,"recovery_error",master_recovery?r->master.recovery_error:c->recovery_error);
    cJSON *items=object(j,core,"axes");
    for(unsigned a=0;a<3;a++){
        cJSON *axis=object(j,items,axes[a]);const P4AxisSettings *cfg=&m->axis[a];
        signed_count(j,axis,"count",c->raw_count[a],pose);signed_count(j,axis,"origin_count",c->origin_count[a],pose);signed_count(j,axis,"position_count",c->position_count[a],pose);signed_count(j,axis,"target_count",c->target_count[a],pose);
        number(j,axis,"position_mm",pose?absolute[a]:NAN);boolean(j,axis,"referenced",pose&&(c->reference_mask&(1U<<a))!=0);
        number(j,axis,"target_mm",pose?(double)c->target_count[a]/cfg->counts_per_mm:NAN);number(j,axis,"planned_velocity_mm_s",pose?c->planned_velocity[a]:NAN);number(j,axis,"control_velocity_mm_s",pose?c->output_velocity[a]:NAN);number(j,axis,"following_error_mm",pose?c->following_error_mm[a]:NAN);
        number(j,axis,"counts_per_mm",configured?cfg->counts_per_mm:NAN);number(j,axis,"mm_per_rev",configured?cfg->mm_per_rev:NAN);number(j,axis,"max_speed_mm_s",configured?cfg->max_speed:NAN);
        number(j,axis,"kv",configured?cfg->kv:NAN);number(j,axis,"max_following_error_mm",configured?cfg->max_error:NAN);number(j,axis,"position_tolerance_mm",configured?cfg->tolerance:NAN);
        number(j,axis,"path_kv_per_s",configured?cfg->path_kv:NAN);number(j,axis,"path_tracking_deadband_mm",configured?cfg->path_deadband:NAN);number(j,axis,"path_settle_tolerance_mm",configured?cfg->path_tolerance:NAN);
        number(j,axis,"configured_acceleration_mm_s2",configured?cfg->acceleration:NAN);number(j,axis,"configured_deceleration_mm_s2",configured?cfg->deceleration:NAN);number(j,axis,"acceleration_cap_mm_s2",configured?cfg->acceleration_cap:NAN);number(j,axis,"deceleration_cap_mm_s2",configured?cfg->deceleration_cap:NAN);
    }
    cJSON *t=object(j,core,"timing");boolean(j,t,"historical",!pose);boolean(j,t,"sampled",r->master.cycles>0||r->shadow_cycles>0||r->timing.total_max_us>0);number(j,t,"period_us",1000);number(j,t,"core",1);number(j,t,"task_priority",20);
    number(j,t,"max_late_us",fmax(r->master.max_late_us,r->max_alarm_lateness_us));integer(j,t,"overruns",r->master.deadline_misses);number(j,t,"skipped_alarms",r->skipped_alarms);
    number(j,t,"bus_last_us",r->timing.bus_last_us);number(j,t,"bus_max_us",r->timing.bus_max_us);number(j,t,"control_last_us",r->timing.control_last_us);number(j,t,"control_max_us",r->timing.control_max_us);
    number(j,t,"publication_last_us",r->timing.publication_last_us);number(j,t,"publication_max_us",r->timing.publication_max_us);number(j,t,"total_last_us",r->timing.total_last_us);number(j,t,"total_max_us",r->timing.total_max_us);
    bool matched=r->program_id&&c->program_id==r->program_id&&c->epoch==r->controller_epoch&&(!r->program_preparing||c->program_active);
    if(!matched){null(j,core,"program");return;}
    cJSON *p=object(j,core,"program");integer(j,p,"id",c->program_id);number(j,p,"phase",c->program_phase);number(j,p,"motion_index",c->program_source_index);number(j,p,"piece_index",c->program_piece_index);
    if(motion_source_known(c))number(j,p,"source_line",c->program_source_line);else null(j,p,"source_line");
    number(j,p,"progress_mm",c->program_progress_mm);number(j,p,"piece_progress_mm",c->program_piece_progress_mm);
    integer(j,p,"window_generation",c->program_window_generation);integer(j,p,"published_generation",c->program_published_generation);integer(j,p,"acknowledged_generation",c->program_acknowledged_generation);
    number(j,p,"buffered_seconds",c->program_buffered_seconds);boolean(j,p,"total_known",c->program_total_known);
}

cJSON *p4_ui_hmi_state(const P4RuntimeSnapshot *r,const P4MachineSettings *m,
                   const P4UiSession *session,uint64_t sequence,uint64_t now,const char *ticket,
                   const P4UiConnections *connections,P4HmiStatus *status){
    if(!r||!m||sequence>UI_SAFE_INTEGER)return NULL;
    cJSON *out=cJSON_CreateObject();if(!out)return NULL;Json j={true};
    bool subscription=session&&session->ready&&!session->ui_version_mismatch&&session->epoch==r->controller_epoch&&
        session->view>=P4_UI_VIEW_NONE&&session->view<=P4_UI_VIEW_CORE&&session->view_id<=UI_SAFE_INTEGER;
    P4UiView view=subscription?session->view:P4_UI_VIEW_NONE;
    uint64_t view_id=subscription?session->view_id:0;

    const P4MasterSnapshot *b=&r->master;const P4ControlSnapshot *c=&r->control;
    const bool machine=p4_machine_settings_valid(m),motion=machine&&m->motion_config_valid;
    const bool fresh=b->opened&&recent(b->sample_time_us,now);
    P4UiFacts facts=p4_ui_facts(r,now,UI_FRESH_US,motion);
    const bool connected=facts.bus_live,pose=connected&&facts.control_live;
    const bool owned=session_owned(r,session);
    const char *op=operation(r,owned?session:NULL);
    const P4UiManual *xy_contact=owned?p4_ui_touch_contact(session,P4_UI_TOUCH_XY):NULL;
    const P4UiManual *z_contact=owned?p4_ui_touch_contact(session,P4_UI_TOUCH_Z):NULL;
    const P4UiAccess access={.ready=session&&session->ready&&!session->ui_version_mismatch&&session->epoch==r->controller_epoch,
        .operator_session=session&&session->authenticated&&!session->observer,.owned=owned,.locked=owned&&session->input_locked,
        .manual=owned&&p4_ui_manual_busy(session),.jog=owned&&p4_ui_jog_busy(session),
        .touch=owned&&((xy_contact&&!xy_contact->handwheel)||(z_contact&&!z_contact->handwheel)||
            (c->mode==P4_CONTROL_JOG&&c->jog_touch))};
    facts.busy|=access.manual;
    const bool busy=facts.busy;
    const bool fault=facts.fault,warning=facts.warning,config_known=facts.config_known,confirmed=facts.confirmed,motion_ready=facts.motion_ready;
    const bool ui_mismatch=session&&session->ui_version_mismatch;
    const P4UiDiagnostic primary=p4_ui_diagnostic(&facts,ui_mismatch);
    const P4Message detail=primary.message;
    double absolute[3],offset[3],relative[3],home[3],min[3],max[3],stored_min[3],stored_max[3],applied_min[3],applied_max[3],speed[3];
    for(unsigned a=0;a<3;a++){
        const double counts=m->axis[a].counts_per_mm;
        absolute[a]=counts?(double)c->position_count[a]/counts:NAN;
        offset[a]=counts?(double)m->workspace.offset_count[a]/counts:NAN;relative[a]=relative_mm(c->position_count[a],m->workspace.offset_count[a],m->axis[a].counts_per_mm);
        home[a]=counts?(double)m->axis[a].home_count/counts:NAN;
        min[a]=counts?(double)m->axis[a].min_count/counts:NAN;max[a]=counts?(double)m->axis[a].max_count/counts:NAN;
        stored_min[a]=m->workspace.limits_enabled&&counts?(double)m->workspace.min_count[a]/counts:min[a];
        stored_max[a]=m->workspace.limits_enabled&&counts?(double)m->workspace.max_count[a]/counts:max[a];
        applied_min[a]=counts?(double)c->work_limits.min_count[a]/counts:NAN;applied_max[a]=counts?(double)c->work_limits.max_count[a]/counts:NAN;
        speed[a]=m->axis[a].max_speed;
    }
    char epoch[32];snprintf(epoch,sizeof(epoch),"p4-%016"PRIx64,r->controller_epoch);
    string(&j,out,"type","state");integer(&j,out,"seq",sequence);string(&j,out,"build","native-C ESP32-P4");string(&j,out,"mode","live");
    const bool spindle=(b->outputs[0]&(1U<<P4_MASTER_AUX_SHIFT))!=0;
    const bool coolant=(b->outputs[0]&(2U<<P4_MASTER_AUX_SHIFT))!=0;
    const bool available=control_available(r,session);
    const uint8_t direction_block_mask=pose&&confirmed?p4_ui_direction_block_mask(m,r):0;
    if(status){
        status->bytes[P4_HMI_PROGRESS]=UINT8_MAX;
        for(unsigned a=0;a<3;a++){
            p4_hmi_put(status->bytes+P4_HMI_POSITION+8*a,pose?(uint64_t)c->position_count[a]:0,8);
            p4_hmi_put(status->bytes+P4_HMI_WORK_OFFSET+8*a,motion?(uint64_t)m->workspace.offset_count[a]:0,8);
            p4_hmi_put(status->bytes+P4_HMI_COUNTS_PER_MM+4*a,m->axis[a].counts_per_mm,4);
        }
        status->bytes[P4_HMI_FLAGS]=(uint8_t)(connected|(pose<<1)|(motion<<2)|(busy<<3)|(spindle<<4)|(coolant<<5)|(owned<<6)|(available<<7));
        status->bytes[P4_HMI_REFERENCED]=pose?c->reference_mask:0;
        status->bytes[P4_HMI_DIRECTION_BLOCKS]=direction_block_mask;
        status->bytes[P4_HMI_JOG_MASK]=pose?c->jog_mask:0;
    }else{
        number(&j,out,"direction_block_mask",direction_block_mask);
        number(&j,out,"jog_mask",pose?c->jog_mask:0);
        boolean(&j,out,"hardware_connected",connected);point(&j,out,"absolute",absolute,pose);point(&j,out,"relative",relative,pose);point(&j,out,"work_offset",offset,motion);
        cJSON *refs=object(&j,out,"referenced");for(unsigned a=0;a<3;a++)boolean(&j,refs,axes[a],pose&&(c->reference_mask&(1U<<a))!=0);
        boolean(&j,out,"busy",busy);boolean(&j,out,"spindle",spindle);boolean(&j,out,"coolant",coolant);
        boolean(&j,out,"can_control",owned);boolean(&j,out,"control_available",available);
    }
    if(op)string(&j,out,"operation",op);else null(&j,out,"operation");
    const char *active_axis=c->axis>=0&&c->axis<3?axes[c->axis]:NULL;
    if(op&&same(op,"home")){
        cJSON *h=object(&j,out,"homing_phase");
        if(active_axis)string(&j,h,"axis",active_axis);else null(&j,h,"axis");
        number(&j,h,"phase",c->homing_phase);
    }else null(&j,out,"homing_phase");
    double norm=0.;for(unsigned a=0;a<3;a++)norm=hypot(norm,c->output_velocity[a]);number(&j,out,"speed",pose?norm:NAN);message(&j,out,"message",detail);
    cJSON *controller=object(&j,out,"controller"),*diagnostics=object(&j,controller,"diagnostics");
    string(&j,controller,"id","ethercat");string(&j,controller,"label","EtherCAT");string(&j,controller,"runtime","esp32-p4");string(&j,controller,"epoch",epoch);
    number(&j,controller,"runtime_mode",r->mode);
    cJSON *permissions=status?NULL:object(&j,controller,"permissions");
    uint32_t allowed=0;
    for(unsigned i=0;i<P4_UI_PERMISSION_COUNT;i++){
        const P4UiPermission permission=p4_ui_permission(&facts,access,(P4UiOperation)i);
        if(status){
            allowed|=(uint32_t)permission.allowed<<i;
            p4_hmi_put(status->bytes+P4_HMI_REASONS+2*i,permission.reason.id,2);
        }else{
            cJSON *entry=object(&j,permissions,p4_ui_permission_name((P4UiOperation)i));
            boolean(&j,entry,"allowed",permission.allowed);message(&j,entry,"reason",permission.reason);
        }
    }
    if(status)p4_hmi_put(status->bytes+P4_HMI_PERMISSIONS,allowed,4);
    cJSON *primary_json=object(&j,diagnostics,"primary");
    message(&j,primary_json,"message",primary.message);string(&j,primary_json,"severity",primary.severity);string(&j,primary_json,"source",primary.source);
    P4Phase status_step=P4_PHASE_UNKNOWN;
    if(same(primary.state,"fault"))status_step=P4_PHASE_FAULT;
    else if(same(primary.state,"ready"))status_step=P4_PHASE_IDLE;
    else if(same(primary.state,"busy"))status_step=c->status_step?c->status_step:r->program_preparing||r->program_ready?P4_PHASE_PREPARING:P4_PHASE_UNKNOWN;
    if(status)status->bytes[P4_HMI_STEP]=(uint8_t)status_step;else number(&j,primary_json,"step",status_step);
    if(status_step&&status_step!=P4_PHASE_FAULT&&same(primary.state,"busy")&&active_axis)string(&j,primary_json,"axis",active_axis);
    string(&j,controller,"view",p4_ui_view_name(view));integer(&j,controller,"view_id",view_id);
    if(r->firmware_version[0])string(&j,out,"firmware_version",r->firmware_version);
    number(&j,controller,"ui_version",P4_UI_VERSION);boolean(&j,controller,"ui_version_mismatch",ui_mismatch);
    string(&j,controller,"gui_revision",p4_assets_source_sha256());
    boolean(&j,controller,"motion_ready",motion_ready);
    boolean(&j,controller,"motion_locked",owned&&session->input_locked);
    boolean(&j,controller,"events_pending",events_pending(r));
    string(&j,controller,"core_state",r->core_state==P4_CORE_RUN?"RUN":"STOP");
    number(&j,controller,"core_status_bits",r->core_status_bits);number(&j,controller,"core_ack_required_bits",r->core_ack_required_bits);
    const P4CoreEvent *event=primary.event;
    if(event&&(event->kind==P4_CORE_EVENT_BOOT||event->kind==P4_CORE_EVENT_BUS)&&event->requires_ack&&
       !event->recovering&&event->id&&event->id<=UI_SAFE_INTEGER&&p4_ui_permission(&facts,access,P4_UI_EVENT_ACK).allowed)
        integer(&j,controller,"core_ack_id",event->id);
    else null(&j,controller,"core_ack_id");
    number(&j,controller,"heartbeat_ms",50);number(&j,controller,"fresh_ms",250);number(&j,controller,"request_timeout_ms",150000);
    static const char *const command_requests[]={"program_pause","program_resume","program_abort","program_override"};
    cJSON *requests=array(&j,controller,"command_requests");
    for(unsigned i=0;i<sizeof(command_requests)/sizeof(*command_requests);i++)string(&j,requests,NULL,command_requests[i]);
    if(ticket&&*ticket){
        string(&j,controller,"request_url","/api/ui-request");string(&j,controller,"request_token",ticket);
        static const char *const actions[]={"clear_offsets","clear_offset","slot_zero_all","slot_store","slot_zero","slot_limit","slot_z_guard"};
        cJSON *bulk=array(&j,controller,"bulk_commands");for(unsigned i=0;i<sizeof(actions)/sizeof(*actions);i++)string(&j,bulk,NULL,actions[i]);
    }
    boolean(&j,controller,"simulated",false);boolean(&j,controller,"program_execution",motion&&r->control_configured);message(&j,controller,"program_reason",p4_message(motion?P4_MSG_NONE:P4_MSG_MOTION_CONFIG_MISSING));
    boolean(&j,controller,"touch_distance",motion&&r->control_configured);string(&j,controller,"diagnostic_tab","CAT");string(&j,controller,"diagnostic_icon","ethernet");
    boolean(&j,diagnostics,"connected",connected);string(&j,diagnostics,"state",primary.state);
    message(&j,diagnostics,"detail",detail);diagnostic(&j,diagnostics,"validation_error",r->workspace_error);boolean(&j,diagnostics,"manual_active",op&&strcmp(op,"program")!=0);
    cJSON *missing=array(&j,diagnostics,"reference_missing");for(unsigned a=0;a<3;a++)if(!pose||!(c->reference_mask&(1U<<a)))string(&j,missing,NULL,axes[a]);
    cJSON *cap=object(&j,out,"capabilities"),*supported_axes=array(&j,cap,"axes");for(unsigned a=0;a<3;a++)if(motion&&r->control_configured)string(&j,supported_axes,NULL,axes[a]);
    boolean(&j,cap,"home",motion&&r->control_configured);boolean(&j,cap,"park",false);boolean(&j,cap,"probe",false);boolean(&j,cap,"probe_check",false);
    boolean(&j,cap,"outputs",motion&&r->control_configured);boolean(&j,cap,"recover",fault);boolean(&j,cap,"recover_available",r->boot_verified&&!busy);
    boolean(&j,cap,"manual_unreferenced",false);boolean(&j,cap,"slot_limits",motion&&r->control_configured);boolean(&j,cap,"slot_z_guard",motion&&r->control_configured);
    boolean(&j,cap,"distance",motion&&r->control_configured);boolean(&j,cap,"touch_distance",motion&&r->control_configured);boolean(&j,cap,"program_execution",motion&&r->control_configured);
    boolean(&j,cap,"path_move",false);boolean(&j,cap,"tool_change",false);boolean(&j,cap,"m6",false);boolean(&j,cap,"spindle_speed",false);
    cJSON *slots=view==P4_UI_VIEW_POS?object(&j,out,"position_slots"):NULL,*zeros=object(&j,out,"slot_zeros"),*slot_limits=object(&j,out,"slot_limits");
    for(unsigned p=0;p<6;p++)if(slots&&machine&&m->position[p].present)point(&j,slots,slot_names[p],m->position[p].requested_mm,true);
    for(unsigned a=0;a<3;a++){
        unsigned selected=m->workspace.selected[a];if(motion&&selected&&selected<=6){char name[2]={(char)('A'+selected-1),0};string(&j,zeros,axes[a],name);}
        cJSON *entry=object(&j,slot_limits,axes[a]);const unsigned ids[2]={m->workspace.min_slot[a],m->workspace.max_slot[a]};
        for(unsigned side=0;side<2;side++)if(motion&&ids[side]&&ids[side]<=6){cJSON *bound=object(&j,entry,side?"max":"min");char name[2]={(char)('A'+ids[side]-1),0};string(&j,bound,"slot",name);number(&j,bound,"position",m->position[ids[side]-1].requested_mm[a]);}
    }
    if(view==P4_UI_VIEW_POS)boolean(&j,out,"slot_guard_z",machine&&m->workspace.z_guard);
    boolean(&j,out,"slot_z_blocked",pose&&p4_ui_z_guard_blocked(m,r));bounds(&j,out,"native_limits",min,max,motion);if(view==P4_UI_VIEW_POS)bounds(&j,out,"machine_limits",min,max,motion);bounds(&j,out,"limits",stored_min,stored_max,motion);
    point(&j,out,"home_position",home,motion);string(&j,out,"coordinate_frame","operator-xyz-v1");cJSON *map=object(&j,out,"axis_map");for(unsigned a=0;a<3;a++)string(&j,map,axes[a],axes[a]);
    point(&j,out,"axis_max_speed",speed,motion);number(&j,out,"max_speed",motion?fmax(speed[0],fmax(speed[1],speed[2])):NAN);
    cJSON *scaling=object(&j,out,"scaling");double pulse[3],rev[3],counts[3];for(unsigned a=0;a<3;a++){pulse[a]=m->full_steps_per_rev*64.;rev[a]=m->axis[a].mm_per_rev;counts[a]=m->axis[a].counts_per_mm;}
    point(&j,scaling,"pulses_per_revolution",pulse,motion);point(&j,scaling,"mm_per_revolution",rev,motion);point(&j,scaling,"steps_per_mm",counts,motion);
    boolean(&j,out,"limits_pending",motion&&!confirmed);boolean(&j,out,"motion_limits_ready",confirmed);integer(&j,out,"limits_revision",r->stored_limits_revision);
    if(view==P4_UI_VIEW_POS){cJSON *pos=object(&j,out,"pos_limits");bound_array(&j,pos,"stored",stored_min,stored_max,motion);boolean(&j,pos,"z_guard",machine&&m->workspace.z_guard);
    integer(&j,pos,"revision",r->stored_limits_revision);integer(&j,pos,"ack_revision",c->limits_revision);boolean(&j,pos,"confirmed",confirmed);boolean(&j,pos,"pending",motion&&!confirmed);
    message(&j,pos,"message",r->workspace_message);diagnostic(&j,pos,"error",r->workspace_error);integer(&j,pos,"attempt_revision",r->stored_limits_revision);bound_array(&j,pos,"applied",applied_min,applied_max,config_known&&c->limits_revision!=0);boolean(&j,pos,"applied_z_guard",config_known&&c->work_limits.z_guard);
    }
    cJSON *touch=object(&j,out,"touch"),*pads=object(&j,touch,"pads");
    TouchPad xy=touch_pad(r,xy_contact,3,pose,now),z=touch_pad(r,z_contact,4,pose,now);
    if(xy.active)touch_values(&j,object(&j,pads,"xy"),&xy,c);
    if(z.active)touch_values(&j,object(&j,pads,"z"),&z,c);
    TouchPad combined=xy.active?xy:z;
    combined.stationary=pose&&stationary(r);
    if(xy.active&&z.active){
        combined.axis=xy.axis==axes[0]?"XZ":xy.axis==axes[1]?"YZ":"XYZ";
        combined.input_active=xy.input_active||z.input_active;
        combined.coasting=xy.coasting||z.coasting;
        combined.remaining=fmax(xy.remaining,z.remaining);
        combined.velocity=hypot(xy.velocity,z.velocity);
        combined.target=hypot(xy.target,z.target);
    }
    touch_values(&j,touch,&combined,c);
    string(&j,touch,"drive_mode","velocity");boolean(&j,touch,"inertia_enabled",true);
    program(&j,out,r,m,motion&&r->control_configured,pose,owned,session&&session->input_locked,view==P4_UI_VIEW_CODE||view==P4_UI_VIEW_CORE);
    cJSON *bus=object(&j,out,"ethercat");boolean(&j,bus,"fresh",fresh);boolean(&j,bus,"process_data_valid",connected);number(&j,bus,"do",b->outputs[0]);
    if(view==P4_UI_VIEW_CAT)cat_details(&j,bus,r,m,machine,connected,warning);
    if(view==P4_UI_VIEW_CORE)core_details(&j,out,r,m,config_known,pose,owned,absolute,now,connections);
    if(view==P4_UI_VIEW_TOOLS)object(&j,out,"tools"); /* Content stays on existing tools_read RPC. */
    if(view==P4_UI_VIEW_PAR){
        const P4UiParPublished *sent=&session->published_par;bool pending=r->mode==P4_CONFIGURING||!r->control_configured;
        if(sent->view_id!=view_id||sent->epoch!=r->controller_epoch||sent->limits_revision!=r->stored_limits_revision||
           sent->machine_valid!=r->machine_config_valid||sent->pending!=pending){
            char token[64];snprintf(token,sizeof(token),"p4-%016"PRIx64":%"PRIu64":%u:%u",r->controller_epoch,r->stored_limits_revision,r->machine_config_valid,pending);
            cJSON *par=object(&j,out,"par");string(&j,par,"change_token",token);
        }
    }
    cJSON *monitor=object(&j,out,"monitor"),*signals=array(&j,monitor,"signals");boolean(&j,monitor,"simulated",false);string(&j,monitor,"io_hex","—");string(&j,monitor,"status_hex","—");
    for(unsigned a=0;a<3;a++){cJSON *signal=object(&j,signals,NULL);char id[32];snprintf(id,sizeof(id),"ethercat-ref-%s",axes[a]);string(&j,signal,"id",id);if(connected)boolean(&j,signal,"value",(b->reference_inputs&(1U<<a))!=0);else null(&j,signal,"value");}
    cJSON *system=object(&j,out,"system");object(&j,system,"storage");
    if(!j.ok){cJSON_Delete(out);return NULL;}return out;
}
cJSON *p4_ui_state_with_connections(const P4RuntimeSnapshot *r,const P4MachineSettings *m,
                   const P4UiSession *session,uint64_t sequence,uint64_t now,const char *ticket,const P4UiConnections *connections){
    return p4_ui_hmi_state(r,m,session,sequence,now,ticket,connections,NULL);
}
cJSON *p4_ui_state(const P4RuntimeSnapshot *r,const P4MachineSettings *m,
                   const P4UiSession *session,uint64_t sequence,uint64_t now,const char *ticket){
    return p4_ui_state_with_connections(r,m,session,sequence,now,ticket,NULL);
}
