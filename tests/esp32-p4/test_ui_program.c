/* Actual GUI program manager + actual state projection/parser. Runtime plan
 * preparation and the atomic CPU1 broker submission are mocked boundaries.
 * No socket, master, hardware or fake trajectory algorithm.
 * python3 tests/esp32-p4/test_ui_program.py [-v] [--sanitize] */
#include "../../src/firmware/main/p4_ui_program.h"
#include "fixture_machine.h"
#include "../../src/firmware/main/p4_ui_state.h"
#include "../../src/firmware/main/p4_assets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks,preparations,submissions,releases,cancellations,stops,overrides;
static uint64_t now=1000000,assigned=100;
static P4RuntimeSnapshot state;
static P4MachineSettings machine;
static P4UiSession session;
static P4ControlRequest sent[32];
static bool native_owned=true,prepare_fail,submit_fail,change_document,fail_reply;
static void (*in_prepare)(void),(*in_submit)(void);
static char expected_key[65],cache[2048];
static PipNcDiagnostic error;
static const char client[]="browser-synthetic-0123456789012345";
static const char other_client[]="browser-synthetic-9999999999999999";
static const char owner[]="synthetic-native-owner";
static const char replacement[]="replacement-native-owner";
static const char *current_owner=owner;
static cJSON *received_context;
static unsigned allocations,fail_at,live_allocations;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"ui program line%d %s [ID %u]\n",__LINE__,#x,error.id);abort();}}while(0)
static cJSON *get(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
const char *p4_assets_source_sha256(void){return "1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef";}
int64_t esp_timer_get_time(void){return (int64_t)now;}
void p4_runtime_snapshot(P4RuntimeSnapshot *out){*out=state;}
bool p4_runtime_machine(P4MachineSettings *out){*out=machine;return true;}
bool p4_runtime_owned(const char *token){return native_owned&&!strcmp(token,current_owner);}
bool p4_ui_commands_owned(const P4UiSession *s){return s&&p4_runtime_owned(s->owner_token);}
void p4_ui_commands_epoch(uint64_t value,char out[33]){snprintf(out,33,"test-epoch-%llu",(unsigned long long)value);}
void p4_runtime_release(const char *token){
    releases++;
    if(p4_runtime_owned(token)){native_owned=false;state.owner_active=false;state.program_ready=state.program_preparing=false;}
}
void p4_runtime_cancel_program_preparation(const char *token,uint64_t epoch,uint64_t id){
    if(!p4_runtime_owned(token)||epoch!=state.controller_epoch||id!=assigned)return;
    cancellations++;state.program_preparing=state.program_ready=false;
}
bool p4_runtime_abort_program(const char *token,uint64_t epoch,uint64_t id,PipNcDiagnostic *err){
    if(!p4_runtime_owned(token)||epoch!=state.controller_epoch||id!=assigned)return pipnc_diagnostic_fail(err,PIPNC_DIAG_UI_PROGRAM_RUN_IDENTITY);
    stops++;p4_runtime_release(token);state.mode=P4_STOPPING;state.control.reference_mask=0;return true;
}
bool p4_runtime_prepare_program_context(const char *token,const char *source,const char *name,double percent,const cJSON *context,PipNcDiagnostic *err){
    CHECK(p4_runtime_owned(token)&&source&&*source&&name&&percent>=1&&percent<=100);
    preparations++;cJSON_Delete(received_context);received_context=cJSON_Duplicate(context,true);
    if(prepare_fail){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    assigned++;state.program_preparing=true;state.program_ready=false;
    if(in_prepare)in_prepare();
    if(fail_reply)fail_at=allocations+1;
    return true;
}
uint64_t p4_runtime_program_preparation_id(const char *token,uint64_t epoch){return p4_runtime_owned(token)&&epoch==state.controller_epoch?assigned:0;}
bool p4_runtime_override(const char *token,uint64_t epoch,uint64_t id,double percent,PipNcDiagnostic *err){
    (void)err;CHECK(p4_runtime_owned(token)&&epoch==state.controller_epoch&&id==state.program_id&&percent>=1&&percent<=100);overrides++;return true;
}
char *p4_runtime_program_document_bound(P4RuntimeSnapshot *out){
    *out=state;if(!cache[0])return NULL;
    size_t length=strlen(cache);char *copy=malloc(length+1);CHECK(copy);memcpy(copy,cache,length+1);
    if(change_document)state.program_id++;
    return copy;
}
static bool submit(const char *token,uint64_t epoch,const P4ControlRequest *request,PipNcDiagnostic *err){
    CHECK(p4_runtime_owned(token)&&epoch==state.controller_epoch&&request->epoch==epoch&&submissions<32);
    sent[submissions++]=*request;
    if(in_submit)in_submit();
    if(submit_fail){pipnc_diagnostic_fail(err,PIPNC_DIAG_UNKNOWN);return false;}
    return true;
}
static void word(unsigned a,unsigned offset,unsigned value){state.master.outputs[1+8*a+offset]=(uint8_t)value;state.master.outputs[1+8*a+offset+1]=(uint8_t)(value>>8);}
static void fresh(void){state.master.sample_time_us=state.control.sample_us=now;}
static void fixture(void){
    state.mode=P4_FAULT;
    p4_ui_program_tick(submit,now);
    p4_ui_program_closed(current_owner);
    current_owner=owner;
    char fixture_error[128];CHECK(p4_test_machine_fixture(&machine,"src/firmware/Machine.example.ini",fixture_error,sizeof(fixture_error)));
    memset(&state,0,sizeof(state));state.mode=P4_RUNNING;state.core_state=P4_CORE_RUN;state.boot_verified=state.control_configured=state.machine_config_valid=state.owner_active=state.ethernet_ready=true;
    state.controller_epoch=17;state.stored_limits_revision=3;
    state.master.opened=state.master.mapped=state.master.link_up=state.master.inputs_valid=true;state.master.state=P4_MASTER_OPERATIONAL;state.master.last_wkc=P4_MASTER_EXPECTED_WKC;state.master.discovered_slaves=P4_MASTER_SLAVES;state.master.aggregate_al_state=8;
    state.master.outputs[0]=P4_MASTER_ALIVE_MASK;state.master.di_valid=true;state.master.digital_inputs=3;
    state.control.epoch=17;state.control.configured=true;state.control.mode=P4_CONTROL_HOLD;state.control.reference_mask=state.control.enable_mask=7;state.control.limits_revision=3;state.control.finished=true;
    for(unsigned a=0;a<3;a++){word(a,4,5);state.control.output.control[a]=5;state.master.drives[a].status_word=3;}
    memset(&session,0,sizeof(session));session.authenticated=session.ready=true;session.epoch=17;strcpy(session.owner_token,owner);
    memset(expected_key,'a',64);expected_key[64]=0;
    preparations=submissions=releases=cancellations=stops=overrides=0;native_owned=true;prepare_fail=submit_fail=change_document=fail_reply=false;in_prepare=in_submit=NULL;cache[0]=0;error.id=0;fresh();
    cJSON_Delete(received_context);received_context=NULL;
}
static cJSON *start_data(void){
    cJSON *data=cJSON_CreateObject();CHECK(data);
    CHECK(cJSON_AddStringToObject(data,"source","G1 X10 F600\nM2\n")&&cJSON_AddStringToObject(data,"document_key",expected_key)&&cJSON_AddStringToObject(data,"client_token",client)&&cJSON_AddNumberToObject(data,"override_percent",100));return data;
}
static cJSON *request(const char *action,const cJSON *data){return p4_ui_program_request(&session,action,data,submit,&error);}
static cJSON *started(void){cJSON *data=start_data(),*out=request("program_start",data);cJSON_Delete(data);CHECK(out);p4_ui_program_reply(owner,true);return out;}
static cJSON *binding(void){
    cJSON *data=cJSON_CreateObject();char run[40];snprintf(run,sizeof(run),"p4-%llu",(unsigned long long)assigned);
    CHECK(cJSON_AddStringToObject(data,"run_id",run)&&cJSON_AddStringToObject(data,"client_token",client));return data;
}
static void prepared(void){
    state.program_preparing=false;state.program_ready=true;state.program_id=assigned;strcpy(state.program_key,expected_key);state.program_motion_count=1;state.program_event_count=2;
    state.program_message=p4_message(P4_MSG_NONE);pipnc_diagnostic_clear(&state.program_error);fresh();
}
static void running(void){
    state.program_ready=false;state.control.program_id=assigned;state.control.program_active=state.control.program_attached=true;state.control.program_finished=false;state.control.program_phase=P4_PHASE_RUNNING;state.control.mode=P4_CONTROL_PROGRAM;
    fresh();p4_ui_program_tick(submit,now);
}
static void active_fixture(void){fixture();cJSON_Delete(started());prepared();p4_ui_program_tick(submit,now);CHECK(submissions==1);running();}
static void start_once(void){
    fixture();cJSON *data=start_data(),*out=request("program_start",data),*program=get(out,"program");CHECK(out);cJSON_Delete(data);
    CHECK(!state.shadow_passed);
    CHECK(preparations==1&&submissions==0&&get(out,"can_control")->type==cJSON_True);
    CHECK(!strcmp(get(program,"status")->valuestring,"running")&&get(program,"native_phase")->valuedouble==P4_PHASE_PREPARING);
    CHECK(cJSON_IsString(get(program,"run_id"))&&cJSON_IsNull(get(program,"native_id"))&&cJSON_IsNull(get(program,"position"))&&cJSON_IsNull(get(program,"source_line")));cJSON_Delete(out);
    for(unsigned i=0;i<24;i++){fresh();p4_ui_program_tick(submit,now);now+=1000;}CHECK(!submissions);
    prepared();p4_ui_program_tick(submit,now);CHECK(!submissions);p4_ui_program_reply("another-owner",true);p4_ui_program_tick(submit,now);CHECK(!submissions);
    p4_ui_program_reply(owner,true);p4_ui_program_tick(submit,now);CHECK(submissions==1&&sent[0].mode==P4_CONTROL_PROGRAM&&sent[0].id==assigned&&!sent[0].pause&&sent[0].aux_mask==0);
    for(unsigned i=0;i<20;i++){fresh();p4_ui_program_tick(submit,now);now+=1000;}CHECK(submissions==1);
    running();p4_ui_program_tick(submit,now);CHECK(submissions==1&&!releases);
}
static void admission(void){
    for(unsigned kind=0;kind<31;kind++){
        fixture();cJSON *data=start_data();
        switch(kind){
            case 0:session.observer=true;break;case 1:session.authenticated=false;break;case 2:session.ready=false;break;case 3:session.epoch++;break;
            case 4:native_owned=false;break;case 5:state.control.reference_mask=3;break;case 6:state.control.output.control[1]=1;break;case 7:word(1,4,1);break;
            case 8:state.master.outputs[0]=P4_MASTER_ALIVE_MASK|2U;break;case 9:state.control.planned_velocity[0]=.1;break;case 10:state.workspace_pending=true;break;
            case 11:state.control.limits_revision++;break;case 12:state.control.sample_us=now-10001;break;case 13:state.master.last_wkc=8;break;
            case 14:cJSON_AddNumberToObject(data,"rapid_speed_mm_s",30);break;case 15:cJSON_SetValuestring(get(data,"client_token"),"short");break;
            case 16:get(data,"override_percent")->valuedouble=NAN;break;case 17:cJSON_AddNumberToObject(data,"preview_tool_diameter",INFINITY);break;
            case 18:cJSON_AddBoolToObject(data,"tool_number",true);break;case 19:cJSON_AddStringToObject(data,"tool_revision",expected_key);break;
            case 20:cJSON_AddStringToObject(data,"source","duplicated");break;
            case 21:session.manual.kind=P4_UI_MANUAL_TOUCH;break;
            case 22:session.input_locked=true;break;
            case 23:state.core_events[0].pending=true;state.core_state=P4_CORE_STOP;break;
            case 24:state.core_events[1].pending=true;state.core_state=P4_CORE_STOP;break;
            case 25:state.core_state=P4_CORE_STOP;break;
            case 26:state.master.outputs[0]=P4_MASTER_ALIVE_MASK|128U;break;
            case 27:state.files_saving=true;break;
            case 28:state.control.sample_us=state.master.sample_time_us=now-20000;break;
            case 29:state.master.di_valid=false;break;
            case 30:state.ethernet_ready=false;break;
        }
        if(kind==28){
            cJSON *projection=p4_ui_state(&state,&machine,&session,1,now,NULL);CHECK(projection);
            CHECK(cJSON_IsTrue(get(get(get(get(projection,"controller"),"permissions"),"program_start"),"allowed")));
            cJSON_Delete(projection);
        }
        CHECK(!request("program_start",data)&&preparations==0&&submissions==0);cJSON_Delete(data);
    }
}
static void context_and_failures(void){
    fixture();cJSON *data=start_data();CHECK(cJSON_AddNumberToObject(data,"preview_tool_diameter",4.2)&&cJSON_AddNumberToObject(data,"tool_number",1)&&cJSON_AddStringToObject(data,"tool_revision",expected_key));
    cJSON *out=request("program_start",data);CHECK(out&&cJSON_GetArraySize(received_context)==3);
    CHECK(get(received_context,"preview_tool_diameter")->valuedouble==4.2&&!get(received_context,"source")&&!get(received_context,"client_token"));cJSON_Delete(data);cJSON_Delete(out);
    for(unsigned kind=0;kind<10;kind++){
        fixture();cJSON_Delete(started());prepared();
        switch(kind){case 0:state.program_id++;break;case 1:strcpy(state.program_key,"wrong");break;case 2:state.program_ready=false;state.program_error=pipnc_diagnostic(PIPNC_DIAG_UNKNOWN);break;
            case 3:state.control.position_count[1]=3;break;case 4:state.control.limits_revision++;break;case 5:state.controller_epoch++;break;
            case 6:native_owned=false;break;case 7:state.control.reference_mask=0;break;case 8:state.master.inputs_valid=false;break;case 9:assigned++;break;}
        p4_ui_program_tick(submit,now);CHECK(!submissions);fresh();state.program_ready=true;p4_ui_program_tick(submit,now);CHECK(!submissions);
    }
    fixture();prepare_fail=true;data=start_data();CHECK(!request("program_start",data)&&preparations==1&&!submissions);cJSON_Delete(data);
    fixture();cJSON_Delete(started());prepared();submit_fail=true;p4_ui_program_tick(submit,now);CHECK(submissions==1&&!stops);fresh();p4_ui_program_tick(submit,now);CHECK(submissions==1);
}
static void close_during_prepare(void){p4_ui_program_closed(owner);}
static void rejected_preparation_keeps_owner(void){
    for(unsigned scenario=0;scenario<3;scenario++){
        fixture();cJSON_Delete(started());prepared();
        if(scenario==0){
            state.program_ready=false;state.program_message=p4_message_axis(P4_MSG_CONTROL_SOFT_LIMIT,2);
        }else if(scenario==1){
            state.program_ready=false;state.program_error=pipnc_diagnostic(PIPNC_DIAG_PROGRAM_21009);
        }else strcpy(state.program_key,"unexpected-key");
        p4_ui_program_tick(submit,now);
        CHECK(!submissions&&!stops&&!releases&&cancellations==1&&state.owner_active&&native_owned);
        CHECK(state.control.mode==P4_CONTROL_HOLD&&state.control.reference_mask==7&&state.control.enable_mask==7);
        cJSON *read=cJSON_CreateObject(),*out=request("program_read",read),*job=get(out,"program");
        CHECK(out&&strcmp(get(job,"status")->valuestring,"aborted")==0);
        CHECK(get(job,"native_phase")->valueint==P4_PHASE_START_REJECTED);
        const cJSON *message=get(job,"message"),*validation=get(job,"validation_error");
        if(scenario==0){
            CHECK(get(message,"id")->valueint==P4_MSG_CONTROL_SOFT_LIMIT);
            CHECK(get(get(message,"params"),"axis")->valueint==2);
        }else if(scenario==1){
            CHECK(cJSON_IsNull(message)&&get(validation,"id")->valueint==PIPNC_DIAG_PROGRAM_21009);
        }else CHECK(get(message,"id")->valueint==P4_MSG_PROGRAM_BINDING_INVALID);
        cJSON_Delete(out);cJSON_Delete(read);
        /* A fresh, explicit start uses the same browser lease. */
        cJSON_Delete(started());prepared();p4_ui_program_tick(submit,now);
        CHECK(submissions==1&&!stops&&!releases&&native_owned);
    }
}
static void nested_tick(void){p4_ui_program_tick(submit,now);}
static void close_during_submit(void){p4_ui_program_closed(owner);}
static void cancellation(void){
    fixture();cJSON *pending=start_data(),*accepted=request("program_start",pending);CHECK(accepted);cJSON_Delete(accepted);cJSON_Delete(pending);
    prepared();p4_ui_program_reply(owner,false);p4_ui_program_reply(owner,true);fresh();p4_ui_program_tick(submit,now);CHECK(!submissions&&!stops&&cancellations==1&&native_owned);
    fixture();in_prepare=close_during_prepare;cJSON *data=start_data();CHECK(!request("program_start",data)&&preparations==1&&!stops);cJSON_Delete(data);fresh();p4_ui_program_tick(submit,now);CHECK(!submissions);
    fixture();cJSON_Delete(started());prepared();in_submit=nested_tick;p4_ui_program_tick(submit,now);CHECK(submissions==1);in_submit=NULL;
    fixture();cJSON_Delete(started());prepared();in_submit=close_during_submit;p4_ui_program_tick(submit,now);CHECK(submissions==1&&!stops);in_submit=NULL;fresh();p4_ui_program_tick(submit,now);CHECK(submissions==1);
    active_fixture();p4_ui_program_closed("another-owner");CHECK(!stops);p4_ui_program_closed(owner);
    p4_runtime_release(owner);fresh();p4_ui_program_tick(submit,now);
    CHECK(!stops&&submissions==1&&state.control.program_active&&state.control.reference_mask==7);
    current_owner=replacement;native_owned=state.owner_active=true;strcpy(session.owner_token,replacement);
    cJSON *transfer=binding();cJSON_SetValuestring(get(transfer,"client_token"),other_client);
    cJSON *pause=request("program_pause",transfer);CHECK(pause&&submissions==2&&sent[1].pause);cJSON_Delete(pause);
    cJSON *aborted=request("program_abort",transfer);CHECK(aborted&&stops==1);cJSON_Delete(aborted);cJSON_Delete(transfer);
    fixture();cJSON_Delete(started());data=binding();cJSON *out=request("program_abort",data);CHECK(out&&stops==1&&!submissions);cJSON_Delete(out);cJSON_Delete(data);
    /* A completed snapshot arriving after abort can never arm RUN again. */
    prepared();state.control.program_id=assigned;state.control.program_finished=true;state.control.program_phase=P4_PHASE_COMPLETE;fresh();p4_ui_program_tick(submit,now);CHECK(!submissions);
}
static void pause_resume_override(void){
    active_fixture();state.master.outputs[0]=7;state.control.output.aux_mask=3;fresh();p4_ui_program_tick(submit,now);CHECK(!stops);
    cJSON *data=binding(),*out=request("program_pause",data);CHECK(out&&submissions==2&&sent[1].mode==P4_CONTROL_PROGRAM&&sent[1].pause);cJSON_Delete(out);
    CHECK(!request("program_resume",data)&&submissions==2);
    state.control.program_paused=true;state.control.program_phase=P4_PHASE_PAUSED;fresh();out=request("program_resume",data);CHECK(out&&submissions==3&&!sent[2].pause);cJSON_Delete(out);
    state.control.program_phase=P4_PHASE_M0;state.control.event_index=1;state.control.event_nonce=77;
    CHECK(!request("program_resume",data)&&submissions==3);
    CHECK(cJSON_AddNumberToObject(data,"wait_event_index",1)&&cJSON_AddNumberToObject(data,"wait_nonce",78));CHECK(!request("program_resume",data)&&submissions==3);
    cJSON_SetNumberValue(get(data,"wait_nonce"),77);out=request("program_resume",data);CHECK(out&&submissions==4&&sent[3].mode==P4_CONTROL_EVENT_ACK&&sent[3].event_index==1&&sent[3].event_nonce==77);cJSON_Delete(out);
    state.control.event_nonce=78;CHECK(!request("program_resume",data)&&submissions==4);cJSON_Delete(data);
    data=binding();CHECK(cJSON_AddNumberToObject(data,"override_percent",50));state.control.can_override=false;CHECK(!request("program_override",data)&&!overrides);
    state.control.program_phase=P4_PHASE_PAUSED;state.control.can_override=true;out=request("program_override",data);CHECK(out&&overrides==1&&submissions==4);cJSON_Delete(out);
    state.control.program_phase=P4_PHASE_RUNNING;state.control.program_paused=false;
    word(0,4,1);state.control.output.control[0]=1;state.control.output.velocity[0]=100;
    CHECK((out=request("program_override",data))&&overrides==2&&submissions==4);cJSON_Delete(out);
    state.control.can_override=false;state.control.program_phase=P4_PHASE_M0;CHECK(!request("program_override",data)&&overrides==2);cJSON_Delete(data);
    data=binding();cJSON_SetValuestring(get(data,"client_token"),other_client);CHECK(!request("program_abort",data)&&!stops);cJSON_Delete(data);
}
static void locked_program_controls(void){
    /* Only the native CORE projection decides which event bits inhibit motion. */
    fixture();state.core_events[0].pending=true;cJSON_Delete(started());
    CHECK(preparations==1&&!stops);
    /* A Start accepted before the input lock is an existing bound operation. */
    fixture();cJSON_Delete(started());session.input_locked=true;prepared();
    p4_ui_program_tick(submit,now);CHECK(submissions==1&&!stops&&native_owned);
    running();CHECK(submissions==1&&!stops);
    active_fixture();session.input_locked=true;
    state.master.outputs[0]=7;state.control.output.aux_mask=3;
    fresh();p4_ui_program_tick(submit,now);
    CHECK(!stops&&native_owned&&state.control.reference_mask==7&&state.control.output.aux_mask==3&&submissions==1);
    cJSON *data=binding(),*out=request("program_pause",data);
    CHECK(out&&submissions==2&&sent[1].pause&&!stops);cJSON_Delete(out);
    state.control.program_paused=true;state.control.program_phase=P4_PHASE_PAUSED;
    CHECK(!request("program_resume",data)&&submissions==2&&!stops&&error.id==PIPNC_DIAG_UI_PROGRAM_MOTION_LOCKED);
    cJSON *read=cJSON_CreateObject();CHECK(cJSON_AddStringToObject(read,"client_token",client));out=request("program_read",read);
    CHECK(out&&cJSON_IsTrue(get(out,"can_control"))&&cJSON_IsFalse(get(get(out,"program"),"can_resume")));
    cJSON_Delete(out);cJSON_Delete(read);
    state.control.can_override=true;CHECK(cJSON_AddNumberToObject(data,"override_percent",50));
    CHECK(!request("program_override",data)&&!overrides&&!stops&&error.id==PIPNC_DIAG_UI_PROGRAM_MOTION_LOCKED);
    cJSON_DeleteItemFromObjectCaseSensitive(data,"override_percent");
    session.input_locked=false;out=request("program_resume",data);
    CHECK(out&&submissions==3&&!sent[2].pause&&!stops);cJSON_Delete(out);
    session.input_locked=true;out=request("program_abort",data);
    CHECK(out&&stops==1);cJSON_Delete(out);cJSON_Delete(data);
}
static void read_and_complete(void){
    active_fixture();cJSON *read=cJSON_CreateObject();CHECK(cJSON_AddStringToObject(read,"client_token",client)&&cJSON_AddBoolToObject(read,"include_preview",true));
    snprintf(cache,sizeof(cache),"{\"source\":\"G1 X10 F600\\nM2\\n\",\"preview\":{\"document_key\":\"%s\",\"segments\":[],\"instructions\":[]}}",expected_key);
    cJSON *out=request("program_read",read);CHECK(out&&cJSON_IsTrue(get(out,"can_control"))&&cJSON_IsObject(get(out,"preview_result")));CHECK(!get(get(get(out,"preview_result"),"preview"),"blocks"));cJSON_Delete(out);
    session.observer=true;out=request("program_read",read);CHECK(out&&cJSON_IsFalse(get(out,"can_control")));cJSON_Delete(out);session.observer=false;
    change_document=true;out=request("program_read",read);CHECK(out&&cJSON_IsNull(get(out,"preview_result")));cJSON_Delete(out);change_document=false;state.program_id=assigned;
    state.control.program_active=false;state.control.program_finished=true;state.control.program_phase=P4_PHASE_COMPLETE;state.control.mode=P4_CONTROL_HOLD;fresh();p4_ui_program_tick(submit,now);
    CHECK(!stops&&submissions==1);out=request("program_read",read);CHECK(out&&!strcmp(get(get(out,"program"),"status")->valuestring,"completed"));cJSON_Delete(out);
    state.control.program_attached=false;out=request("program_read",read);CHECK(out&&cJSON_IsTrue(get(get(out,"program"),"can_override"))&&cJSON_IsFalse(get(get(out,"program"),"can_resume")));cJSON_Delete(out);cJSON_Delete(read);
    cJSON *data=binding();CHECK(!request("program_abort",data)&&!stops);cJSON_Delete(data);
}
static void old_terminal_and_deadlines(void){
    fixture();state.program_id=assigned;state.control.program_id=assigned;state.control.program_finished=true;state.control.program_phase=P4_PHASE_COMPLETE;state.control.program_source_line=999;
    strcpy(state.program_key,"old-document-key");strcpy(state.program_name,"previous program");
    cJSON *out=started(),*program=get(out,"program");CHECK(cJSON_IsNull(get(program,"position"))&&cJSON_IsNull(get(program,"source_line"))&&cJSON_IsNull(get(program,"native_id")));
    CHECK(!strcmp(get(program,"document_key")->valuestring,expected_key));cJSON_Delete(out);
    prepared();p4_ui_program_tick(submit,now);CHECK(submissions==1&&!stops);
    /* Late terminal metadata from the old ID cannot complete the new run. */
    fresh();p4_ui_program_tick(submit,now);CHECK(!stops);now+=250001;fresh();p4_ui_program_tick(submit,now);CHECK(!stops);
    state.control.program_id=assigned;state.control.program_finished=true;fresh();p4_ui_program_tick(submit,now);CHECK(submissions==1);
    fixture();cJSON_Delete(started());now+=180000001;fresh();p4_ui_program_tick(submit,now);CHECK(!submissions&&!stops);
    prepared();p4_ui_program_reply(owner,true);fresh();p4_ui_program_tick(submit,now);CHECK(!submissions);
}
static cJSON *base_preparing(void){
    cJSON *base=cJSON_Parse("{\"native_id\":null,\"native_phase\":\"preparing\",\"status\":\"running\",\"run_id\":null,\"document_key\":null,\"source_key\":null,\"position\":null,\"name\":\"\",\"origin\":null,\"total_blocks\":null,\"motion_blocks\":null,\"event_blocks\":null,\"can_pause\":false,\"can_resume\":false,\"can_override\":false}");CHECK(base);cJSON_ReplaceItemInObjectCaseSensitive(base,"native_phase",cJSON_CreateNumber(P4_PHASE_PREPARING));return base;
}
static void pending_metadata_and_override(void){
    fixture();cJSON *data=start_data();cJSON_SetNumberValue(get(data,"override_percent"),50);
    cJSON *out=request("program_start",data);CHECK(out);cJSON *program=get(out,"program");
    CHECK(get(program,"override_requested_percent")->valuedouble==50&&get(program,"override_percent")->valuedouble==100&&cJSON_IsFalse(get(program,"override_preparing")));
    cJSON_Delete(out);cJSON_Delete(data);
    program=base_preparing();cJSON_SetValuestring(get(program,"name"),"old 7948 block job");
    cJSON_ReplaceItemInObjectCaseSensitive(program,"origin",cJSON_Parse("{\"X\":200,\"Y\":200,\"Z\":62.5}"));
    cJSON_ReplaceItemInObjectCaseSensitive(program,"total_blocks",cJSON_CreateNumber(7948));
    cJSON_ReplaceItemInObjectCaseSensitive(program,"motion_blocks",cJSON_CreateNumber(7948));
    CHECK(p4_ui_program_project(program,&session));
    CHECK(cJSON_IsNull(get(program,"total_blocks"))&&cJSON_IsNull(get(program,"motion_blocks"))&&cJSON_IsNull(get(program,"origin"))&&!get(program,"name")->valuestring[0]);
    CHECK(get(program,"override_requested_percent")->valuedouble==50&&get(program,"override_percent")->valuedouble==100);cJSON_Delete(program);
    prepared();p4_ui_program_reply(owner,true);p4_ui_program_tick(submit,now);CHECK(submissions==1);
    data=cJSON_CreateObject();out=request("program_read",data);CHECK(out&&get(get(out,"program"),"total_blocks")->valuedouble==3);cJSON_Delete(out);
    state.control.override_percent=state.control.override_requested_percent=50;running();
    out=request("program_read",data);CHECK(out&&get(get(out,"program"),"override_percent")->valuedouble==50&&get(get(out,"program"),"override_requested_percent")->valuedouble==50);cJSON_Delete(out);cJSON_Delete(data);
    /* The dispatcher can have sampled the pre-START state immediately before
     * tick accepted a newer native snapshot: seen_native alone is not enough. */
    program=base_preparing();CHECK(p4_ui_program_project(program,&session)&&cJSON_IsNull(get(program,"position"))&&cJSON_IsNull(get(program,"native_id")));cJSON_Delete(program);
}
static void terminal_never_masks_foreign_preparation(void){
    for(unsigned kind=0;kind<2;kind++){
        active_fixture();
        if(kind){cJSON *data=binding();cJSON_Delete(request("program_abort",data));cJSON_Delete(data);}
        else{state.control.program_active=false;state.control.program_finished=true;state.control.program_phase=P4_PHASE_COMPLETE;state.control.mode=P4_CONTROL_HOLD;fresh();p4_ui_program_tick(submit,now);}
        cJSON *base=base_preparing(),*before=cJSON_Duplicate(base,true);CHECK(before&&p4_ui_program_project(base,&session)&&cJSON_Compare(base,before,true));
        cJSON_Delete(before);cJSON_Delete(base);
        state.control.program_active=false;state.program_preparing=true;
        snprintf(cache,sizeof(cache),"{\"source\":\"old frozen source\",\"preview\":{\"document_key\":\"%s\",\"segments\":[]}}",expected_key);
        cJSON *read=cJSON_Parse("{\"include_preview\":true}"),*out=request("program_read",read);CHECK(out&&cJSON_IsNull(get(out,"preview_result"))&&cJSON_IsNull(get(get(out,"program"),"run_id")));cJSON_Delete(out);cJSON_Delete(read);
    }
}
static void projection_preserves_page_partition(void){
    const char *details[]={"origin","position","target","motion_fraction","instruction_index","native_motion_index","native_motion_source_line","elapsed_plan_seconds","elapsed_active_seconds","total_plan_seconds","total_plan_known","rolling","buffered_seconds","total_blocks","motion_blocks","event_blocks","loaded_blocks","dwell_remaining_seconds"};
    fixture();cJSON_Delete(started());
    for(unsigned active=0;active<2;active++){
        if(active){prepared();p4_ui_program_tick(submit,now);running();}
        session.view=P4_UI_VIEW_NONE;session.view_id=1;
        cJSON *out=p4_ui_state(&state,&machine,&session,1,now,NULL);CHECK(out);cJSON *program=get(out,"program");CHECK(program);
        for(unsigned i=0;i<sizeof(details)/sizeof(*details);i++)CHECK(!get(program,details[i]));
        CHECK(p4_ui_program_project(program,&session));
        for(unsigned i=0;i<sizeof(details)/sizeof(*details);i++)CHECK(!get(program,details[i]));
        CHECK(cJSON_IsString(get(program,"run_id"))&&cJSON_IsString(get(program,"document_key"))&&get(program,"source_line")&&get(program,"can_resume"));cJSON_Delete(out);
        program=p4_ui_state_program(&state,&machine,&session,now);CHECK(program&&p4_ui_program_project(program,&session));
        for(unsigned i=0;i<sizeof(details)/sizeof(*details);i++)CHECK(get(program,details[i]));
        cJSON_Delete(program);
    }
}
static void *allocate(size_t size){if(++allocations==fail_at)return NULL;void *p=malloc(size);if(p)live_allocations++;return p;}
static void release(void *pointer){if(pointer){CHECK(live_allocations);live_allocations--;free(pointer);}}
static void response_oom(void){
    fixture();cJSON *data=start_data();cJSON_Hooks hooks={.malloc_fn=allocate,.free_fn=release};allocations=live_allocations=0;fail_at=0;cJSON_InitHooks(&hooks);fail_reply=true;
    CHECK(!request("program_start",data)&&preparations==1&&!stops&&!submissions);cJSON_Delete(received_context);received_context=NULL;CHECK(!live_allocations);cJSON_InitHooks(NULL);cJSON_Delete(data);
}
int main(void){
    CHECK(p4_ui_program_handles("program_read")&&!p4_ui_program_handles("program_park")&&!p4_ui_program_handles("program_compile")&&!p4_ui_program_handles(NULL));
    start_once();admission();context_and_failures();rejected_preparation_keeps_owner();cancellation();pause_resume_override();locked_program_controls();read_and_complete();old_terminal_and_deadlines();pending_metadata_and_override();terminal_never_masks_foreign_preparation();projection_preserves_page_partition();response_oom();
    cJSON_Delete(received_context);printf("P4 original program lifecycle: %u checks passed\n",checks);return 0;
}
