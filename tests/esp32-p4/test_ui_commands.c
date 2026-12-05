/* Real command module + real Machine.ini parser, no SDK/device.
 * cc -std=c11 -O2 -Wall -Wextra -Werror -I src/firmware/main \
 *   -I .local/esp-idf/components/json/cJSON tests/esp32-p4/test_ui_commands.c \
 *   src/firmware/main/p4_ui_commands.c src/firmware/main/p4_settings.c \
 *   /tmp/p4-cjson.o -lm -o /tmp/p4-ui-commands
 * /tmp/p4-ui-commands src/firmware/Machine.example.ini
 * For ASan/UBSan rebuild every object with -fsanitize=address,undefined \
 * -fno-sanitize-recover=all -fno-omit-frame-pointer -O1 -g.
 * Compile vendor cJSON.c separately (Mac SDK deprecated sprintf warning only).
 * Runtime mocks record API boundaries; the actual broker and CPU1 deadline
 * functions are separately extracted verbatim by test_runtime_broker.py.
 */
#include "p4_ui_commands.h"
#include "p4_assets.h"
#include "fixture_machine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);abort();}}while(0)
static P4RuntimeSnapshot runtime;
static P4MachineSettings machine,saved,expected;
static P4UiSession session;
static uint64_t now,client_id,native_id,received_until;
static P4ControlRequest received;
static unsigned controls,renews,releases,stops,master_stops,recovers,saves,acquires,event_acks;
static bool owner,save_success,acquire_epoch_race,release_success,event_ack_success;
static uint64_t ack_epoch,ack_id;
static char native_owner[33],ticket[33];
static PipNcDiagnostic error;

void p4_runtime_snapshot(P4RuntimeSnapshot *out){*out=runtime;}
bool p4_runtime_machine(P4MachineSettings *out){*out=machine;return true;}
bool p4_runtime_owned(const char *token){return owner&&token&&*token&&!strcmp(token,native_owner);}
bool p4_runtime_acquire_checked(const char *name,uint64_t epoch,char out[33],PipNcDiagnostic *why){
    (void)why;CHECK(name&&*name);acquires++;
    if(acquire_epoch_race)runtime.controller_epoch++;
    if(owner||!epoch||epoch!=runtime.controller_epoch)return false;
    owner=true;memset(native_owner,'a',32);native_owner[32]=0;memcpy(out,native_owner,33);return true;
}
void p4_runtime_release(const char *token){if(p4_runtime_owned(token))owner=false;}
bool p4_runtime_ack_event(const char *token,uint64_t epoch,uint64_t event_id,PipNcDiagnostic *why){
    CHECK(p4_runtime_owned(token));event_acks++;ack_epoch=epoch;ack_id=event_id;
    if(!event_ack_success)pipnc_diagnostic_fail(why,PIPNC_DIAG_UNKNOWN);
    return event_ack_success;
}
bool p4_runtime_command(P4Command command,PipNcDiagnostic *why){
    (void)why;CHECK(command==P4_STOP||command==P4_MASTER_STOP||command==P4_RECOVER);
    if(command==P4_STOP||command==P4_MASTER_STOP){owner=false;stops++;if(command==P4_MASTER_STOP)master_stops++;}else recovers++;
    return true;
}
void p4_runtime_stop(const char *token,uint64_t epoch){
    if(epoch!=runtime.controller_epoch||!p4_runtime_owned(token))owner=false;
    stops++;
}
bool p4_runtime_control(const char *token,uint64_t sequence,const P4ControlRequest *request,bool renew,bool release,PipNcDiagnostic *why){
    (void)why;CHECK(p4_runtime_owned(token)&&sequence>0);controls++;
    if(renew){CHECK(!request&&!release);renews++;return true;}
    if(release){CHECK(!request);releases++;if(!release_success){pipnc_diagnostic_fail(why,PIPNC_DIAG_UNKNOWN);return false;}received.velocity_mm_s=0.;return true;}
    CHECK(request);received=*request;return true;
}
bool p4_runtime_touch_control(const char *token,uint64_t sequence,const P4ControlRequest *request,uint64_t until,uint64_t *assigned,PipNcDiagnostic *why){
    CHECK(until>now&&until-now<=100000);received_until=until;
    bool ok=p4_runtime_control(token,sequence,request,false,false,why);
    if(ok){if(!received.id)received.id=++native_id;*assigned=received.id;}return ok;
}
bool p4_runtime_save_workspace_checked(const char *token,const P4MachineSettings *candidate,const P4MachineSettings *before,PipNcDiagnostic *why){
    CHECK(p4_runtime_owned(token));CHECK(!memcmp(before,&machine,sizeof(machine)));
    CHECK(p4_machine_settings_valid(candidate));saved=*candidate;expected=*before;saves++;
    if(!save_success)pipnc_diagnostic_fail(why,PIPNC_DIAG_UNKNOWN);
    return save_success;
}

static P4MachineSettings initial;
static void reset(void){
    machine=initial;now=1000000;client_id=0;native_id=100;controls=renews=releases=stops=master_stops=recovers=saves=acquires=event_acks=0;owner=false;save_success=release_success=event_ack_success=true;acquire_epoch_race=false;ack_epoch=ack_id=0;
    runtime=(P4RuntimeSnapshot){.mode=P4_RUNNING,.boot_verified=true,.ethernet_ready=true,.machine_config_valid=true,
        .control_configured=true,.controller_epoch=7,.stored_limits_revision=1,.core_state=P4_CORE_RUN};
    runtime.control=(P4ControlSnapshot){.configured=true,.epoch=7,.sample_us=now,.limits_revision=1,
        .reference_mask=7,.enable_mask=7,.mode=P4_CONTROL_HOLD,.command_id=90};
    for(unsigned a=0;a<3;a++){runtime.control.output.control[a]=5;runtime.control.position_count[a]=machine.axis[a].home_count;}
    /* Ordinary testing point inside all physical limits. */
    runtime.control.position_count[0]=runtime.control.position_count[1]=200*1280;
    runtime.control.position_count[2]=100*1280;
    runtime.master.outputs[0]=P4_MASTER_ALIVE_MASK;
    received=(P4ControlRequest){0};error.id=ticket[0]=native_owner[0]=0;
    p4_ui_commands_init(&session,true,false,7);
}
bool p4_runtime_save_workspace_checked_result(const char *token,const P4MachineSettings *candidate,const P4MachineSettings *before,P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);bool ok=p4_runtime_save_workspace_checked(token,candidate,before,error);if(ok&&commit)commit->committed=true;return ok;
}
static bool handle(const char *body){cJSON *j=cJSON_Parse(body);CHECK(j);bool ok=p4_ui_commands_handle(&session,j,now,&error);cJSON_Delete(j);return ok;}
static bool command(const char *action,const char *arguments){char body[2048];
    snprintf(body,sizeof(body),"{\"type\":\"command\",\"id\":%llu,\"action\":\"%s\",\"controller_epoch\":\"p4-0000000000000007\"%s}",(unsigned long long)++client_id,action,arguments?arguments:"");return handle(body);
}
#define GUI_REVISION "1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef"
const char *p4_assets_source_sha256(void){return GUI_REVISION;}
static void ready(void){CHECK(handle("{\"type\":\"ready\",\"ui_version\":12,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\",\"gui_revision\":\"" GUI_REVISION "\"}"));}
static void acquire(void){ready();CHECK(command("take_control",NULL));CHECK(p4_ui_commands_owned(&session));}
static void grant(void){uint8_t random[16];memset(random,(int)(client_id+1),sizeof(random));p4_ui_commands_grant(&session,random,now,ticket);CHECK(strlen(ticket)==32);}
static void touch_begin(const char *token){char args[256];grant();snprintf(args,sizeof(args),",\"axis\":\"X\",\"token\":\"%s\",\"ticket\":\"%s\",\"drive_mode\":\"velocity\"",token,ticket);CHECK(command("touch_begin",args));}
static bool delta(const char *token,unsigned sequence,double velocity,double age){char args[512];snprintf(args,sizeof(args),",\"token\":\"%s\",\"sequence\":%u,\"velocity_mm_s\":%.17g,\"delta_mm\":0.01,\"dt_ms\":20,\"age_ms\":%.17g,\"ticket\":\"%s\"",token,sequence,velocity,age,ticket);return command("touch_delta",args);}
static void actual_hold(uint64_t id){runtime.control.command_id=id;runtime.control.mode=P4_CONTROL_HOLD;runtime.control.sample_us=now;for(unsigned a=0;a<3;a++){runtime.control.output.control[a]=5;runtime.control.output.velocity[a]=0;runtime.control.output_velocity[a]=runtime.control.planned_velocity[a]=0.;}}
static void adoption(void){runtime.control.command_id=received.id;runtime.control.mode=P4_CONTROL_VELOCITY;runtime.control.axis=0;runtime.control.output.control[0]=1;runtime.control.output.velocity[0]=1;runtime.control.output_velocity[0]=received.velocity_mm_s;}

static void identity(void){
    reset();session.authenticated=false;session.observer=true;ready();CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(!command("take_control",NULL)&&acquires==0&&controls==0);
    reset();CHECK(!command("home",NULL));CHECK(!handle("{\"type\":\"ready\",\"ui_version\":4,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));
    acquire();CHECK(!handle("{\"type\":\"command\",\"id\":1,\"action\":\"home\",\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(!handle("{\"type\":\"command\",\"id\":99,\"action\":\"home\",\"controller_epoch\":\"p4-0000000000000008\"}"));CHECK(controls==0);
    /* A disconnected prior session cannot stop a newer native owner. */
    strcpy(native_owner,"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");p4_ui_commands_close(&session);CHECK(stops==0);
    reset();acquire();runtime.controller_epoch=8;runtime.control.epoch=8;p4_ui_commands_tick(&session,&runtime,now);CHECK(!session.ready&&!session.owner_token[0]&&!stops&&!owner&&session.epoch==8);
    reset();ready();acquire_epoch_race=true;CHECK(!command("take_control",NULL));
    CHECK(acquires==1&&!owner&&!session.owner_token[0]&&!stops&&!controls);
    p4_ui_commands_tick(&session,&runtime,now);CHECK(!session.ready&&!stops&&!session.owner_token[0]);
}
static void ui_major(void){
    reset();CHECK(!handle("{\"type\":\"ready\",\"ui_version\":9,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(session.ui_version_mismatch&&!session.ready&&error.id==PIPNC_DIAG_UI_VERSION_MISMATCH);
    CHECK(error.payload==PIPNC_PAYLOAD_RANGE&&error.data.range.actual==9&&error.data.range.minimum==P4_UI_VERSION&&error.data.range.maximum==P4_UI_VERSION&&!strcmp(error.token,"ui_version"));
    CHECK(!command("take_control",NULL)&&!acquires&&!controls);
    CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}"));CHECK(!renews);
    ready();CHECK(!session.ui_version_mismatch&&session.ready&&!owner&&!acquires);CHECK(command("take_control",NULL));CHECK(p4_ui_commands_owned(&session));
    CHECK(!handle("{\"type\":\"ready\",\"ui_version\":9,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000006\"}"));
    CHECK(p4_ui_commands_owned(&session)&&!session.ui_version_mismatch&&!stops); /* Old epoch cannot withdraw the current owner. */
    grant();session.manual.kind=P4_UI_MANUAL_JOG;strcpy(session.manual.token,"old-gesture");
    CHECK(!handle("{\"type\":\"ready\",\"ui_version\":9,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(!stops&&!owner&&!session.owner_token[0]&&!session.ready&&session.ui_version_mismatch);CHECK(session.manual.kind==P4_UI_MANUAL_NONE&&!session.grants[0].born_us);
    CHECK(!command("home",NULL)&&!controls);CHECK(command("stop",NULL)&&stops==1); /* STOP remains independent of READY. */
    reset();CHECK(!handle("{\"type\":\"ready\",\"ui_version\":10,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));CHECK(session.ui_version_mismatch&&!session.ready);
    reset();CHECK(!handle("{\"type\":\"ready\",\"ui_version\":11,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));CHECK(session.ui_version_mismatch&&!session.ready);
    reset();CHECK(!handle("{\"type\":\"ready\",\"ui_version\":13,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));CHECK(session.ui_version_mismatch&&!session.ready);
    reset();CHECK(!handle("{\"type\":\"ready\",\"ui_version\":12,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(session.ui_version_mismatch&&!session.ready&&error.id==PIPNC_DIAG_UI_VERSION_MISMATCH);
    CHECK(!command("take_control",NULL)&&!acquires);acquire();
    CHECK(!handle("{\"type\":\"ready\",\"ui_version\":12,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\",\"gui_revision\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}"));
    CHECK(session.ui_version_mismatch&&!session.ready&&!owner&&error.id==PIPNC_DIAG_UI_VERSION_MISMATCH);
    CHECK(command("stop",NULL)&&stops==1);
}
static bool view(const char *page,uint64_t id){char body[256];snprintf(body,sizeof(body),"{\"type\":\"view\",\"page\":\"%s\",\"view_id\":%llu,\"controller_epoch\":\"p4-0000000000000007\"}",page,(unsigned long long)id);return handle(body);}
static void subscriptions(void){
 reset();CHECK(!view("cat",1)&&session.view==P4_UI_VIEW_NONE&&!session.view_id);ready();
 session.authenticated=false;session.observer=true;
 const char *names[]={"none","pos","code","tools","par","cat","core"};
 for(unsigned i=0;i<7;i++){CHECK(view(names[i],i+1)&&session.view==(P4UiView)i&&session.view_id==i+1);CHECK(!controls&&!renews&&!releases&&!stops&&!acquires&&!saves&&!session.client_sequence&&!session.broker_sequence);}
 CHECK(!view("cat",7)&&session.view==P4_UI_VIEW_CORE&&session.view_id==7);
 const char *bad[]={"{\"type\":\"view\",\"page\":\"cat\",\"view_id\":8,\"controller_epoch\":\"p4-0000000000000008\"}","{\"type\":\"view\",\"page\":\"cat\",\"view_id\":true,\"controller_epoch\":\"p4-0000000000000007\"}","{\"type\":\"view\",\"page\":\"cat\",\"view_id\":0,\"controller_epoch\":\"p4-0000000000000007\"}","{\"type\":\"view\",\"page\":\"cat\",\"view_id\":8.5,\"controller_epoch\":\"p4-0000000000000007\"}","{\"type\":\"view\",\"page\":\"cat\",\"view_id\":9007199254740992,\"controller_epoch\":\"p4-0000000000000007\"}","{\"type\":\"view\",\"page\":\"cat\",\"view_id\":8,\"owner\":true,\"controller_epoch\":\"p4-0000000000000007\"}"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){CHECK(!handle(bad[i]));CHECK(session.view==P4_UI_VIEW_CORE&&session.view_id==7&&!controls&&!renews&&!stops&&!acquires);}
 CHECK(!view("prg",8)&&!view("manual",8)&&!view("CAT",8));CHECK(view("par",8));
 p4_ui_commands_state_sent(&session,&runtime,7);CHECK(!session.published_par.view_id);
 p4_ui_commands_state_sent(&session,&runtime,8);CHECK(session.published_par.view_id==8&&session.published_par.epoch==7&&session.published_par.limits_revision==1);
 P4UiParPublished previous=session.published_par;runtime.controller_epoch=8;p4_ui_commands_state_sent(&session,&runtime,8);CHECK(!memcmp(&previous,&session.published_par,sizeof(previous)));
 p4_ui_commands_tick(&session,&runtime,now);CHECK(session.view==P4_UI_VIEW_NONE&&!session.view_id&&!session.published_par.view_id&&!session.ready&&!stops);
 reset();ready();CHECK(view("cat",UINT64_C(9007199254740991)));CHECK(!view("core",UINT64_C(9007199254740991)));p4_ui_commands_close(&session);CHECK(!session.view_id&&session.view==P4_UI_VIEW_NONE);
 reset();CHECK(!handle("{\"type\":\"ready\",\"ui_version\":7,\"mode\":\"live\",\"controller_epoch\":\"p4-0000000000000007\"}"));CHECK(!view("cat",1)&&session.ui_version_mismatch&&!controls&&!acquires);
}
static void home_and_gates(void){
    reset();acquire();runtime.control.reference_mask=runtime.control.enable_mask=0;memset(&runtime.control.output,0,sizeof(runtime.control.output));
    CHECK(command("home",NULL)&&received.mode==P4_CONTROL_HOME&&received.id==0&&controls==1);
    runtime.master.outputs[0]=3;CHECK(!command("home",NULL)&&controls==1);
    runtime.master.outputs[0]=P4_MASTER_ALIVE_MASK|128U;CHECK(!command("home",NULL)&&controls==1);
    runtime.master.outputs[0]=P4_MASTER_ALIVE_MASK;runtime.control.sample_us=now-10001;CHECK(!command("home",NULL));
    reset();acquire();runtime.program_preparing=true;CHECK(!command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"j1\""));
    runtime.program_preparing=false;CHECK(!runtime.shadow_passed);
    CHECK(command("home",NULL)&&received.mode==P4_CONTROL_HOME&&controls==1);
}
static void jog_and_old_hold(void){
    reset();acquire();CHECK(command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"j1\""));CHECK(received.mode==P4_CONTROL_VELOCITY&&received.id==0&&session.manual.started);
    p4_ui_commands_tick(&session,&runtime,now);CHECK(session.manual.started&&session.manual.kind==P4_UI_MANUAL_JOG); /* old HOLD is not completion */
    CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":\"j1\",\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}"));CHECK(renews==1&&releases==0);
    runtime.control.command_id=101;runtime.control.mode=P4_CONTROL_VELOCITY;p4_ui_commands_tick(&session,&runtime,now);CHECK(session.manual.native_id==101);
    CHECK(command("jog_stop",",\"token\":\"j1\""));CHECK(releases==1&&session.manual.released);
    actual_hold(101);p4_ui_commands_tick(&session,&runtime,now);CHECK(session.manual.kind==P4_UI_MANUAL_NONE);
    CHECK(!command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"j1\""));CHECK(releases==1);
}
static void quick_touch_and_release(void){
    reset();acquire();touch_begin("t1");CHECK(controls==0&&!session.manual.started);
    CHECK(command("touch_release",",\"token\":\"t1\""));CHECK(controls==0&&releases==0);
    CHECK(!delta("t1",1,5,0));CHECK(controls==0);
    /* Stale unrelated release never releases a different finite/program job. */
    CHECK(command("touch_release",",\"token\":\"unrelated\""));CHECK(controls==0);
    actual_hold(90);p4_ui_commands_tick(&session,&runtime,now);
    touch_begin("t2");CHECK(command("stop",",\"scope\":\"manual\""));CHECK(stops==0&&session.manual.kind==P4_UI_MANUAL_NONE);
}
static void touch_input(void){
    reset();acquire();touch_begin("t1");CHECK(!delta("t1",2,5,0));CHECK(controls==0);
    CHECK(!delta("t1",1,5,81));CHECK(controls==0);
    char good[33];strcpy(good,ticket);strcpy(ticket,"not-a-native-grant");CHECK(!delta("t1",2,5,0));strcpy(ticket,good);
    CHECK(delta("t1",3,5,0));CHECK(controls==1&&received.id==101&&received_until==now+100000&&session.manual.native_id==101);
    p4_ui_commands_tick(&session,&runtime,now);CHECK(session.manual.started); /* predecessor HOLD remains irrelevant */
    adoption();CHECK(delta("t1",4,10,0));CHECK(received.id==101&&received.velocity_mm_s==10.);
    CHECK(!delta("t1",4,10,0));CHECK(controls==2);
    now+=99999;runtime.control.sample_us=now;p4_ui_commands_tick(&session,&runtime,now);
    CHECK(releases==0&&!session.manual.stopping);
    now++;runtime.control.sample_us=now;p4_ui_commands_tick(&session,&runtime,now);
    CHECK(releases==1&&session.manual.stopping&&!session.manual.released);
    CHECK(delta("t1",5,10,0)&&controls==3); /* do not replace the brake with new velocity */
    p4_ui_commands_tick(&session,&runtime,now);CHECK(releases==1);
    actual_hold(101);p4_ui_commands_tick(&session,&runtime,now);
    CHECK(session.manual.kind==P4_UI_MANUAL_TOUCH&&!session.manual.started&&controls==3);
    CHECK(delta("t1",6,10,70)&&controls==4&&received.id==102&&received_until==now+30000);
    CHECK(delta("t1",7,10,0)&&controls==5&&received.id==102&&received.velocity_mm_s==10.);
    adoption();
    CHECK(command("touch_release",",\"token\":\"t1\""));
    CHECK(!delta("t1",8,10,0)&&error.id==PIPNC_DIAG_UI_TOUCH_CONTACT_INVALID&&controls==6);
    actual_hold(102);p4_ui_commands_tick(&session,&runtime,now);CHECK(session.manual.kind==P4_UI_MANUAL_NONE);
}
static void touch_wait_for_input(void){
    reset();acquire();touch_begin("t1");
    now+=160000;runtime.control.sample_us=now;
    CHECK(!delta("t1",1,5,0)&&error.id==PIPNC_DIAG_UI_TOUCH_INPUT_STALE&&controls==0);
    grant();CHECK(!delta("t1",1,5,0)&&controls==0);
    CHECK(delta("t1",2,5,0)&&controls==1&&received.velocity_mm_s==5.);
    adoption();
    /* The heartbeat can end the physical contact but never restore motion. */
    now+=100000;runtime.control.sample_us=now;p4_ui_commands_tick(&session,&runtime,now);
    actual_hold(101);
    CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(session.manual.kind==P4_UI_MANUAL_NONE);
    grant();CHECK(!delta("t1",3,5,0)&&error.id==PIPNC_DIAG_UI_TOUCH_CONTACT_INVALID&&controls==3);
}
static void touch_continuous_velocity(void){
    reset();acquire();touch_begin("t1");CHECK(delta("t1",1,5,0));adoption();
    for(unsigned i=2;i<=10;i++){
        now+=85000;runtime.control.sample_us=now;grant();
        const double speed=i<6?5.:-5.;
        CHECK(delta("t1",i,speed,0)&&received.id==101&&received.velocity_mm_s==speed);
        CHECK(!releases&&!session.manual.stopping&&received_until==now+100000);
    }
}
static void handwheel_commands(bool legacy){
    reset();acquire();grant();
    char args[512];
    snprintf(args,sizeof(args),",\"axis\":\"X\",\"token\":\"wheel\",\"ticket\":\"%s\",\"drive_mode\":\"handwheel\",\"p\":31,\"v\":0",ticket);
    CHECK(!command("touch_begin",args)&&!controls);
    snprintf(args,sizeof(args),",\"axis\":\"X\",\"token\":\"wheel\",\"ticket\":\"%s\",\"drive_mode\":\"handwheel\",\"p\":12,\"v\":1.5,\"d\":2.1",ticket);
    CHECK(!command("touch_begin",args)&&!controls);
    snprintf(args,sizeof(args),",\"axis\":\"X\",\"token\":\"wheel\",\"ticket\":\"%s\",\"drive_mode\":\"handwheel\",\"p\":12,\"v\":1.5,\"d\":0.65,\"f\":51",ticket);
    CHECK(!command("touch_begin",args)&&!controls);
    snprintf(args,sizeof(args),",\"axis\":\"X\",\"token\":\"wheel\",\"ticket\":\"%s\",\"drive_mode\":\"handwheel\",\"p\":12,\"v\":1.5,\"d\":0.65,\"f\":25",ticket);
    CHECK(command("touch_begin",args)&&!controls);
    snprintf(args,sizeof(args),",\"token\":\"wheel\",\"sequence\":1,\"displacement_mm\":0.3,\"velocity_mm_s\":4,\"age_ms\":2,\"ticket\":\"%s\"%s",
        ticket,legacy?",\"delta_mm\":0.1,\"dt_ms\":25":"");
    CHECK(command("touch_delta",args));
    CHECK(received.wheel_action==P4_WHEEL_TRACK&&received.wheel_displacement_mm==.3&&received.wheel_p==12.&&received.wheel_v==1.5&&received.wheel_d==.65);
    CHECK(received.wheel_filter_ms==25.);
    CHECK(received.id==101&&received_until==now+98000);
    adoption();
    snprintf(args,sizeof(args),",\"token\":\"wheel\",\"coast\":true,\"age_ms\":4,\"ticket\":\"%s\"",ticket);
    CHECK(command("touch_release",args)&&session.manual.coasting&&received.wheel_action==P4_WHEEL_COAST);
    CHECK(received.wheel_input_until_us==now+98000&&received_until==now+96000);
    CHECK(command("touch_release",args)&&controls==2);
    snprintf(args,sizeof(args),",\"token\":\"wheel\",\"age_ms\":1,\"ticket\":\"%s\"",ticket);
    CHECK(command("touch_grab",args)&&!session.manual.released&&received.wheel_grip==2);
    CHECK(received.id==101&&received.wheel_displacement_mm==0.&&received.velocity_mm_s==0.&&received.wheel_d==.65&&received.wheel_filter_ms==25.);
    snprintf(args,sizeof(args),",\"token\":\"wheel\",\"coast\":true,\"age_ms\":1,\"ticket\":\"%s\"",ticket);
    CHECK(command("touch_release",args)&&session.manual.coasting);
    CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}"));
    CHECK(releases==1&&!session.manual.coasting&&session.manual.released);
    CHECK(!command("touch_grab",",\"token\":\"wheel\",\"age_ms\":0"));
}
static void touch_zero_resume(void){
    reset();acquire();touch_begin("t1");CHECK(delta("t1",1,5,0));adoption();CHECK(delta("t1",2,0,0)&&session.manual.stopping);
    CHECK(delta("t1",3,10,0));CHECK(received.velocity_mm_s==0.&&controls==2); /* no queued positive rearm */
    actual_hold(101);p4_ui_commands_tick(&session,&runtime,now);CHECK(!session.manual.started&&session.manual.kind==P4_UI_MANUAL_TOUCH);
    CHECK(delta("t1",4,10,0)&&received.id==102&&received.velocity_mm_s==10.);
}
static void ticket_and_scope_guards(void){
    reset();acquire();touch_begin("t1");
    now+=150000;runtime.control.sample_us=now;
    CHECK(!delta("t1",1,5,0)&&controls==0);
    reset();acquire();touch_begin("t1");
    session.grants[0].born_us=now+1;CHECK(!delta("t1",1,5,0)&&controls==0);
    reset();acquire();touch_begin("t1");
    CHECK(!command("touch_delta",",\"token\":\"t1\",\"sequence\":true,\"velocity_mm_s\":1,\"delta_mm\":1,\"dt_ms\":20,\"age_ms\":0,\"ticket\":\"not-granted\""));
    CHECK(controls==0);
    reset();acquire();CHECK(command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"j1\""));
    runtime.control.program_active=true;CHECK(command("stop",",\"scope\":\"manual\""));CHECK(stops==0);
    runtime.control.program_active=false;
    CHECK(!command("jog_start",",\"axis\":\"X\",\"direction\":true,\"speed\":5,\"token\":\"j2\""));
}
static void aux_and_limits(void){
    reset();acquire();CHECK(command("output",",\"output\":\"spindle\",\"value\":true"));CHECK(received.mode==P4_CONTROL_HOLD&&received.aux_mask==1);
    runtime.control.output.aux_mask=1;runtime.master.outputs[0]=3;CHECK(command("output",",\"output\":\"coolant\",\"value\":true"));CHECK(received.aux_mask==3);
    reset();acquire();runtime.control.reference_mask=runtime.control.enable_mask=0;memset(&runtime.control.output,0,sizeof(runtime.control.output));CHECK(command("output",",\"output\":\"spindle\",\"value\":true"));CHECK(received.mode==P4_CONTROL_AUX);
    reset();acquire();runtime.control.position_count[0]=machine.axis[0].max_count;
    CHECK(!command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"out\""));
    CHECK(command("move",",\"axis\":\"X\",\"direction\":-1,\"distance\":1,\"speed\":5"));CHECK(received.target_count==machine.axis[0].max_count-1280);
    CHECK(!command("move",",\"axis\":\"X\",\"direction\":1,\"distance\":1,\"speed\":5"));
    machine.workspace.limits_enabled=true;machine.workspace.z_guard=true;machine.workspace.min_count[0]=100*1280;machine.workspace.max_count[0]=300*1280;
    machine.workspace.min_count[1]=100*1280;machine.workspace.max_count[1]=300*1280;machine.workspace.min_count[2]=20*1280;machine.workspace.max_count[2]=125*1280;
    CHECK(!command("move",",\"axis\":\"Z\",\"direction\":-1,\"distance\":1,\"speed\":5"));
    CHECK(command("move",",\"axis\":\"Z\",\"direction\":1,\"distance\":1,\"speed\":5"));
}
static void workspace_actions(void){
    reset();acquire();CHECK(command("slot_store",",\"slot\":\"A\""));CHECK(saves==1&&saved.position[0].requested_mm[0]==200.&&saved.position[0].requested_mm[2]==100.);
    CHECK(!machine.position[0].present); /* no optimistic mutation */
    machine=saved;
    CHECK(!command("slot_zero_all",",\"slot\":\"A\",\"shown_position\":{\"X\":201,\"Y\":200,\"Z\":100}"));CHECK(saves==1);
    CHECK(command("slot_zero_all",",\"slot\":\"A\",\"shown_position\":{\"X\":200,\"Y\":200,\"Z\":100}"));CHECK(saves==2&&saved.workspace.selected[0]==1&&saved.workspace.selected[2]==1);
    machine=saved;CHECK(!command("slot_store",",\"slot\":\"A\",\"overwrite\":true,\"shown_position\":{\"X\":200,\"Y\":200,\"Z\":100}"));CHECK(saves==2);
    CHECK(command("clear_offsets",NULL));CHECK(saves==3&&saved.workspace.selected[0]==0&&saved.workspace.selected[2]==0);
    CHECK(!memcmp(&expected,&machine,sizeof(machine)));machine=saved;
    save_success=false;CHECK(!command("slot_zero",",\"axis\":\"X\",\"slot\":\"A\",\"enabled\":true,\"shown_target\":200"));CHECK(machine.workspace.selected[0]==0);
    CHECK(!command("slot_zero",",\"axis\":\"X\",\"slot\":\"A\",\"enabled\":1,\"shown_target\":200"));
    CHECK(!command("slot_limit",",\"axis\":\"Z\",\"slot\":\"A\",\"enabled\":true,\"side\":\"max\",\"shown_target\":100"));
    runtime.workspace_pending=true;unsigned prior=saves;CHECK(!command("clear_offsets",NULL)&&saves==prior);
}
static void motion_lock(void){
    /* Lock is not a lease release or cancellation of an accepted operation. */
    for(unsigned kind=0;kind<3;kind++){
        reset();acquire();runtime.control.mode=kind==0?P4_CONTROL_HOME:kind==1?P4_CONTROL_PROGRAM:P4_CONTROL_ABSOLUTE;
        runtime.control.program_active=kind==1;runtime.program_preparing=kind==2;
        runtime.control.output.aux_mask=3;runtime.master.outputs[0]=7;
        P4RuntimeSnapshot before=runtime;char token[33];memcpy(token,session.owner_token,sizeof(token));
        session.broker_sequence=41;
        CHECK(command("release_control",NULL)&&session.input_locked&&p4_ui_commands_owned(&session));
        CHECK(!stops&&!controls&&!releases&&acquires==1&&!strcmp(token,session.owner_token)&&session.broker_sequence==41);
        CHECK(!memcmp(&runtime,&before,sizeof(runtime)));
        CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}"));
        CHECK(renews==1&&session.broker_sequence==42&&owner&&!stops&&!releases);
        CHECK(command("take_control",NULL)&&!session.input_locked&&acquires==1&&session.broker_sequence==42&&!strcmp(token,session.owner_token));
    }
    reset();acquire();CHECK(command("release_control",NULL));
    const char *actions[]={"home","jog_start","move","touch_begin","touch_delta"};
    for(unsigned i=0;i<sizeof(actions)/sizeof(*actions);i++)CHECK(!command(actions[i],NULL)&&error.id==PIPNC_DIAG_UI_MOTION_LOCKED&&!controls);
    CHECK(!command("output",",\"output\":\"spindle\",\"value\":true")&&!controls&&error.id==PIPNC_DIAG_UI_OUTPUT_ON_LOCKED);
    runtime.control.output.aux_mask=1;runtime.master.outputs[0]=3;
    CHECK(command("output",",\"output\":\"spindle\",\"value\":false")&&received.aux_mask==0&&owner&&!stops);
    runtime.control.output.aux_mask=0;runtime.master.outputs[0]=P4_MASTER_ALIVE_MASK;
    CHECK(command("clear_offsets",NULL)&&saves==1&&session.input_locked&&owner); /* POS is still editable. */
    CHECK(command("stop",NULL)&&stops==1&&owner&&session.owner_token[0]&&session.input_locked);
    CHECK(command("master_stop",NULL)&&stops==2&&master_stops==1&&!owner&&!session.owner_token[0]);
    reset();CHECK(command("master_stop",NULL)&&stops==1&&master_stops==1); /* No READY/owner prerequisite. */

    reset();acquire();CHECK(command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"lock-jog\""));
    CHECK(command("release_control",NULL)&&session.input_locked&&session.manual.released&&releases==1&&!stops&&owner);
    CHECK(command("release_control",NULL)&&releases==1); /* Idempotent lock, no repeated release. */
    CHECK(command("take_control",NULL)&&!session.input_locked&&acquires==1);
    actual_hold(101);session.manual.native_id=101;p4_ui_commands_tick(&session,&runtime,now);
    CHECK(session.manual.kind==P4_UI_MANUAL_NONE);
    CHECK(!command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"lock-jog\""));
    CHECK(command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"new-jog\""));

    reset();acquire();touch_begin("lock-touch");CHECK(command("release_control",NULL)&&session.input_locked&&!controls&&!stops);
    CHECK(command("take_control",NULL));CHECK(!command("touch_begin",",\"axis\":\"X\",\"token\":\"lock-touch\",\"ticket\":\"invalid\",\"drive_mode\":\"velocity\""));
    reset();acquire();touch_begin("moving-touch");CHECK(delta("moving-touch",1,5.,0.));
    CHECK(command("release_control",NULL)&&session.input_locked&&releases==1&&!stops&&owner);
    CHECK(!delta("moving-touch",2,5.,0.)&&releases==1);

    /* An obsolete hand-contact marker cannot cancel a later HOME/program. */
    for(unsigned kind=0;kind<2;kind++){
        reset();acquire();session.manual=(P4UiManual){.kind=P4_UI_MANUAL_JOG,.axis=0,.started=true,.native_id=91};
        strcpy(session.manual.token,"obsolete");runtime.control.command_id=92;
        runtime.control.mode=kind?P4_CONTROL_PROGRAM:P4_CONTROL_HOME;runtime.control.program_active=kind!=0;
        CHECK(command("release_control",NULL)&&session.input_locked&&owner&&!controls&&!stops&&session.manual.kind==P4_UI_MANUAL_NONE);
    }
    reset();acquire();CHECK(command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"failed-release\""));release_success=false;
    CHECK(!command("release_control",NULL)&&!stops&&!owner&&!session.owner_token[0]&&session.manual.kind==P4_UI_MANUAL_NONE);
}
static void operator_stop_keeps_grant(void){
    reset();acquire();
    CHECK(command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"before-stop\""));
    char token[33];memcpy(token,session.owner_token,sizeof(token));
    CHECK(command("stop",NULL)&&stops==1&&owner&&!strcmp(token,session.owner_token));
    CHECK(!session.input_locked&&session.manual.kind==P4_UI_MANUAL_NONE);
    CHECK(!command("jog_start",",\"axis\":\"X\",\"direction\":1,\"speed\":5,\"token\":\"before-stop\"")&&controls==1);
}
static void core_event_ack(void){
    reset();ready();CHECK(!command("event_ack",",\"event_id\":1")&&!event_acks);
    reset();acquire();CHECK(command("release_control",NULL)&&session.input_locked);
    runtime.core_events[0]=(P4CoreEvent){.id=1,.kind=P4_CORE_EVENT_BOOT,.raised_us=1,.pending=true,.requires_ack=true};
    runtime.core_events[1]=(P4CoreEvent){.id=2,.kind=P4_CORE_EVENT_BUS,.raised_us=2,.pending=true,.requires_ack=true};
    runtime.core_state=P4_CORE_STOP;
    P4RuntimeSnapshot before=runtime;char token[33];memcpy(token,session.owner_token,sizeof(token));
    CHECK(command("event_ack",",\"event_id\":2")&&event_acks==1&&ack_id==2&&ack_epoch==7);
    CHECK(owner&&session.input_locked&&!strcmp(token,session.owner_token)&&!controls&&!stops&&!recovers&&!memcmp(&before,&runtime,sizeof(runtime)));
    event_ack_success=false;CHECK(!command("event_ack",",\"event_id\":1")&&event_acks==2&&error.id==PIPNC_DIAG_UNKNOWN);
    CHECK(!memcmp(&before,&runtime,sizeof(runtime))); /* No optimistic event clear. */
    const char *bad[]={NULL,",\"event_id\":0",",\"event_id\":-1",",\"event_id\":1.5",",\"event_id\":9007199254740992",",\"event_id\":\"2\"",",\"event_id\":2,\"reset\":true"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++)CHECK(!command("event_ack",bad[i])&&event_acks==2);
    CHECK(handle("{\"type\":\"heartbeat\",\"jog_token\":null,\"touch_token\":null,\"controller_epoch\":\"p4-0000000000000007\"}")&&renews==1);
    CHECK(command("take_control",NULL)&&!session.input_locked&&acquires==1);
    CHECK(!command("home",NULL)&&!command("output",",\"output\":\"spindle\",\"value\":true")&&controls==1&&renews==1);
    CHECK(command("clear_offsets",NULL)&&saves==1); /* Pending events only inhibit starts. */
    CHECK(!command("bus_ack",",\"event_id\":2")&&event_acks==2);
    runtime.core_events[0].requires_ack=false; /* Native refuses this non-acknowledgeable protection. */
    CHECK(!command("event_ack",",\"event_id\":1")&&event_acks==3&&runtime.core_events[0].pending);
}
static void typed_range_diagnostics(void){
    reset();acquire();
    char args[256];double requested=machine.axis[0].acceleration_cap+1.;snprintf(args,sizeof(args),",\"axis\":\"X\",\"direction\":1,\"distance\":1,\"speed\":1,\"acceleration\":%.17g",requested);
    CHECK(!command("move",args));
    CHECK(error.id==PIPNC_DIAG_UI_MOVE_RAMP_LIMIT&&error.axis==0&&(error.fields&PIPNC_DIAG_HAS_AXIS));
    CHECK(!strcmp(error.token,"acceleration")&&error.payload==PIPNC_PAYLOAD_RANGE&&error.data.range.actual==requested&&error.data.range.minimum==.000001&&error.data.range.maximum==machine.axis[0].acceleration_cap);
    CHECK(!controls&&!stops&&!saves);
    session.broker_sequence=UINT64_C(9007199254740991);
    CHECK(!command("home",NULL)&&error.id==PIPNC_DIAG_UI_SEQUENCE_EXHAUSTED);
    CHECK(error.data.integer.actual==INT64_C(9007199254740991)&&error.data.integer.limit==INT64_C(9007199254740991)&&!controls);
}
int main(int argc,char **argv){
    CHECK(argc==2);char fixture_error[128];CHECK(p4_test_machine_fixture(&initial,argv[1],fixture_error,sizeof(fixture_error)));
    identity();ui_major();subscriptions();home_and_gates();jog_and_old_hold();quick_touch_and_release();touch_input();touch_wait_for_input();touch_continuous_velocity();handwheel_commands(false);handwheel_commands(true);touch_zero_resume();ticket_and_scope_guards();aux_and_limits();workspace_actions();motion_lock();operator_stop_keeps_grant();core_event_ack();typed_range_diagnostics();
    printf("UI commands: %u checks passed\n",checks);return 0;
}
