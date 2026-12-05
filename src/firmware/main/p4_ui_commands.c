#include "p4_ui_commands.h"
#include "p4_assets.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

#define SAFE_INTEGER UINT64_C(9007199254740991)
#define INPUT_WINDOW_US UINT64_C(100000)
#define GRANT_US UINT64_C(150000)
static bool fail(PipNcDiagnostic *error,PipNcDiagnosticId id){return pipnc_diagnostic_fail(error,id);}
static bool fail_axis(PipNcDiagnostic *error,PipNcDiagnosticId id,int axis){
    if(error&&!error->id){*error=pipnc_diagnostic(id);if(axis>=0)pipnc_diagnostic_axis(error,(unsigned)axis);}return false;
}
static bool fail_range(PipNcDiagnostic *error,PipNcDiagnosticId id,int axis,const char *field,const cJSON *value,double minimum,double maximum){
    if(error&&!error->id){*error=pipnc_diagnostic(id);if(axis>=0)pipnc_diagnostic_axis(error,(unsigned)axis);pipnc_diagnostic_token(error,field);
        error->payload=PIPNC_PAYLOAD_RANGE;error->fields|=PIPNC_DIAG_HAS_MINIMUM|PIPNC_DIAG_HAS_MAXIMUM;
        error->data.range.minimum=minimum;error->data.range.maximum=maximum;
        if(cJSON_IsNumber(value)){error->fields|=PIPNC_DIAG_HAS_ACTUAL;error->data.range.actual=value->valuedouble;}}
    return false;
}
static const cJSON *get(const cJSON *j,const char *name){return cJSON_GetObjectItemCaseSensitive(j,name);}
static const char *text(const cJSON *j,const char *name){const cJSON *v=get(j,name);return cJSON_IsString(v)&&v->valuestring?v->valuestring:NULL;}
static bool same(const char *a,const char *b){return a&&b&&!strcmp(a,b);}
static bool fields(const cJSON *j,const char *allowed){
    if(!cJSON_IsObject(j))return false;
    for(const cJSON *v=j->child;v;v=v->next){
        if(!v->string)return false;
        size_t n=strlen(v->string);bool found=false;
        for(const char *p=allowed;*p;){const char *end=strchr(p,',');size_t count=end?(size_t)(end-p):strlen(p);if(count==n&&!memcmp(p,v->string,n)){found=true;break;}if(!end)break;p=end+1;}
        if(!found)return false;
        for(const cJSON *other=v->next;other;other=other->next)if(same(v->string,other->string))return false;
    }return true;
}
static bool number(const cJSON *j,const char *name,double lo,double hi,double *out){const cJSON *v=get(j,name);if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<lo||v->valuedouble>hi)return false;*out=v->valuedouble;return true;}
static bool integer(const cJSON *j,const char *name,uint64_t max,uint64_t *out){double n;if(!number(j,name,0.,(double)max,&n)||floor(n)!=n)return false;*out=(uint64_t)n;return true;}
static bool boolean(const cJSON *j,const char *name,bool *out){const cJSON *v=get(j,name);if(!cJSON_IsBool(v))return false;*out=cJSON_IsTrue(v);return true;}
static bool token_valid(const char *token){if(!token||!*token||strlen(token)>96)return false;for(const unsigned char *p=(const unsigned char*)token;*p;p++)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='-'||*p=='_'))return false;return true;}
static int axis(const cJSON *j){const char *v=text(j,"axis");return v&&strlen(v)==1&&strchr("XYZ",*v)?(int)(strchr("XYZ",*v)-"XYZ"):-1;}
static int slot(const cJSON *j){const char *v=text(j,"slot");return v&&strlen(v)==1&&*v>='A'&&*v<='F'?*v-'A':-1;}
static bool quiet(const P4RuntimeSnapshot *r){for(unsigned a=0;a<3;a++)if(r->control.output_velocity[a]!=0.||r->control.planned_velocity[a]!=0.||r->control.output.velocity[a]!=0)return false;return true;}
static bool held(const P4RuntimeSnapshot *r){if(!quiet(r)||r->control.reference_mask!=7||r->control.enable_mask!=7||r->control.mode!=P4_CONTROL_HOLD)return false;for(unsigned a=0;a<3;a++)if(r->control.output.control[a]!=5)return false;return true;}
static bool fresh(const P4RuntimeSnapshot *r,uint64_t now){return r->controller_epoch==r->control.epoch&&r->control.sample_us&&now>=r->control.sample_us&&now-r->control.sample_us<=10000U;}
static void remember(P4UiSession *s,const char *token){if(token&&*token){snprintf(s->ended_tokens[s->next_ended++%32],97,"%s",token);}}
static bool used(const P4UiSession *s,const char *token){if(same(token,s->manual.token))return true;for(unsigned i=0;i<32;i++)if(same(token,s->ended_tokens[i]))return true;return false;}
static void clear_manual(P4UiSession *s){remember(s,s->manual.token);memset(&s->manual,0,sizeof(s->manual));s->manual.axis=-1;}
void p4_ui_commands_state_sent(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t view_id){
    if(!s||!r||!s->ready||s->ui_version_mismatch||s->view!=P4_UI_VIEW_PAR||!view_id||s->view_id!=view_id||s->epoch!=r->controller_epoch)return;
    s->published_par=(P4UiParPublished){view_id,r->controller_epoch,r->stored_limits_revision,r->machine_config_valid,r->mode==P4_CONFIGURING||!r->control_configured};
}
void p4_ui_commands_epoch(uint64_t epoch,char out[33]){snprintf(out,33,"p4-%016"PRIx64,epoch);}
void p4_ui_commands_init(P4UiSession *s,bool authenticated,bool observer,uint64_t epoch){if(!s)return;memset(s,0,sizeof(*s));s->authenticated=authenticated;s->observer=observer;s->epoch=epoch;s->manual.axis=-1;}
bool p4_ui_commands_owned(const P4UiSession *s){return s&&s->authenticated&&!s->observer&&s->ready&&!s->ui_version_mismatch&&s->owner_token[0]&&p4_runtime_owned(s->owner_token);}
void p4_ui_commands_close(P4UiSession *s){if(!s)return;if(s->owner_token[0])p4_runtime_release(s->owner_token);memset(s->owner_token,0,sizeof(s->owner_token));s->input_locked=false;clear_manual(s);s->ready=false;s->view=P4_UI_VIEW_NONE;s->view_id=0;memset(&s->published_par,0,sizeof(s->published_par));memset(s->grants,0,sizeof(s->grants));}
void p4_ui_commands_grant(P4UiSession *s,const uint8_t random[16],uint64_t now,char out[33]){
    if(out)out[0]=0;
    if(!s||!random||!out||!now)return;
    P4UiGrant *grant=&s->grants[s->next_grant++%32];grant->born_us=now;
    for(unsigned i=0;i<16;i++)snprintf(grant->token+2*i,3,"%02x",random[i]);
    memcpy(out,grant->token,33);
}
static uint64_t grant_until(const P4UiSession *s,const cJSON *j,uint64_t now){const char *v=text(j,"ticket");if(!v)return 0;for(unsigned i=0;i<32;i++)if(same(v,s->grants[i].token)&&s->grants[i].born_us&&now>=s->grants[i].born_us&&now-s->grants[i].born_us<GRANT_US)return s->grants[i].born_us+GRANT_US;return 0;}
static bool next_sequence(P4UiSession *s,uint64_t *seq,PipNcDiagnostic *error){
    if(s->broker_sequence>=SAFE_INTEGER){
        if(error&&!error->id){*error=pipnc_diagnostic(PIPNC_DIAG_UI_SEQUENCE_EXHAUSTED);error->payload=PIPNC_PAYLOAD_INTEGER;error->fields=PIPNC_DIAG_HAS_LIMIT;error->data.integer.limit=SAFE_INTEGER;
            if(s->broker_sequence<=INT64_MAX){error->fields|=PIPNC_DIAG_HAS_ACTUAL;error->data.integer.actual=(int64_t)s->broker_sequence;}}
        return false;
    }
    *seq=++s->broker_sequence;return true;
}
static bool send(P4UiSession *s,const P4ControlRequest *r,bool release,PipNcDiagnostic *error){uint64_t seq;if(!next_sequence(s,&seq,error))return false;return p4_runtime_control(s->owner_token,seq,r,false,release,error);}
static bool release_manual(P4UiSession *s,PipNcDiagnostic *error){
    if(s->manual.kind==P4_UI_MANUAL_NONE||(s->manual.released&&!s->manual.coasting))return true;
    s->manual.released=true;s->manual.coasting=false;
    s->manual.desired_velocity=0.;s->manual.input_until_us=0;remember(s,s->manual.token);
    if(!s->manual.started){clear_manual(s);return true;}
    return send(s,NULL,true,error);
}
static bool command_ready(const P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now,PipNcDiagnostic *error){
    if(!p4_ui_commands_owned(s)||r->mode!=P4_RUNNING||!fresh(r,now)||!r->control_configured||r->control.fault||r->program_preparing||r->program_ready||r->control.program_active||r->workspace_pending||r->stored_limits_revision!=r->control.limits_revision||!r->control.limits_revision)
        return fail(error,PIPNC_DIAG_UI_COMMAND_PREREQUISITES);
    return true;
}
static bool motion_ready(const P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now,bool home,PipNcDiagnostic *error){
    if(!command_ready(s,r,now,error))return false;
    if(home){if(!quiet(r)||(r->master.outputs[0]&~P4_MASTER_ALIVE_MASK)||r->control.output.aux_mask)return fail(error,PIPNC_DIAG_UI_HOME_QUIET_REQUIRED);}
    else if(r->control.reference_mask!=7||r->control.enable_mask!=7)return fail(error,PIPNC_DIAG_UI_REFERENCE_REQUIRED);
    return true;
}
static bool matching_epoch(const cJSON *j,uint64_t epoch){char expected[33];p4_ui_commands_epoch(epoch,expected);return same(text(j,"controller_epoch"),expected);}
void p4_ui_commands_tick(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now){
    if(!s||!r)return;
    if(s->epoch!=r->controller_epoch){p4_ui_commands_close(s);s->epoch=r->controller_epoch;s->client_sequence=s->broker_sequence=0;return;}
    if(s->owner_token[0]&&!p4_runtime_owned(s->owner_token)){memset(s->owner_token,0,sizeof(s->owner_token));s->input_locked=false;clear_manual(s);return;}
    if(s->manual.kind==P4_UI_MANUAL_NONE)return;
    if(r->control.fault||r->control.reference_mask!=7||r->mode!=P4_RUNNING){clear_manual(s);return;}
    if(s->manual.kind==P4_UI_MANUAL_TOUCH&&!s->manual.handwheel&&s->manual.started&&!s->manual.released&&!s->manual.stopping&&
       s->manual.input_until_us&&s->manual.input_until_us<=now){
        /* Brake the current move. Only contact loss or an explicit release ends the finger's token. */
        s->manual.stopping=true;
        s->manual.desired_velocity=0.;
        s->manual.sent_velocity=0.;
        s->manual.input_until_us=0;
        PipNcDiagnostic error={0};(void)send(s,NULL,true,&error);
    }
    if(s->manual.started&&!s->manual.native_id&&r->control.command_id>s->manual.after_command_id&&
       (r->control.mode==P4_CONTROL_VELOCITY||r->control.mode==P4_CONTROL_HOLD))s->manual.native_id=r->control.command_id;
    if(s->manual.started&&s->manual.native_id&&r->control.command_id==s->manual.native_id&&held(r)){
        if(s->manual.released||s->manual.handwheel||s->manual.kind==P4_UI_MANUAL_JOG)clear_manual(s);
        else{s->manual.started=false;s->manual.native_id=0;s->manual.stopping=false;s->manual.sent_velocity=0.;s->manual.desired_velocity=0.;}
    }
}
bool p4_ui_commands_bulk(const cJSON *message){const char *action=text(message,"action");return action&&(!strncmp(action,"slot_",5)||same(action,"clear_offset")||same(action,"clear_offsets")||same(action,"zero"));}
static bool exact_position(const cJSON *j,const P4PositionSettings *p){if(!fields(j,"X,Y,Z")||cJSON_GetArraySize(j)!=3)return false;for(unsigned a=0;a<3;a++){double v;char key[2]={(char)('X'+a),0};if(!number(j,key,-1e12,1e12,&v)||v!=p->requested_mm[a])return false;}return true;}
static bool workspace(P4UiSession *s,const cJSON *j,const char *action,const P4RuntimeSnapshot *r,uint64_t now,P4StorageCommit *commit,PipNcDiagnostic *error){
    if(!motion_ready(s,r,now,false,error)||!held(r)||(r->master.outputs[0]&~P4_MASTER_ALIVE_MASK)||r->control.output.aux_mask||s->manual.kind!=P4_UI_MANUAL_NONE)return fail(error,PIPNC_DIAG_UI_WORKSPACE_HOLD_REQUIRED);
    P4MachineSettings before,m;if(!p4_runtime_machine(&before)||!before.motion_config_valid)return fail(error,PIPNC_DIAG_UI_CONFIG_MISSING);m=before;m.workspace.present=true;m.workspace.present_keys=(UINT32_C(1)<<11)-1;
    int a=axis(j),p=slot(j);bool enabled=false;
    if(same(action,"clear_offsets")){
        if(!fields(j,"type,id,action,controller_epoch"))goto invalid;
        for(unsigned i=0;i<3;i++)m.workspace.selected[i]=0;
    }else if(same(action,"clear_offset")){
        if(!fields(j,"type,id,action,controller_epoch,axis")||a<0)goto invalid;
        m.workspace.selected[a]=0;
    }else if(same(action,"slot_zero_all")){
        if(!fields(j,"type,id,action,controller_epoch,slot,shown_position")||p<0||!m.position[p].present||!exact_position(get(j,"shown_position"),&m.position[p]))goto changed;
        for(unsigned i=0;i<3;i++)m.workspace.selected[i]=(uint8_t)(p+1);
    }else if(same(action,"slot_store")){
        if(!fields(j,"type,id,action,controller_epoch,slot,overwrite,shown_position")||p<0)goto invalid;
        bool overwrite=false;if(get(j,"overwrite")&&!boolean(j,"overwrite",&overwrite))goto invalid;
        if(m.position[p].present?(!overwrite||!exact_position(get(j,"shown_position"),&m.position[p])):overwrite)goto changed;
        for(unsigned i=0;i<3;i++)if(m.workspace.selected[i]==p+1||m.workspace.min_slot[i]==p+1||m.workspace.max_slot[i]==p+1)return fail(error,PIPNC_DIAG_UI_WORKSPACE_SLOT_BOUND);
        m.position[p].present=true;m.position[p].present_keys=7;for(unsigned i=0;i<3;i++)m.position[p].requested_mm[i]=(double)r->control.position_count[i]/m.axis[i].counts_per_mm;
    }else if(same(action,"slot_zero")||same(action,"slot_limit")){
        if(!fields(j,same(action,"slot_zero")?"type,id,action,controller_epoch,axis,slot,enabled,shown_target":"type,id,action,controller_epoch,axis,slot,enabled,shown_target,side")||a<0||p<0||!m.position[p].present||!boolean(j,"enabled",&enabled))goto invalid;
        double target;if(enabled&&(!number(j,"shown_target",-1e12,1e12,&target)||target!=m.position[p].requested_mm[a]))goto changed;
        if(same(action,"slot_zero")){if(enabled)m.workspace.selected[a]=(uint8_t)(p+1);else if(m.workspace.selected[a]==p+1)m.workspace.selected[a]=0;}
        else{
            const char *side=text(j,"side");if(!same(side,"min")&&!same(side,"max"))goto invalid;
            if(a==2&&same(side,"max"))return fail(error,PIPNC_DIAG_UI_Z_MAX_UNSUPPORTED);
            uint8_t *selected=same(side,"min")?m.workspace.min_slot:m.workspace.max_slot;
            if(enabled)selected[a]=(uint8_t)(p+1);else if(selected[a]==p+1)selected[a]=0;
            m.workspace.limits_enabled=false;for(unsigned i=0;i<3;i++)if(m.workspace.min_slot[i]||m.workspace.max_slot[i])m.workspace.limits_enabled=true;
        }
    }else if(same(action,"slot_z_guard")){
        if(!fields(j,"type,id,action,controller_epoch,enabled")||!boolean(j,"enabled",&enabled))goto invalid;
        m.workspace.z_guard=enabled;
    }else return fail(error,PIPNC_DIAG_UI_WORKSPACE_ACTION_UNSUPPORTED);
    if(!p4_machine_settings_rederive(&m,error))return false;
    return p4_runtime_save_workspace_checked_result(s->owner_token,&m,&before,commit,error);
changed:return fail(error,PIPNC_DIAG_UI_WORKSPACE_SLOT_CHANGED);
invalid:return fail(error,PIPNC_DIAG_UI_WORKSPACE_SCHEMA);
}
static bool direction_allowed(const P4MachineSettings *m,const P4RuntimeSnapshot *r,int axis,int direction){
    int64_t current=r->control.position_count[axis];
    int64_t next=current+direction;
    if(!work_limits_target_allowed((double)m->axis[axis].min_count,(double)m->axis[axis].max_count,(double)current,(double)next))return false;
    if(m->workspace.limits_enabled){
        if(!work_limits_target_allowed((double)m->workspace.min_count[axis],(double)m->workspace.max_count[axis],(double)current,(double)next))return false;
        if(axis==2&&direction<0&&m->workspace.z_guard)for(unsigned a=0;a<2;a++)
            if(r->control.position_count[a]<m->workspace.min_count[a]||r->control.position_count[a]>m->workspace.max_count[a])return false;
    }
    return true;
}
static bool wheel_send(P4UiSession *s,const P4RuntimeSnapshot *r,unsigned action,uint64_t grip,
                       double displacement,double velocity,uint64_t raw_until,uint64_t until,PipNcDiagnostic *error){
    P4UiManual *m=&s->manual;
    P4MachineSettings machine;
    if(!p4_runtime_machine(&machine)||!machine.motion_config_valid)return fail(error,PIPNC_DIAG_UI_CONFIG_MISSING);
    const P4AxisSettings *a=&machine.axis[m->axis];
    P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_VELOCITY,.axis=m->axis,.id=m->native_id,
        .velocity_mm_s=velocity,.acceleration=a->acceleration,.deceleration=a->deceleration,.aux_mask=r->control.output.aux_mask,
        .wheel_action=action,.wheel_grip=grip,.wheel_displacement_mm=displacement,.wheel_input_until_us=raw_until,
        .wheel_p=m->wheel_p,.wheel_v=m->wheel_v,.wheel_d=m->wheel_d,.wheel_filter_ms=m->wheel_filter_ms};
    uint64_t broker,native_id;
    if(!next_sequence(s,&broker,error)||!p4_runtime_touch_control(s->owner_token,broker,&request,until,&native_id,error))return false;
    m->started=true;m->native_id=native_id;
    m->wheel_grip=grip;m->wheel_displacement_mm=displacement;
    m->desired_velocity=velocity;m->input_until_us=raw_until;
    m->released=m->coasting=action==P4_WHEEL_COAST;
    return true;
}
static uint64_t touch_deadline(uint64_t now,uint64_t grant,double age){
    const uint64_t until=now+INPUT_WINDOW_US-(uint64_t)ceil(age*1000.);
    return grant<until?grant:until;
}
static bool touch_delta(P4UiSession *s,const cJSON *j,const P4RuntimeSnapshot *r,uint64_t now,PipNcDiagnostic *error){
    P4UiManual *m=&s->manual;const char *token=text(j,"token");uint64_t seq;double age,v,legacy_value;
    if(!fields(j,"type,id,action,controller_epoch,token,sequence,age_ms,ticket,velocity_mm_s,displacement_mm,delta_mm,dt_ms")||
       (!m->handwheel&&get(j,"displacement_mm")))return fail(error,PIPNC_DIAG_UI_TOUCH_SCHEMA);
    if(m->kind!=P4_UI_MANUAL_TOUCH||m->released||!same(token,m->token))return fail(error,PIPNC_DIAG_UI_TOUCH_CONTACT_INVALID);
    if(!integer(j,"sequence",SAFE_INTEGER,&seq)||!seq||seq<=m->sequence||(!m->sequence&&seq!=1))
        return fail(error,PIPNC_DIAG_UI_TOUCH_INPUT_STALE);
    /* Even a discarded sample counts toward the sequence of this contact. */
    m->sequence=seq;
    const uint64_t grant=grant_until(s,j,now);
    const bool legacy_metrics=!m->handwheel||get(j,"delta_mm")||get(j,"dt_ms");
    if(!grant||!number(j,"age_ms",0,80,&age)||!number(j,"velocity_mm_s",-1e9,1e9,&v)||
       (legacy_metrics&&(!number(j,"delta_mm",-1e9,1e9,&legacy_value)||!number(j,"dt_ms",1,100,&legacy_value))))
        return fail(error,PIPNC_DIAG_UI_TOUCH_INPUT_STALE);
    if(m->stopping)return true; /* Wait for tick to observe HOLD for this motion ID. */
    const uint64_t until=touch_deadline(now,grant,age);
    if(m->handwheel){
        double displacement;
        if(!number(j,"displacement_mm",-1e9,1e9,&displacement))return fail(error,PIPNC_DIAG_UI_TOUCH_SCHEMA);
        if(!m->started&&!held(r))return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
        return wheel_send(s,r,P4_WHEEL_TRACK,m->wheel_grip,displacement,v,until,until,error);
    }
    P4MachineSettings machine;if(!p4_runtime_machine(&machine)||!machine.motion_config_valid)return fail(error,PIPNC_DIAG_UI_CONFIG_MISSING);
    const P4AxisSettings *a=&machine.axis[m->axis];v=fmax(-a->max_speed,fmin(a->max_speed,v));
    if(v&&!direction_allowed(&machine,r,m->axis,v>0?1:-1))v=0.;
    if(!m->started&&(v==0.||!held(r)))return true;
    P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_VELOCITY,.axis=m->axis,.id=m->started?m->native_id:0,
        .velocity_mm_s=v,.acceleration=a->acceleration,.deceleration=a->deceleration,.aux_mask=r->control.output.aux_mask};
    uint64_t native_id=0,broker;if(!next_sequence(s,&broker,error))return false;
    if(!p4_runtime_touch_control(s->owner_token,broker,&request,until,&native_id,error))return false;
    m->started=true;m->native_id=native_id;m->desired_velocity=m->sent_velocity=v;
    m->input_until_us=v!=0.?until:0;m->stopping=v==0.;
    return true;
}
bool p4_ui_commands_handle(P4UiSession *s,const cJSON *j,uint64_t now,PipNcDiagnostic *error){
    return p4_ui_commands_handle_result(s,j,now,NULL,error);
}
bool p4_ui_commands_handle_result(P4UiSession *s,const cJSON *j,uint64_t now,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    pipnc_diagnostic_clear(error);
    if(!s||!j||!now)return fail(error,PIPNC_DIAG_UI_COMMAND_EMPTY);
    P4RuntimeSnapshot r;p4_runtime_snapshot(&r);p4_ui_commands_tick(s,&r,now);
    const char *type=text(j,"type");
    if(same(type,"ready")){
        uint64_t version;
        if(!fields(j,"type,ui_version,mode,controller_epoch,gui_revision")||!same(text(j,"mode"),"live")||!matching_epoch(j,s->epoch))return fail(error,PIPNC_DIAG_UI_EPOCH_MISMATCH);
        if(!integer(j,"ui_version",SAFE_INTEGER,&version)||version!=P4_UI_VERSION){
            p4_ui_commands_close(s);s->ui_version_mismatch=true;
            return fail_range(error,PIPNC_DIAG_UI_VERSION_MISMATCH,-1,"ui_version",get(j,"ui_version"),P4_UI_VERSION,P4_UI_VERSION);
        }
        if(!same(text(j,"gui_revision"),p4_assets_source_sha256())){
            p4_ui_commands_close(s);s->ui_version_mismatch=true;
            return fail(error,PIPNC_DIAG_UI_VERSION_MISMATCH);
        }
        s->ui_version_mismatch=false;s->ready=true;return true;
    }
    if(same(type,"view")){
        uint64_t id;const char *page=text(j,"page");
        if(!s->ready||s->ui_version_mismatch||!fields(j,"type,page,view_id,controller_epoch")||!matching_epoch(j,s->epoch)||
           !page||!integer(j,"view_id",SAFE_INTEGER,&id)||!id||id<=s->view_id)return fail(error,PIPNC_DIAG_UI_VIEW_STALE);
        int found=-1;for(int v=P4_UI_VIEW_NONE;v<=P4_UI_VIEW_CORE;v++)if(same(page,p4_ui_view_name((P4UiView)v))){found=v;break;}
        if(found<0)return fail(error,PIPNC_DIAG_UI_VIEW_UNKNOWN);
        s->view=(P4UiView)found;s->view_id=id;return true;
    }
    if(same(type,"heartbeat")){
        if(!fields(j,"type,jog_token,touch_token,controller_epoch")||!matching_epoch(j,s->epoch))return fail(error,PIPNC_DIAG_UI_HEARTBEAT_EPOCH);
        s->last_heartbeat_us=now;if(!p4_ui_commands_owned(s))return true;
        if(s->manual.kind!=P4_UI_MANUAL_NONE&&(!s->manual.released||s->manual.coasting)){const char *name=s->manual.kind==P4_UI_MANUAL_TOUCH?"touch_token":"jog_token";const cJSON *v=get(j,name);if(!cJSON_IsNull(v)&&!cJSON_IsString(v))return fail(error,PIPNC_DIAG_UI_CONTACT_TOKEN_REQUIRED);if(!same(text(j,name),s->manual.token)&&!release_manual(s,error))return false;}
        uint64_t seq;if(!next_sequence(s,&seq,error))return false;return p4_runtime_control(s->owner_token,seq,NULL,true,false,error);
    }
    if(!same(type,"command")||!s->authenticated||s->observer)return fail(error,PIPNC_DIAG_UI_OBSERVER);
    const char *action=text(j,"action");uint64_t id;if(!action||!integer(j,"id",SAFE_INTEGER,&id)||!id||id<=s->client_sequence)return fail(error,PIPNC_DIAG_UI_COMMAND_ID);s->client_sequence=id;
    if(same(action,"master_stop")){
        if(!fields(j,"type,id,action,controller_epoch"))return fail(error,PIPNC_DIAG_UI_MASTER_STOP_SCHEMA);
        bool ok=p4_runtime_command(P4_MASTER_STOP,error);memset(s->owner_token,0,sizeof(s->owner_token));s->input_locked=false;clear_manual(s);return ok;
    }
    if(same(action,"stop")){
        const char *scope=text(j,"scope");if(!fields(j,"type,id,action,controller_epoch,scope")||(scope&&!same(scope,"manual")))return fail(error,PIPNC_DIAG_UI_STOP_SCOPE);
        if(scope&&(!matching_epoch(j,s->epoch)||!p4_ui_commands_owned(s)))return fail(error,PIPNC_DIAG_UI_MANUAL_STOP_OWNER);
        if(scope&&(s->manual.kind==P4_UI_MANUAL_NONE||r.control.program_active||r.program_preparing||r.program_ready))return true;
        if(scope&&(!s->manual.started||(s->manual.native_id&&r.control.command_id>s->manual.native_id))){clear_manual(s);return true;}
        if(scope){
            if(release_manual(s,error))return true;
            p4_runtime_release(s->owner_token);memset(s->owner_token,0,sizeof(s->owner_token));clear_manual(s);return false;
        }
        p4_runtime_stop(s->owner_token,s->epoch);
        clear_manual(s);return true;
    }
    if(!s->ready||!matching_epoch(j,s->epoch))return fail(error,PIPNC_DIAG_UI_READY_REQUIRED);
    if(same(action,"take_control")){
        if(!fields(j,"type,id,action,controller_epoch"))return fail(error,PIPNC_DIAG_UI_CLAIM_SCHEMA);
        if(p4_ui_commands_owned(s)){s->input_locked=false;return true;}
        if(!p4_runtime_acquire_checked("PipNC-Oberflaeche",s->epoch,s->owner_token,error))return false;
        s->input_locked=false;s->broker_sequence=0;s->last_heartbeat_us=now;return true;
    }
    if(!p4_ui_commands_owned(s))return fail(error,PIPNC_DIAG_UI_OWNER_EXPIRED);
    if(same(action,"release_control")){
        if(!fields(j,"type,id,action,controller_epoch"))return fail(error,PIPNC_DIAG_UI_RELEASE_SCHEMA);
        s->input_locked=true;
        /* Lock never cancels HOME/a program, even if an obsolete contact is
         * still waiting for its last state. End only this manual operation. */
        if(r.control.program_active||r.program_preparing||r.program_ready||r.control.mode==P4_CONTROL_HOME||r.control.mode==P4_CONTROL_PROGRAM||
           (s->manual.native_id&&r.control.command_id>s->manual.native_id))clear_manual(s);
        if(release_manual(s,error))return true;
        /* A failed release cannot be followed by renewals of nonzero manual
         * velocity. This fallback is only for the failed hand-contact stop. */
        p4_runtime_release(s->owner_token);memset(s->owner_token,0,sizeof(s->owner_token));clear_manual(s);return false;
    }
    if(same(action,"event_ack")){
        uint64_t event_id;
        if(!fields(j,"type,id,action,controller_epoch,event_id")||!integer(j,"event_id",SAFE_INTEGER,&event_id)||!event_id)
            return fail(error,PIPNC_DIAG_UI_EVENT_ID);
        return p4_runtime_ack_event(s->owner_token,s->epoch,event_id,error);
    }
    if(p4_ui_commands_bulk(j))return workspace(s,j,action,&r,now,commit,error);
    if(same(action,"touch_release")||same(action,"touch_brake")||same(action,"touch_end")||same(action,"jog_stop")){
        if(!fields(j,"type,id,action,controller_epoch,token,coast,ticket,age_ms"))return fail(error,PIPNC_DIAG_UI_CONTACT_RELEASE_SCHEMA);
        if(!same(text(j,"token"),s->manual.token))return true;
        bool coast=false;if(get(j,"coast")&&!boolean(j,"coast",&coast))return fail(error,PIPNC_DIAG_UI_COAST_UNSUPPORTED);
        if(coast){
            P4UiManual *m=&s->manual;
            if(!same(action,"touch_release")||!m->handwheel)return fail(error,PIPNC_DIAG_UI_COAST_UNSUPPORTED);
            if(m->released)return true;
            const uint64_t grant=grant_until(s,j,now);
            double age;
            if(m->started&&!s->input_locked&&r.core_state==P4_CORE_RUN&&
               r.control.command_id==m->native_id&&r.control.mode==P4_CONTROL_VELOCITY&&
               grant&&number(j,"age_ms",0,80,&age)&&motion_ready(s,&r,now,false,error)){
                const uint64_t until=touch_deadline(now,grant,age);
                return wheel_send(s,&r,P4_WHEEL_COAST,m->wheel_grip,m->wheel_displacement_mm,
                                  m->desired_velocity,m->input_until_us,until,error);
            }
        }
        return release_manual(s,error);
    }
    if(same(action,"touch_delta")){if(s->input_locked||r.core_state!=P4_CORE_RUN)return fail(error,PIPNC_DIAG_UI_MOTION_LOCKED);if(!motion_ready(s,&r,now,false,error))return false;return touch_delta(s,j,&r,now,error);}
    if(same(action,"recover")){if(!fields(j,"type,id,action,controller_epoch")||!quiet(&r)||r.control.program_active)return fail(error,PIPNC_DIAG_UI_RECOVER_QUIET_REQUIRED);clear_manual(s);return p4_runtime_command(P4_RECOVER,error);}
    if(same(action,"output")){
        if(!command_ready(s,&r,now,error))return false;
        bool value;const char *output=text(j,"output");if(!fields(j,"type,id,action,controller_epoch,output,value")||!boolean(j,"value",&value)||(!same(output,"spindle")&&!same(output,"coolant"))||!quiet(&r)||r.control.program_active||s->manual.kind!=P4_UI_MANUAL_NONE)return fail(error,PIPNC_DIAG_UI_OUTPUT_QUIET_REQUIRED);
        if(value&&(s->input_locked||r.core_state!=P4_CORE_RUN))return fail(error,PIPNC_DIAG_UI_OUTPUT_ON_LOCKED);
        unsigned bit=same(output,"spindle")?1U:2U,mask=r.control.output.aux_mask;mask=value?mask|bit:mask&~bit;
        bool refs=r.control.reference_mask==7;
        if(refs?!held(&r):(r.control.reference_mask||r.control.enable_mask))return fail(error,PIPNC_DIAG_UI_OUTPUT_HOLD_REQUIRED);
        if(!refs)for(unsigned a=0;a<3;a++)if(r.control.output.control[a])return fail(error,PIPNC_DIAG_UI_DRIVES_NOT_OFF);
        P4ControlRequest request={.epoch=s->epoch,.mode=refs?P4_CONTROL_HOLD:P4_CONTROL_AUX,.axis=-1,.aux_mask=(uint8_t)mask};return send(s,&request,false,error);
    }
    if(s->input_locked||r.core_state!=P4_CORE_RUN)return fail(error,PIPNC_DIAG_UI_MOTION_LOCKED);
    if(!motion_ready(s,&r,now,same(action,"home"),error))return false;
    if(same(action,"touch_grab")){
        P4UiManual *m=&s->manual;
        const uint64_t grant=grant_until(s,j,now);
        double age;
        if(!fields(j,"type,id,action,controller_epoch,token,ticket,age_ms")||!m->handwheel||!m->coasting||
           !same(text(j,"token"),m->token)||r.control.command_id!=m->native_id||r.control.mode!=P4_CONTROL_VELOCITY||
           !grant||!number(j,"age_ms",0,80,&age)||m->wheel_grip>=SAFE_INTEGER)return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
        const uint64_t until=touch_deadline(now,grant,age);
        return wheel_send(s,&r,P4_WHEEL_TRACK,m->wheel_grip+1,0.,0.,until,until,error);
    }
    if(same(action,"home")){if(!fields(j,"type,id,action,controller_epoch")||s->manual.kind!=P4_UI_MANUAL_NONE)return fail(error,PIPNC_DIAG_UI_HOME_CONTACT_ACTIVE);P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_HOME,.axis=-1};return send(s,&request,false,error);}
    if(same(action,"touch_begin")||same(action,"jog_start")){
        int a=axis(j);const char *token=text(j,"token");bool touch=same(action,"touch_begin");
        if(!fields(j,touch?"type,id,action,controller_epoch,axis,token,ticket,drive_mode,p,v,d,f":"type,id,action,controller_epoch,axis,token,direction,speed")||a<0||!token_valid(token)||used(s,token)||s->manual.kind!=P4_UI_MANUAL_NONE||!held(&r))return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
        if(touch){
            const char *mode=text(j,"drive_mode");
            const bool wheel=same(mode,"handwheel");
            double p=0.,v=1.,d=0.,filter_ms=0.;
            if(!grant_until(s,j,now))return fail(error,PIPNC_DIAG_UI_TOUCH_GRANT_EXPIRED);
            if(wheel?(!number(j,"p",0.,P4_WHEEL_P_MAX,&p)||!number(j,"v",0.,P4_WHEEL_V_MAX,&v)||
                    (get(j,"d")&&!number(j,"d",0.,P4_WHEEL_D_MAX,&d))||
                    (get(j,"f")&&!number(j,"f",0.,P4_WHEEL_FILTER_MAX_MS,&filter_ms))):
                (!same(mode,"velocity")||get(j,"p")||get(j,"v")||get(j,"d")||get(j,"f")))return fail(error,PIPNC_DIAG_UI_TOUCH_SCHEMA);
            s->manual=(P4UiManual){.kind=P4_UI_MANUAL_TOUCH,.axis=a,.handwheel=wheel,.wheel_grip=1,
                .wheel_p=p,.wheel_v=v,.wheel_d=d,.wheel_filter_ms=filter_ms};
            snprintf(s->manual.token,sizeof(s->manual.token),"%s",token);return true;
        }
        double direction,speed;P4MachineSettings machine;p4_runtime_machine(&machine);
        if(!number(j,"direction",-1,1,&direction)||(direction!=1.&&direction!=-1.)||!number(j,"speed",.1,machine.axis[a].max_speed,&speed))return fail(error,PIPNC_DIAG_UI_JOG_PARAMETERS);
        if(!direction_allowed(&machine,&r,a,direction>0?1:-1))return fail_axis(error,PIPNC_DIAG_UI_DIRECTION_LIMIT,a);
        P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_VELOCITY,.axis=a,.velocity_mm_s=direction*speed,.acceleration=machine.axis[a].acceleration,.deceleration=machine.axis[a].deceleration,.aux_mask=r.control.output.aux_mask};
        if(!send(s,&request,false,error))return false;
        s->manual=(P4UiManual){.kind=P4_UI_MANUAL_JOG,.axis=a,.started=true,.after_command_id=r.control.command_id,.desired_velocity=direction*speed,.sent_velocity=direction*speed};snprintf(s->manual.token,sizeof(s->manual.token),"%s",token);return true;
    }
    if(same(action,"move")){
        int a=axis(j);double direction,distance,speed;P4MachineSettings machine;p4_runtime_machine(&machine);
        if(!fields(j,"type,id,action,controller_epoch,axis,direction,distance,speed,acceleration,deceleration")||a<0||s->manual.kind!=P4_UI_MANUAL_NONE||!held(&r)||!number(j,"direction",-1,1,&direction)||(direction!=1.&&direction!=-1.)||!number(j,"distance",.001,1000,&distance)||!number(j,"speed",.1,machine.axis[a].max_speed,&speed))return fail(error,PIPNC_DIAG_UI_MOVE_PARAMETERS);
        double acceleration=machine.axis[a].acceleration,deceleration=machine.axis[a].deceleration;
        if((get(j,"acceleration")&&!number(j,"acceleration",.000001,machine.axis[a].acceleration_cap,&acceleration))||(get(j,"deceleration")&&!number(j,"deceleration",.000001,machine.axis[a].deceleration_cap,&deceleration))){
            const cJSON *value=get(j,"acceleration");bool invalid=value&&(!cJSON_IsNumber(value)||!isfinite(value->valuedouble)||value->valuedouble<.000001||value->valuedouble>machine.axis[a].acceleration_cap);
            return fail_range(error,PIPNC_DIAG_UI_MOVE_RAMP_LIMIT,a,invalid?"acceleration":"deceleration",invalid?value:get(j,"deceleration"),.000001,invalid?machine.axis[a].acceleration_cap:machine.axis[a].deceleration_cap);
        }
        double displacement=direction*distance*machine.axis[a].counts_per_mm;if(!isfinite(displacement)||fabs(displacement)>0x1p48){
            bool empty=error&&!error->id;fail_range(error,PIPNC_DIAG_UI_MOVE_RANGE,a,"displacement",NULL,-0x1p48,0x1p48);
            if(empty){error->fields|=PIPNC_DIAG_HAS_ACTUAL;error->data.range.actual=displacement;}return false;
        }
        int64_t target=r.control.position_count[a]+(int64_t)llround(displacement),lo=machine.axis[a].min_count,hi=machine.axis[a].max_count;
        if(machine.workspace.limits_enabled){lo=machine.workspace.min_count[a];hi=machine.workspace.max_count[a];}
        if(!direction_allowed(&machine,&r,a,direction>0?1:-1)||!work_limits_target_allowed((double)lo,(double)hi,(double)r.control.position_count[a],(double)target))return fail_axis(error,PIPNC_DIAG_UI_MOVE_TARGET_LIMIT,a);
        P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_ABSOLUTE,.axis=a,.target_count=target,.speed_mm_s=speed,.acceleration=acceleration,.deceleration=deceleration,.aux_mask=r.control.output.aux_mask};return send(s,&request,false,error);
    }
    return fail(error,PIPNC_DIAG_UI_ACTION_UNSUPPORTED);
}
