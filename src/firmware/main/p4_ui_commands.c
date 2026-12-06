#include "p4_ui_commands.h"
#include "p4_ui_policy.h"
#include "p4_assets.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

#define SAFE_INTEGER UINT64_C(9007199254740991)
#define INPUT_WINDOW_US UINT64_C(100000)
#define GRANT_US UINT64_C(150000)
#define COAST_MAX_MS UINT64_C(1500)
#define JOG_HEARTBEAT_US UINT64_C(200000)
#define TOUCH_CHANNELS ((1U<<P4_UI_TOUCH_COUNT)-1U)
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
static int axis(const cJSON *j){const char *v=text(j,"axis");return v&&v[0]>='X'&&v[0]<='Z'&&!v[1]?v[0]-'X':-1;}
static int slot(const cJSON *j){const char *v=text(j,"slot");return v&&strlen(v)==1&&*v>='A'&&*v<='F'?*v-'A':-1;}
static bool quiet(const P4RuntimeSnapshot *r){for(unsigned a=0;a<3;a++)if(r->control.output_velocity[a]!=0.||r->control.planned_velocity[a]!=0.||r->control.output.velocity[a]!=0)return false;return true;}
static bool held(const P4RuntimeSnapshot *r){if(!quiet(r)||r->control.reference_mask!=7||r->control.enable_mask!=7||r->control.mode!=P4_CONTROL_HOLD)return false;for(unsigned a=0;a<3;a++)if(r->control.output.control[a]!=5)return false;return true;}
static bool confirmed_hold(const P4RuntimeSnapshot *r){return held(r)&&p4_ui_hold(r,false);}
static bool fresh(const P4RuntimeSnapshot *r,uint64_t now){return r->controller_epoch==r->control.epoch&&r->control.sample_us&&now>=r->control.sample_us&&now-r->control.sample_us<=10000U;}
static void remember(P4UiSession *s,const char *token){if(token&&*token){snprintf(s->ended_tokens[s->next_ended++%32],97,"%s",token);}}
static P4UiManual *touch_slot(P4UiSession *s,P4UiTouchChannel channel){
    if(s->manual.kind==P4_UI_MANUAL_TOUCH&&s->manual.axis==2)
        return channel==P4_UI_TOUCH_Z?&s->manual:NULL;
    return channel==P4_UI_TOUCH_Z?&s->touch_z:&s->manual;
}
static P4UiManual *touch_by_token(P4UiSession *s,const char *token){
    if(!token||!token[0])return NULL;
    if(same(token,s->manual.token))return &s->manual;
    if(same(token,s->touch_z.token))return &s->touch_z;
    return NULL;
}
static bool used(const P4UiSession *s,const char *token){
    if(same(token,s->manual.token)||same(token,s->touch_z.token))return true;
    for(unsigned a=0;a<3;a++)if(same(token,s->jog[a].token))return true;
    for(unsigned i=0;i<32;i++)if(same(token,s->ended_tokens[i]))return true;
    return false;
}
static void clear_contact(P4UiSession *s,P4UiManual *m){
    remember(s,m->token);
    *m=(P4UiManual){.axis=-1};
}
static void clear_manual(P4UiSession *s){clear_contact(s,&s->manual);clear_contact(s,&s->touch_z);}
static void clear_jogs(P4UiSession *s){
    for(unsigned a=0;a<3;a++)remember(s,s->jog[a].token);
    memset(s->jog,0,sizeof(s->jog));
}
void p4_ui_commands_state_sent(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t view_id){
    if(!s||!r||!s->ready||s->ui_version_mismatch||s->view!=P4_UI_VIEW_PAR||!view_id||s->view_id!=view_id||s->epoch!=r->controller_epoch)return;
    s->published_par=(P4UiParPublished){view_id,r->controller_epoch,r->stored_limits_revision,r->machine_config_valid,r->mode==P4_CONFIGURING||!r->control_configured};
}
void p4_ui_commands_epoch(uint64_t epoch,char out[33]){snprintf(out,33,"p4-%016"PRIx64,epoch);}
void p4_ui_commands_init(P4UiSession *s,bool authenticated,bool observer,uint64_t epoch){if(!s)return;memset(s,0,sizeof(*s));s->authenticated=authenticated;s->observer=observer;s->epoch=epoch;s->manual.axis=s->touch_z.axis=-1;}
bool p4_ui_commands_owned(const P4UiSession *s){return s&&s->authenticated&&!s->observer&&s->ready&&!s->ui_version_mismatch&&s->owner_token[0]&&p4_runtime_owned(s->owner_token);}
void p4_ui_commands_close(P4UiSession *s){if(!s)return;if(s->owner_token[0])p4_runtime_release(s->owner_token);memset(s->owner_token,0,sizeof(s->owner_token));s->input_locked=false;clear_manual(s);clear_jogs(s);s->ready=false;s->view=P4_UI_VIEW_NONE;s->view_id=0;memset(&s->published_par,0,sizeof(s->published_par));memset(s->grants,0,sizeof(s->grants));}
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
static bool send_jog(P4UiSession *s,const P4ControlRequest *request,uint64_t *assigned,PipNcDiagnostic *error){
    uint64_t seq;
    return next_sequence(s,&seq,error)&&p4_runtime_jog_control(s->owner_token,seq,request,assigned,error);
}
static P4ControlRequest jog_vector(const P4UiSession *s,const P4RuntimeSnapshot *r){
    P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_JOG,.axis=-1,.aux_mask=r->control.output.aux_mask};
    for(unsigned a=0;a<3;a++)if(s->jog[a].token[0])request.jog_velocity_mm_s[a]=s->jog[a].velocity_mm_s;
    return request;
}
static bool stop_jogs(P4UiSession *s,const P4RuntimeSnapshot *r,unsigned axes,PipNcDiagnostic *error){
    P4ControlRequest request=jog_vector(s,r);
    unsigned stopped=0;
    for(unsigned a=0;a<3;a++)if((axes&(1U<<a))&&s->jog[a].token[0]){
        request.jog_velocity_mm_s[a]=0.;stopped|=1U<<a;
    }
    if(!stopped)return true;
    uint64_t assigned;
    if(!send_jog(s,&request,&assigned,error)){
        /* The broker cannot renew the previous nonzero vector after a lost release. */
        p4_runtime_release(s->owner_token);memset(s->owner_token,0,sizeof(s->owner_token));
        clear_jogs(s);
        return false;
    }
    for(unsigned a=0;a<3;a++)if(stopped&(1U<<a)){
        remember(s,s->jog[a].token);
        s->jog[a]=(P4UiJogContact){.brake_after_id=assigned,.stopping=true};
    }
    return true;
}
static double touch_velocity(const P4UiManual *m,unsigned axis){
    if(m->xy&&axis<2)return m->desired_xy[axis];
    return m->axis==(int)axis?m->desired_velocity:0.;
}
static void touch_set_velocity(P4UiManual *m,const double velocity[3]){
    if(m->xy)memcpy(m->desired_xy,velocity,sizeof(m->desired_xy));
    else m->desired_velocity=velocity[m->axis];
}
static bool send_touch_vector(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now,
                              uint64_t *native_id,PipNcDiagnostic *error){
    P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_JOG,.axis=-1,.jog_touch=true,
        .aux_mask=r->control.output.aux_mask};
    uint64_t input_until[3]={0},seq;
    for(unsigned channel=0;channel<P4_UI_TOUCH_COUNT;channel++){
        const P4UiManual *m=p4_ui_touch_contact(s,channel);
        if(!m||m->handwheel||m->input_until_us<=now)continue;
        for(unsigned a=0;a<3;a++){
            const double speed=touch_velocity(m,a);
            if(!speed)continue;
            request.jog_velocity_mm_s[a]=speed;
            input_until[a]=m->input_until_us;
        }
    }
    return next_sequence(s,&seq,error)&&
        p4_runtime_touch_jog_control(s->owner_token,seq,&request,input_until,native_id,error);
}
static bool touch_vector_sample(P4UiSession *s,const P4RuntimeSnapshot *r,P4UiManual *m,
                                const double velocity[3],uint64_t now,uint64_t until,PipNcDiagnostic *error){
    const uint64_t old_until=m->input_until_us;
    const double old_velocity[]={touch_velocity(m,0),touch_velocity(m,1),touch_velocity(m,2)};
    const bool moving=velocity[0]!=0.||velocity[1]!=0.||velocity[2]!=0.;
    touch_set_velocity(m,velocity);
    m->input_until_us=moving?until:0;
    uint64_t native_id;
    if(!send_touch_vector(s,r,now,&native_id,error)){
        touch_set_velocity(m,old_velocity);
        m->input_until_us=old_until;
        return false;
    }
    if(!m->started)m->first_native_id=native_id;
    m->started=true;
    m->native_id=native_id;
    m->stopping=!moving;
    return true;
}
static bool failed_touch_release(P4UiSession *s){
    p4_runtime_release(s->owner_token);memset(s->owner_token,0,sizeof(s->owner_token));clear_manual(s);
    return false;
}
static bool brake_touch(P4UiSession *s,const P4RuntimeSnapshot *r,P4UiManual *m,uint64_t now,PipNcDiagnostic *error){
    if(m->stopping)return true;
    const double zero[3]={0};
    const bool stopped=m->handwheel?send(s,NULL,true,error):touch_vector_sample(s,r,m,zero,now,0,error);
    return stopped||failed_touch_release(s);
}
static bool release_contacts(P4UiSession *s,const P4RuntimeSnapshot *r,unsigned channels,uint64_t now,PipNcDiagnostic *error){
    unsigned pending=0;
    for(unsigned channel=0;channel<P4_UI_TOUCH_COUNT;channel++){
        if(!(channels&(1U<<channel)))continue;
        P4UiManual *m=touch_slot(s,channel);
        if(!m||m->kind==P4_UI_MANUAL_NONE||(m->released&&!m->coasting))continue;
        m->released=true;m->coasting=false;m->coast_until_us=0;m->input_until_us=0;
        m->desired_velocity=m->desired_xy[0]=m->desired_xy[1]=0.;
        if(!m->started){clear_contact(s,m);continue;}
        remember(s,m->token);
        if(m->handwheel)return brake_touch(s,r,m,now,error);
        if(!m->stopping)pending|=1U<<channel;
    }
    if(!pending)return true;
    uint64_t native_id;
    if(!send_touch_vector(s,r,now,&native_id,error))return failed_touch_release(s);
    for(unsigned channel=0;channel<P4_UI_TOUCH_COUNT;channel++)if(pending&(1U<<channel)){
        P4UiManual *m=touch_slot(s,channel);
        m->native_id=native_id;m->stopping=true;
    }
    return true;
}
static bool release_touch(P4UiSession *s,const P4RuntimeSnapshot *r,const P4UiManual *m,
                          uint64_t now,PipNcDiagnostic *error){
    return release_contacts(s,r,1U<<(m->axis==2?P4_UI_TOUCH_Z:P4_UI_TOUCH_XY),now,error);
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
static bool touch_axes_held(const P4RuntimeSnapshot *r,unsigned axes){
    if(r->control.mode!=P4_CONTROL_HOLD&&(r->control.mode!=P4_CONTROL_JOG||!r->control.jog_touch))return false;
    if(r->control.jog_mask&axes)return false;
    for(unsigned a=0;a<3;a++)if((axes&(1U<<a))&&!p4_ui_axis_held(r,a))return false;
    return true;
}
static void tick_touch_contacts(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now){
    unsigned coast_expired=0;
    PipNcDiagnostic error={0};
    for(unsigned channel=0;channel<P4_UI_TOUCH_COUNT;channel++){
        P4UiManual *m=touch_slot(s,channel);
        if(!m||m->kind==P4_UI_MANUAL_NONE)continue;
        if(m->coasting&&!m->handwheel&&(now>=m->coast_until_us||now>=m->input_until_us)){
            coast_expired|=1U<<channel;
            continue;
        }
        if(!m->handwheel&&m->started&&!m->released&&m->input_until_us&&m->input_until_us<=now&&
           !brake_touch(s,r,m,now,&error))return;
        if(!m->started||!m->native_id)continue;
        const bool finished=m->handwheel?r->control.command_id==m->native_id&&held(r):
            m->stopping&&r->control.command_id>=m->native_id&&touch_axes_held(r,p4_ui_touch_mask(m));
        if(!finished)continue;
        if(m->released||m->handwheel)clear_contact(s,m);
        else{
            m->started=m->stopping=false;
            m->native_id=m->first_native_id=0;
        }
    }
    if(coast_expired)(void)release_contacts(s,r,coast_expired,now,&error);
}
void p4_ui_commands_tick(P4UiSession *s,const P4RuntimeSnapshot *r,uint64_t now){
    if(!s||!r)return;
    if(s->epoch!=r->controller_epoch){p4_ui_commands_close(s);s->epoch=r->controller_epoch;s->client_sequence=s->broker_sequence=0;return;}
    if(s->owner_token[0]&&!p4_runtime_owned(s->owner_token)){memset(s->owner_token,0,sizeof(s->owner_token));s->input_locked=false;clear_manual(s);clear_jogs(s);return;}
    if(r->control.fault||r->control.reference_mask!=7||r->mode!=P4_RUNNING){clear_manual(s);clear_jogs(s);return;}
    if(p4_ui_jog_busy(s)){
        if(r->control.mode!=P4_CONTROL_HOLD&&r->control.mode!=P4_CONTROL_JOG)clear_jogs(s);
        else{
            unsigned expired=0;
            for(unsigned a=0;a<3;a++){
                P4UiJogContact *jog=&s->jog[a];
                if(jog->stopping&&r->control.command_id>=jog->brake_after_id&&
                   !(r->control.jog_mask&(1U<<a))&&p4_ui_axis_held(r,a))*jog=(P4UiJogContact){0};
                if(jog->token[0]&&!p4_ui_recent(jog->renewed_us,now,JOG_HEARTBEAT_US-1))expired|=1U<<a;
            }
            if(expired){PipNcDiagnostic error={0};(void)stop_jogs(s,r,expired,&error);}
        }
    }
    tick_touch_contacts(s,r,now);
}
bool p4_ui_commands_bulk(const cJSON *message){const char *action=text(message,"action");return action&&(!strncmp(action,"slot_",5)||same(action,"clear_offset")||same(action,"clear_offsets")||same(action,"zero"));}
static bool exact_position(const cJSON *j,const P4PositionSettings *p){if(!fields(j,"X,Y,Z")||cJSON_GetArraySize(j)!=3)return false;for(unsigned a=0;a<3;a++){double v;char key[2]={(char)('X'+a),0};if(!number(j,key,-1e12,1e12,&v)||v!=p->requested_mm[a])return false;}return true;}
static bool workspace(P4UiSession *s,const cJSON *j,const char *action,const P4RuntimeSnapshot *r,uint64_t now,P4StorageCommit *commit,PipNcDiagnostic *error){
    if(!motion_ready(s,r,now,false,error)||!held(r)||(r->master.outputs[0]&~P4_MASTER_ALIVE_MASK)||r->control.output.aux_mask||p4_ui_manual_busy(s))return fail(error,PIPNC_DIAG_UI_WORKSPACE_HOLD_REQUIRED);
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
        for(unsigned i=0;i<3;i++)if(m.workspace.min_slot[i]==p+1||m.workspace.max_slot[i]==p+1)return fail(error,PIPNC_DIAG_UI_WORKSPACE_SLOT_BOUND);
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
static bool active_touch(const P4UiManual *m,const P4RuntimeSnapshot *r){
    if(!m->handwheel)return m->started&&r->control.mode==P4_CONTROL_JOG&&r->control.jog_touch&&
        r->control.command_id>=m->first_native_id&&(r->control.jog_mask&p4_ui_touch_mask(m));
    return m->started&&m->native_id&&m->axis>=0&&m->axis<3&&
        r->control.command_id==m->native_id&&r->control.mode==P4_CONTROL_VELOCITY;
}
static double coast_speed(double target,double output,double previous){
    if(target*output<=0.||target*previous<=0.)return 0.;
    return copysign(fmin(fabs(target),fmin(fabs(output),fabs(previous))),target);
}
static bool velocity_coast(P4UiSession *s,P4UiManual *m,const cJSON *j,const P4RuntimeSnapshot *r,
                           uint64_t now,PipNcDiagnostic *error){
    if(m->released)return true; /* A duplicate release cannot extend the window. */
    uint64_t duration_ms;double age;
    if(s->input_locked||r->core_state!=P4_CORE_RUN||m->stopping||!active_touch(m,r)||
       now>=m->input_until_us||!grant_until(s,j,now)||!number(j,"age_ms",0,80,&age)||
       !integer(j,"coast_ms",COAST_MAX_MS,&duration_ms)||(double)duration_ms<=age||
       !motion_ready(s,r,now,false,error))return release_touch(s,r,m,now,error);
    double velocity[3]={0};
    for(unsigned a=0;a<3;a++){
        const double current=touch_velocity(m,a);
        velocity[a]=coast_speed(current,r->control.output_velocity[a],current);
    }
    if(velocity[0]==0.&&velocity[1]==0.&&velocity[2]==0.)return release_touch(s,r,m,now,error);
    touch_set_velocity(m,velocity);
    m->coast_until_us=now+duration_ms*1000-(uint64_t)ceil(age*1000.);
    m->released=m->coasting=true;
    return true;
}
static bool touch_velocity_delta(P4UiSession *s,const P4RuntimeSnapshot *r,P4UiManual *m,uint64_t now,
                                  uint64_t until,double velocity[3],PipNcDiagnostic *error){
    P4MachineSettings machine;
    if(!p4_runtime_machine(&machine)||!machine.motion_config_valid)return fail(error,PIPNC_DIAG_UI_CONFIG_MISSING);
    if(m->coasting){
        if(now>=m->coast_until_us||!active_touch(m,r))return release_touch(s,r,m,now,error);
        if(m->coast_until_us<until)until=m->coast_until_us;
    }
    const unsigned axes=p4_ui_touch_mask(m);
    for(unsigned a=0;a<3;a++)if(axes&(1U<<a)){
        const double max=machine.axis[a].max_speed;
        double v=fmax(-max,fmin(max,velocity[a]));
        if(v&&!p4_ui_direction_allowed(&machine,r,a,v>0?1:-1))v=0.;
        if(m->coasting)v=coast_speed(v,r->control.output_velocity[a],touch_velocity(m,a));
        velocity[a]=v;
    }
    if(velocity[0]==0.&&velocity[1]==0.&&velocity[2]==0.){
        if(m->coasting)return release_touch(s,r,m,now,error);
        if(!m->started||m->stopping)return true;
    }
    if(!m->started&&!touch_axes_held(r,axes))return true;
    return touch_vector_sample(s,r,m,velocity,now,until,error);
}
static bool touch_delta(P4UiSession *s,const cJSON *j,const P4RuntimeSnapshot *r,uint64_t now,PipNcDiagnostic *error){
    P4UiManual *m=touch_by_token(s,text(j,"token"));
    if(!m||(m->released&&(!m->coasting||m->handwheel)))return fail(error,PIPNC_DIAG_UI_TOUCH_CONTACT_INVALID);
    uint64_t seq;double age,velocity[3]={0},legacy_value;
    if(!fields(j,m->xy?"type,id,action,controller_epoch,token,sequence,age_ms,ticket,velocity_x_mm_s,velocity_y_mm_s":
                      "type,id,action,controller_epoch,token,sequence,age_ms,ticket,velocity_mm_s,displacement_mm,delta_mm,dt_ms")||
       (!m->handwheel&&get(j,"displacement_mm")))return fail(error,PIPNC_DIAG_UI_TOUCH_SCHEMA);
    if(!integer(j,"sequence",SAFE_INTEGER,&seq)||!seq||seq<=m->sequence||(!m->sequence&&seq!=1))
        return fail(error,PIPNC_DIAG_UI_TOUCH_INPUT_STALE);
    /* Even a discarded sample counts toward the sequence of this contact. */
    m->sequence=seq;
    const uint64_t grant=grant_until(s,j,now);
    if(!grant||!number(j,"age_ms",0,80,&age))return fail(error,PIPNC_DIAG_UI_TOUCH_INPUT_STALE);
    uint64_t until=touch_deadline(now,grant,age);
    if(m->xy){
        if(!number(j,"velocity_x_mm_s",-1e9,1e9,&velocity[0])||!number(j,"velocity_y_mm_s",-1e9,1e9,&velocity[1]))
            return fail(error,PIPNC_DIAG_UI_TOUCH_INPUT_STALE);
        return touch_velocity_delta(s,r,m,now,until,velocity,error);
    }
    const bool legacy_metrics=get(j,"delta_mm")||get(j,"dt_ms");
    if(!number(j,"velocity_mm_s",-1e9,1e9,&velocity[m->axis])||
       (legacy_metrics&&(!number(j,"delta_mm",-1e9,1e9,&legacy_value)||!number(j,"dt_ms",1,100,&legacy_value))))
        return fail(error,PIPNC_DIAG_UI_TOUCH_INPUT_STALE);
    if(m->handwheel){
        double displacement;
        if(!number(j,"displacement_mm",-1e9,1e9,&displacement))return fail(error,PIPNC_DIAG_UI_TOUCH_SCHEMA);
        if(!m->started&&!held(r))return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
        return wheel_send(s,r,P4_WHEEL_TRACK,m->wheel_grip,displacement,velocity[m->axis],until,until,error);
    }
    return touch_velocity_delta(s,r,m,now,until,velocity,error);
}
static bool nullable_token(const cJSON *value){
    return !value||cJSON_IsNull(value)||cJSON_IsString(value);
}
static bool contact_tokens(const cJSON *array,const cJSON *legacy,const char *tokens[],unsigned count){
    if(!nullable_token(legacy))return false;
    if(!array){
        const char *token=cJSON_IsString(legacy)?legacy->valuestring:NULL;
        for(unsigned i=0;i<count;i++)tokens[i]=token;
        return true;
    }
    if(legacy||!cJSON_IsArray(array)||cJSON_GetArraySize(array)!=(int)count)return false;
    const cJSON *item=array->child;
    for(unsigned i=0;i<count;i++,item=item->next){
        if(!nullable_token(item))return false;
        tokens[i]=cJSON_IsString(item)?item->valuestring:NULL;
    }
    return true;
}
static bool heartbeat(P4UiSession *s,const cJSON *j,const P4RuntimeSnapshot *r,uint64_t now,PipNcDiagnostic *error){
    if(!fields(j,"type,jog_token,jog_tokens,touch_token,touch_tokens,controller_epoch")||!matching_epoch(j,s->epoch))
        return fail(error,PIPNC_DIAG_UI_HEARTBEAT_EPOCH);
    const char *jog_tokens[3],*touch_tokens[P4_UI_TOUCH_COUNT];
    if(!contact_tokens(get(j,"jog_tokens"),get(j,"jog_token"),jog_tokens,3)||
       !contact_tokens(get(j,"touch_tokens"),get(j,"touch_token"),touch_tokens,P4_UI_TOUCH_COUNT))
        return fail(error,PIPNC_DIAG_UI_CONTACT_TOKEN_REQUIRED);
    s->last_heartbeat_us=now;
    if(!p4_ui_commands_owned(s))return true;
    unsigned missing_touch=0;
    for(unsigned i=0;i<P4_UI_TOUCH_COUNT;i++){
        const P4UiManual *m=p4_ui_touch_contact(s,i);
        if(m&&(!m->released||m->coasting)&&!same(touch_tokens[i],m->token))missing_touch|=1U<<i;
    }
    if(missing_touch&&!release_contacts(s,r,missing_touch,now,error))return false;
    unsigned missing=0;
    for(unsigned a=0;a<3;a++){
        const P4UiJogContact *contact=&s->jog[a];
        if(contact->token[0]&&!same(jog_tokens[a],contact->token))missing|=1U<<a;
    }
    if(missing){
        if(!stop_jogs(s,r,missing,error))return false;
    }else{
        uint64_t seq;
        if(!next_sequence(s,&seq,error)||!p4_runtime_control(s->owner_token,seq,NULL,true,false,error))return false;
    }
    for(unsigned a=0;a<3;a++)if(s->jog[a].token[0])s->jog[a].renewed_us=now;
    return true;
}
static bool jog_start(P4UiSession *s,const cJSON *j,const P4RuntimeSnapshot *r,uint64_t now,PipNcDiagnostic *error){
    const int a=axis(j);const char *token=text(j,"token");
    if(!fields(j,"type,id,action,controller_epoch,axis,token,direction,speed")||a<0||!token_valid(token)||
       used(s,token)||p4_ui_touch_busy(s)||s->jog[a].token[0]||s->jog[a].stopping||
       (r->control.mode==P4_CONTROL_JOG?
        !p4_ui_jog_busy(s)||(r->control.jog_mask&(1U<<a))||!p4_ui_axis_held(r,(unsigned)a):!confirmed_hold(r)))
        return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
    double direction,speed;P4MachineSettings machine;
    if(!p4_runtime_machine(&machine)||!machine.motion_config_valid||
       !number(j,"direction",-1,1,&direction)||(direction!=1.&&direction!=-1.)||
       !number(j,"speed",.1,machine.axis[a].max_speed,&speed))return fail(error,PIPNC_DIAG_UI_JOG_PARAMETERS);
    if(!p4_ui_direction_allowed(&machine,r,(unsigned)a,direction>0?1:-1))return fail_axis(error,PIPNC_DIAG_UI_DIRECTION_LIMIT,a);
    P4ControlRequest request=jog_vector(s,r);
    request.jog_velocity_mm_s[a]=direction*speed;
    if(!send_jog(s,&request,NULL,error))return false;
    s->jog[a]=(P4UiJogContact){.velocity_mm_s=direction*speed,.renewed_us=now};
    snprintf(s->jog[a].token,sizeof(s->jog[a].token),"%s",token);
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
    if(same(type,"heartbeat"))return heartbeat(s,j,&r,now,error);
    if(!same(type,"command")||!s->authenticated||s->observer)return fail(error,PIPNC_DIAG_UI_OBSERVER);
    const char *action=text(j,"action");uint64_t id;if(!action||!integer(j,"id",SAFE_INTEGER,&id)||!id||id<=s->client_sequence)return fail(error,PIPNC_DIAG_UI_COMMAND_ID);s->client_sequence=id;
    if(same(action,"master_stop")){
        if(!fields(j,"type,id,action,controller_epoch"))return fail(error,PIPNC_DIAG_UI_MASTER_STOP_SCHEMA);
        bool ok=p4_runtime_command(P4_MASTER_STOP,error);memset(s->owner_token,0,sizeof(s->owner_token));s->input_locked=false;clear_manual(s);clear_jogs(s);return ok;
    }
    if(same(action,"stop")){
        const char *scope=text(j,"scope");if(!fields(j,"type,id,action,controller_epoch,scope")||(scope&&!same(scope,"manual")))return fail(error,PIPNC_DIAG_UI_STOP_SCOPE);
        if(scope&&(!matching_epoch(j,s->epoch)||!p4_ui_commands_owned(s)))return fail(error,PIPNC_DIAG_UI_MANUAL_STOP_OWNER);
        if(scope&&(r.control.program_active||r.program_preparing||r.program_ready||r.control.mode==P4_CONTROL_HOME))return true;
        if(scope&&p4_ui_jog_busy(s))return stop_jogs(s,&r,7,error);
        if(scope)return release_contacts(s,&r,TOUCH_CHANNELS,now,error);
        p4_runtime_stop(s->owner_token,s->epoch);
        clear_manual(s);clear_jogs(s);return true;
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
        if(r.control.program_active||r.program_preparing||r.program_ready||r.control.mode==P4_CONTROL_HOME||r.control.mode==P4_CONTROL_PROGRAM){
            clear_manual(s);clear_jogs(s);
            return true;
        }
        if(s->manual.handwheel&&s->manual.native_id&&r.control.command_id>s->manual.native_id)clear_manual(s);
        if(p4_ui_jog_busy(s))return stop_jogs(s,&r,7,error);
        return release_contacts(s,&r,TOUCH_CHANNELS,now,error);
    }
    if(same(action,"event_ack")){
        uint64_t event_id;
        if(!fields(j,"type,id,action,controller_epoch,event_id")||!integer(j,"event_id",SAFE_INTEGER,&event_id)||!event_id)
            return fail(error,PIPNC_DIAG_UI_EVENT_ID);
        return p4_runtime_ack_event(s->owner_token,s->epoch,event_id,error);
    }
    if(p4_ui_commands_bulk(j))return workspace(s,j,action,&r,now,commit,error);
    if(same(action,"jog_stop")){
        const char *token=text(j,"token");
        if(!fields(j,"type,id,action,controller_epoch,token")||!token_valid(token))return fail(error,PIPNC_DIAG_UI_CONTACT_RELEASE_SCHEMA);
        for(unsigned a=0;a<3;a++)if(same(token,s->jog[a].token))return stop_jogs(s,&r,1U<<a,error);
        return true;
    }
    if(same(action,"touch_release")||same(action,"touch_brake")||same(action,"touch_end")){
        if(!fields(j,"type,id,action,controller_epoch,token,coast,ticket,age_ms,coast_ms"))return fail(error,PIPNC_DIAG_UI_CONTACT_RELEASE_SCHEMA);
        P4UiManual *m=touch_by_token(s,text(j,"token"));
        if(!m)return true;
        bool coast=false;if(get(j,"coast")&&!boolean(j,"coast",&coast))return fail(error,PIPNC_DIAG_UI_COAST_UNSUPPORTED);
        if(coast){
            if(!same(action,"touch_release"))return fail(error,PIPNC_DIAG_UI_COAST_UNSUPPORTED);
            if(!m->handwheel)return velocity_coast(s,m,j,&r,now,error);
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
        return release_touch(s,&r,m,now,error);
    }
    if(same(action,"touch_delta")){if(s->input_locked||r.core_state!=P4_CORE_RUN)return fail(error,PIPNC_DIAG_UI_MOTION_LOCKED);if(!motion_ready(s,&r,now,false,error))return false;return touch_delta(s,j,&r,now,error);}
    if(same(action,"recover")){if(!fields(j,"type,id,action,controller_epoch")||!quiet(&r)||r.control.program_active||r.control.mode==P4_CONTROL_JOG||p4_ui_jog_busy(s))return fail(error,PIPNC_DIAG_UI_RECOVER_QUIET_REQUIRED);clear_manual(s);return p4_runtime_command(P4_RECOVER,error);}
    if(same(action,"output")){
        if(!command_ready(s,&r,now,error))return false;
        bool value;const char *output=text(j,"output");if(!fields(j,"type,id,action,controller_epoch,output,value")||!boolean(j,"value",&value)||(!same(output,"spindle")&&!same(output,"coolant"))||!quiet(&r)||r.control.program_active||p4_ui_manual_busy(s))return fail(error,PIPNC_DIAG_UI_OUTPUT_QUIET_REQUIRED);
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
        P4UiManual *m=touch_by_token(s,text(j,"token"));
        const uint64_t grant=grant_until(s,j,now);
        double age;
        if(!fields(j,"type,id,action,controller_epoch,token,ticket,age_ms")||!m||!m->coasting||
           !active_touch(m,&r)||
           !grant||!number(j,"age_ms",0,80,&age)||m->wheel_grip>=SAFE_INTEGER)return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
        if(!m->handwheel){
            if(!brake_touch(s,&r,m,now,error))return false;
            m->coasting=m->released=false;m->coast_until_us=m->input_until_us=0;
            m->desired_velocity=0.;m->stopping=true;
            return true;
        }
        const uint64_t until=touch_deadline(now,grant,age);
        return wheel_send(s,&r,P4_WHEEL_TRACK,m->wheel_grip+1,0.,0.,until,until,error);
    }
    if(same(action,"home")){if(!fields(j,"type,id,action,controller_epoch")||r.control.mode==P4_CONTROL_JOG||p4_ui_manual_busy(s))return fail(error,PIPNC_DIAG_UI_HOME_CONTACT_ACTIVE);P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_HOME,.axis=-1};return send(s,&request,false,error);}
    if(same(action,"jog_start"))return jog_start(s,j,&r,now,error);
    if(same(action,"touch_begin")){
        const int a=axis(j);const char *token=text(j,"token");const bool xy=same(text(j,"axis"),"XY");
        const char *mode=text(j,"drive_mode");
        const bool wheel=same(mode,"handwheel");
        P4UiManual *m=wheel?&s->manual:touch_slot(s,a==2?P4_UI_TOUCH_Z:P4_UI_TOUCH_XY);
        if(!fields(j,"type,id,action,controller_epoch,axis,token,ticket,drive_mode,p,v,d,f")||(a<0&&!xy)||!token_valid(token)||
           used(s,token)||p4_ui_jog_busy(s)||!m||m->kind!=P4_UI_MANUAL_NONE||
           (wheel?(p4_ui_touch_busy(s)||!held(&r)):
            (s->manual.handwheel||!touch_axes_held(&r,xy?3U:1U<<a))))
            return fail(error,PIPNC_DIAG_UI_NEW_CONTACT_REQUIRED);
        double p=0.,v=1.,d=0.,filter_ms=0.;
        if(!grant_until(s,j,now))return fail(error,PIPNC_DIAG_UI_TOUCH_GRANT_EXPIRED);
        if(wheel?(xy||!number(j,"p",0.,P4_WHEEL_P_MAX,&p)||!number(j,"v",0.,P4_WHEEL_V_MAX,&v)||
                (get(j,"d")&&!number(j,"d",0.,P4_WHEEL_D_MAX,&d))||
                (get(j,"f")&&!number(j,"f",0.,P4_WHEEL_FILTER_MAX_MS,&filter_ms))):
            (!same(mode,"velocity")||get(j,"p")||get(j,"v")||get(j,"d")||get(j,"f")))return fail(error,PIPNC_DIAG_UI_TOUCH_SCHEMA);
        *m=(P4UiManual){.kind=P4_UI_MANUAL_TOUCH,.axis=a,.handwheel=wheel,.xy=xy,.wheel_grip=1,
            .wheel_p=p,.wheel_v=v,.wheel_d=d,.wheel_filter_ms=filter_ms};
        snprintf(m->token,sizeof(m->token),"%s",token);
        return true;
    }
    if(same(action,"move")){
        int a=axis(j);double direction,distance,speed;P4MachineSettings machine;p4_runtime_machine(&machine);
        if(!fields(j,"type,id,action,controller_epoch,axis,direction,distance,speed,acceleration,deceleration")||a<0||p4_ui_manual_busy(s)||!held(&r)||!number(j,"direction",-1,1,&direction)||(direction!=1.&&direction!=-1.)||!number(j,"distance",.001,1000,&distance)||!number(j,"speed",.1,machine.axis[a].max_speed,&speed))return fail(error,PIPNC_DIAG_UI_MOVE_PARAMETERS);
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
        if(!p4_ui_direction_allowed(&machine,&r,a,direction>0?1:-1)||!work_limits_target_allowed((double)lo,(double)hi,(double)r.control.position_count[a],(double)target))return fail_axis(error,PIPNC_DIAG_UI_MOVE_TARGET_LIMIT,a);
        P4ControlRequest request={.epoch=s->epoch,.mode=P4_CONTROL_ABSOLUTE,.axis=a,.target_count=target,.speed_mm_s=speed,.acceleration=acceleration,.deceleration=deceleration,.aux_mask=r.control.output.aux_mask};return send(s,&request,false,error);
    }
    return fail(error,PIPNC_DIAG_UI_ACTION_UNSUPPORTED);
}
