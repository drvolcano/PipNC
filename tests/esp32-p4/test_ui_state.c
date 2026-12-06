/* Actual CPU0 projection, public synthetic snapshots only. No SDK or I/O beyond
 * reading the checked-in nonsecret Machine.example.ini/POS.example.ini pair. Link with
 * p4_ui_state.c, p4_settings.c and the actual cJSON.c; not p4_ui_commands.c.
 * The pure owner-authority query is stubbed explicitly below. */
#include "../../src/firmware/main/p4_ui_state.h"
#include "p4_assets.h"
#include "fixture_machine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks,owned_queries;
static bool actual_owned=true;
#define CHECK(condition) do{++checks;assert(condition);}while(0)
bool p4_ui_commands_owned(const P4UiSession *session){++owned_queries;return session&&actual_owned;}
const char *p4_assets_source_sha256(void){return "1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef";}

static const cJSON *get(const cJSON *o,const char *path){
    const char *p=path;
    while(o&&*p){char key[80];size_t n=strcspn(p,".");CHECK(n<sizeof(key));memcpy(key,p,n);key[n]=0;o=cJSON_GetObjectItemCaseSensitive(o,key);p+=n;if(*p)++p;}
    if(!o)fprintf(stderr,"missing state path: %s\n",path);
    CHECK(o!=NULL);return o;
}
static void truth(const cJSON *o,const char *key,bool value){const cJSON *v=get(o,key);CHECK(cJSON_IsBool(v));if(cJSON_IsTrue(v)!=value)fprintf(stderr,"%s actual %d expected %d\n",key,cJSON_IsTrue(v),value);CHECK(cJSON_IsTrue(v)==value);}
static void numeric(const cJSON *o,const char *key,double value){const cJSON *v=get(o,key);CHECK(cJSON_IsNumber(v));if(v->valuedouble!=value)fprintf(stderr,"%s actual %.17g expected %.17g\n",key,v->valuedouble,value);CHECK(v->valuedouble==value);}
static void nil(const cJSON *o,const char *key){const cJSON *v=get(o,key);if(!cJSON_IsNull(v))fprintf(stderr,"Expected null at %s, type %d\n",key,v->type);CHECK(cJSON_IsNull(v));}
static void equals(const cJSON *o,const char *key,const char *value){const cJSON *v=get(o,key);if(!cJSON_IsString(v))fprintf(stderr,"Expected text at %s, type %d\n",key,v->type);CHECK(cJSON_IsString(v));CHECK(!strcmp(v->valuestring,value));}
static void coded(const cJSON *o,const char *key,P4MessageId id){char path[160];snprintf(path,sizeof(path),"%s.id",key);numeric(o,path,id);snprintf(path,sizeof(path),"%s.params",key);CHECK(cJSON_IsObject(get(o,path)));}
static void put16(uint8_t *out,uint16_t value){out[0]=(uint8_t)value;out[1]=(uint8_t)(value>>8);}
static cJSON *state(const P4RuntimeSnapshot *r,const P4MachineSettings *m,const P4UiSession *s){cJSON *o=p4_ui_state(r,m,s,43,1000000,"synthetic-http-context");CHECK(o);return o;}

static P4MachineSettings fixture(const char *filename){
    char error[192];P4MachineSettings m;CHECK(p4_test_machine_fixture(&m,filename,error,sizeof(error)));
    const char *workspace="[pos]\nversion=1\nsections=15\n[position.A]\nx_mm=100.12345678901235\ny_mm=200.25\nz_mm=100.5\n"
        "[position.B]\nx_mm=50.12345\ny_mm=60.12345\nz_mm=80.12345\n"
        "[position.C]\nx_mm=350.12345\ny_mm=400.12345\nz_mm=125\n"
        "[workspace]\nselected_x=1\nselected_y=1\nselected_z=1\n"
        "min_slot_x=2\nmin_slot_y=2\nmin_slot_z=2\nmax_slot_x=3\nmax_slot_y=3\nmax_slot_z=3\nlimits_enabled=1\nz_guard=1\n";
    /* Keep the actual drive/XYZ profile and merge a synthetic POS through the
     * same parser used for the separate file. */
    PipNcDiagnostic diagnostic={0};CHECK(p4_pos_settings_parse(&m,&m,workspace,strlen(workspace),&diagnostic));CHECK(m.motion_config_valid);return m;
}
static P4RuntimeSnapshot runtime(const P4MachineSettings *m){
    P4RuntimeSnapshot r={0};r.mode=P4_RUNNING;r.core_state=P4_CORE_RUN;r.boot_verified=r.control_configured=r.shadow_passed=r.owner_active=r.ethernet_ready=r.machine_config_valid=true;r.controller_epoch=17;r.stored_limits_revision=9;
    P4MasterSnapshot *b=&r.master;b->state=P4_MASTER_OPERATIONAL;b->opened=b->mapped=b->link_up=b->inputs_valid=true;b->sample_time_us=1000000;b->discovered_slaves=6;b->last_wkc=b->expected_wkc=12;b->aggregate_al_state=8;b->di_valid=true;b->digital_inputs=0xa5;b->reference_inputs=5;b->sdo_writes_ok=30;b->sdo_readbacks_ok=219;b->cycles=1234;b->wc_incomplete_cycles=4;b->max_late_us=13;
    b->outputs[0]=P4_MASTER_ALIVE_MASK;
    const uint32_t products[]={0x044c2c52,0x03fa3052,0x07d83052,0x1b813052,0x1b813052,0x1b813052};
    for(unsigned a=0;a<6;a++){b->slaves[a].al_state=8;b->slaves[a].revision=100+a;b->slaves[a].vendor_id=2;b->slaves[a].product_code=products[a];}
    const double position[3]={100.,200.,125.};P4ControlSnapshot *c=&r.control;c->epoch=17;c->sample_us=1000000;c->configured=true;c->reference_mask=c->enable_mask=7;c->mode=P4_CONTROL_HOLD;c->axis=-1;c->fault_axis=-1;c->finished=true;c->limits_revision=9;c->work_enabled=true;c->work_limits.revision=9;c->work_limits.z_guard=true;
    for(unsigned a=0;a<3;a++){
        c->position_count[a]=(int64_t)llround(position[a]*m->axis[a].counts_per_mm);c->target_count[a]=c->position_count[a];c->origin_count[a]=-(int64_t)(10*m->axis[a].counts_per_mm);c->raw_count[a]=c->position_count[a]+c->origin_count[a];
        c->work_limits.min_count[a]=m->workspace.min_count[a];c->work_limits.max_count[a]=m->workspace.max_count[a];
        put16(b->outputs+1+8*a+4,5);b->drives[a].status_word=3;b->drives[a].encoder_status=(uint16_t)(0x8000+a);b->drives[a].counter_raw=(uint16_t)(1000+a);b->drives[a].latch_raw=(uint16_t)(2000+a);
    }
    return r;
}
static P4UiSession session(void){P4UiSession s={0};s.authenticated=s.ready=true;s.epoch=17;s.view=P4_UI_VIEW_CAT;s.view_id=1;strcpy(s.owner_token,"DO-NOT-SERIALIZE-OWNER");strcpy(s.manual.token,"DO-NOT-SERIALIZE-GESTURE");return s;}

static void basic(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m),before=r;P4UiSession s=session();s.view=P4_UI_VIEW_POS;P4UiSession old=s;P4MachineSettings config=*m;
    cJSON *o=state(&r,m,&s);equals(o,"type","state");numeric(o,"seq",43);truth(o,"hardware_connected",true);equals(o,"mode","live");
    equals(o,"controller.id","ethercat");equals(o,"controller.runtime","esp32-p4");equals(o,"controller.epoch","p4-0000000000000011");numeric(o,"controller.heartbeat_ms",50);numeric(o,"controller.fresh_ms",250);numeric(o,"controller.request_timeout_ms",150000);numeric(o,"controller.ui_version",12);truth(o,"controller.ui_version_mismatch",false);truth(o,"controller.motion_locked",false);
    equals(o,"controller.gui_revision",p4_assets_source_sha256());
    const char *obsolete[]={"options","can_select","switching"};for(unsigned i=0;i<3;i++)CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"controller"),obsolete[i]));
    CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"controller.diagnostics"),"switch_ready"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"controller.diagnostics"),"switch_reasons"));
    equals(o,"controller.request_url","/api/ui-request");equals(o,"controller.request_token","synthetic-http-context");CHECK(cJSON_GetArraySize(get(o,"controller.bulk_commands"))==7);CHECK(!cJSON_GetObjectItemCaseSensitive(o,"manual_input"));
    const char *commands[]={"program_pause","program_resume","program_abort","program_override"};
    const cJSON *command_requests=get(o,"controller.command_requests");CHECK(cJSON_GetArraySize(command_requests)==4);
    for(unsigned i=0;i<4;i++){const cJSON *entry=cJSON_GetArrayItem(command_requests,(int)i);CHECK(cJSON_IsString(entry)&&!strcmp(entry->valuestring,commands[i]));}
    truth(o,"can_control",true);truth(o,"control_available",false);truth(o,"busy",false);nil(o,"operation");equals(o,"coordinate_frame","operator-xyz-v1");
    numeric(o,"absolute.X",100);numeric(o,"absolute.Y",200);numeric(o,"absolute.Z",125);
    truth(o,"referenced.X",true);truth(o,"referenced.Y",true);truth(o,"referenced.Z",true);
    P4HmiStatus image;
    cJSON *hmi=p4_ui_hmi_state(&r,m,&s,43,1000000,"synthetic-http-context",NULL,&image);
    CHECK(hmi&&!cJSON_GetObjectItemCaseSensitive(hmi,"absolute"));
    CHECK(image.bytes[P4_HMI_REFERENCED]==7&&image.bytes[P4_HMI_STEP]==P4_PHASE_IDLE);
    CHECK((image.bytes[P4_HMI_FLAGS]&0x4f)==0x47);
    for(unsigned a=0;a<3;a++){
        CHECK(p4_hmi_get(image.bytes+P4_HMI_POSITION+8*a,8)==(uint64_t)r.control.position_count[a]);
        CHECK(p4_hmi_get(image.bytes+P4_HMI_WORK_OFFSET+8*a,8)==(uint64_t)m->workspace.offset_count[a]);
        CHECK(p4_hmi_get(image.bytes+P4_HMI_COUNTS_PER_MM+4*a,4)==m->axis[a].counts_per_mm);
    }
    const cJSON *permission=get(o,"controller.permissions")->child;unsigned index=0;
    for(;permission;permission=permission->next,index++){
        const cJSON *reason=get(permission,"reason");
        CHECK(p4_hmi_get(image.bytes+P4_HMI_REASONS+2*index,2)==(uint64_t)(cJSON_IsNull(reason)?0:get(reason,"id")->valueint));
        CHECK(((p4_hmi_get(image.bytes+P4_HMI_PERMISSIONS,4)>>index)&1)==cJSON_IsTrue(get(permission,"allowed")));
    }
    CHECK(index==31);cJSON_Delete(hmi);
    for(unsigned a=0;a<3;a++){char key[64];snprintf(key,sizeof(key),"work_offset.%c",'X'+a);numeric(o,key,(double)m->workspace.offset_count[a]/m->axis[a].counts_per_mm);snprintf(key,sizeof(key),"relative.%c",'X'+a);numeric(o,key,(double)(r.control.position_count[a]-m->workspace.offset_count[a])/m->axis[a].counts_per_mm);}
    numeric(o,"position_slots.A.X",m->position[0].requested_mm[0]);equals(o,"slot_zeros.X","A");equals(o,"slot_limits.X.min.slot","B");numeric(o,"slot_limits.X.min.position",m->position[1].requested_mm[0]);
    truth(o,"motion_limits_ready",true);truth(o,"pos_limits.confirmed",true);numeric(o,"pos_limits.revision",9);numeric(o,"pos_limits.ack_revision",9);truth(o,"pos_limits.pending",false);truth(o,"slot_z_blocked",false);
    const cJSON *pair=cJSON_GetArrayItem(get(o,"pos_limits.stored"),0);CHECK(cJSON_GetArrayItem(pair,0)->valuedouble==(double)m->workspace.min_count[0]/m->axis[0].counts_per_mm);
    truth(o,"capabilities.park",false);truth(o,"capabilities.probe",false);truth(o,"capabilities.tool_change",false);CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"capabilities"),"usb"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"capabilities"),"pico_bob"));truth(o,"capabilities.manual_unreferenced",false);truth(o,"capabilities.home",true);truth(o,"capabilities.touch_distance",true);
    cJSON_Delete(o);s.view=P4_UI_VIEW_CAT;o=state(&r,m,&s);
    const char *core_only[]={"timing","period_us","max_late_us","overruns"};for(unsigned i=0;i<sizeof(core_only)/sizeof(*core_only);i++)CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),core_only[i]));
    CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"realtime_kernel"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"fifo"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"mlock"));
    CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"participants"));const cJSON *slaves=get(o,"ethercat.slaves");CHECK(cJSON_GetArraySize(slaves)==6);
    for(unsigned a=0;a<6;a++){const cJSON *slave=cJSON_GetArrayItem(slaves,(int)a);numeric(slave,"revision",100+a);numeric(slave,"vendor_id",r.master.slaves[a].vendor_id);numeric(slave,"product_code",r.master.slaves[a].product_code);}
    const cJSON *signals=get(o,"monitor.signals");CHECK(cJSON_GetArraySize(signals)==3);
    for(unsigned a=0;a<3;a++){char id[32];snprintf(id,sizeof(id),"ethercat-ref-%c",'X'+a);const cJSON *signal=cJSON_GetArrayItem(signals,(int)a);CHECK(cJSON_GetArraySize(signal)==2);equals(signal,"id",id);truth(signal,"value",a!=1);}
    numeric(o,"ethercat.state",P4_MASTER_OPERATIONAL);numeric(o,"ethercat.di",0xa5);truth(o,"ethercat.di_valid",true);numeric(o,"ethercat.working_counter",12);numeric(o,"ethercat.expected_working_counter",12);numeric(o,"ethercat.reference_inputs",5);CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"reference_mask"));
    for(unsigned a=0;a<3;a++){const cJSON *drive=cJSON_GetArrayItem(slaves,(int)a+3);numeric(drive,"counter",1000+a);numeric(drive,"latch",2000+a);numeric(drive,"control",5);numeric(drive,"velocity",0);numeric(drive,"run_current_ma",m->run_current_ma);CHECK(!cJSON_GetObjectItemCaseSensitive(drive,"kv"));}
    equals(o,"touch.drive_mode","velocity");truth(o,"touch.inertia_enabled",true);
    truth(o,"touch.coasting",false);truth(o,"touch.stationary",true);
    cJSON_Delete(o);s.view=P4_UI_VIEW_CODE;o=state(&r,m,&s);
    cJSON *program=p4_ui_state_program(&r,m,&s,1000000);CHECK(program);CHECK(cJSON_Compare(program,get(o,"program"),true));cJSON_Delete(program);
    char *raw=cJSON_PrintUnformatted(o);CHECK(raw);CHECK(!strstr(raw,"DO-NOT-SERIALIZE"));CHECK(!strstr(raw,"password"));CHECK(!strstr(raw,"admin_key"));cJSON_free(raw);cJSON_Delete(o);
    CHECK(!memcmp(&before,&r,sizeof(r)));old.view=P4_UI_VIEW_CODE;CHECK(!memcmp(&old,&s,sizeof(s)));CHECK(!memcmp(&config,m,sizeof(*m)));
    o=p4_ui_state(&r,m,&s,1,1000000,NULL);CHECK(o);CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"controller"),"request_url"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"controller"),"request_token"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"controller"),"bulk_commands"));CHECK(cJSON_GetArraySize(get(o,"controller.command_requests"))==4);cJSON_Delete(o);
}

static void manual_direction_blocks(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();
    for(unsigned a=0;a<3;a++)
        r.control.position_count[a]=m->workspace.min_count[a]+(m->workspace.max_count[a]-m->workspace.min_count[a])/2;
    /* A planned stop on the face cannot block the operator before arrival. */
    r.control.target_count[0]=m->workspace.max_count[0];
    cJSON *out=state(&r,m,&s);numeric(out,"direction_block_mask",0);cJSON_Delete(out);
    for(unsigned a=0;a<3;a++){
        const int64_t inside=r.control.position_count[a];
        r.control.position_count[a]=m->workspace.min_count[a]+1;
        out=state(&r,m,&s);numeric(out,"direction_block_mask",1U<<(2*a));cJSON_Delete(out);
        r.control.position_count[a]=m->workspace.max_count[a]-2;
        out=state(&r,m,&s);numeric(out,"direction_block_mask",0);cJSON_Delete(out);
        r.control.position_count[a]=m->workspace.max_count[a]-1;
        P4HmiStatus image;
        out=p4_ui_hmi_state(&r,m,&s,43,1000000,NULL,NULL,&image);
        CHECK(out&&image.bytes[P4_HMI_DIRECTION_BLOCKS]==(1U<<(2*a+1)));
        CHECK(!cJSON_GetObjectItemCaseSensitive(out,"direction_block_mask"));cJSON_Delete(out);
        r.control.position_count[a]=inside;
    }
    r.control.position_count[0]=m->workspace.max_count[0]+1;
    out=state(&r,m,&s);numeric(out,"direction_block_mask",(1U<<1)|(1U<<4));cJSON_Delete(out);
    r.workspace_pending=true;
    out=state(&r,m,&s);numeric(out,"direction_block_mask",0);cJSON_Delete(out);
    r.workspace_pending=false;r.control.sample_us=1;
    out=state(&r,m,&s);numeric(out,"direction_block_mask",0);cJSON_Delete(out);
}
static void ui_version_and_raw_identity(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.ui_version_mismatch=true;
    unsigned prior=owned_queries;cJSON *o=state(&r,m,&s);truth(o,"can_control",false);truth(o,"control_available",false);CHECK(owned_queries==prior);
    truth(o,"controller.ui_version_mismatch",true);equals(o,"controller.diagnostics.state","warning");coded(o,"controller.diagnostics.detail",P4_MSG_UI_VERSION);
    truth(o,"hardware_connected",true);truth(o,"referenced.X",true);truth(o,"capabilities.recover",false);nil(o,"operation");numeric(o,"absolute.Z",125);cJSON_Delete(o);
    r.runtime_error=p4_message(P4_MSG_RUNTIME_FAULT);r.mode=P4_FAULT;o=state(&r,m,&s);equals(o,"controller.diagnostics.state","fault");coded(o,"controller.diagnostics.detail",P4_MSG_RUNTIME_FAULT);truth(o,"capabilities.recover",true);cJSON_Delete(o);
    r=runtime(m);s=session();r.master.slaves[1].vendor_id=999;r.master.slaves[1].product_code=123;r.master.discovered_slaves=4;r.master.aggregate_al_state=4;
    o=state(&r,m,&s);numeric(o,"ethercat.responding",4);const cJSON *slave=cJSON_GetArrayItem(get(o,"ethercat.slaves"),1);numeric(slave,"vendor_id",999);numeric(slave,"product_code",123);numeric(slave,"al_state",8);
    truth(o,"hardware_connected",false);nil(o,"ethercat.di");nil(cJSON_GetArrayItem(get(o,"monitor.signals"),0),"value");cJSON_Delete(o);
}

static void admission_and_motion_readiness(const P4MachineSettings *m){
    P4UiSession s=session();actual_owned=false;
    /* Maintenance ownership is independent of OP, reference and the optional
     * manually started diagnostic. */
    for(unsigned mode=P4_IDLE;mode<=P4_SHADOW;mode++){
        P4RuntimeSnapshot r=runtime(m);r.mode=(P4Mode)mode;r.owner_active=false;r.shadow_passed=false;r.maintenance_available=true;
        r.master.state=P4_MASTER_STOPPED;r.master.opened=r.master.inputs_valid=false;
        r.control.reference_mask=r.control.enable_mask=0;
        cJSON *o=state(&r,m,&s);
        numeric(o,"controller.runtime_mode",mode);
        truth(o,"control_available",true);
        truth(o,"can_control",false);truth(o,"hardware_connected",false);truth(o,"controller.motion_ready",false);
        cJSON_Delete(o);r.maintenance_available=false;o=state(&r,m,&s);truth(o,"control_available",false);cJSON_Delete(o);
    }
    for(unsigned invalid=0;invalid<12;invalid++){
        P4RuntimeSnapshot r=runtime(m);r.mode=P4_IDLE;r.owner_active=false;r.maintenance_available=invalid<6;P4UiSession candidate=s;
        switch(invalid){
            case 0:candidate.authenticated=false;break;case 1:candidate.observer=true;break;
            case 2:candidate.ready=false;break;case 3:candidate.ui_version_mismatch=true;break;
            case 4:candidate.epoch++;break;case 5:candidate.epoch=r.controller_epoch=0;break;
            case 6:r.boot_verified=false;break;case 7:r.owner_active=true;break;
            case 8:r.shadow_active=true;break;case 9:r.benchmark_active=true;break;
            case 10:r.nc_config_saving=true;break;
            case 11:r.workspace_pending=true;r.control_configured=false;break;
        }
        cJSON *o=state(&r,m,&candidate);truth(o,"control_available",false);truth(o,"can_control",false);cJSON_Delete(o);
    }
    P4RuntimeSnapshot r=runtime(m);r.owner_active=false;
    cJSON *o=state(&r,m,NULL);truth(o,"control_available",false);truth(o,"can_control",false);
    truth(o,"controller.motion_ready",true);cJSON_Delete(o);
    /* Motion readiness describes native controller state, not ownership,
     * reference completion or whether another program occupies the actor. */
    r.control.reference_mask=r.control.enable_mask=0;r.program_ready=r.program_preparing=true;
    r.control.program_active=r.control.program_attached=true;
    o=state(&r,m,&s);truth(o,"controller.motion_ready",true);truth(o,"can_control",false);cJSON_Delete(o);
    for(unsigned invalid=0;invalid<16;invalid++){
        r=runtime(m);
        switch(invalid){
            case 0:r.master.link_up=false;break;case 1:r.master.sample_time_us=749999;break;
            case 2:r.control.sample_us=749999;break;case 3:r.control.epoch++;break;
            case 4:r.control_configured=false;break;case 5:r.control.configured=false;break;
            case 6:r.boot_verified=false;break;case 7:r.mode=P4_FAULT;break;
            case 8:r.control.fault=true;break;case 9:r.master.drives[0].status_word|=8;break;
            case 10:r.workspace_pending=true;break;case 11:r.workspace_error=pipnc_diagnostic(PIPNC_DIAG_RUNTIME_21100);break;
            case 12:r.stored_limits_revision=0;break;case 13:r.control.limits_revision++;break;
            case 14:r.master.fault=P4_MASTER_FAULT_WKC;break;
            case 15:r.nc_config_saving=true;break;
        }
        o=state(&r,m,&s);truth(o,"controller.motion_ready",false);cJSON_Delete(o);
    }
    P4MachineSettings drive_only;PipNcDiagnostic error={0};
    CHECK(p4_machine_settings_parse(&drive_only,"[drive]\n",8,&error));
    r=runtime(m);o=state(&r,&drive_only,&s);truth(o,"controller.motion_ready",false);cJSON_Delete(o);
    /* A genuine owner is still the owner while STOPPED or UPDATING; losing
     * process data is never a synthetic owner release or control acquisition. */
    actual_owned=true;r=runtime(m);r.mode=P4_UPDATING;
    r.master.state=P4_MASTER_STOPPED;r.master.opened=r.master.inputs_valid=false;
    o=state(&r,m,&s);truth(o,"can_control",true);truth(o,"control_available",false);
    truth(o,"controller.motion_ready",false);truth(o,"hardware_connected",false);cJSON_Delete(o);
}

static void invalid_process(const P4MachineSettings *m){
    for(unsigned bad=0;bad<15;bad++){
        P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();uint64_t now=1000000;
        switch(bad){case 0:r.ethernet_ready=false;break;case 1:r.master.opened=false;break;case 2:r.master.mapped=false;break;case 3:r.master.link_up=false;break;case 4:r.master.inputs_valid=false;break;case 5:r.master.state=P4_MASTER_SAFEOP;break;case 6:r.master.fault=P4_MASTER_FAULT_WKC;break;case 7:r.master.discovered_slaves=5;break;case 8:r.master.last_wkc=11;break;case 9:r.master.aggregate_al_state=4;break;case 10:r.master.sample_time_us=0;break;case 11:now=1250001;break;case 12:r.master.sample_time_us=1000001;break;case 13:r.control.epoch++;break;case 14:r.control.sample_us=0;break;}
        cJSON *o=p4_ui_state(&r,m,&s,1,now,NULL);CHECK(o);truth(o,"hardware_connected",bad>=13);nil(o,"absolute.X");truth(o,"referenced.X",false);
        if(bad<13){nil(o,"ethercat.di");truth(o,"ethercat.di_valid",false);nil(cJSON_GetArrayItem(get(o,"monitor.signals"),0),"value");}
        cJSON_Delete(o);
    }
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();r.master.state=P4_MASTER_STOPPED;r.master.mapped=false;r.master.opened=false;r.control_configured=false;r.control.configured=false;r.master.sdo_writes_ok=r.master.sdo_readbacks_ok=0;
    cJSON *o=state(&r,m,&s);truth(o,"hardware_connected",false);const cJSON *drive=cJSON_GetArrayItem(get(o,"ethercat.slaves"),3);nil(drive,"run_current_ma");nil(drive,"nominal_supply_mV");CHECK(!cJSON_GetObjectItemCaseSensitive(drive,"kv"));cJSON_Delete(o);
    P4MachineSettings drive_only;PipNcDiagnostic error={0};CHECK(p4_machine_settings_parse(&drive_only,"[drive]\n",8,&error));o=state(&r,&drive_only,&s);truth(o,"capabilities.home",false);truth(o,"capabilities.program_execution",false);nil(o,"home_position.X");nil(o,"axis_max_speed.X");CHECK(cJSON_GetArraySize(get(o,"capabilities.axes"))==0);cJSON_Delete(o);
}

static void stopped_and_transition_diagnostics(const P4MachineSettings *m){
    P4UiSession s=session();P4RuntimeSnapshot r=runtime(m);
    r.master.state=P4_MASTER_STOPPED;r.master.opened=r.master.inputs_valid=false;
    r.mode=P4_IDLE;
    cJSON *o=state(&r,m,&s);equals(o,"controller.diagnostics.state","stopped");
    nil(o,"controller.diagnostics.detail");truth(o,"hardware_connected",false);
    truth(o,"controller.motion_ready",false);truth(o,"capabilities.recover",false);cJSON_Delete(o);
    const P4Mode transitions[]={P4_BOOTCHECK,P4_STARTING,P4_STOPPING,P4_CONFIGURING,P4_UPDATING,P4_RECOVERING};
    for(unsigned i=0;i<sizeof(transitions)/sizeof(*transitions);i++){
        r.mode=transitions[i];o=state(&r,m,&s);equals(o,"controller.diagnostics.state","busy");
        truth(o,"hardware_connected",false);truth(o,"capabilities.recover",false);cJSON_Delete(o);
    }
    r.mode=P4_SHADOW;r.shadow_active=true;r.shadow_passed=false;
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","busy");truth(o,"hardware_connected",false);cJSON_Delete(o);
    r.shadow_active=false;r.mode=P4_BENCHMARK;r.benchmark_active=true;
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","busy");truth(o,"hardware_connected",false);cJSON_Delete(o);
    /* Missing PDOs in RUNNING are abnormal, but projection severity must not
     * invent a native fault latch or a recovery capability. */
    r.mode=P4_RUNNING;r.benchmark_active=false;r.shadow_passed=true;
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","fault");
    coded(o,"controller.diagnostics.detail",P4_MSG_PROCESS_DATA_MISSING);
    truth(o,"capabilities.recover",false);truth(o,"controller.motion_ready",false);cJSON_Delete(o);
    s.ui_version_mismatch=true;
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","warning");
    coded(o,"controller.diagnostics.detail",P4_MSG_UI_VERSION);cJSON_Delete(o);
    r.mode=P4_CONFIGURING;r.control.fault=true;r.control.error=p4_message(P4_MSG_CONTROL_DRIVE);
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","fault");
    coded(o,"controller.diagnostics.detail",P4_MSG_CONTROL_DRIVE);truth(o,"capabilities.recover",true);cJSON_Delete(o);
}

static void ownership_touch_limits(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_POS;
    for(unsigned i=0;i<5;i++){P4UiSession candidate=s;actual_owned=i!=0;if(i==1)candidate.authenticated=false;if(i==2)candidate.observer=true;if(i==3)candidate.ready=false;if(i==4)candidate.epoch++;unsigned before=owned_queries;cJSON *o=state(&r,m,&candidate);truth(o,"can_control",false);if(i)CHECK(owned_queries==before);cJSON_Delete(o);}actual_owned=true;
    s.manual.kind=P4_UI_MANUAL_TOUCH;s.manual.axis=2;s.manual.desired_velocity=-3.;s.manual.sequence=19;
    cJSON *o=state(&r,m,&s);truth(o,"busy",true);equals(o,"operation","touch");truth(o,"touch.active",true);truth(o,"touch.input_active",true);equals(o,"touch.axis","Z");truth(o,"touch.stationary",true);numeric(o,"touch.target_velocity_mm_s",-3);cJSON_Delete(o);
    r.control.planned_velocity[2]=-2.;o=state(&r,m,&s);truth(o,"touch.stationary",false);cJSON_Delete(o);r.control.planned_velocity[2]=0.;
    s.manual.released=true;s.manual.started=true;o=state(&r,m,&s);truth(o,"touch.input_active",false);cJSON_Delete(o);
    s.manual.kind=P4_UI_MANUAL_NONE;r.workspace_pending=true;o=state(&r,m,&s);truth(o,"motion_limits_ready",false);truth(o,"pos_limits.pending",true);cJSON_Delete(o);
    r.workspace_pending=false;r.control.limits_revision=8;o=state(&r,m,&s);truth(o,"pos_limits.confirmed",false);numeric(o,"pos_limits.ack_revision",8);cJSON_Delete(o);
    r.control.limits_revision=9;r.workspace_error=pipnc_diagnostic(PIPNC_DIAG_RUNTIME_21100);o=state(&r,m,&s);truth(o,"pos_limits.confirmed",false);numeric(o,"pos_limits.error.id",PIPNC_DIAG_RUNTIME_21100);cJSON_Delete(o);
    pipnc_diagnostic_clear(&r.workspace_error);r.control.position_count[0]=m->workspace.min_count[0]-1;o=state(&r,m,&s);truth(o,"slot_z_blocked",true);cJSON_Delete(o);
    r.master.outputs[0]=P4_MASTER_ALIVE_MASK;o=state(&r,m,&s);truth(o,"spindle",false);truth(o,"coolant",false);numeric(o,"ethercat.do",1);cJSON_Delete(o);
    r.master.outputs[0]=7;o=state(&r,m,&s);truth(o,"spindle",true);truth(o,"coolant",true);numeric(o,"ethercat.do",7);cJSON_Delete(o);
    r.master.drives[0].status_word=11;o=state(&r,m,&s);equals(o,"controller.diagnostics.state","fault");truth(o,"capabilities.recover",true);truth(o,"hardware_connected",true);cJSON_Delete(o);
    r.master.drives[0].status_word=3;s.view=P4_UI_VIEW_CORE;r.shadow_passed=false;o=state(&r,m,&s);equals(o,"controller.diagnostics.state","ready");nil(o,"controller.diagnostics.detail");truth(o,"controller.motion_ready",true);truth(o,"core.shadow_passed",false);cJSON_Delete(o);r.shadow_passed=true;
    r.master.drives[0].status_word=3;r.mode=P4_RECOVERING;r.master.recovery_active=true;r.master.recovery_phase=P4_PHASE_PULSE;o=state(&r,m,&s);equals(o,"operation","recover");truth(o,"core.recovery_active",true);numeric(o,"core.recovery_phase",P4_PHASE_PULSE);truth(o,"capabilities.recover_available",false);cJSON_Delete(o);
}
static void concurrent_manual(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);
    P4UiSession s=session();
    r.control.mode=P4_CONTROL_JOG;
    r.control.jog_mask=3;
    r.control.finished=false;
    r.control.output_velocity[0]=3.;
    r.control.output_velocity[1]=-4.;
    strcpy(s.jog[0].token,"contact-x");
    strcpy(s.jog[1].token,"contact-y");
    cJSON *o=state(&r,m,&s);
    equals(o,"operation","jog");
    truth(o,"controller.permissions.jog.allowed",true);
    truth(o,"controller.permissions.touch.allowed",false);
    numeric(o,"jog_mask",3);
    cJSON_Delete(o);
    P4HmiStatus image;
    o=p4_ui_hmi_state(&r,m,&s,43,1000000,"synthetic-http-context",NULL,&image);
    CHECK(o&&image.bytes[P4_HMI_JOG_MASK]==3);
    cJSON_Delete(o);

    r.control.jog_touch=true;
    memset(s.jog,0,sizeof(s.jog));
    s.manual=(P4UiManual){.kind=P4_UI_MANUAL_TOUCH,.axis=-1,.xy=true,.started=true,.released=true,
        .coasting=true,.coast_until_us=1100000,.desired_xy={3.,-4.}};
    o=state(&r,m,&s);
    equals(o,"operation","touch");
    equals(o,"touch.axis","XY");
    truth(o,"touch.active",true);
    truth(o,"touch.input_active",false);
    truth(o,"touch.coasting",true);
    numeric(o,"touch.velocity_mm_s",5.);
    numeric(o,"touch.target_velocity_mm_s",5.);
    truth(o,"controller.permissions.touch.allowed",true);
    truth(o,"controller.permissions.jog.allowed",false);
    cJSON_Delete(o);
    o=state(&r,m,NULL);
    equals(o,"operation","touch");
    equals(o,"touch.axis","XY");
    truth(o,"touch.input_active",false);
    numeric(o,"touch.velocity_mm_s",5.);
    cJSON_Delete(o);

    r.control.jog_mask=7;
    r.control.output_velocity[2]=-2.;
    s.touch_z=(P4UiManual){.kind=P4_UI_MANUAL_TOUCH,.axis=2,.started=true,.desired_velocity=-2.};
    o=state(&r,m,&s);
    equals(o,"touch.axis","XYZ");
    truth(o,"touch.input_active",true);
    equals(o,"touch.pads.xy.axis","XY");
    truth(o,"touch.pads.xy.input_active",false);
    truth(o,"touch.pads.xy.coasting",true);
    numeric(o,"touch.pads.xy.velocity_mm_s",5.);
    equals(o,"touch.pads.z.axis","Z");
    truth(o,"touch.pads.z.input_active",true);
    truth(o,"touch.pads.z.coasting",false);
    numeric(o,"touch.pads.z.target_velocity_mm_s",-2.);
    truth(o,"controller.permissions.touch.allowed",true);
    truth(o,"controller.permissions.home.allowed",false);
    cJSON_Delete(o);

    s.input_locked=true;
    o=state(&r,m,&s);
    truth(o,"controller.permissions.touch.allowed",false);
    cJSON_Delete(o);
}

static void runtime_fault(const P4MachineSettings *m){
    /* A runtime fault can stop the master before either native subsystem has
     * latched its own error. Preserve that factual distinction in the GUI. */
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();r.mode=P4_FAULT;
    r.master.state=P4_MASTER_STOPPED;r.master.opened=false;r.master.inputs_valid=false;
    memset(r.master.outputs,0,sizeof(r.master.outputs));r.master.all_outputs_zero=true;
    r.control.mode=P4_CONTROL_STOP;r.control.reference_mask=r.control.enable_mask=0;
    CHECK(r.master.fault==P4_MASTER_FAULT_NONE);CHECK(!r.control.fault);
    CHECK(!r.runtime_error.id&&!r.master.fault_reason.id);
    P4RuntimeSnapshot before=r;
    cJSON *o=state(&r,m,&s);equals(o,"controller.diagnostics.state","fault");
    coded(o,"controller.diagnostics.detail",P4_MSG_RUNTIME_FAULT);
    coded(o,"message",P4_MSG_RUNTIME_FAULT);
    nil(o,"ethercat.error");
    truth(o,"capabilities.recover",true);truth(o,"capabilities.recover_available",true);
    truth(o,"hardware_connected",false);truth(o,"controller.diagnostics.connected",false);
    CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"motion_fault"));truth(o,"ethercat.bus_trip",false);
    truth(o,"busy",false);nil(o,"operation");nil(o,"absolute.X");truth(o,"referenced.X",false);
    numeric(o,"ethercat.do",0);cJSON_Delete(o);CHECK(!memcmp(&before,&r,sizeof(r)));
    r.master.fault_reason=p4_message(P4_MSG_MASTER_LINK_DOWN);
    r.runtime_error=p4_message(P4_MSG_RUNTIME_FAULT);
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","fault");coded(o,"controller.diagnostics.detail",P4_MSG_RUNTIME_FAULT);cJSON_Delete(o);
    r.runtime_error=p4_message(P4_MSG_NONE);o=state(&r,m,&s);coded(o,"controller.diagnostics.detail",P4_MSG_MASTER_LINK_DOWN);cJSON_Delete(o);
    /* A stopped, fault-free runtime is stopped: no invented fault/recovery. */
    r.master.fault_reason=p4_message(P4_MSG_NONE);r.mode=P4_IDLE;o=state(&r,m,&s);
    equals(o,"controller.diagnostics.state","stopped");truth(o,"capabilities.recover",false);
    nil(o,"controller.diagnostics.detail");cJSON_Delete(o);
}

static void optional_shadow(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_CORE;r.shadow_passed=false;
    r.shadow_error=p4_message(P4_MSG_RUNTIME_BUS_PLUS_CONTROL_EXCEEDED_1MS);
    cJSON *o=state(&r,m,&s);equals(o,"controller.diagnostics.state","ready");
    nil(o,"controller.diagnostics.detail");nil(o,"message");truth(o,"controller.motion_ready",true);truth(o,"capabilities.recover",false);
    truth(o,"core.shadow_passed",false);cJSON_Delete(o);
    r.mode=P4_IDLE;r.master.state=P4_MASTER_STOPPED;r.master.opened=false;r.master.inputs_valid=false;
    memset(r.master.outputs,0,sizeof(r.master.outputs));r.master.all_outputs_zero=true;
    r.control.mode=P4_CONTROL_STOP;r.control.reference_mask=r.control.enable_mask=0;
    o=state(&r,m,&s);equals(o,"controller.diagnostics.state","stopped");
    nil(o,"controller.diagnostics.detail");nil(o,"message");
    truth(o,"capabilities.recover",false);CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"motion_fault"));CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"bus_trip"));cJSON_Delete(o);
    r=runtime(m);r.shadow_passed=false;r.shadow_active=true;
    r.shadow_error=p4_message(P4_MSG_SHADOW_CONFIG);o=state(&r,m,&s);
    coded(o,"controller.diagnostics.detail",P4_MSG_SHADOW_ACTIVE);
    coded(o,"message",P4_MSG_SHADOW_ACTIVE);
    truth(o,"busy",true);nil(o,"operation");truth(o,"capabilities.recover",false);
    truth(o,"capabilities.recover_available",false);cJSON_Delete(o);
    r.master.opened=false;r.master.state=P4_MASTER_STOPPED;
    o=state(&r,m,&s);coded(o,"controller.diagnostics.detail",P4_MSG_SHADOW_ACTIVE);
    truth(o,"hardware_connected",false);truth(o,"busy",true);cJSON_Delete(o);
    r.master.fault_reason=p4_message(P4_MSG_MASTER_LINK_DOWN);o=state(&r,m,&s);
    coded(o,"controller.diagnostics.detail",P4_MSG_MASTER_LINK_DOWN);cJSON_Delete(o);
    r.runtime_error=p4_message(P4_MSG_RUNTIME_FAULT);o=state(&r,m,&s);
    coded(o,"controller.diagnostics.detail",P4_MSG_RUNTIME_FAULT);cJSON_Delete(o);
    r.runtime_error=r.master.fault_reason=p4_message(P4_MSG_NONE);r.master.opened=true;r.master.state=P4_MASTER_OPERATIONAL;
    r.shadow_active=false;r.shadow_passed=true;o=state(&r,m,&s);
    equals(o,"controller.diagnostics.state","ready");nil(o,"controller.diagnostics.detail");cJSON_Delete(o);
}

static void program_states(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_CODE;P4ControlSnapshot *c=&r.control;r.program_id=c->program_id=123;r.program_motion_count=9;r.program_event_count=4;strcpy(r.program_name,"example.nc");strcpy(r.program_key,"synthetic-source-bound-key");c->program_active=true;c->program_phase=P4_PHASE_RUNNING;c->program_source_line=17;c->program_source_index=8;c->program_elapsed_seconds=3.;c->program_total_seconds=10.;c->override_percent=50.;c->override_requested_percent=75.;c->override_revision=2;c->override_applied_revision=1;c->mode=P4_CONTROL_PROGRAM;c->program_attached=true;
    cJSON *o=state(&r,m,&s);equals(o,"program.run_id","p4-123");equals(o,"program.status","running");equals(o,"program.document_key","synthetic-source-bound-key");numeric(o,"program.native_id",123);numeric(o,"program.source_line",17);nil(o,"program.instruction_index");numeric(o,"program.native_motion_index",8);nil(o,"program.motion_fraction");numeric(o,"program.elapsed_plan_seconds",3);nil(o,"program.elapsed_active_seconds");numeric(o,"program.remaining_seconds",7);numeric(o,"program.override_percent",50);numeric(o,"program.override_requested_percent",75);truth(o,"program.can_pause",true);numeric(o,"program.loaded_blocks",13);cJSON_Delete(o);
    c->program_total_known=true;c->program_progress_fraction=.30;c->status_step=P4_PHASE_RUNNING;
    o=state(&r,m,&s);numeric(o,"program.progress_percent",30);numeric(o,"controller.diagnostics.primary.step",P4_PHASE_RUNNING);cJSON_Delete(o);
    c->program_total_seconds=17.;c->override_requested_percent=50.;c->override_revision=3;
    o=state(&r,m,&s);numeric(o,"program.progress_percent",30);numeric(o,"program.elapsed_plan_seconds",3);numeric(o,"program.remaining_seconds",14);cJSON_Delete(o);
    c->program_paused=true;c->status_step=P4_PHASE_PAUSED;
    o=state(&r,m,&s);numeric(o,"program.progress_percent",30);numeric(o,"controller.diagnostics.primary.step",P4_PHASE_PAUSED);cJSON_Delete(o);
    c->program_paused=false;c->status_step=P4_PHASE_RUNNING;c->program_total_known=false;c->program_total_seconds=NAN;
    o=state(&r,m,&s);nil(o,"program.progress_percent");nil(o,"program.remaining_seconds");cJSON_Delete(o);
    c->program_paused=true;c->program_phase=P4_PHASE_M0;c->event_index=2;c->event_nonce=77;o=state(&r,m,&s);equals(o,"program.status","paused");equals(o,"program.wait_reason","m0");numeric(o,"program.wait_event_index",2);numeric(o,"program.wait_nonce",77);truth(o,"program.can_resume",true);nil(o,"program.source_line");CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"program_source_line"));numeric(o,"program.native_motion_source_line",17);cJSON_Delete(o);
    cJSON *direct=p4_ui_state_program(&r,m,&s,1000000);o=state(&r,m,&s);CHECK(direct&&cJSON_Compare(direct,get(o,"program"),true));cJSON_Delete(direct);cJSON_Delete(o);
    c->event_nonce=0;o=state(&r,m,&s);truth(o,"program.can_resume",false);cJSON_Delete(o);c->event_nonce=77;
    c->program_phase=P4_PHASE_DWELL;c->program_paused=false;o=state(&r,m,&s);equals(o,"program.wait_reason","dwell");nil(o,"program.dwell_remaining_seconds");nil(o,"program.wait_nonce");cJSON_Delete(o);
    c->program_paused=true;c->program_phase=P4_PHASE_PAUSED;c->override_preparing=true;r.program_preparing=true;o=state(&r,m,&s);equals(o,"program.status","paused");truth(o,"program.override_preparing",true);truth(o,"program.can_resume",false);numeric(o,"program.loaded_blocks",13);cJSON_Delete(o);r.program_preparing=false;c->override_preparing=false;
    c->program_finished=true;c->program_active=false;c->program_paused=false;c->status_step=P4_PHASE_UNKNOWN;c->program_phase=P4_PHASE_COMPLETE;c->mode=P4_CONTROL_HOLD;o=state(&r,m,&s);equals(o,"program.status","completed");numeric(o,"program.motion_fraction",1);numeric(o,"program.progress_percent",100);cJSON_Delete(o);
    put16(r.master.outputs+5,1);o=state(&r,m,&s);equals(o,"program.status","running");cJSON_Delete(o);put16(r.master.outputs+5,5);
    c->program_attached=false;c->mode=P4_CONTROL_ABSOLUTE;c->finished=false;c->planned_velocity[0]=1.;o=state(&r,m,&s);equals(o,"program.status","completed");cJSON_Delete(o);c->program_attached=true;c->mode=P4_CONTROL_HOLD;c->finished=true;c->planned_velocity[0]=0.;
    r.program_preparing=true;o=state(&r,m,&s);equals(o,"program.status","running");numeric(o,"program.native_phase",P4_PHASE_PREPARING);nil(o,"program.run_id");nil(o,"program.document_key");nil(o,"program.source_line");nil(o,"program.loaded_blocks");nil(o,"program.total_blocks");nil(o,"program.remaining_seconds");nil(o,"program.position");nil(o,"program.origin");equals(o,"program.name","");cJSON_Delete(o);r.program_preparing=false;
    c->program_id=122;o=state(&r,m,&s);truth(o,"program.can_resume",false);nil(o,"program.source_line");cJSON_Delete(o);c->program_id=123;c->epoch++;
    o=state(&r,m,&s);truth(o,"program.can_resume",false);nil(o,"program.source_line");cJSON_Delete(o);
}

static void calibration(const P4MachineSettings *machine){
    P4MachineSettings m=*machine;PipNcDiagnostic error={0};m.axis[2].mm_per_rev=20.;CHECK(p4_machine_settings_rederive(&m,&error));CHECK(m.axis[2].counts_per_mm==640);
    P4RuntimeSnapshot r=runtime(&m);P4UiSession s=session();s.view=P4_UI_VIEW_CORE;r.control.planned_velocity[2]=5.;r.control.output_velocity[2]=4.;r.control.following_error_mm[2]=1./640.;
    cJSON *o=state(&r,&m,&s);numeric(o,"absolute.Z",125);numeric(o,"relative.Z",24.5);numeric(o,"scaling.steps_per_mm.Z",640);numeric(o,"scaling.mm_per_revolution.Z",20);
    const cJSON *drive=get(o,"core.axes.Z");numeric(drive,"position_mm",125);numeric(drive,"target_mm",125);numeric(drive,"count",r.control.raw_count[2]);numeric(drive,"planned_velocity_mm_s",5);numeric(drive,"control_velocity_mm_s",4);numeric(drive,"following_error_mm",1./640.);cJSON_Delete(o);
    r.control.position_count[2]=INT64_MIN;o=state(&r,&m,&s);nil(o,"relative.Z");cJSON_Delete(o);
}

static void static_keys(const cJSON *parent){
    for(const cJSON *child=parent?parent->child:NULL;child;child=child->next){
        if(cJSON_IsObject(parent)){CHECK(child->string);CHECK(child->type&cJSON_StringIsConst);}
        else CHECK(!child->string);
        /* Only keys may borrow storage: values must survive caller mutation. */
        if(cJSON_IsString(child))CHECK(!(child->type&cJSON_IsReference));
        static_keys(child);
    }
}
static unsigned clobber_stack(void){
    volatile unsigned char bytes[4096];unsigned sum=0;
    for(unsigned i=0;i<sizeof(bytes);i++){bytes[i]=(unsigned char)(i*17U);sum+=bytes[i];}
    return sum;
}
static void key_and_value_lifetime(const P4MachineSettings *machine){
    P4MachineSettings m=*machine;PipNcDiagnostic error={0};
    for(unsigned p=0;p<6;p++){
        m.position[p]=m.position[0];m.position[p].present=true;
        for(unsigned a=0;a<3;a++)m.position[p].requested_mm[a]=10.*(p+1)+a;
    }
    CHECK(p4_machine_settings_rederive(&m,&error));
    P4RuntimeSnapshot r=runtime(&m);P4UiSession s=session();s.view=P4_UI_VIEW_POS;char ticket[48]="owned-before-mutation";
    r.mode=P4_FAULT;r.runtime_error=p4_message(P4_MSG_RUNTIME_FAULT);
    r.program_id=r.control.program_id=123;strcpy(r.program_name,"source-before.nc");
    r.control.program_phase=P4_PHASE_RUNNING;r.control.program_active=true;
    cJSON *o=p4_ui_state(&r,&m,&s,43,1000000,ticket);CHECK(o);
    strcpy(ticket,"changed");r.runtime_error=p4_message(P4_MSG_UNKNOWN);strcpy(r.program_name,"changed");
    memset(&m,0,sizeof(m));memset(&s,0,sizeof(s));CHECK(clobber_stack()>0);
    equals(o,"controller.request_token","owned-before-mutation");coded(o,"message",P4_MSG_RUNTIME_FAULT);
    equals(o,"program.name","source-before.nc");
    const cJSON *slots=get(o,"position_slots");CHECK(cJSON_GetArraySize(slots)==6);
    for(unsigned p=0;p<6;p++){
        char slot[2]={(char)('A'+p),0};const cJSON *point=cJSON_GetObjectItemCaseSensitive(slots,slot);CHECK(point);
        numeric(point,"X",10.*(p+1));numeric(point,"Y",10.*(p+1)+1);numeric(point,"Z",10.*(p+1)+2);
    }
    const cJSON *signals=get(o,"monitor.signals");
    const char *ids[]={"ethercat-ref-X","ethercat-ref-Y","ethercat-ref-Z"};
    for(unsigned a=0;a<3;a++)equals(cJSON_GetArrayItem(signals,(int)a),"id",ids[a]);
    static_keys(o);char *raw=cJSON_PrintUnformatted(o);CHECK(raw);cJSON_free(raw);
    cJSON *copy=cJSON_Duplicate(o,true);CHECK(copy&&cJSON_Compare(o,copy,true));cJSON_Delete(o);
    static_keys(copy);raw=cJSON_PrintUnformatted(copy);CHECK(raw);CHECK(strstr(raw,"source-before.nc"));
    cJSON_free(raw);cJSON_Delete(copy);
}

static size_t allocation,fail_at,outstanding;
static void *allocate(size_t n){if(++allocation==fail_at)return NULL;void *p=malloc(n);if(p)++outstanding;return p;}
static void deallocate(void *p){if(p){CHECK(outstanding>0);--outstanding;free(p);}}
static const char *const program_details[]={"origin","position","target","motion_fraction","instruction_index","native_motion_index","native_motion_source_line","elapsed_plan_seconds","elapsed_active_seconds","total_plan_seconds","total_plan_known","rolling","buffered_seconds","total_blocks","motion_blocks","event_blocks","loaded_blocks","dwell_remaining_seconds"};
static void remove_extras(cJSON *o){
 const char *const extras[]={"position_slots","machine_limits","slot_guard_z","pos_limits","core","tools","par"};
 for(unsigned i=0;i<sizeof(extras)/sizeof(*extras);i++)cJSON_DeleteItemFromObjectCaseSensitive(o,extras[i]);
 cJSON *controller=cJSON_GetObjectItemCaseSensitive(o,"controller");cJSON_DeleteItemFromObjectCaseSensitive(controller,"view");cJSON_DeleteItemFromObjectCaseSensitive(controller,"view_id");
 cJSON *program=cJSON_GetObjectItemCaseSensitive(o,"program");for(unsigned i=0;i<sizeof(program_details)/sizeof(*program_details);i++)cJSON_DeleteItemFromObjectCaseSensitive(program,program_details[i]);
 cJSON *bus=cJSON_GetObjectItemCaseSensitive(o,"ethercat");for(cJSON *item=bus->child;item;){cJSON *next=item->next;if(strcmp(item->string,"fresh")&&strcmp(item->string,"process_data_valid")&&strcmp(item->string,"do"))cJSON_DeleteItemFromObjectCaseSensitive(bus,item->string);item=next;}
}
static void view_contract(const P4MachineSettings *m){
 P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_NONE;s.view_id=1;
 cJSON *base=state(&r,m,&s);CHECK(cJSON_GetArraySize(get(base,"ethercat"))==3);remove_extras(base);
 size_t counts[P4_UI_VIEW_CORE+1]={0};cJSON_Hooks hooks={allocate,deallocate};
 for(unsigned v=P4_UI_VIEW_NONE;v<=P4_UI_VIEW_CORE;v++){
  s.view=(P4UiView)v;s.view_id=v+1;P4UiSession before=s;
  allocation=outstanding=fail_at=0;cJSON_InitHooks(&hooks);cJSON *o=state(&r,m,&s);counts[v]=allocation;
  equals(o,"controller.view",p4_ui_view_name((P4UiView)v));numeric(o,"controller.view_id",v+1);numeric(o,"ethercat.do",P4_MASTER_ALIVE_MASK);
  const char *const pos[]={"position_slots","machine_limits","slot_guard_z","pos_limits"};
  for(unsigned i=0;i<4;i++)CHECK((cJSON_GetObjectItemCaseSensitive(o,pos[i])!=NULL)==(v==P4_UI_VIEW_POS));
  CHECK((cJSON_GetObjectItemCaseSensitive(o,"core")!=NULL)==(v==P4_UI_VIEW_CORE));CHECK((cJSON_GetObjectItemCaseSensitive(o,"tools")!=NULL)==(v==P4_UI_VIEW_TOOLS));
  if(v==P4_UI_VIEW_TOOLS)CHECK(cJSON_GetArraySize(get(o,"tools"))==0);
  const cJSON *program=get(o,"program");for(unsigned i=0;i<sizeof(program_details)/sizeof(*program_details);i++)CHECK((cJSON_GetObjectItemCaseSensitive(program,program_details[i])!=NULL)==(v==P4_UI_VIEW_CODE||v==P4_UI_VIEW_CORE));
  if(v==P4_UI_VIEW_CAT){const cJSON *slave=cJSON_GetArrayItem(get(o,"ethercat.slaves"),3);numeric(slave,"counter",1000);CHECK(!cJSON_GetObjectItemCaseSensitive(slave,"position_mm")&&!cJSON_GetObjectItemCaseSensitive(slave,"kv"));}
  else CHECK(cJSON_GetArraySize(get(o,"ethercat"))==3);
  remove_extras(o);CHECK(cJSON_Compare(base,o,true));cJSON_Delete(o);CHECK(!outstanding);cJSON_InitHooks(NULL);CHECK(!memcmp(&s,&before,sizeof(s)));
 }
 CHECK(counts[P4_UI_VIEW_NONE]<counts[P4_UI_VIEW_POS]&&counts[P4_UI_VIEW_NONE]<counts[P4_UI_VIEW_CODE]&&counts[P4_UI_VIEW_NONE]<counts[P4_UI_VIEW_CAT]&&counts[P4_UI_VIEW_NONE]<counts[P4_UI_VIEW_CORE]);
 cJSON_Delete(base);
 for(unsigned bad=0;bad<5;bad++){
  s=session();if(bad==0)s.ready=false;if(bad==1)s.ui_version_mismatch=true;if(bad==2)s.epoch++;if(bad==3)s.view=(P4UiView)999;if(bad==4)s.view_id=UINT64_C(9007199254740992);
  cJSON *o=state(&r,m,&s);equals(o,"controller.view","none");numeric(o,"controller.view_id",0);CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"ethercat"),"slaves")&&!cJSON_GetObjectItemCaseSensitive(o,"core"));cJSON_Delete(o);
 }
 /* Read-only subscribers get data, never owner authority. */
 s=session();s.authenticated=false;s.observer=true;s.view=P4_UI_VIEW_CORE;cJSON *o=state(&r,m,&s);CHECK(get(o,"core"));truth(o,"can_control",false);cJSON_Delete(o);
}
static void core_contract(const P4MachineSettings *m){
 P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_CORE;
 r.timing=(P4CycleTiming){101,202,303,404,505,606,707,808};r.skipped_alarms=9;r.control.planned_velocity[0]=3;r.control.output_velocity[0]=2;r.control.following_error_mm[0]=.001;
 cJSON *o=state(&r,m,&s);truth(o,"core.fresh",true);truth(o,"core.process_data_valid",true);numeric(o,"core.axes.X.position_mm",100);numeric(o,"core.axes.X.planned_velocity_mm_s",3);numeric(o,"core.axes.X.control_velocity_mm_s",2);
 numeric(o,"core.axes.X.configured_acceleration_mm_s2",m->axis[0].acceleration);numeric(o,"core.axes.X.acceleration_cap_mm_s2",m->axis[0].acceleration_cap);numeric(o,"core.timing.bus_last_us",101);numeric(o,"core.timing.total_max_us",808);numeric(o,"core.timing.skipped_alarms",9);cJSON_Delete(o);
 r.master.opened=r.master.inputs_valid=false;r.master.state=P4_MASTER_STOPPED;r.mode=P4_FAULT;r.runtime_error=p4_message(P4_MSG_RUNTIME_OPERATOR_STOP);
 o=state(&r,m,&s);truth(o,"core.fresh",true);truth(o,"core.process_data_valid",false);truth(o,"core.configured",true);truth(o,"core.timing.historical",true);numeric(o,"core.timing.total_max_us",808);coded(o,"core.runtime_error",P4_MSG_RUNTIME_OPERATOR_STOP);nil(o,"core.axes.X.position_mm");nil(o,"core.axes.X.count");numeric(o,"core.axes.X.kv",m->axis[0].kv);cJSON_Delete(o);
 r=runtime(m);r.control.raw_count[0]=INT64_MAX;r.control.origin_count[1]=INT64_MIN;o=state(&r,m,&s);nil(o,"core.axes.X.count");nil(o,"core.axes.Y.origin_count");cJSON_Delete(o);
 r.program_id=r.control.program_id=123;r.control.program_phase=P4_PHASE_RUNNING;r.control.program_active=true;r.control.program_window_generation=10;r.control.program_published_generation=11;r.control.program_acknowledged_generation=10;r.control.program_source_line=17;
 o=state(&r,m,&s);numeric(o,"core.program.window_generation",10);numeric(o,"core.program.published_generation",11);numeric(o,"core.program.source_line",17);cJSON_Delete(o);
 r.control.program_phase=P4_PHASE_M0;o=state(&r,m,&s);nil(o,"core.program.source_line");cJSON_Delete(o);r.control.program_id=122;o=state(&r,m,&s);nil(o,"core.program");cJSON_Delete(o);
}
static void par_markers(const P4MachineSettings *m){
 P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_PAR;s.view_id=42;
 cJSON *o=state(&r,m,&s);equals(o,"par.change_token","p4-0000000000000011:9:1:0");CHECK(cJSON_GetArraySize(get(o,"par"))==1);cJSON_Delete(o);
 s.published_par=(P4UiParPublished){42,17,9,true,false};o=state(&r,m,&s);CHECK(!cJSON_GetObjectItemCaseSensitive(o,"par"));cJSON_Delete(o);
 for(unsigned change=0;change<4;change++){
  P4RuntimeSnapshot candidate=r;P4UiSession next=s;if(change==0)next.view_id++;if(change==1)candidate.stored_limits_revision++;if(change==2)candidate.mode=P4_CONFIGURING;if(change==3)candidate.machine_config_valid=false;
  o=state(&candidate,m,&next);CHECK(get(o,"par.change_token"));cJSON_Delete(o);
 }
 /* Building a frame never consumes the change notification before Send ACK. */
 o=state(&r,m,&(P4UiSession){.ready=true,.epoch=17,.view=P4_UI_VIEW_PAR,.view_id=1});CHECK(get(o,"par"));cJSON_Delete(o);
}
static void receive_timing_contract(const P4MachineSettings *m){
 P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_CAT;
 const char *times[]={"lrw_send_us","lrw_wait_us","al_send_us","al_wait_us","lrw_send_max_us","lrw_wait_max_us","al_send_max_us","al_wait_max_us","pre_fault_us","al_wkc"};
 cJSON *o=state(&r,m,&s);const cJSON *t=get(o,"ethercat.receive_timing");truth(t,"valid",false);nil(t,"cycle");numeric(t,"stage_mask",0);
 for(unsigned i=0;i<sizeof(times)/sizeof(*times);i++)nil(t,times[i]);cJSON_Delete(o);
 r.master.receive_timing=(P4MasterReceiveTiming){.valid=true,.cycle=123,.stage_mask=P4_MASTER_TRACE_LRW_SEND|P4_MASTER_TRACE_LRW_WAIT|P4_MASTER_TRACE_AL_SEND|P4_MASTER_TRACE_AL_WAIT|P4_MASTER_TRACE_AL_RESULT,
  .lrw_send_us=0,.lrw_wait_us=100,.al_send_us=5,.al_wait_us=650,.lrw_send_max_us=25,.lrw_wait_max_us=100,.al_send_max_us=5,.al_wait_max_us=650,.al_wkc=-1};
 P4MasterReceiveTiming before=r.master.receive_timing;o=state(&r,m,&s);t=get(o,"ethercat.receive_timing");truth(t,"valid",true);numeric(t,"cycle",123);numeric(t,"stage_mask",31);
 numeric(t,"lrw_send_us",0);numeric(t,"lrw_wait_us",100);numeric(t,"al_send_us",5);numeric(t,"al_wait_us",650);numeric(t,"al_wkc",-1);nil(t,"pre_fault_us");CHECK(!memcmp(&before,&r.master.receive_timing,sizeof(before)));cJSON_Delete(o);
 /* Last-cycle validity is independent of historical maxima and cleanup. */
 r.master.receive_timing.stage_mask=P4_MASTER_TRACE_PRE_FAULT;r.master.receive_timing.pre_fault_us=780;r.master.receive_timing.al_send_max_us=0;
 r.master.state=P4_MASTER_STOPPED;r.master.opened=r.master.inputs_valid=false;
 o=state(&r,m,&s);t=get(o,"ethercat.receive_timing");nil(t,"lrw_send_us");nil(t,"lrw_wait_us");nil(t,"al_send_us");nil(t,"al_wait_us");nil(t,"al_wkc");numeric(t,"pre_fault_us",780);
 numeric(t,"lrw_send_max_us",25);numeric(t,"lrw_wait_max_us",100);nil(t,"al_send_max_us");numeric(t,"al_wait_max_us",650);truth(o,"ethercat.fresh",false);cJSON_Delete(o);
 r.master.receive_timing.stage_mask=P4_MASTER_TRACE_AL_SEND|P4_MASTER_TRACE_AL_RESULT;r.master.receive_timing.al_send_us=r.master.receive_timing.al_send_max_us=0;r.master.receive_timing.al_wkc=0;
 o=state(&r,m,&s);t=get(o,"ethercat.receive_timing");numeric(t,"al_send_us",0);numeric(t,"al_send_max_us",0);numeric(t,"al_wkc",0);nil(t,"pre_fault_us");cJSON_Delete(o);
 r.master.receive_timing.stage_mask=P4_MASTER_TRACE_AL_WAIT|P4_MASTER_TRACE_PRE_FAULT;r.master.receive_timing.al_wait_us=r.master.receive_timing.al_wait_max_us=r.master.receive_timing.pre_fault_us=UINT32_MAX;
 o=state(&r,m,&s);t=get(o,"ethercat.receive_timing");numeric(t,"al_wait_us",UINT32_MAX);numeric(t,"al_wait_max_us",UINT32_MAX);numeric(t,"pre_fault_us",UINT32_MAX);cJSON_Delete(o);
 for(unsigned view=P4_UI_VIEW_NONE;view<=P4_UI_VIEW_CORE;view++){
  s.view=(P4UiView)view;o=state(&r,m,&s);const cJSON *bus=get(o,"ethercat");
  CHECK((cJSON_GetObjectItemCaseSensitive(bus,"receive_timing")!=NULL)==(view==P4_UI_VIEW_CAT));
  const cJSON *core=cJSON_GetObjectItemCaseSensitive(o,"core");
  if(core)CHECK(!cJSON_GetObjectItemCaseSensitive(core,"receive_timing"));
  CHECK(!cJSON_GetObjectItemCaseSensitive(o,"receive_timing"));cJSON_Delete(o);
 }
}
static void connections_contract(const P4MachineSettings *m){
 P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_CORE;
 P4UiConnections hosts={.count=2};hosts.entries[0]=(P4UiConnection){.id=51,.generation=3,.requested_ui_version=7,.ready=false,.ui_version_mismatch=true,.heartbeat_us=1000000,.pending_sequence=12,.pending_since_us=900000,.ack_sequence=11,.ack_us=950000};
 strcpy(hosts.entries[0].ip,"192.0.2.45");strcpy(hosts.entries[0].user_agent,"Browser \"quote\" <script>\\test");strcpy(hosts.entries[0].view,"core");
 hosts.entries[1]=(P4UiConnection){.id=52,.generation=9,.observer=true,.ready=true,.owns_control=false,.heartbeat_us=1000001,.ack_sequence=9};strcpy(hosts.entries[1].view,"none");
 P4UiConnections before=hosts;cJSON *o=p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts);CHECK(o);const cJSON *items=get(o,"core.connections");CHECK(cJSON_IsArray(items)&&cJSON_GetArraySize(items)==2);const cJSON *first=cJSON_GetArrayItem(items,0),*second=cJSON_GetArrayItem(items,1);
 numeric(first,"id",51);numeric(first,"generation",3);numeric(first,"requested_ui_version",7);equals(first,"ip","192.0.2.45");equals(first,"user_agent",hosts.entries[0].user_agent);equals(first,"role","operator");truth(first,"owns_control",false);truth(first,"ui_version_mismatch",true);truth(first,"ready",false);equals(first,"view","core");numeric(first,"last_heartbeat_age_ms",0);numeric(first,"pending_state_seq",12);numeric(first,"pending_state_age_ms",100);numeric(first,"last_ack_seq",11);numeric(first,"last_ack_age_ms",50);
 equals(second,"role","observer");nil(second,"ip");nil(second,"requested_ui_version");nil(second,"last_heartbeat_age_ms");nil(second,"pending_state_seq");nil(second,"pending_state_age_ms");numeric(second,"last_ack_seq",9);nil(second,"last_ack_age_ms");CHECK(!memcmp(&before,&hosts,sizeof(hosts)));
 strcpy(hosts.entries[0].user_agent,"changed");equals(first,"user_agent",before.entries[0].user_agent);char *raw=cJSON_PrintUnformatted(o);CHECK(raw&&!strstr(raw,"DO-NOT-SERIALIZE")&&!strstr(raw,"owner_token")&&!strstr(raw,"socket")&&!strstr(raw,"Authorization"));cJSON *parsed=cJSON_Parse(raw);CHECK(parsed&&cJSON_Compare(o,parsed,true));cJSON_free(raw);cJSON_Delete(parsed);cJSON_Delete(o);
 o=state(&r,m,&s);nil(o,"core.connections");cJSON_Delete(o);hosts.count=0;o=p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts);CHECK(o&&cJSON_IsArray(get(o,"core.connections"))&&cJSON_GetArraySize(get(o,"core.connections"))==0);cJSON_Delete(o);
 hosts=before;hosts.entries[0].owns_control=true;hosts.entries[0].ready=true;hosts.entries[0].ui_version_mismatch=false;o=p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts);CHECK(o);truth(cJSON_GetArrayItem(get(o,"core.connections"),0),"owns_control",true);cJSON_Delete(o);
 for(unsigned view=P4_UI_VIEW_NONE;view<P4_UI_VIEW_CORE;view++){
  s.view=(P4UiView)view;cJSON *base=p4_ui_state(&r,m,&s,43,1000000,NULL),*extra=p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts);CHECK(base&&extra&&cJSON_Compare(base,extra,true));cJSON_Delete(base);cJSON_Delete(extra);
 }
 s.view=P4_UI_VIEW_CORE;hosts.count=P4_UI_CONNECTION_LIMIT+1;CHECK(!p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts));hosts=before;memset(hosts.entries[0].user_agent,'x',sizeof(hosts.entries[0].user_agent));CHECK(!p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts));
 hosts=before;cJSON_Hooks hooks={allocate,deallocate};cJSON_InitHooks(&hooks);allocation=fail_at=outstanding=0;o=p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts);CHECK(o);size_t total=allocation;cJSON_Delete(o);CHECK(outstanding==0);
 for(size_t i=1;i<=total;i++){allocation=outstanding=0;fail_at=i;o=p4_ui_state_with_connections(&r,m,&s,43,1000000,NULL,&hosts);CHECK(!o&&outstanding==0);}fail_at=0;cJSON_InitHooks(NULL);
}
static void oom(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();cJSON_Hooks hooks={allocate,deallocate};cJSON_InitHooks(&hooks);
    cJSON *o;size_t total;
    for(unsigned view=P4_UI_VIEW_NONE;view<=P4_UI_VIEW_CORE;view++){
        s.view=(P4UiView)view;s.view_id=1;allocation=fail_at=outstanding=0;o=state(&r,m,&s);total=allocation;cJSON_Delete(o);CHECK(outstanding==0);
        for(size_t i=1;i<=total;i++){allocation=outstanding=0;fail_at=i;o=p4_ui_state(&r,m,&s,1,1000000,"synthetic-context");CHECK(!o);CHECK(outstanding==0);}
    }
    allocation=fail_at=outstanding=0;o=p4_ui_state_program(&r,m,&s,1000000);CHECK(o);total=allocation;cJSON_Delete(o);CHECK(outstanding==0);
    for(size_t i=1;i<=total;i++){allocation=outstanding=0;fail_at=i;o=p4_ui_state_program(&r,m,&s,1000000);CHECK(!o);CHECK(outstanding==0);}
    cJSON_InitHooks(NULL);
}

static void motion_lock_and_events(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m),before=r;P4UiSession s=session();s.input_locked=true;
    cJSON *o=state(&r,m,&s);truth(o,"can_control",true);truth(o,"control_available",true);
    truth(o,"controller.motion_locked",true);truth(o,"controller.motion_ready",true);equals(o,"controller.core_state","RUN");cJSON_Delete(o);
    CHECK(!memcmp(&before,&r,sizeof(r)));
    r.control.mode=P4_CONTROL_HOME;r.control.finished=false;r.control.axis=2;
    r.control.homing_phase=r.control.status_step=P4_PHASE_SEEK;o=state(&r,m,&s);
    truth(o,"can_control",true);truth(o,"control_available",true);equals(o,"operation","home");equals(o,"homing_phase.axis","Z");
    numeric(o,"controller.diagnostics.primary.step",P4_PHASE_SEEK);equals(o,"controller.diagnostics.primary.axis","Z");cJSON_Delete(o);
    r.control.mode=P4_CONTROL_VELOCITY;r.control.axis=1;r.control.status_step=P4_PHASE_MANUAL_BRAKING;
    o=state(&r,m,&s);numeric(o,"controller.diagnostics.primary.step",P4_PHASE_MANUAL_BRAKING);equals(o,"controller.diagnostics.primary.axis","Y");cJSON_Delete(o);
    r.control.fault=true;r.control.error=p4_message_axis(P4_MSG_CONTROL_FOLLOWING_ERROR,1);
    o=state(&r,m,&s);numeric(o,"controller.diagnostics.primary.step",P4_PHASE_FAULT);coded(o,"controller.diagnostics.primary.message",P4_MSG_CONTROL_FOLLOWING_ERROR);cJSON_Delete(o);
    r=runtime(m);s.view=P4_UI_VIEW_CODE;r.program_id=r.control.program_id=123;
    r.control.program_active=r.control.program_attached=true;r.control.mode=P4_CONTROL_PROGRAM;r.control.program_phase=P4_PHASE_RUNNING;
    o=state(&r,m,&s);truth(o,"program.can_pause",true);truth(o,"can_control",true);truth(o,"control_available",true);cJSON_Delete(o);
    r.control.program_paused=true;r.control.program_phase=P4_PHASE_M0;r.control.event_nonce=42;
    o=state(&r,m,&s);truth(o,"program.can_resume",false);cJSON_Delete(o);
    s.input_locked=false;o=state(&r,m,&s);truth(o,"program.can_resume",true);cJSON_Delete(o);
    actual_owned=false;s.input_locked=true;o=state(&r,m,&s);truth(o,"can_control",false);truth(o,"controller.motion_locked",false);truth(o,"control_available",false);cJSON_Delete(o);actual_owned=true;

    r=runtime(m);r.core_state=P4_CORE_STOP;r.core_status_bits=P4_CORE_STATUS_BOOT|P4_CORE_STATUS_BUS;r.core_ack_required_bits=r.core_status_bits;s=session();s.input_locked=true;s.view=P4_UI_VIEW_CORE;
    r.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.raised_us=100,.pending=true,.requires_ack=true};
    r.core_events[1]=(P4CoreEvent){.id=2,.kind=P4_CORE_EVENT_BUS,.raised_us=200,.pending=true,.requires_ack=true};
    r.core_events[0].cause=p4_message(P4_MSG_CORE_BOOT);r.core_events[1].cause=p4_message(P4_MSG_CORE_BUS_INTERRUPTED);
    before=r;o=state(&r,m,&s);truth(o,"controller.events_pending",true);equals(o,"controller.core_state","STOP");truth(o,"controller.motion_ready",false);
    numeric(o,"controller.core_status_bits",P4_CORE_STATUS_BOOT|P4_CORE_STATUS_BUS);numeric(o,"controller.core_ack_required_bits",P4_CORE_STATUS_BOOT|P4_CORE_STATUS_BUS);
    truth(o,"can_control",true);truth(o,"control_available",true);numeric(o,"controller.core_ack_id",2);
    CHECK(cJSON_GetArraySize(get(o,"core.events"))==P4_CORE_EVENT_SLOTS);
    const cJSON *boot=cJSON_GetArrayItem(get(o,"core.events"),0),*bus=cJSON_GetArrayItem(get(o,"core.events"),1);
    numeric(boot,"id",1);equals(boot,"kind","boot");numeric(boot,"code",1);numeric(boot,"raised_us",100);truth(boot,"can_ack",true);truth(boot,"requires_ack",true);
    numeric(bus,"id",2);equals(bus,"kind","bus");numeric(bus,"code",2);truth(bus,"can_ack",true);truth(bus,"pending",true);
    CHECK(!memcmp(&before,&r,sizeof(r)));r.core_events[0].cause=p4_message(P4_MSG_UNKNOWN);coded(boot,"cause",P4_MSG_CORE_BOOT);cJSON_Delete(o);r=before;
    s.view=P4_UI_VIEW_NONE;o=state(&r,m,&s);numeric(o,"controller.core_ack_id",2);cJSON_Delete(o);
    r.core_events[0].pending=false;o=state(&r,m,&s);numeric(o,"controller.core_ack_id",2);cJSON_Delete(o);
    actual_owned=false;o=state(&r,m,&s);nil(o,"controller.core_ack_id");cJSON_Delete(o);
    actual_owned=true;r=before;s.view=P4_UI_VIEW_CORE;
    for(unsigned bad=0;bad<10;bad++){
        P4RuntimeSnapshot candidate=r;P4UiSession user=s;
        if(bad==0)user.observer=true;if(bad==1)user.epoch++;if(bad==2)candidate.master.inputs_valid=false;
        if(bad==3)candidate.control.fault=true;if(bad==4)candidate.core_events[1].recovering=true;
        if(bad==5)candidate.core_events[1].requires_ack=false;if(bad==6)candidate.core_events[1].id=UINT64_C(9007199254740992);
        if(bad==7)candidate.machine_config_valid=false;
        if(bad==8)candidate.core_status_bits|=P4_CORE_STATUS_NOT_READY;
        if(bad==9)candidate.core_status_bits|=P4_CORE_STATUS_FAULT;
        o=state(&candidate,m,&user);
        if(bad==1)CHECK(!cJSON_GetObjectItemCaseSensitive(o,"core"));
        else{bus=cJSON_GetArrayItem(get(o,"core.events"),1);truth(bus,"can_ack",false);}
        cJSON_Delete(o);
    }
    /* Pending non-acknowledgeable protections still stop motion. */
    r.core_events[0].pending=false;r.core_events[1].requires_ack=false;
    o=state(&r,m,&s);truth(o,"controller.events_pending",true);truth(o,"controller.motion_ready",false);truth(cJSON_GetArrayItem(get(o,"core.events"),1),"can_ack",false);cJSON_Delete(o);
    r=before;for(unsigned view=P4_UI_VIEW_NONE;view<=P4_UI_VIEW_CAT;view++){
        s.view=(P4UiView)view;o=state(&r,m,&s);CHECK(!cJSON_GetObjectItemCaseSensitive(o,"core"));truth(o,"controller.events_pending",true);
        char *raw=cJSON_PrintUnformatted(o);CHECK(raw&&!strstr(raw,"synthetic boot episode")&&!strstr(raw,"synthetic bus episode"));cJSON_free(raw);cJSON_Delete(o);
    }
    r=before;r.core_events[0].pending=r.core_events[1].pending=false;r.core_state=P4_CORE_RUN;s.view=P4_UI_VIEW_CORE;
    o=state(&r,m,&s);truth(o,"controller.events_pending",false);truth(o,"controller.motion_ready",true);equals(o,"controller.core_state","RUN");cJSON_Delete(o);
    /* Display pending and the centrally configured inhibit policy are distinct. */
    r.core_events[0].pending=true;o=state(&r,m,&s);truth(o,"controller.events_pending",true);truth(o,"controller.motion_ready",true);equals(o,"controller.core_state","RUN");cJSON_Delete(o);
    r=runtime(m);r.core_state=P4_CORE_STOP;r.core_status_bits=P4_CORE_STATUS_DI1|P4_CORE_STATUS_DI2;
    r.core_events[2]=(P4CoreEvent){.id=3,.kind=P4_CORE_EVENT_DI1,.pending=true};
    r.core_events[3]=(P4CoreEvent){.id=4,.kind=P4_CORE_EVENT_DI2,.pending=true};
    o=state(&r,m,&s);const cJSON *di1=cJSON_GetArrayItem(get(o,"core.events"),2),*di2=cJSON_GetArrayItem(get(o,"core.events"),3);
    equals(di1,"kind","shutdown");numeric(di1,"code",16);truth(di1,"requires_ack",false);truth(di1,"can_ack",false);
    equals(di2,"kind","contactor");numeric(di2,"code",32);truth(di2,"requires_ack",false);truth(di2,"can_ack",false);
    truth(o,"controller.motion_ready",false);numeric(o,"controller.core_status_bits",48);numeric(o,"controller.core_ack_required_bits",0);cJSON_Delete(o);
}
static void message_contract(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);P4UiSession s=session();s.view=P4_UI_VIEW_CORE;
    r.runtime_error=(P4Message){.id=P4_MSG_RUNTIME_FAULT,.child_id=P4_MSG_MASTER_WKC,
        .fields=P4_MSG_PARAM_SLAVE|P4_MSG_PARAM_INDEX|P4_MSG_PARAM_SUBINDEX|P4_MSG_PARAM_SEQUENCE|P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED,
        .slave=4,.index=0x8010,.subindex=1,.sequence=UINT64_MAX,.actual=INT64_MIN,.expected=12};
    cJSON *o=state(&r,m,&s);coded(o,"message",P4_MSG_RUNTIME_FAULT);
    numeric(o,"message.child_id",P4_MSG_MASTER_WKC);numeric(o,"message.params.slave",4);
    numeric(o,"message.params.index",0x8010);numeric(o,"message.params.subindex",1);
    equals(o,"message.params.sequence","18446744073709551615");equals(o,"message.params.actual","-9223372036854775808");numeric(o,"message.params.expected",12);
    CHECK(!cJSON_GetObjectItemCaseSensitive(get(o,"message.params"),"axis"));
    r.runtime_error=p4_message(P4_MSG_NONE);coded(o,"message",P4_MSG_RUNTIME_FAULT);cJSON_Delete(o);
    o=state(&r,m,&s);nil(o,"message");nil(o,"core.runtime_error");cJSON_Delete(o);
}
static void permission(const cJSON *o,const char *name,bool allowed,P4MessageId reason){
    char key[160];snprintf(key,sizeof(key),"controller.permissions.%s.allowed",name);truth(o,key,allowed);
    snprintf(key,sizeof(key),"controller.permissions.%s.reason",name);if(reason)coded(o,key,reason);else nil(o,key);
}
static void primary_aliases(const cJSON *o,const char *severity,const char *source){
    equals(o,"controller.diagnostics.primary.severity",severity);equals(o,"controller.diagnostics.primary.source",source);
    CHECK(cJSON_Compare(get(o,"message"),get(o,"controller.diagnostics.primary.message"),true));
    CHECK(cJSON_Compare(get(o,"controller.diagnostics.detail"),get(o,"controller.diagnostics.primary.message"),true));
}
static P4RuntimeSnapshot policy_runtime(const P4MachineSettings *m){
    P4RuntimeSnapshot r=runtime(m);for(unsigned a=0;a<3;a++)r.control.output.control[a]=5;return r;
}
static void operation_policy(const P4MachineSettings *m){
    P4RuntimeSnapshot r=policy_runtime(m);P4UiSession s=session();actual_owned=true;r.shadow_passed=false;
    cJSON *o=state(&r,m,&s);CHECK(cJSON_GetArraySize(get(o,"controller.permissions"))==31);
    const char *allowed[]={"home","jog","move","touch","spindle_on","spindle_off","coolant_on","coolant_off","program_start","settings_save","tools_save","workspace_save","file_save","master_stop","stop","edit_machine","release_control","take_control","program_compile"};
    for(unsigned i=0;i<sizeof(allowed)/sizeof(*allowed);i++)permission(o,allowed[i],true,P4_MSG_NONE);
    permission(o,"park",false,P4_MSG_UI_UNSUPPORTED);permission(o,"probe",false,P4_MSG_UI_UNSUPPORTED);permission(o,"probe_check",false,P4_MSG_UI_UNSUPPORTED);
    permission(o,"program_resume",false,P4_MSG_UI_HOLD_REQUIRED);primary_aliases(o,"ready","none");cJSON_Delete(o);
    /* A historical optional diagnostic result is not production readiness.
     * An explicitly running diagnostic still exclusively occupies the actor. */
    r.shadow_error=p4_message(P4_MSG_SHADOW_CONFIG);o=state(&r,m,&s);
    permission(o,"home",true,P4_MSG_NONE);permission(o,"program_start",true,P4_MSG_NONE);primary_aliases(o,"ready","none");cJSON_Delete(o);
    r.shadow_active=true;o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_BUSY);permission(o,"program_start",false,P4_MSG_UI_BUSY);
    primary_aliases(o,"info","shadow");coded(o,"message",P4_MSG_SHADOW_ACTIVE);cJSON_Delete(o);r.shadow_active=false;
    r.benchmark_active=true;o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_BUSY);primary_aliases(o,"info","benchmark");coded(o,"message",P4_MSG_BENCHMARK_ACTIVE);cJSON_Delete(o);r.benchmark_active=false;
    /* Input locking changes new starts, not ownership or local drafts/commits. */
    s.input_locked=true;o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_MOTION_LOCKED);permission(o,"spindle_on",false,P4_MSG_UI_MOTION_LOCKED);
    permission(o,"edit_machine",true,P4_MSG_NONE);permission(o,"settings_save",true,P4_MSG_NONE);permission(o,"tools_save",true,P4_MSG_NONE);permission(o,"file_save",true,P4_MSG_NONE);
    permission(o,"spindle_off",true,P4_MSG_NONE);permission(o,"release_control",true,P4_MSG_NONE);permission(o,"take_control",true,P4_MSG_NONE);cJSON_Delete(o);s.input_locked=false;
    /* A live override changes the playback rate. Pause and STOP remain
     * available when a browser locks while an owned job keeps running. */
    r.control.mode=P4_CONTROL_PROGRAM;r.control.program_active=r.control.program_attached=r.control.can_override=true;
    r.control.program_id=r.program_id=77;r.control.output.control[0]=1;put16(r.master.outputs+5,1);
    r.control.output.velocity[0]=100;put16(r.master.outputs+7,100);
    o=state(&r,m,&s);permission(o,"program_override",true,P4_MSG_NONE);truth(o,"program.can_override",true);cJSON_Delete(o);
    s.input_locked=true;o=state(&r,m,&s);permission(o,"program_override",false,P4_MSG_UI_MOTION_LOCKED);truth(o,"program.can_override",false);
    permission(o,"program_pause",true,P4_MSG_NONE);permission(o,"stop",true,P4_MSG_NONE);cJSON_Delete(o);s.input_locked=false;
    r=policy_runtime(m);
    /* A real SD transaction inhibits new work while retaining owner drafts. */
    r.files_saving=true;o=state(&r,m,&s);permission(o,"edit_machine",true,P4_MSG_NONE);permission(o,"file_save",false,P4_MSG_UI_BUSY);permission(o,"settings_save",false,P4_MSG_UI_BUSY);permission(o,"program_compile",false,P4_MSG_UI_BUSY);permission(o,"home",false,P4_MSG_UI_BUSY);
    permission(o,"stop",true,P4_MSG_NONE);primary_aliases(o,"info","runtime");coded(o,"message",P4_MSG_UI_BUSY);cJSON_Delete(o);r.files_saving=false;
    /* Display availability deliberately accepts20ms-old PDOs, admission does
     * not: its independent regression lives in the actual program manager. */
    r.master.sample_time_us=r.control.sample_us=980000;o=state(&r,m,&s);permission(o,"home",true,P4_MSG_NONE);cJSON_Delete(o);
    r.master.sample_time_us=r.control.sample_us=749999;o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_NOT_READY);permission(o,"edit_machine",true,P4_MSG_NONE);permission(o,"settings_save",false,P4_MSG_UI_HOLD_REQUIRED);primary_aliases(o,"error","ethercat");cJSON_Delete(o);
    r=policy_runtime(m);r.network_config_valid=true;r.owner_active=false;actual_owned=false;s.owner_token[0]=0;
    o=state(&r,m,&s);permission(o,"network_save",true,P4_MSG_NONE);permission(o,"home",false,P4_MSG_UI_NOT_OWNER);permission(o,"edit_machine",false,P4_MSG_UI_NOT_OWNER);permission(o,"stop",true,P4_MSG_NONE);permission(o,"program_compile",true,P4_MSG_NONE);
    permission(o,"file_save",true,P4_MSG_NONE);permission(o,"tools_save",false,P4_MSG_UI_NOT_OWNER);cJSON_Delete(o);
    r.control.program_active=true;o=state(&r,m,&s);permission(o,"file_save",false,P4_MSG_UI_BUSY);cJSON_Delete(o);
    r.control.program_active=false;s.observer=true;s.authenticated=false;
    o=state(&r,m,&s);permission(o,"network_save",false,P4_MSG_UI_NOT_OWNER);permission(o,"take_control",false,P4_MSG_UI_NOT_OWNER);permission(o,"master_stop",false,P4_MSG_UI_NOT_OWNER);permission(o,"program_compile",true,P4_MSG_NONE);permission(o,"file_save",false,P4_MSG_UI_NOT_OWNER);cJSON_Delete(o);actual_owned=true;s=session();r=policy_runtime(m);
    /* The native policy bitmask, not raw pending booleans, inhibits starts. */
    r.core_state=P4_CORE_STOP;r.core_status_bits=P4_CORE_STATUS_BOOT;
    r.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true,.cause=p4_message(P4_MSG_CORE_BOOT)};
    o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_CORE_STOP);permission(o,"event_ack",true,P4_MSG_NONE);permission(o,"settings_save",true,P4_MSG_NONE);primary_aliases(o,"warning","core");coded(o,"message",P4_MSG_CORE_BOOT);cJSON_Delete(o);
    r.files_saving=true;s.view=P4_UI_VIEW_CORE;o=state(&r,m,&s);permission(o,"event_ack",true,P4_MSG_NONE);truth(cJSON_GetArrayItem(get(o,"core.events"),0),"can_ack",true);permission(o,"home",false,P4_MSG_UI_BUSY);primary_aliases(o,"warning","core");cJSON_Delete(o);r.files_saving=false;s.view=P4_UI_VIEW_CAT;
    r.core_state=P4_CORE_RUN;o=state(&r,m,&s);permission(o,"home",true,P4_MSG_NONE);primary_aliases(o,"ready","none");cJSON_Delete(o);
    r.core_events[0].requires_ack=false;o=state(&r,m,&s);permission(o,"event_ack",false,P4_MSG_UI_NOT_READY);cJSON_Delete(o);
    r=policy_runtime(m);r.master.outputs[0]=3;r.control.output.aux_mask=1;o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_OUTPUTS_ON);permission(o,"spindle_off",true,P4_MSG_NONE);permission(o,"coolant_on",true,P4_MSG_NONE);cJSON_Delete(o);
    r=policy_runtime(m);r.master.outputs[0]=9;o=state(&r,m,&s);permission(o,"home",false,P4_MSG_UI_OUTPUTS_ON);permission(o,"file_save",false,P4_MSG_UI_OUTPUTS_ON);cJSON_Delete(o);
    r=policy_runtime(m);r.control.reference_mask=r.control.enable_mask=0;r.control.mode=P4_CONTROL_STOP;for(unsigned a=0;a<3;a++){put16(r.master.outputs+5+8*a,0);r.control.output.control[a]=0;}
    o=state(&r,m,&s);permission(o,"home",true,P4_MSG_NONE);permission(o,"jog",false,P4_MSG_UI_REFERENCE_REQUIRED);permission(o,"spindle_on",true,P4_MSG_NONE);primary_aliases(o,"ready","none");nil(o,"controller.diagnostics.primary.message");cJSON_Delete(o);
    r.control.configured=r.control_configured=false;o=state(&r,m,&s);permission(o,"file_save",true,P4_MSG_NONE);permission(o,"tools_save",true,P4_MSG_NONE);permission(o,"settings_save",false,P4_MSG_UI_NOT_READY);cJSON_Delete(o);r.control.configured=r.control_configured=true;
    r.master.opened=r.master.mapped=false;r.master.state=P4_MASTER_STOPPED;r.master.outputs[0]=0;r.mode=P4_IDLE;
    o=state(&r,m,&s);permission(o,"controller_start",true,P4_MSG_NONE);permission(o,"controller_shadow",true,P4_MSG_NONE);permission(o,"file_save",true,P4_MSG_NONE);primary_aliases(o,"info","ethercat");nil(o,"message");cJSON_Delete(o);
}
static void episode_primary(const P4MachineSettings *m){
    P4RuntimeSnapshot r=policy_runtime(m);P4UiSession s=session();r.core_state=P4_CORE_STOP;r.core_status_bits=P4_CORE_STATUS_BOOT|P4_CORE_STATUS_BUS;
    r.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.pending=true,.requires_ack=true,.cause=p4_message(P4_MSG_CORE_BOOT)};
    r.core_events[1]=(P4CoreEvent){.id=2,.kind=P4_CORE_EVENT_BUS,.pending=true,.requires_ack=true,.recovering=true,
        .cause={.id=P4_MSG_MASTER_WKC,.fields=P4_MSG_PARAM_ACTUAL|P4_MSG_PARAM_EXPECTED,.actual=8,.expected=12}};
    const P4Mode retries[]={P4_IDLE,P4_SHADOW,P4_STARTING};
    for(unsigned i=0;i<3;i++){
        r.mode=retries[i];r.shadow_active=r.mode==P4_SHADOW;r.master.opened=r.master.link_up=false;r.master.state=P4_MASTER_STOPPED;
        cJSON *o=state(&r,m,&s);primary_aliases(o,"warning","core");coded(o,"message",P4_MSG_MASTER_WKC);numeric(o,"message.params.actual",8);numeric(o,"message.params.expected",12);
        nil(o,"controller.core_ack_id");cJSON_Delete(o);
    }
    /* Once OP is restored, Quittieren targets the visible BUS episode.
     * The next visible reason follows the same order until the machine is on. */
    P4CoreEvent events[P4_CORE_EVENT_SLOTS];memcpy(events,r.core_events,sizeof(events));r=policy_runtime(m);memcpy(r.core_events,events,sizeof(events));r.core_events[1].recovering=false;r.core_state=P4_CORE_STOP;r.core_status_bits=P4_CORE_STATUS_BOOT|P4_CORE_STATUS_BUS;
    cJSON *o=state(&r,m,&s);primary_aliases(o,"warning","core");coded(o,"message",P4_MSG_MASTER_WKC);permission(o,"event_ack",true,P4_MSG_NONE);numeric(o,"controller.core_ack_id",2);cJSON_Delete(o);
    r.core_status_bits|=P4_CORE_STATUS_DI1;r.core_events[2]=(P4CoreEvent){.id=3,.kind=P4_CORE_EVENT_DI1,.pending=true,.requires_ack=false,.cause=p4_message(P4_MSG_CORE_SHUTDOWN_OPEN)};
    r.core_status_bits|=P4_CORE_STATUS_DI2;r.core_events[3]=(P4CoreEvent){.id=4,.kind=P4_CORE_EVENT_DI2,.pending=true,.cause=p4_message(P4_MSG_CORE_CONTACTOR_OFF)};
    r.master.digital_inputs&=~3U;
    o=state(&r,m,&s);coded(o,"message",P4_MSG_MASTER_WKC);numeric(o,"controller.core_ack_id",2);cJSON_Delete(o);
    r.control.fault=true;r.control.error=p4_message_axis(P4_MSG_CONTROL_FOLLOWING_ERROR,1);
    o=state(&r,m,&s);primary_aliases(o,"critical","control");coded(o,"message",P4_MSG_CONTROL_FOLLOWING_ERROR);nil(o,"controller.core_ack_id");cJSON_Delete(o);
    r.control.fault=false;r.control.error=p4_message(P4_MSG_NONE);
    r.core_events[1].pending=false;r.core_status_bits&=~P4_CORE_STATUS_BUS;
    o=state(&r,m,&s);coded(o,"message",P4_MSG_CORE_SHUTDOWN_OPEN);nil(o,"controller.core_ack_id");cJSON_Delete(o);
    r.core_events[2].pending=false;r.core_status_bits&=~P4_CORE_STATUS_DI1;r.master.digital_inputs|=1U;
    o=state(&r,m,&s);coded(o,"message",P4_MSG_CORE_BOOT);numeric(o,"controller.core_ack_id",1);permission(o,"home",false,P4_MSG_UI_CORE_STOP);cJSON_Delete(o);
    r.core_events[0].pending=false;r.core_status_bits&=~P4_CORE_STATUS_BOOT;
    o=state(&r,m,&s);coded(o,"message",P4_MSG_CORE_CONTACTOR_OFF);nil(o,"controller.core_ack_id");permission(o,"home",false,P4_MSG_UI_CORE_STOP);cJSON_Delete(o);
    r.control.fault=true;r.control.error=p4_message_axis(P4_MSG_CONTROL_FOLLOWING_ERROR,1);s.ui_version_mismatch=true;
    o=state(&r,m,&s);primary_aliases(o,"critical","control");coded(o,"message",P4_MSG_CONTROL_FOLLOWING_ERROR);numeric(o,"message.params.axis",1);nil(o,"controller.core_ack_id");cJSON_Delete(o);
}
int main(int argc,char **argv){
    P4MachineSettings m=fixture(argc>1?argv[1]:"src/firmware/Machine.example.ini");
    CHECK(!p4_ui_state(NULL,&m,NULL,1,1,NULL));CHECK(!p4_ui_state(&(P4RuntimeSnapshot){0},NULL,NULL,1,1,NULL));CHECK(!p4_ui_state(&(P4RuntimeSnapshot){0},&m,NULL,UINT64_MAX,1,NULL));
    CHECK(!p4_ui_state_program(NULL,&m,NULL,1));CHECK(!p4_ui_state_program(&(P4RuntimeSnapshot){0},NULL,NULL,1));
    basic(&m);manual_direction_blocks(&m);ui_version_and_raw_identity(&m);admission_and_motion_readiness(&m);invalid_process(&m);stopped_and_transition_diagnostics(&m);ownership_touch_limits(&m);concurrent_manual(&m);runtime_fault(&m);optional_shadow(&m);program_states(&m);calibration(&m);key_and_value_lifetime(&m);view_contract(&m);core_contract(&m);par_markers(&m);receive_timing_contract(&m);connections_contract(&m);motion_lock_and_events(&m);message_contract(&m);operation_policy(&m);episode_primary(&m);oom(&m);
    printf("P4 UI state: %u checks PASS\n",checks);return 0;
}
