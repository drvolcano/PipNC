#include "p4_ui_queries.h"
#include "p4_files.h"
#include "p4_network_json.h"
#include "p4_program.h"
#include "p4_storage_commit_json.h"
#include "../../backend/programs.h"
#include "../../backend/program_ir.h"
#include <math.h>
#include <openssl/sha.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const axes[]={"X","Y","Z"};
static const cJSON *get(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static bool fail(PipNcDiagnostic *error,PipNcDiagnosticId id){return pipnc_diagnostic_fail(error,id);}
static bool fail_field(PipNcDiagnostic *error,PipNcDiagnosticId id,unsigned axis,const char *field){
    if(error&&!error->id){*error=pipnc_diagnostic(id);pipnc_diagnostic_axis(error,axis);pipnc_diagnostic_token(error,field);}return false;
}
static const char *string(const cJSON *o,const char *key,size_t max){
    const cJSON *v=get(o,key);return cJSON_IsString(v)&&v->valuestring&&strlen(v->valuestring)<=max?v->valuestring:NULL;
}
static bool keys(const cJSON *o,const char *allowed){
    if(!cJSON_IsObject(o))return false;
    for(const cJSON *a=o->child;a;a=a->next){
        if(!a->string)return false;
        bool found=false;const char *p=allowed;size_t n=strlen(a->string);
        while(*p){const char *end=strchr(p,',');size_t length=end?(size_t)(end-p):strlen(p);
            if(n==length&&!memcmp(a->string,p,n)){found=true;break;}
            if(!end)break;
            p=end+1;
        }
        if(!found)return false;
        for(const cJSON *b=a->next;b;b=b->next)if(b->string&&!strcmp(a->string,b->string))return false;
    }
    return true;
}
static bool valid_json(const cJSON *o,unsigned depth,size_t *budget){
    if(!o||depth>16||!*budget)return false;
    --*budget;
    if(cJSON_IsNumber(o))return isfinite(o->valuedouble);
    if(cJSON_IsString(o))return o->valuestring!=NULL;
    if(cJSON_IsBool(o)||cJSON_IsNull(o))return true;
    if(!cJSON_IsObject(o)&&!cJSON_IsArray(o))return false;
    if(cJSON_IsObject(o)&&cJSON_GetArraySize(o)>128)return false;
    for(const cJSON *a=o->child;a;a=a->next){
        if(cJSON_IsObject(o)){
            if(!a->string)return false;
            for(const cJSON *b=a->next;b;b=b->next)if(b->string&&!strcmp(a->string,b->string))return false;
        }
        if(!valid_json(a,depth+1,budget))return false;
    }
    return true;
}
static bool same(const cJSON *a,const cJSON *b){
    if(!a||!b||(a->type&255)!=(b->type&255))return false;
    if(cJSON_IsNumber(a))return a->valuedouble==b->valuedouble;
    if(cJSON_IsString(a))return !strcmp(a->valuestring,b->valuestring);
    if(cJSON_IsArray(a)){
        const cJSON *x=a->child,*y=b->child;
        for(;x&&y;x=x->next,y=y->next)if(!same(x,y))return false;
        return !x&&!y;
    }
    if(cJSON_IsObject(a)){
        if(cJSON_GetArraySize(a)!=cJSON_GetArraySize(b))return false;
        for(const cJSON *x=a->child;x;x=x->next)if(!same(x,get(b,x->string)))return false;
    }
    return true;
}
static bool add(cJSON *o,const char *name,cJSON *value){
    if(!value)return false;
    if(!(name?cJSON_AddItemToObject(o,name,value):cJSON_AddItemToArray(o,value))){cJSON_Delete(value);return false;}
    return true;
}
static bool number(cJSON *o,const char *key,double value){return add(o,key,cJSON_CreateNumber(value));}
static bool empty(const cJSON *data){return keys(data,"")&&!data->child;}
static bool owner_mutation(const char *action){return !strcmp(action,"settings_save")||!strcmp(action,"tools_save")||!strcmp(action,"controller_start")||!strcmp(action,"controller_shadow");}
bool p4_ui_query_handles(const char *action){
    static const char *const actions[]={"settings_read","settings_save","network_read","network_save","tools_read","tools_save","program_list","program_load","program_save","program_delete","program_compile","controller_start","controller_shadow"};
    for(unsigned i=0;action&&i<sizeof(actions)/sizeof(*actions);i++)if(!strcmp(action,actions[i]))return true;
    return false;
}
static bool owned_idle(const P4UiSession *session,bool files_locked,PipNcDiagnostic *error){
    if(!session||!session->authenticated||session->observer||!session->ready||!session->epoch||!p4_ui_commands_owned(session))
        return fail(error,PIPNC_DIAG_UI_QUERY_OWNER_REQUIRED);
    (void)files_locked;
    P4RuntimeSnapshot *s=malloc(sizeof(*s));
    if(!s)return fail(error,PIPNC_DIAG_UI_QUERY_PERMISSION_MEMORY);
    p4_runtime_snapshot(s);
    const P4ControlSnapshot *c=&s->control;
    bool ok=s->boot_verified&&s->controller_epoch==session->epoch&&s->owner_active&&
        (s->mode==P4_IDLE||s->mode==P4_RUNNING||s->mode==P4_FAULT)&&!s->program_preparing&&!s->program_ready&&
        !s->shadow_active&&!s->benchmark_active&&!c->program_active&&!c->program_attached&&!c->recovery_active&&
        !c->output.aux_mask&&(c->mode==P4_CONTROL_STOP||c->mode==P4_CONTROL_HOLD||c->mode==P4_CONTROL_AUX);
    for(unsigned a=0;a<3;a++)ok=ok&&c->output.control[a]==(c->mode==P4_CONTROL_HOLD?5:0)&&
        c->output.velocity[a]==0&&c->planned_velocity[a]==0.&&c->output_velocity[a]==0.;
    free(s);
    return ok||fail(error,PIPNC_DIAG_UI_SAVE_QUIET_REQUIRED);
}
static cJSON *controller(const P4UiSession *session,const char *action,const cJSON *data,PipNcDiagnostic *error){
    if(!empty(data))return fail(error,PIPNC_DIAG_UI_CONTROLLER_SCHEMA),NULL;
    P4RuntimeSnapshot *s=malloc(sizeof(*s));
    if(!s)return fail(error,PIPNC_DIAG_UI_CONTROLLER_PERMISSION_MEMORY),NULL;
    p4_runtime_snapshot(s);const P4ControlSnapshot *c=&s->control;
    bool ok=s->mode==P4_IDLE&&s->boot_verified&&s->ethernet_ready&&s->machine_config_valid&&s->control_configured&&
        s->controller_epoch==session->epoch&&c->epoch==session->epoch&&s->owner_active&&
        !s->program_preparing&&!s->program_ready&&!s->shadow_active&&!s->benchmark_active&&
        !c->program_active&&!c->program_attached&&!c->recovery_active&&!c->enable_mask&&!c->output.aux_mask&&
        s->master.state==P4_MASTER_STOPPED&&!s->master.opened&&!s->master.motion_enabled&&!s->master.recovery_active&&s->master.all_outputs_zero;
    for(unsigned a=0;a<3;a++)ok=ok&&!c->output.control[a]&&!c->output.velocity[a]&&c->planned_velocity[a]==0.&&c->output_velocity[a]==0.;
    for(unsigned i=0;i<P4_MASTER_OUTPUT_BYTES;i++)ok=ok&&!s->master.outputs[i];
    free(s);
    if(!ok)return fail(error,PIPNC_DIAG_UI_CONTROLLER_PREREQUISITES),NULL;
    /* Build the complete receipt before the native state transition. There is
     * no retry, ownership acquisition, motion request or invented state here. */
    cJSON *result=cJSON_CreateObject();
    if(!result||!add(result,"accepted",cJSON_CreateTrue())){cJSON_Delete(result);return NULL;}
    if(!p4_runtime_owned_command(session->owner_token,session->epoch,
        !strcmp(action,"controller_start")?P4_START:P4_RUN_SHADOW,error)){cJSON_Delete(result);return NULL;}
    return result;
}
static bool machine_read(P4MachineSettings *machine,PipNcDiagnostic *error){
    return (p4_runtime_machine(machine)&&p4_machine_settings_valid(machine)&&machine->motion_config_valid)||
        fail(error,PIPNC_DIAG_UI_MACHINE_CONFIG_INVALID);
}
static bool revision(const P4MachineSettings *machine,char out[65],PipNcDiagnostic *error){
    char *ini=malloc(P4_SETTINGS_MAX_BYTES+1);unsigned char digest[32];
    if(!ini)return fail(error,PIPNC_DIAG_UI_SETTINGS_REVISION_MEMORY);
    bool ok=p4_machine_settings_serialize(machine,ini,P4_SETTINGS_MAX_BYTES+1,error)&&SHA256((const unsigned char*)ini,strlen(ini),digest);
    free(ini);if(!ok)return false;
    for(unsigned i=0;i<32;i++)snprintf(out+2*i,3,"%02x",digest[i]);
    return true;
}
static cJSON *settings_values(const P4MachineSettings *machine){
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    const char *groups[]={"pulses_per_revolution","mm_per_revolution","limits","home_position","axis_max_speed","axis_acceleration","axis_deceleration"};
    for(unsigned g=0;g<sizeof(groups)/sizeof(*groups);g++){
        cJSON *map=cJSON_AddObjectToObject(o,groups[g]);if(!map)goto bad;
        for(unsigned a=0;a<3;a++){
            const P4AxisSettings *v=&machine->axis[a];
            const double values[]={machine->full_steps_per_rev*64.,v->mm_per_rev,0.,v->home_mm,v->max_speed,v->acceleration,v->deceleration};
            if(g==2){
                cJSON *bounds=cJSON_CreateArray();if(!bounds)goto bad;
                bool ok=number(bounds,NULL,v->min_mm)&&number(bounds,NULL,v->max_mm);
                if(!ok){cJSON_Delete(bounds);goto bad;}
                if(!add(map,axes[a],bounds))goto bad;
            }else if(!number(map,axes[a],values[g]))goto bad;
        }
    }
    cJSON *home=cJSON_AddObjectToObject(o,"homing");if(!home)goto bad;
    cJSON *order=cJSON_AddArrayToObject(home,"order");if(!order)goto bad;
    for(unsigned i=0;i<3;i++)if(!add(order,NULL,cJSON_CreateString(axes[2-i])))goto bad;
    for(unsigned kind=0;kind<2;kind++){
        cJSON *map=cJSON_AddObjectToObject(home,kind?"release_speed":"seek_speed");if(!map)goto bad;
        for(unsigned a=0;a<3;a++)if(!number(map,axes[a],kind?machine->axis[a].home_release_mm_s:machine->axis[a].home_seek_mm_s))goto bad;
    }
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *settings_result_pending(const P4MachineSettings *machine,bool pending,PipNcDiagnostic *error){
    char hash[65];if(!revision(machine,hash,error))return NULL;
    cJSON *o=cJSON_CreateObject(),*values=settings_values(machine),*active=pending?cJSON_CreateNull():values?cJSON_Duplicate(values,true):NULL;
    if(!o||!values||!active){cJSON_Delete(o);cJSON_Delete(values);cJSON_Delete(active);return NULL;}
    if(!add(o,"values",values)){cJSON_Delete(active);goto bad;}
    if(!add(o,"active_values",active)||!add(o,"revision",cJSON_CreateString(hash))||
       !add(o,"restart_required",cJSON_CreateFalse()))goto bad;
    if(!add(o,"pending",cJSON_CreateBool(pending)))goto bad;
    cJSON *supported=cJSON_AddArrayToObject(o,"supported_paths"),*readonly=cJSON_AddArrayToObject(o,"readonly_paths"),*steps=cJSON_AddObjectToObject(o,"steps_per_mm"),*axis_values=cJSON_AddObjectToObject(o,"axis_values");
    if(!supported||!readonly||!steps||!axis_values)goto bad;
    const char *maps[]={"pulses_per_revolution","mm_per_revolution","limits","home_position","axis_max_speed","axis_acceleration","axis_deceleration","homing.seek_speed","homing.release_speed"};
    for(unsigned a=0;a<3;a++){
        if(!number(steps,axes[a],machine->axis[a].counts_per_mm))goto bad;
        cJSON *v=cJSON_AddObjectToObject(axis_values,axes[a]);if(!v)goto bad;
        if(!number(v,"max_speed",machine->axis[a].max_speed)||!number(v,"acceleration",machine->axis[a].acceleration)||
           !number(v,"deceleration",machine->axis[a].deceleration)||!number(v,"acceleration_cap",machine->axis[a].acceleration_cap)||
           !number(v,"deceleration_cap",machine->axis[a].deceleration_cap))goto bad;
        for(unsigned g=0;g<sizeof(maps)/sizeof(*maps);g++){
            char path[64];snprintf(path,sizeof(path),"%s.%s",maps[g],axes[a]);
            if(g==2){for(unsigned b=0;b<2;b++){snprintf(path,sizeof(path),"limits.%s.%u",axes[a],b);if(!add(supported,NULL,cJSON_CreateString(path)))goto bad;}}
            else if(!add(supported,NULL,cJSON_CreateString(path)))goto bad;
            if(g==0&&!add(readonly,NULL,cJSON_CreateString(path)))goto bad;
        }
    }
    if(!add(supported,NULL,cJSON_CreateString("homing.order"))||!add(readonly,NULL,cJSON_CreateString("homing.order")))goto bad;
    return o;
bad:cJSON_Delete(o);return NULL;
}
static cJSON *settings_result(const P4MachineSettings *machine,PipNcDiagnostic *error){
    P4RuntimeSnapshot *s=malloc(sizeof(*s));if(!s)return NULL;
    p4_runtime_snapshot(s);bool pending=s->mode==P4_CONFIGURING||!s->control_configured;free(s);
    return settings_result_pending(machine,pending,error);
}
static bool settings_apply(P4MachineSettings *machine,const cJSON *values,PipNcDiagnostic *error){
    if(!keys(values,"pulses_per_revolution,mm_per_revolution,limits,home_position,axis_max_speed,axis_acceleration,axis_deceleration,homing")||cJSON_GetArraySize(values)!=8)
        return fail(error,PIPNC_DIAG_UI_SETTINGS_SCHEMA);
    const cJSON *home=get(values,"homing");
    if(!keys(home,"order,seek_speed,release_speed")||cJSON_GetArraySize(home)!=3)return fail(error,PIPNC_DIAG_UI_HOME_SCHEMA);
    cJSON *before=settings_values(machine);if(!before)return fail(error,PIPNC_DIAG_UI_SETTINGS_CHECK_MEMORY);
    bool fixed=same(get(values,"pulses_per_revolution"),get(before,"pulses_per_revolution"))&&same(get(home,"order"),get(get(before,"homing"),"order"));
    cJSON_Delete(before);
    if(!fixed)return fail(error,PIPNC_DIAG_UI_FIXED_SETTINGS);
    const char *groups[]={"mm_per_revolution","home_position","axis_max_speed","axis_acceleration","axis_deceleration","homing.seek_speed","homing.release_speed"};
    for(unsigned a=0;a<3;a++){
        P4AxisSettings *v=&machine->axis[a];double *targets[]={&v->mm_per_rev,&v->home_mm,&v->max_speed,&v->acceleration,&v->deceleration,&v->home_seek_mm_s,&v->home_release_mm_s};
        for(unsigned g=0;g<sizeof(groups)/sizeof(*groups);g++){
            const cJSON *map=g<5?get(values,groups[g]):get(home,g==5?"seek_speed":"release_speed");
            const cJSON *value=get(map,axes[a]);
            if(!keys(map,"X,Y,Z")||cJSON_GetArraySize(map)!=3||!cJSON_IsNumber(value)||!isfinite(value->valuedouble))return fail_field(error,PIPNC_DIAG_UI_XYZ_PARAMETERS,a,groups[g]);
            *targets[g]=value->valuedouble;
        }
        const cJSON *map=get(values,"limits"),*bounds=get(map,axes[a]);
        if(!keys(map,"X,Y,Z")||cJSON_GetArraySize(map)!=3||!cJSON_IsArray(bounds)||cJSON_GetArraySize(bounds)!=2||
           !cJSON_IsNumber(cJSON_GetArrayItem(bounds,0))||!cJSON_IsNumber(cJSON_GetArrayItem(bounds,1)))return fail_field(error,PIPNC_DIAG_UI_MACHINE_LIMITS_SCHEMA,a,"limits");
        v->min_mm=cJSON_GetArrayItem(bounds,0)->valuedouble;v->max_mm=cJSON_GetArrayItem(bounds,1)->valuedouble;
    }
    return p4_machine_settings_rederive(machine,error);
}
static cJSON *settings(const P4UiSession *session,const char *action,const cJSON *data,PipNcDiagnostic *error){
    bool saving=!strcmp(action,"settings_save");
    if((saving&&!keys(data,"values,revision"))||(!saving&&!empty(data)))return fail(error,PIPNC_DIAG_UI_SETTINGS_REQUEST_SCHEMA),NULL;
    P4MachineSettings *machine=malloc(sizeof(*machine));if(!machine)return NULL;
    cJSON *result=NULL;char hash[65];P4MachineSettings *before=NULL;P4RuntimeSnapshot *snapshot=NULL;
    if(!machine_read(machine,error))goto done;
    if(!saving){result=settings_result(machine,error);goto done;}
    const char *expected=string(data,"revision",64);
    if(!expected||!revision(machine,hash,error)||strcmp(hash,expected)){fail(error,PIPNC_DIAG_UI_SETTINGS_REVISION_CHANGED);goto done;}
    before=malloc(sizeof(*before));snapshot=malloc(sizeof(*snapshot));
    if(!before||!snapshot){fail(error,PIPNC_DIAG_UI_SETTINGS_COMPARE_MEMORY);goto done;}
    *before=*machine;
    if(!settings_apply(machine,get(data,"values"),error)||!owned_idle(session,false,error))goto done;
    /* Preallocate the complete changed-value receipt before persistence. The
     * active/pending flags below are filled from the actual native snapshot. */
    result=settings_result_pending(machine,false,error);
    cJSON *receipt=p4_storage_commit_json_prepare();
    if(!result||!receipt){cJSON_Delete(receipt);goto failed;}
    if(!cJSON_AddItemToObjectCS(result,"commit",receipt)){cJSON_Delete(receipt);goto failed;}
    char changed_hash[65];if(!revision(machine,changed_hash,error))goto failed;
    P4StorageCommit commit={0};
    if(strcmp(changed_hash,hash)&&!p4_runtime_save_nc_config_checked_result(session->owner_token,session->epoch,before,machine,&commit,error))goto failed;
    p4_storage_commit_json_finish(receipt,&commit);
    p4_runtime_snapshot(snapshot);bool pending=snapshot->mode==P4_CONFIGURING||!snapshot->control_configured;
    cJSON_SetBoolValue((cJSON*)get(result,"pending"),pending);
    if(pending){cJSON *active=(cJSON*)get(result,"active_values");cJSON_Delete(active->child);active->child=NULL;active->type=(active->type&cJSON_StringIsConst)|cJSON_NULL;}
    goto done;
failed:cJSON_Delete(result);result=NULL;
done:free(snapshot);free(before);free(machine);return result;
}
static cJSON *network(const P4UiSession *session,const char *action,const cJSON *data,PipNcDiagnostic *error){
    const bool saving=!strcmp(action,"network_save");
    P4NetworkEdit edit={0};
    if(saving?(!keys(data,"hostname,mode,ssid,revision,password")||!p4_network_json_edit(data,&edit)):!empty(data))
        return fail(error,PIPNC_DIAG_UI_QUERY_SCHEMA),NULL;
    if(!session||!session->ready||session->ui_version_mismatch||!session->epoch)
        return fail(error,PIPNC_DIAG_UI_QUERY_OWNER_REQUIRED),NULL;
    if(saving&&(!session->authenticated||session->observer))
        return fail(error,PIPNC_DIAG_UI_OBSERVER),NULL;
    cJSON *result=NULL;
    if(saving){
        result=cJSON_CreateObject();
        if(!result||!add(result,"commit",p4_storage_commit_json_prepare())){
            cJSON_Delete(result);
            return NULL;
        }
    }
    /* Changing the next-boot network configuration needs the normal GUI
     * role, independently of control ownership and the machine's state. */
    if(!p4_runtime_files_begin(false,error)){
        cJSON_Delete(result);
        return NULL;
    }
    bool ok;
    if(saving){
        P4StorageCommit commit={0};
        ok=p4_file_service_save_network(edit.revision,edit.mode,edit.ssid,edit.hostname,edit.password,&commit,error);
        if(ok)p4_storage_commit_json_finish(cJSON_GetObjectItemCaseSensitive(result,"commit"),&commit);
    }else{
        P4NetworkView view;
        ok=p4_file_service_network_view(&view);
        if(ok)result=p4_network_json_view(&view);
        else fail(error,PIPNC_DIAG_STORAGE_NETWORK_UNAVAILABLE);
    }
    p4_runtime_files_end(false);
    if(!ok){cJSON_Delete(result);return NULL;}
    return result;
}
static cJSON *tools(const P4UiSession *session,const char *action,const cJSON *data,PipNcDiagnostic *error){
    bool saving=!strcmp(action,"tools_save");
    if((saving&&(!keys(data,"tools,selected_tool,revision")||cJSON_GetArraySize(data)!=3))||(!saving&&!empty(data)))return fail(error,PIPNC_DIAG_UI_TOOLS_SCHEMA),NULL;
    cJSON *receipt=saving?p4_storage_commit_json_prepare():NULL;
    if(saving&&!receipt)return NULL;
    if(!p4_runtime_files_begin_checked(session->owner_token,session->epoch,saving,error)){cJSON_Delete(receipt);return NULL;}
    cJSON *result=NULL;P4StorageCommit commit={0};
    if(!saving)(void)p4_files_tools_snapshot(&result,error);
    else{
        const char *expected=string(data,"revision",64);
        if(!expected)fail(error,PIPNC_DIAG_UI_TOOLS_REVISION_REQUIRED);
        else if(p4_files_tools_save(get(data,"tools"),get(data,"selected_tool"),expected,&result,&commit,error)){
            p4_storage_commit_json_finish(receipt,&commit);cJSON_AddItemToObjectCS(result,"commit",receipt);receipt=NULL;
        }
    }
    p4_runtime_files_end(saving);cJSON_Delete(receipt);return result;
}
static cJSON *program_file(const P4UiSession *session,const char *action,const cJSON *data,PipNcDiagnostic *error){
    bool list=!strcmp(action,"program_list"),load=!strcmp(action,"program_load"),save=!strcmp(action,"program_save"),mutating=!list&&!load;
    const char *name=string(data,"name",P4_FILES_NAME_MAX),*source=save?string(data,"source",P4_FILES_SOURCE_MAX):NULL;
    if((list&&!empty(data))||(!list&&(!keys(data,save?"name,source":"name")||!name||!*name||(save&&!source))))return fail(error,PIPNC_DIAG_UI_PROGRAM_FILE_SCHEMA),NULL;
    if(mutating){
        if(!session||!session->authenticated||session->observer)return fail(error,PIPNC_DIAG_UI_OBSERVER),NULL;
        if(session->ui_version_mismatch)return fail(error,PIPNC_DIAG_UI_VERSION_MISMATCH),NULL;
        if(!session->ready||!session->epoch)return fail(error,PIPNC_DIAG_UI_READY_REQUIRED),NULL;
        if(!p4_runtime_program_file_write_begin(session->epoch,error))return NULL;
    }else if(!p4_runtime_files_begin(false,error))return NULL;
    cJSON *result=cJSON_CreateObject();bool ok=result!=NULL;
    cJSON *receipt=mutating?p4_storage_commit_json_prepare():NULL;if(mutating)ok=ok&&receipt!=NULL;
    P4StorageCommit commit={0};
    if(ok&&list){cJSON *rows=NULL;ok=p4_files_gcode_list(&rows,error);if(ok)ok=add(result,"programs",rows);}
    else if(ok&&load){
        char *text=NULL;size_t length=0;ok=p4_files_gcode_read(name,&text,&length,error);
        if(ok)ok=add(result,"name",cJSON_CreateString(name))&&add(result,"source",cJSON_CreateString(text));
        free(text);
    }else if(ok){
        /* Allocate the complete receipt before changing a file. A late receipt
         * allocation must not turn an already committed save into an error. */
        ok=add(result,"name",cJSON_CreateString(name))&&add(result,save?"saved":"deleted",cJSON_CreateTrue());
        if(ok)ok=save?p4_files_gcode_write_result(name,source,strlen(source),&commit,error):p4_files_gcode_delete_result(name,&commit,error);
        if(ok){p4_storage_commit_json_finish(receipt,&commit);cJSON_AddItemToObjectCS(result,"commit",receipt);receipt=NULL;}
    }
    p4_runtime_files_end(mutating);cJSON_Delete(receipt);
    if(!ok){cJSON_Delete(result);result=NULL;}
    return result;
}
static cJSON *compile(const cJSON *data,PipNcDiagnostic *error){
    P4MachineSettings *machine=malloc(sizeof(*machine));if(!machine)return NULL;
    if(!machine_read(machine,error)){free(machine);return NULL;}
    cJSON *profile=p4_program_profile(machine);free(machine);if(!profile)return NULL;
    cJSON *table=NULL,*result=NULL;
    if(p4_runtime_files_begin(false,error)){
        bool ok=p4_files_tools_snapshot(&table,error);p4_runtime_files_end(false);
        if(ok){
            NativeProgramIR *ir=native_program_ir_compile_diagnostic(data,table,profile,error);
            if(ir)result=native_program_ir_document(ir);
            native_program_ir_free(ir);
            if(result){
                cJSON *context=cJSON_CreateObject();bool copied=context!=NULL;
                const char *fields[]={"preview_tool_diameter","tool_number","tool_revision"};
                for(unsigned i=0;copied&&i<sizeof(fields)/sizeof(*fields);i++)if(get(data,fields[i]))
                    copied=add(context,fields[i],cJSON_Duplicate(get(data,fields[i]),true));
                if(!copied){cJSON_Delete(context);cJSON_Delete(result);result=NULL;}
                else if(!add(result,"compile_context",context)){cJSON_Delete(result);result=NULL;}
                if(result&&!add(result,"preview_context",p4_program_preview_context(table,profile))){cJSON_Delete(result);result=NULL;}
            }
        }
    }
    cJSON_Delete(table);cJSON_Delete(profile);return result;
}
cJSON *p4_ui_query(const P4UiSession *session,const char *action,const cJSON *data,PipNcDiagnostic *error){
    pipnc_diagnostic_clear(error);
    size_t budget=50000;
    if(!p4_ui_query_handles(action)||!cJSON_IsObject(data)||!valid_json(data,0,&budget))return fail(error,PIPNC_DIAG_UI_QUERY_SCHEMA),NULL;
    if(owner_mutation(action)&&!owned_idle(session,false,error))return NULL;
    cJSON *result;
    if(!strncmp(action,"controller_",11))result=controller(session,action,data,error);
    else if(!strncmp(action,"settings_",9))result=settings(session,action,data,error);
    else if(!strncmp(action,"network_",8))result=network(session,action,data,error);
    else if(!strncmp(action,"tools_",6))result=tools(session,action,data,error);
    else if(!strcmp(action,"program_compile"))result=compile(data,error);
    else result=program_file(session,action,data,error);
    if(!result&&!pipnc_diagnostic_present(error))fail(error,PIPNC_DIAG_UI_QUERY_FAILED);
    return result;
}
