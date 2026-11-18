#pragma once

#include "p4_settings.h"
#include "p4_storage_commit.h"

/* CPU0 file service. Initialize at boot, then serialize through the file
 * transaction lock. The control worker receives copies of validated values. */
void p4_file_service_set_cooperate(void (*cooperate)(void));
bool p4_file_service_boot_network(P4Settings *out,char *source,size_t source_size,
                                  bool *missing,uint32_t revision,PipNcDiagnostic *error);
bool p4_file_service_boot_machine(P4MachineSettings *out,char *source,size_t source_size,
                                  PipNcDiagnostic *error);
bool p4_file_service_machine_snapshot(P4MachineSettings *out);
bool p4_file_service_save_machine(const void *data,size_t length,P4MachineSettings *out,
                                  P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_file_service_save_settings(P4MachineSettings *candidate,P4StorageCommit *commit,
                                   PipNcDiagnostic *error);
bool p4_file_service_save_pos(const P4MachineSettings *candidate,P4MachineSettings *out,
                              P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_file_service_recover_machine(bool restore,P4MachineSettings *out,PipNcDiagnostic *error);
bool p4_file_service_benchmark_source(char **source,size_t *length,PipNcDiagnostic *error);

typedef struct {
    P4SettingsMode mode;
    char ssid[33],hostname[64];
    uint32_t revision;
    bool password_set,editable,restart_required;
} P4NetworkView;
bool p4_file_service_network_view(P4NetworkView *out);
/* A NULL password retains it, an empty password clears it. This only
 * persists settings. It does not touch Wi-Fi, EtherCAT or controller state. */
bool p4_file_service_save_network(uint32_t revision,P4SettingsMode mode,const char *ssid,
                                  const char *hostname,const char *password,
                                  P4StorageCommit *commit,PipNcDiagnostic *error);
