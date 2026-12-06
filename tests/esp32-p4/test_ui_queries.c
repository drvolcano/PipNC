/* Offline RPC contract: actual query, files, settings, compiler and program
 * preparation modules. Runtime ownership/configuration are mocked boundaries.
 * Run: python3 tests/esp32-p4/test_ui_queries.py [-v] [--sanitize]
 * No socket, SD device, credential file, EtherCAT or controller command. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "../../src/firmware/main/p4_ui_queries.h"
#include "fixture_machine.h"
#include "../../src/firmware/main/p4_file_service.h"
#include "../../src/firmware/main/p4_files.h"
#include "../../src/firmware/main/p4_storage_commit_json.h"
#include "../../src/firmware/main/p4_program.h"
#include "../../src/firmware/main/p4_config.h"
#include "../../src/backend/programs.h"
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned checks,locks,unlocks,saves,commands,snapshot_calls,lose_owner_on_snapshot,machine_reads;
static bool native_owned=true,locked,deny_files,deny_save,lose_owner_on_lock,deny_command;
static P4Command last_command;
static char command_token[33];
static uint64_t command_epoch;
static P4Mode previous_mode;
static P4RuntimeSnapshot snapshot;
static P4MachineSettings machine;
static P4UiSession session;
static char volume[128];
static PipNcDiagnostic error;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"query line%d: %s [ID %u]\n",__LINE__,#x,error.id);abort();}}while(0)
static cJSON *field(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static cJSON *axis(cJSON *o,const char *group,unsigned a){return field(field(o,group),(const char*[]){"X","Y","Z"}[a]);}
const char *p4_storage_sd_root(void){return volume;}
void p4_runtime_snapshot(P4RuntimeSnapshot *out){*out=snapshot;if(++snapshot_calls==lose_owner_on_snapshot)native_owned=false;}
bool p4_runtime_machine(P4MachineSettings *out){machine_reads++;*out=machine;return true;}
bool p4_ui_commands_owned(const P4UiSession *s){return native_owned&&s->owner_token[0];}
bool p4_runtime_owned_command(const char *token,uint64_t epoch,P4Command command,PipNcDiagnostic *err){
    CHECK(command==P4_START||command==P4_RUN_SHADOW);
    commands++;last_command=command;snprintf(command_token,sizeof(command_token),"%s",token);command_epoch=epoch;
    if(!native_owned||epoch!=snapshot.controller_epoch){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    if(deny_command){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    return true;
}
bool p4_runtime_files_begin(bool mutating,PipNcDiagnostic *err){
    CHECK(!locked);
    if(deny_files||(mutating&&((snapshot.mode!=P4_IDLE&&snapshot.mode!=P4_RUNNING&&snapshot.mode!=P4_FAULT)||snapshot.program_ready))){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    locks++;locked=true;previous_mode=snapshot.mode;if(mutating)snapshot.files_saving=true;
    if(lose_owner_on_lock)native_owned=false;
    return true;
}
bool p4_runtime_files_begin_checked(const char *token,uint64_t epoch,bool mutating,PipNcDiagnostic *err){
    CHECK(token&&!strcmp(token,session.owner_token)&&epoch==session.epoch);
    if(mutating&&(!native_owned||epoch!=snapshot.controller_epoch)){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    if(!p4_runtime_files_begin(mutating,err))return false;
    if(mutating&&!native_owned){locked=false;snapshot.files_saving=false;unlocks++;pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    return true;
}
bool p4_runtime_program_file_write_begin(uint64_t epoch,PipNcDiagnostic *err){
    CHECK(epoch&&epoch==session.epoch);
    if(epoch!=snapshot.controller_epoch)return pipnc_diagnostic_fail(err,PIPNC_DIAG_RUNTIME_21115);
    return p4_runtime_files_begin(true,err);
}
void p4_runtime_files_end(bool mutating){CHECK(locked);locked=false;unlocks++;if(mutating)snapshot.files_saving=false;}
bool p4_runtime_save_nc_config_checked(const char *token,uint64_t epoch,const P4MachineSettings *expected,const P4MachineSettings *candidate,PipNcDiagnostic *err){
    CHECK(!locked);saves++;
    CHECK(token&&!strcmp(token,session.owner_token)&&epoch==session.epoch&&expected&&candidate);
    CHECK(!memcmp(expected,&machine,sizeof(machine)));
    if(deny_save){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    P4MachineSettings next=*candidate;if(!p4_machine_settings_rederive(&next,err))return false;
    machine=next;snapshot.mode=P4_CONFIGURING;return true;
}
static bool storage_cleanup;
bool p4_runtime_save_nc_config_checked_result(const char *token,uint64_t epoch,const P4MachineSettings *expected,const P4MachineSettings *candidate,P4StorageCommit *commit,PipNcDiagnostic *err){
    p4_storage_commit_reset(commit);bool ok=p4_runtime_save_nc_config_checked(token,epoch,expected,candidate,err);
    if(ok){commit->committed=true;if(storage_cleanup)p4_storage_commit_cleanup(commit,true,EIO);}
    return ok;
}
static P4NetworkView saved_network;
static unsigned network_saves;
bool p4_file_service_network_view(P4NetworkView *out){
    CHECK(locked&&!snapshot.files_saving);*out=saved_network;return true;
}
bool p4_file_service_save_network(uint32_t revision,P4SettingsMode mode,const char *ssid,const char *hostname,
                                  const char *password,P4StorageCommit *commit,PipNcDiagnostic *err){
    CHECK(locked&&!snapshot.files_saving&&mode==P4_SETTINGS_STATION&&!strcmp(ssid,"Workshop")&&!password);
    if(revision!=saved_network.revision)return pipnc_diagnostic_fail(err,PIPNC_DIAG_STORAGE_NETWORK_REVISION);
    snprintf(saved_network.hostname,sizeof(saved_network.hostname),"%s",hostname);
    saved_network.revision++;saved_network.restart_required=true;
    network_saves++;commit->committed=true;return true;
}
static void fixture(void){
    char fixture_error[128];CHECK(p4_test_machine_fixture(&machine,"src/firmware/Machine.example.ini",fixture_error,sizeof(fixture_error)));
    memset(&snapshot,0,sizeof(snapshot));snapshot.mode=P4_IDLE;snapshot.boot_verified=true;
    snapshot.controller_epoch=17;snapshot.owner_active=true;snapshot.control_configured=true;snapshot.control.mode=P4_CONTROL_STOP;
    snapshot.ethernet_ready=snapshot.machine_config_valid=snapshot.master.all_outputs_zero=true;snapshot.control.epoch=17;
    memset(&session,0,sizeof(session));session.authenticated=session.ready=true;session.epoch=17;strcpy(session.owner_token,"synthetic-owner");
    native_owned=true;storage_cleanup=false;deny_files=deny_save=lose_owner_on_lock=deny_command=false;saves=commands=snapshot_calls=lose_owner_on_snapshot=0;
    command_token[0]=0;command_epoch=0;
}
static cJSON *query(const char *action,const cJSON *data){return p4_ui_query(&session,action,data,&error);}
static cJSON *request(const char *action,const char *raw){cJSON *data=cJSON_Parse(raw);CHECK(data);cJSON *out=query(action,data);cJSON_Delete(data);return out;}
static cJSON *read_settings(void){cJSON *out=request("settings_read","{}");CHECK(out);return out;}
static cJSON *edit_settings(cJSON *record){
    cJSON *data=cJSON_CreateObject();CHECK(data);CHECK(cJSON_AddItemToObject(data,"values",cJSON_Duplicate(field(record,"values"),true)));
    CHECK(cJSON_AddStringToObject(data,"revision",field(record,"revision")->valuestring));return data;
}
static void network_contract(void){
    fixture();native_owned=false;snapshot.owner_active=false;session.owner_token[0]=0;
    saved_network=(P4NetworkView){.mode=P4_SETTINGS_STATION,.hostname="pipnc",.ssid="Workshop",
        .revision=10,.password_set=true,.editable=true};
    cJSON *out=request("network_read","{}");CHECK(out&&cJSON_GetArraySize(out)==7&&cJSON_IsTrue(field(out,"password_set")));
    CHECK(!field(out,"password")&&!field(out,"admin_key"));cJSON_Delete(out);
    const char edit[]="{\"hostname\":\"pipnc-test\",\"mode\":\"station\",\"ssid\":\"Workshop\",\"revision\":10}";
    session.observer=true;
    CHECK(!request("network_save",edit)&&error.id==PIPNC_DIAG_UI_OBSERVER&&!network_saves);
    session.observer=false;session.ready=false;
    CHECK(!request("network_save",edit)&&!network_saves);
    session.ready=true;
    CHECK(!request("network_save","{\"hostname\":\"pipnc\",\"mode\":\"station\",\"ssid\":\"Workshop\",\"revision\":10,\"admin_key\":\"unexpected\"}"));
    snapshot.mode=P4_RUNNING;snapshot.control.program_active=true;session.input_locked=true;
    out=request("network_save",edit);CHECK(out&&cJSON_IsTrue(field(field(out,"commit"),"committed")));
    CHECK(network_saves==1&&snapshot.mode==P4_RUNNING&&!commands&&!locked&&snapshot.control.program_active);
    cJSON_Delete(out);
    CHECK(!request("network_save",edit)&&error.id==PIPNC_DIAG_STORAGE_NETWORK_REVISION&&network_saves==1);
    out=request("network_read","{}");CHECK(out&&cJSON_IsTrue(field(out,"restart_required"))&&
        !strcmp(field(out,"hostname")->valuestring,"pipnc-test"));cJSON_Delete(out);
}
static void settings_contract(void){
    fixture();cJSON *record=read_settings(),*values=field(record,"values");
    CHECK(axis(values,"axis_max_speed",0)->valuedouble==100&&axis(values,"axis_max_speed",1)->valuedouble==100&&axis(values,"axis_max_speed",2)->valuedouble==30);
    CHECK(!field(values,"max_speed")&&!field(values,"acceleration")&&!field(values,"touch")&&!field(values,"probing")&&!field(values,"positions"));
    CHECK(cJSON_IsArray(field(record,"supported_paths"))&&cJSON_GetArraySize(field(record,"readonly_paths"))==4);
    CHECK(cJSON_IsObject(field(record,"active_values"))&&!cJSON_IsTrue(field(record,"pending"))&&!cJSON_IsTrue(field(record,"restart_required")));
    CHECK(strlen(field(record,"revision")->valuestring)==64&&axis(record,"steps_per_mm",2)->valuedouble==1280);
    cJSON *data=edit_settings(record),*out=query("settings_save",data);CHECK(out&&saves==0);cJSON_Delete(out);cJSON_Delete(data);
    data=edit_settings(record);values=field(data,"values");
    cJSON_SetNumberValue(axis(values,"axis_max_speed",2),20.12345);
    cJSON_SetNumberValue(axis(values,"axis_acceleration",1),35.5);cJSON_SetNumberValue(axis(values,"axis_deceleration",1),25.25);
    out=query("settings_save",data);CHECK(out&&saves==1);
    CHECK(machine.axis[0].max_speed==100&&machine.axis[1].max_speed==100&&machine.axis[2].max_speed==20.12345);
    CHECK(machine.axis[1].acceleration==35.5&&machine.axis[1].deceleration==25.25&&machine.axis[2].path_deadband==.01);
    CHECK(cJSON_IsTrue(field(out,"pending"))&&cJSON_IsNull(field(out,"active_values"))&&!cJSON_IsTrue(field(out,"restart_required")));
    CHECK(strcmp(field(out,"revision")->valuestring,field(record,"revision")->valuestring));
    cJSON_Delete(out);cJSON_Delete(data);cJSON_Delete(record);
    snapshot.mode=P4_IDLE;snapshot.control_configured=false;record=read_settings();CHECK(cJSON_IsNull(field(record,"active_values"))&&cJSON_IsTrue(field(record,"pending")));cJSON_Delete(record);
}
static void settings_rejections(void){
    for(unsigned kind=0;kind<10;kind++){
        fixture();cJSON *record=read_settings(),*data=edit_settings(record),*v=field(data,"values");
        switch(kind){
            case 0:cJSON_SetNumberValue(axis(v,"pulses_per_revolution",0),200);break;
            case 1:cJSON_ReplaceItemInArray(field(field(v,"homing"),"order"),0,cJSON_CreateString("X"));break;
            case 2:cJSON_AddObjectToObject(v,"touch");break;
            case 3:cJSON_SetNumberValue(axis(v,"axis_max_speed",2),101);break;
            case 4:cJSON_SetNumberValue(axis(v,"axis_acceleration",2),126);break;
            case 5:cJSON_ReplaceItemInObjectCaseSensitive(field(v,"axis_deceleration"),"Y",cJSON_CreateTrue());break;
            case 6:cJSON_DeleteItemFromObjectCaseSensitive(field(v,"mm_per_revolution"),"X");break;
            case 7:cJSON_SetNumberValue(cJSON_GetArrayItem(axis(v,"limits",0),1),-1);break;
            case 8:cJSON_SetValuestring(field(data,"revision"),"old");break;
            case 9:machine.workspace.z_guard=!machine.workspace.z_guard;break;
        }
        char before[4097],after[4097];CHECK(p4_machine_settings_serialize(&machine,before,sizeof(before),&error));
        CHECK(!query("settings_save",data)&&error.id&&saves==0);
        if(kind==5)CHECK(error.id==PIPNC_DIAG_UI_XYZ_PARAMETERS&&error.axis==1&&!strcmp(error.token,"axis_deceleration"));
        if(kind==6)CHECK(error.id==PIPNC_DIAG_UI_XYZ_PARAMETERS&&error.axis==0&&!strcmp(error.token,"mm_per_revolution"));
        CHECK(p4_machine_settings_serialize(&machine,after,sizeof(after),&error)&&!strcmp(before,after));
        cJSON_Delete(data);cJSON_Delete(record);
    }
    fixture();cJSON *record=read_settings(),*data=edit_settings(record);
    cJSON_SetNumberValue(axis(field(data,"values"),"axis_max_speed",2),20);
    snapshot.mode=P4_RUNNING;snapshot.control.mode=P4_CONTROL_HOLD;snapshot.control.reference_mask=snapshot.control.enable_mask=7;
    for(unsigned a=0;a<3;a++)snapshot.control.output.control[a]=5;
    cJSON *saved=query("settings_save",data);CHECK(saved&&machine.axis[2].max_speed==20&&saves==1);
    CHECK(cJSON_IsTrue(field(saved,"pending"))&&cJSON_IsNull(field(saved,"active_values")));cJSON_Delete(saved);
    cJSON_Delete(record);cJSON_Delete(data);
}
static cJSON *save_tool(void);
static void ownership(void){
    for(unsigned kind=0;kind<17;kind++){
        fixture();switch(kind){
            case 0:session.authenticated=false;break;case 1:session.observer=true;break;case 2:session.ready=false;break;
            case 3:session.epoch=18;break;case 4:native_owned=false;break;case 5:snapshot.owner_active=false;break;
            case 6:snapshot.program_ready=true;break;case 7:snapshot.program_preparing=true;break;
            case 8:snapshot.control.program_attached=true;break;case 9:snapshot.control.program_active=true;break;
            case 10:snapshot.control.recovery_active=true;break;case 11:snapshot.control.mode=P4_CONTROL_HOME;break;
            case 12:snapshot.control.output.velocity[1]=1;break;case 13:snapshot.control.output.aux_mask=1;break;
            case 14:snapshot.control.planned_velocity[0]=.1;break;case 15:snapshot.control.output_velocity[2]=NAN;break;
            case 16:snapshot.control.output.control[0]=1;break;
        }
        cJSON *data=save_tool();
        unsigned before=locks;CHECK(!query("tools_save",data));CHECK(locks==before);cJSON_Delete(data);
    }
    fixture();cJSON *data=save_tool();lose_owner_on_lock=true;
    CHECK(!query("tools_save",data));CHECK(!locked&&locks==unlocks);cJSON_Delete(data);
}
static void files(void){
    fixture();cJSON *out=request("program_list","{}");CHECK(out&&cJSON_GetArraySize(field(out,"programs"))==0);cJSON_Delete(out);
    const char *source="G21 G90\r\n(ä UTF8 exact)\r\nG1 X1 F600\r\n";
    cJSON *data=cJSON_CreateObject();CHECK(cJSON_AddStringToObject(data,"name","Exact source.nc")&&cJSON_AddStringToObject(data,"source",source));
    session.input_locked=true;session.owner_token[0]=0;native_owned=snapshot.owner_active=false;
    out=query("program_save",data);CHECK(out&&cJSON_IsTrue(field(out,"saved"))&&!session.owner_token[0]);cJSON_Delete(out);
    const char *name="{\"name\":\"Exact source.nc\"}";
    const PipNcDiagnosticId denied[]={PIPNC_DIAG_UI_OBSERVER,PIPNC_DIAG_UI_OBSERVER,PIPNC_DIAG_UI_READY_REQUIRED,
        PIPNC_DIAG_UI_VERSION_MISMATCH,PIPNC_DIAG_UI_READY_REQUIRED,PIPNC_DIAG_RUNTIME_21115};
    const P4UiSession valid=session;
    for(unsigned i=0;i<sizeof(denied)/sizeof(*denied);i++){
        session=valid;
        switch(i){case 0:session.authenticated=false;break;case 1:session.observer=true;break;
            case 2:session.ready=false;break;case 3:session.ui_version_mismatch=true;break;
            case 4:session.epoch=0;break;case 5:session.epoch++;break;}
        unsigned before=locks;
        CHECK(!query("program_save",data)&&error.id==denied[i]);
        CHECK(!request("program_delete",name)&&error.id==denied[i]&&locks==before);
    }
    session=valid;session.observer=true;
    out=request("program_load","{\"name\":\"Exact source.nc\"}");CHECK(out&&!strcmp(field(out,"source")->valuestring,source));cJSON_Delete(out);
    out=request("program_list","{}");CHECK(out&&cJSON_GetArraySize(field(out,"programs"))==1);CHECK(field(cJSON_GetArrayItem(field(out,"programs"),0),"size_bytes")->valuedouble==strlen(source));cJSON_Delete(out);
    session=valid;cJSON_Delete(data);
    CHECK(!request("program_save","{\"name\":\"../Network.ini\",\"source\":\"x\"}"));CHECK(!request("program_save","{\"name\":\"x.nc\",\"source\":\"x\",\"extra\":1}"));
    CHECK(!request("program_load","{\"name\":\"Exact source.nc\",\"name\":\"other.nc\"}"));
    CHECK(!request("program_list","{\"path\":\"/\"}"));CHECK(!request("program_delete","{\"name\":true}"));
    snapshot.owner_active=true; /* Another session controls motion. */
    out=request("program_delete",name);CHECK(out&&cJSON_IsTrue(field(out,"deleted"))&&!session.owner_token[0]);cJSON_Delete(out);
    out=request("program_list","{}");CHECK(out&&!cJSON_GetArraySize(field(out,"programs")));cJSON_Delete(out);CHECK(!locked&&locks==unlocks);
}
static cJSON *save_tool(void){
    cJSON *read=request("tools_read","{}");CHECK(read);
    cJSON *data=cJSON_Parse("{\"tools\":[{\"number\":1,\"name\":\"Fräser\",\"diameter\":4,\"diameter_correction\":0.2}],\"selected_tool\":1}");CHECK(data);
    CHECK(cJSON_AddStringToObject(data,"revision",field(read,"revision")->valuestring));cJSON_Delete(read);return data;
}
static unsigned cooperate_calls;
static void cooperate(void){cooperate_calls++;}
static unsigned json_allocations,json_fail_at,json_live;
static void *json_allocate(size_t length){
    if(++json_allocations==json_fail_at)return NULL;
    void *out=malloc(length);if(out)json_live++;return out;
}
static void json_release(void *pointer){if(pointer){CHECK(json_live);json_live--;free(pointer);}}
static void allocation_failures(void){
    fixture();cJSON *data=cJSON_CreateObject();CHECK(data);
    for(unsigned at=1;at<=180;at++){
        cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};json_allocations=json_live=0;json_fail_at=at;cJSON_InitHooks(&hooks);
        cJSON *out=query("settings_read",data);
        if(out)CHECK(field(out,"values")&&field(out,"active_values")&&field(out,"supported_paths")&&field(out,"readonly_paths")&&field(out,"revision"));else CHECK(error.id);
        cJSON_Delete(out);CHECK(!json_live&&!locked);cJSON_InitHooks(NULL);
    }
    cJSON_Delete(data);
    /* A receipt-allocation failure must not enqueue a native start. */
    const char *actions[]={"controller_start","controller_shadow"};
    for(unsigned a=0;a<2;a++)for(unsigned at=1;at<=3;at++){
        fixture();data=cJSON_CreateObject();CHECK(data);
        cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};json_allocations=json_live=0;json_fail_at=at;cJSON_InitHooks(&hooks);
        cJSON *out=query(actions[a],data);CHECK(!out&&!commands&&error.id);cJSON_Delete(out);CHECK(!json_live);cJSON_InitHooks(NULL);cJSON_Delete(data);
    }
    /* Compact compile metadata/context is observational and owns every copy,
     * including OOM after the checked IR already exists. */
    fixture();data=cJSON_Parse("{\"source\":\"G1 X1 F60\",\"preview_tool_diameter\":null}");CHECK(data);
    cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};json_allocations=json_live=json_fail_at=0;cJSON_InitHooks(&hooks);
    cJSON *out=query("program_compile",data);CHECK(out);unsigned total=json_allocations;cJSON_Delete(out);CHECK(!json_live);cJSON_InitHooks(NULL);
    for(unsigned at=1;at<=total;at++){
        json_allocations=json_live=0;json_fail_at=at;cJSON_InitHooks(&hooks);out=query("program_compile",data);
        CHECK(!out&&error.id&&!json_live&&!commands&&!saves&&!snapshot.program_id&&!locked);cJSON_InitHooks(NULL);
    }
    cJSON_Delete(data);
}
static void controller_contract(void){
    const char *actions[]={"controller_start","controller_shadow"};
    for(unsigned a=0;a<2;a++){
        fixture();CHECK(p4_ui_query_handles(actions[a]));
        /* No bus sample/REF is fabricated or required before the very first
         * start. A closed master's initial pending limits ACK is permitted. */
        snapshot.workspace_pending=true;P4RuntimeSnapshot before=snapshot;unsigned before_locks=locks;
        cJSON *out=request(actions[a],"{}");CHECK(out&&cJSON_IsTrue(field(out,"accepted"))&&cJSON_GetArraySize(out)==1);
        CHECK(commands==1&&last_command==(a?P4_RUN_SHADOW:P4_START)&&!strcmp(command_token,session.owner_token)&&command_epoch==session.epoch);
        CHECK(!memcmp(&before,&snapshot,sizeof(snapshot))&&locks==before_locks&&!saves);cJSON_Delete(out);
        const char *bad[]={"{\"epoch\":17}","{\"force\":true}","{\"accepted\":true}","[]","null","{\"extra\":1,\"extra\":2}"};
        for(unsigned b=0;b<sizeof(bad)/sizeof(*bad);b++){fixture();CHECK(!request(actions[a],bad[b])&&!commands&&error.id);}
        for(unsigned kind=0;kind<35;kind++){
            fixture();switch(kind){
                case 0:session.authenticated=false;break;case 1:session.observer=true;break;case 2:session.ready=false;break;
                case 3:session.epoch=0;break;case 4:session.epoch=18;break;case 5:native_owned=false;break;case 6:snapshot.owner_active=false;break;
                case 7:snapshot.boot_verified=false;break;case 8:snapshot.ethernet_ready=false;break;case 9:snapshot.machine_config_valid=false;break;
                case 10:snapshot.control_configured=false;break;case 11:snapshot.controller_epoch=18;break;case 12:snapshot.control.epoch=16;break;
                case 13:snapshot.mode=P4_RUNNING;break;case 14:snapshot.master.opened=true;break;case 15:snapshot.master.state=P4_MASTER_OPERATIONAL;break;
                case 16:snapshot.master.motion_enabled=true;break;case 17:snapshot.master.recovery_active=true;break;case 18:snapshot.master.all_outputs_zero=false;break;
                case 19:snapshot.control.output.aux_mask=1;break;case 20:snapshot.control.output.control[0]=1;break;case 21:snapshot.control.output.velocity[1]=1;break;
                case 22:snapshot.control.planned_velocity[0]=NAN;break;case 23:snapshot.control.output_velocity[2]=.1;break;case 24:snapshot.control.enable_mask=7;break;
                case 25:snapshot.program_ready=true;break;case 26:snapshot.program_preparing=true;break;case 27:snapshot.shadow_active=true;break;
                case 28:snapshot.benchmark_active=true;break;case 29:snapshot.control.program_active=true;break;case 30:snapshot.control.program_attached=true;break;
                case 31:snapshot.control.recovery_active=true;break;case 32:snapshot.control.mode=P4_CONTROL_HOME;break;
                case 33:session.epoch=16;break;case 34:snapshot.control.epoch=18;break;
            }
            CHECK(!request(actions[a],"{}")&&!commands&&error.id);
        }
        for(unsigned byte=0;byte<P4_MASTER_OUTPUT_BYTES;byte++){
            fixture();snapshot.master.outputs[byte]=1;CHECK(!request(actions[a],"{}")&&!commands);
        }
        fixture();lose_owner_on_snapshot=2;CHECK(!request(actions[a],"{}")&&commands==1&&error.id==PIPNC_DIAG_UNKNOWN);
        fixture();deny_command=true;CHECK(!request(actions[a],"{}")&&commands==1&&error.id==PIPNC_DIAG_UNKNOWN);
    }
}
static void tools_and_compiler(void){
    fixture();cJSON *data=save_tool(),*out=query("tools_save",data);CHECK(out);
    CHECK(field(cJSON_GetArrayItem(field(out,"tools"),0),"effective_diameter")->valuedouble==4.2);
    CHECK(!query("tools_save",data)&&error.id==PIPNC_DIAG_FILES_TOOL_REVISION_CONFLICT);cJSON_Delete(data);
    cJSON *compile_data=cJSON_Parse("{\"source\":\"G1 X10 F600\\nM2\\n\",\"tool_number\":1}");CHECK(compile_data);
    /* Source bytes and document key use exactly the same helper/tool snapshot
     * as the native runtime preparer, without attaching its plan. */
    cJSON_SetValuestring(field(compile_data,"source"),"G1 X10 F600\nM2\n");
    CHECK(cJSON_AddStringToObject(compile_data,"tool_revision",field(out,"revision")->valuestring));
    session.observer=true;native_owned=false;
    native_program_set_yield(cooperate);cJSON *compiled=query("program_compile",compile_data);CHECK(compiled&&cooperate_calls>0);
    CHECK(!strcmp(field(compiled,"source")->valuestring,field(compile_data,"source")->valuestring));
    const cJSON *compact=field(compiled,"preview"),*context=field(compiled,"compile_context");
    CHECK(cJSON_IsFalse(field(compact,"drawing_available"))&&cJSON_IsFalse(field(compact,"drawing_simplified")));
    CHECK(cJSON_IsArray(field(compact,"segments"))&&!cJSON_GetArraySize(field(compact,"segments")));
    CHECK(cJSON_IsArray(field(compact,"segment_tool_diameters"))&&!cJSON_GetArraySize(field(compact,"segment_tool_diameters")));
    CHECK(cJSON_IsArray(field(compact,"segment_instruction_indices"))&&!cJSON_GetArraySize(field(compact,"segment_instruction_indices")));
    CHECK(!field(compact,"blocks")&&!field(compact,"duration_estimate"));
    CHECK(cJSON_IsObject(context)&&cJSON_GetArraySize(context)==2&&!field(context,"source"));
    CHECK(cJSON_Compare(field(context,"tool_number"),field(compile_data,"tool_number"),true));
    CHECK(cJSON_Compare(field(context,"tool_revision"),field(compile_data,"tool_revision"),true));
    const cJSON *drawing=field(compiled,"preview_context");cJSON *profile=p4_program_profile(&machine);CHECK(profile);
    CHECK(cJSON_IsObject(drawing)&&cJSON_GetArraySize(drawing)==2);
    cJSON_DeleteItemFromObjectCaseSensitive(out,"commit");CHECK(cJSON_Compare(field(drawing,"tools"),out,true)&&cJSON_Compare(field(drawing,"profile"),profile,true));cJSON_Delete(profile);
    P4Program program={0};P4ControlConfig config;CHECK(p4_config_control(&machine,&config));
    P4ControlSnapshot control={.epoch=17,.limits_revision=1};
    CHECK(p4_program_prepare_with_tools(&program,field(compile_data,"source")->valuestring,"fixture",1,&machine,&config,&control,false,100,out,1));
    CHECK(!strcmp(field(field(compiled,"preview"),"document_key")->valuestring,program.key));
    CHECK(cJSON_Compare(field(program.document,"preview_context"),drawing,true));
    CHECK(!program.ready&&!program.stream&&!program.events&&!snapshot.program_id&&saves==0);
    p4_program_dispose(&program);cJSON_Delete(compiled);
    cJSON_SetValuestring(field(compile_data,"tool_revision"),"old");CHECK(!query("program_compile",compile_data)&&error.id==PIPNC_DIAG_NC_TOOL_REVISION_CHANGED);
    CHECK(!request("program_compile","{\"source\":\"G1 X1 F600\",\"controller_epoch\":17}"));
    cJSON_Delete(compile_data);cJSON_Delete(out);
    out=request("program_compile","{\"source\":\"G1 X1 F60\"}");CHECK(out&&cJSON_IsObject(field(out,"compile_context"))&&!cJSON_GetArraySize(field(out,"compile_context")));cJSON_Delete(out);
    out=request("program_compile","{\"source\":\"G1 X1 F60\",\"preview_tool_diameter\":null}");CHECK(out&&cJSON_IsNull(field(field(out,"compile_context"),"preview_tool_diameter")));cJSON_Delete(out);
    CHECK(!snapshot.program_id&&saves==0);
    native_program_set_yield(NULL);CHECK(!locked&&locks==unlocks);
}
/* Retired CAM RPC: reject before files, machine/profile reads, compiler
 * cooperation, JSON construction, ownership checks or runtime mutation. */
static void generator_rejected(void){
    fixture();cJSON *data=cJSON_Parse("{\"shape\":{\"length\":20,\"width\":20,\"corner_radius\":10,\"angle\":0},\"cut\":{\"tool_diameter\":4,\"depth\":2,\"stepdown\":1,\"stepover\":1,\"feed\":300,\"entry_feed\":80,\"safe_z\":5,\"mode\":\"clear\"},\"repeat\":{\"count_x\":1,\"count_y\":1,\"delta_x\":30,\"delta_y\":30}}");CHECK(data);
    const P4MachineSettings before_machine=machine;const P4RuntimeSnapshot before_snapshot=snapshot;
    native_program_set_yield(cooperate);
    for(unsigned kind=0;kind<3;kind++){
        session.observer=kind==1;session.authenticated=kind!=2;native_owned=kind==0;
        deny_files=deny_save=true;
        const unsigned before_locks=locks,before_unlocks=unlocks,before_reads=machine_reads,before_snapshots=snapshot_calls,before_cooperate=cooperate_calls;
        CHECK(!p4_ui_query_handles("program_generate"));
        cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};json_allocations=json_live=0;json_fail_at=1;cJSON_InitHooks(&hooks);
        cJSON *out=p4_ui_query(kind==2?NULL:&session,"program_generate",data,&error);
        CHECK(!out&&error.id==PIPNC_DIAG_UI_QUERY_SCHEMA&&json_allocations==0&&json_live==0);cJSON_InitHooks(NULL);
        CHECK(locks==before_locks&&unlocks==before_unlocks&&machine_reads==before_reads&&snapshot_calls==before_snapshots);
        CHECK(cooperate_calls==before_cooperate&&!commands&&!saves&&!locked);
        CHECK(!memcmp(&machine,&before_machine,sizeof(machine))&&!memcmp(&snapshot,&before_snapshot,sizeof(snapshot)));
    }
    native_program_set_yield(NULL);cJSON_Delete(data);
}
static void commit_no_late_allocation(void){
    cJSON_Hooks hooks={.malloc_fn=json_allocate,.free_fn=json_release};unsigned allocations=0;
    for(unsigned variant=0;variant<3;variant++){
        json_allocations=json_live=json_fail_at=0;cJSON_InitHooks(&hooks);
        cJSON *receipt=p4_storage_commit_json_prepare();CHECK(receipt);allocations=json_allocations;
        P4StorageCommit commit={.committed=true};if(variant)p4_storage_commit_cleanup(&commit,variant==2,EIO);
        json_fail_at=json_allocations+1;p4_storage_commit_json_finish(receipt,&commit);
        CHECK(json_allocations==allocations&&cJSON_IsTrue(field(receipt,"committed")));
        CHECK(cJSON_IsTrue(field(receipt,"cleanup_required"))==(variant!=0));
        if(variant)CHECK(field(field(receipt,"message"),"id")->valueint==P4_MSG_STORAGE_CLEANUP_REQUIRED);
        else CHECK(cJSON_IsNull(field(receipt,"message")));
        cJSON_Delete(receipt);CHECK(!json_live);cJSON_InitHooks(NULL);
    }
    for(unsigned at=1;at<=allocations;at++){
        json_allocations=json_live=0;json_fail_at=at;cJSON_InitHooks(&hooks);
        cJSON *receipt=p4_storage_commit_json_prepare();CHECK(!receipt&&!json_live);cJSON_InitHooks(NULL);
    }
}
static void commit_receipts(void){
    fixture();snapshot.mode=P4_RUNNING;snapshot.master.state=P4_MASTER_OPERATIONAL;snapshot.master.opened=true;
    snapshot.master.outputs[0]=P4_MASTER_ALIVE_MASK;snapshot.wifi_connected=false;
    cJSON *record=read_settings(),*data=edit_settings(record);cJSON_SetNumberValue(axis(field(data,"values"),"axis_acceleration",0),30);
    storage_cleanup=true;cJSON *out=query("settings_save",data);CHECK(out&&saves==1);
    const cJSON *commit=field(out,"commit"),*message=field(commit,"message");
    CHECK(cJSON_IsTrue(field(commit,"committed"))&&cJSON_IsTrue(field(commit,"cleanup_required")));
    CHECK(field(message,"id")->valueint==P4_MSG_STORAGE_CLEANUP_REQUIRED&&field(field(message,"params"),"actual")->valueint==EIO);
    CHECK(cJSON_IsTrue(field(out,"pending"))&&!commands&&!locked);cJSON_Delete(out);cJSON_Delete(data);cJSON_Delete(record);
    fixture();snapshot.mode=P4_RUNNING;snapshot.master.state=P4_MASTER_OPERATIONAL;snapshot.master.opened=true;snapshot.master.outputs[0]=1;
    out=request("program_save","{\"name\":\"receipt.nc\",\"source\":\"G1 X1 F60\"}");CHECK(out);
    CHECK(cJSON_IsTrue(field(field(out,"commit"),"committed"))&&cJSON_IsFalse(field(field(out,"commit"),"cleanup_required"))&&cJSON_IsNull(field(field(out,"commit"),"message")));
    CHECK(snapshot.mode==P4_RUNNING&&!snapshot.files_saving&&snapshot.master.outputs[0]==1&&!commands);cJSON_Delete(out);
    out=request("program_delete","{\"name\":\"receipt.nc\"}");CHECK(out&&cJSON_IsTrue(field(field(out,"commit"),"committed")));cJSON_Delete(out);
}
int main(void){
    char temporary[]="/tmp/pipnc-ui-queries-XXXXXX";CHECK(mkdtemp(temporary));snprintf(volume,sizeof(volume),"%s",temporary);
    CHECK(p4_files_tools_refresh(&error));
    CHECK(p4_ui_query_handles("program_compile")&&!p4_ui_query_handles("program_start")&&!p4_ui_query_handles(NULL));
    CHECK(!request("program_start","{}"));CHECK(!request("tools_read","{\"extra\":1}"));
    network_contract();settings_contract();commit_no_late_allocation();commit_receipts();settings_rejections();ownership();files();tools_and_compiler();generator_rejected();controller_contract();allocation_failures();
    char path[256];snprintf(path,sizeof(path),"%s/Tools/T0001.json",volume);CHECK(!unlink(path));snprintf(path,sizeof(path),"%s/Tools/index.json",volume);CHECK(!unlink(path));
    snprintf(path,sizeof(path),"%s/Tools",volume);CHECK(!rmdir(path));snprintf(path,sizeof(path),"%s/GCODE",volume);CHECK(!rmdir(path));CHECK(!rmdir(volume));
    printf("P4 original GUI queries: %u checks passed\n",checks);return 0;
}
