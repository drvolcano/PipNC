#include "p4_file_service.h"
#include "p4_files.h"
#include "p4_runtime.h"
#include "p4_storage.h"

#include <stdlib.h>
#include <string.h>

static P4MachineSettings machine_shadow;
static P4Settings network_shadow;
static P4NetworkView network_view;
static P4Settings boot_network;

void p4_file_service_set_cooperate(void (*cooperate)(void)){
    p4_files_set_cooperate(cooperate);
}

bool p4_file_service_boot_network(P4Settings *out,char *source,size_t source_size,
                                  bool *missing,uint32_t revision,PipNcDiagnostic *error){
    bool loaded=p4_storage_load(out,source,source_size,error);
    *missing=!loaded&&p4_storage_network_missing();
    if(loaded){
        network_shadow=*out;
        boot_network=*out;
        network_view.revision=revision;
    }
    return loaded;
}

bool p4_file_service_boot_machine(P4MachineSettings *out,char *source,size_t source_size,
                                  PipNcDiagnostic *error){
    (void)p4_files_tools_refresh(NULL);
    bool ok=p4_storage_load_machine(&machine_shadow,source,source_size,error)&&
        p4_storage_migrate_pos(&machine_shadow,error);
    if(!ok)machine_shadow=(P4MachineSettings){.status=P4_SETTINGS_INVALID};
    *out=machine_shadow;
    return ok;
}

bool p4_file_service_machine_snapshot(P4MachineSettings *out){
    *out=machine_shadow;
    return p4_machine_settings_valid(out);
}

bool p4_file_service_save_machine(const void *data,size_t length,P4MachineSettings *out,
                                  P4StorageCommit *commit,PipNcDiagnostic *error){
    if(!p4_storage_save_machine_result(data,length,&machine_shadow,commit,error))return false;
    *out=machine_shadow;
    return true;
}

bool p4_file_service_save_settings(P4MachineSettings *candidate,P4StorageCommit *commit,
                                   PipNcDiagnostic *error){
    char *text=malloc(P4_SETTINGS_MAX_BYTES+1U);
    if(!text)return pipnc_diagnostic_fail(error,PIPNC_DIAG_STORAGE_MACHINE_MEMORY);
    bool ok=p4_machine_settings_serialize(candidate,text,P4_SETTINGS_MAX_BYTES+1U,error)&&
        p4_file_service_save_machine(text,strlen(text),candidate,commit,error);
    free(text);
    return ok;
}

bool p4_file_service_save_pos(const P4MachineSettings *candidate,P4MachineSettings *out,
                              P4StorageCommit *commit,PipNcDiagnostic *error){
    if(!p4_storage_save_pos_result(candidate,&machine_shadow,commit,error))return false;
    *out=machine_shadow;
    return true;
}

bool p4_file_service_recover_machine(bool restore,P4MachineSettings *out,PipNcDiagnostic *error){
    if(!p4_storage_machine_recover(restore,&machine_shadow,error))return false;
    *out=machine_shadow;
    return true;
}

bool p4_file_service_benchmark_source(char **source,size_t *length,PipNcDiagnostic *error){
    return p4_files_gcode_read("haase-sphere-burnin-100mm-1mm.nc",source,length,error);
}

bool p4_file_service_network_view(P4NetworkView *out){
    if(network_shadow.status!=P4_SETTINGS_VALID)return false;
    *out=network_view;
    out->mode=network_shadow.mode;
    memcpy(out->ssid,network_shadow.ssid,sizeof(out->ssid));
    memcpy(out->hostname,network_shadow.hostname,sizeof(out->hostname));
    out->password_set=network_shadow.password[0]!=0;
    out->editable=p4_storage_sd_root()!=NULL&&network_view.revision<UINT32_MAX;
    out->restart_required=network_shadow.mode!=boot_network.mode||
        strcmp(network_shadow.ssid,boot_network.ssid)||strcmp(network_shadow.hostname,boot_network.hostname)||
        strcmp(network_shadow.password,boot_network.password);
    return true;
}

bool p4_file_service_save_network(uint32_t revision,P4SettingsMode mode,const char *ssid,
                                  const char *hostname,const char *password,
                                  P4StorageCommit *commit,PipNcDiagnostic *error){
    p4_storage_commit_reset(commit);
    pipnc_diagnostic_clear(error);
    P4NetworkView view;
    if(!p4_file_service_network_view(&view)||!view.editable)
        return pipnc_diagnostic_fail(error,PIPNC_DIAG_STORAGE_NETWORK_UNAVAILABLE);
    if(revision!=view.revision)return pipnc_diagnostic_fail(error,PIPNC_DIAG_STORAGE_NETWORK_REVISION);
    if(!p4_storage_save_network(&network_shadow,mode,ssid,hostname,password,commit,error)){
        if(error&&(error->id==PIPNC_DIAG_STORAGE_EXCHANGE_ROLLBACK_FAILED||
                   error->id==PIPNC_DIAG_STORAGE_NETWORK_REVISION))
            network_shadow.status=P4_SETTINGS_INVALID;
        return false;
    }
    ++network_view.revision;
    return true;
}


bool p4_runtime_prepare_program_context(const char *token,const char *source,const char *name,double percent,
    const cJSON *context,PipNcDiagnostic *error){
    PipNcDiagnostic tools_error={0};
    if(!p4_runtime_files_try_read(error))return false;
    cJSON *tools=NULL;
    (void)p4_files_tools_snapshot(&tools,&tools_error);
    /* Bind the tool rows and machine revision at admission, before a file
     * writer can acquire the same slot or a CPU0 producer can start work. */
    bool ok=p4_runtime_prepare_program_snapshot(token,source,name,percent,context,tools,tools_error,error);
    p4_runtime_files_end(false);
    if(!ok)cJSON_Delete(tools);
    return ok;
}

bool p4_runtime_prepare_program(const char *token,const char *source,const char *name,double percent,PipNcDiagnostic *error){
    return p4_runtime_prepare_program_context(token,source,name,percent,NULL,error);
}
