#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "p4_messages.h"
#include "p4_storage_commit.h"
#include "p4_master.h"
#include "p4_benchmark.h"
#include "p4_plan_benchmark.h"
#include "p4_control.h"
#include "p4_settings.h"
typedef struct cJSON cJSON;
typedef enum { P4_IDLE,P4_STARTING,P4_RUNNING,P4_FAULT,P4_BENCHMARK,P4_UPDATING,P4_STOPPING,P4_BOOTCHECK,P4_CONFIGURING,P4_RECOVERING,P4_SHADOW } P4Mode;
/* STOP withdraws NC outputs/REF but keeps a healthy OP service running.
 * MASTER_STOP is the explicit CAT/maintenance close (also raw /api/stop). */
typedef enum { P4_START,P4_STOP,P4_BENCH,P4_RECOVER,P4_RUN_SHADOW,P4_MASTER_STOP } P4Command;
enum { P4_CORE_EVENT_BOOT=1,P4_CORE_EVENT_BUS=2,P4_CORE_EVENT_DI1=3,P4_CORE_EVENT_DI2=4,P4_CORE_EVENT_SLOTS=4 };
typedef enum { P4_CORE_STOP=0,P4_CORE_RUN=1 } P4CoreServiceState;
enum { P4_CORE_STATUS_BOOT=1U,P4_CORE_STATUS_BUS=2U,P4_CORE_STATUS_NOT_READY=4U,P4_CORE_STATUS_FAULT=8U };
enum { P4_CORE_STATUS_DI1=16U,P4_CORE_STATUS_DI2=32U };
#ifndef P4_CORE_MOTION_INHIBIT_MASK
#define P4_CORE_MOTION_INHIBIT_MASK (P4_CORE_STATUS_BOOT|P4_CORE_STATUS_BUS|P4_CORE_STATUS_NOT_READY|P4_CORE_STATUS_FAULT|P4_CORE_STATUS_DI1|P4_CORE_STATUS_DI2)
#endif
typedef struct {
    uint64_t id,raised_us;
    unsigned kind;
    bool pending,recovering,requires_ack;
    P4Message cause; /* First cause of this interruption; retries never replace it. */
} P4CoreEvent;
/* CPU1 elapsed wall times, including preemption; boot-lifetime maxima. The
 * normal total sample is taken near the end of the diagnostic publication
 * lock. The separate 1-ms guard runs AFTER its unlock and all POD writes;
 * if it trips, total_last_us retains that actual guard measurement. */
typedef struct {
    uint32_t bus_last_us,bus_max_us,control_last_us,control_max_us;
    uint32_t publication_last_us,publication_max_us,total_last_us,total_max_us;
} P4CycleTiming;
/* Last native control deadline overrun, sampled before abort detaches the program. */
typedef struct {
    uint64_t at_us,elapsed_us,bus_us,prefix_us,control_step_us,postbus_other_us;
    uint64_t program_id;
    unsigned program_source_line,program_source_index;
    int control_mode,program_curve_kind; /* 0 none/event, 1 line, 2 arc, 3 cubic blend. */
} P4ControlOverrun;
typedef struct {
    P4Mode mode;
    bool ethernet_ready,benchmark_available,benchmark_active,boot_verified;
    bool network_config_valid,network_fallback,machine_config_valid,wifi_connected,admin_configured;
    char hostname[64],wifi_ip[16],network_source[48],machine_source[48],firmware_version[32];
    PipNcDiagnostic network_error,machine_error;
    /* Boot-lifetime WLAN event evidence, retained across reconnects. */
    uint64_t wifi_disconnect_count;
    uint32_t wifi_last_disconnect_reason,wifi_connect_attempts,wifi_transport_failures;
    uint32_t wifi_link_checks,wifi_station_restart_attempts;
    int32_t wifi_last_connect_result,wifi_last_link_check_result;
    uint64_t wifi_last_disconnect_us,wifi_last_got_ip_us,wifi_last_transport_failure_us;
    uint32_t skipped_alarms,max_alarm_lateness_us,ethernet_rx_drops;
    P4Message runtime_error;
    P4CycleTiming timing;
    P4ControlOverrun control_overrun;
    uint32_t shadow_phase_last_us[4],shadow_phase_max_us[4];
    P4MasterSnapshot master;
    P4CoreEvent core_events[P4_CORE_EVENT_SLOTS]; /* Fixed boot/bus/DI1/DI2 slots, no history/IO. */
    P4CoreServiceState core_state; /* Derived by snapshot: healthy and no pending event. */
    uint32_t core_status_bits,core_ack_required_bits;
    bool drive_recovery_required;
    P4BenchmarkResult benchmark;
    bool plan_benchmark_available;
    P4PlanBenchmarkResult plan_benchmark;
    P4ControlSnapshot control;
    bool control_configured,shadow_passed,shadow_active,owner_active,program_preparing,program_ready;
    bool maintenance_available,maintenance_owner; /* Claim policy/role, never motion permission. */
    bool files_saving; /* Independent SD mutation; never stops the cyclic services. */
    bool nc_config_saving; /* CPU0 SD transaction is still in flight, even after STOP. */
    bool program_producer_active;
    uint64_t controller_epoch,shadow_cycles,shadow_max_us,program_id;
    uint32_t shadow_window_handoffs;
    uint64_t stored_limits_revision;
    bool workspace_pending;
    PipNcDiagnostic workspace_error;
    P4Message shadow_error,program_message,workspace_message,program_override_message;
    char owner_name[48],program_name[96],program_key[65];PipNcDiagnostic program_error;
    PipNcDiagnostic program_override_error;
    unsigned program_motion_count,program_event_count;
    double program_estimated_seconds;
    int64_t program_offset_count[3];
} P4RuntimeSnapshot;
void p4_runtime_snapshot(P4RuntimeSnapshot *out);
bool p4_runtime_command(P4Command command,PipNcDiagnostic *error);
void p4_runtime_stop(const char *token,uint64_t epoch);
/* Acknowledge exactly one recovered episode; never resets/restarts hardware,
 * restores REF/outputs, or clears a newer episode. Current owner/epoch only. */
bool p4_runtime_ack_event(const char *token,uint64_t epoch,uint64_t event_id,PipNcDiagnostic *error);
/* Atomic owner/lease/epoch admission for GUI lifecycle requests. Only START
 * and RUN_SHADOW are accepted; raw authenticated admin commands stay separate. */
bool p4_runtime_owned_command(const char *token,uint64_t epoch,P4Command command,PipNcDiagnostic *error);
/* CPU0 only. OTA can reserve a stationary, operational controller and wait
 * for the CPU1 master to close. Network restart uses the closed path. */
bool p4_runtime_begin_update(bool allow_running_bus);
void p4_runtime_end_update(void);
const char *p4_admin_token(void);
bool p4_runtime_acquire(const char *name,char token[33],PipNcDiagnostic *error);
/* GUI acquisition is atomically bound to the controller epoch it displayed. */
bool p4_runtime_acquire_checked(const char *name,uint64_t epoch,char token[33],PipNcDiagnostic *error);
bool p4_runtime_control(const char *token,uint64_t client_sequence,const P4ControlRequest *request,bool renew,bool release,PipNcDiagnostic *error);
/* Native owner check without renewing or acquiring a lease. */
bool p4_runtime_owned(const char *token);
/* Fresh server-granted TOUCH input; the independent CPU1 input deadline is
 * never extended by ordinary owner/command heartbeat renewal. */
/* Each MAN vector change has a new native ID, including zero on release. */
bool p4_runtime_jog_control(const char *token,uint64_t sequence,const P4ControlRequest *request,
                   uint64_t *assigned_id,PipNcDiagnostic *error);
bool p4_runtime_touch_control(const char *token,uint64_t client_sequence,const P4ControlRequest *request,
    uint64_t input_until_us,uint64_t *assigned_id,PipNcDiagnostic *error);
/* TOUCH velocity targets carry independent absolute input deadlines per axis. */
bool p4_runtime_touch_jog_control(const char *token,uint64_t sequence,const P4ControlRequest *request,
    const uint64_t input_until[3],uint64_t *assigned_id,PipNcDiagnostic *error);
void p4_runtime_release(const char *token);
bool p4_runtime_machine(P4MachineSettings *out);
bool p4_runtime_save_machine_result(const void *data,size_t length,P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_runtime_save_machine(const void *data,size_t length,PipNcDiagnostic *error);
/* GUI-only soft NC configuration. Exact native expected snapshot/owner/epoch,
 * quiet HOLD/OFF and DO0 are rechecked; immutable CPU1 apply follows durable
 * storage. True means persisted+pending, not an invented application ACK. */
bool p4_runtime_save_nc_config_checked_result(const char *token,uint64_t epoch,
    const P4MachineSettings *expected,const P4MachineSettings *candidate,P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_runtime_save_nc_config_checked(const char *token,uint64_t epoch,
    const P4MachineSettings *expected,const P4MachineSettings *candidate,PipNcDiagnostic *error);
bool p4_runtime_recover_machine(bool restore_backup,PipNcDiagnostic *error);
bool p4_runtime_save_workspace(const char *token,const P4MachineSettings *candidate,PipNcDiagnostic *error);
/* Exact previously observed POD snapshot, checked atomically at admission. */
bool p4_runtime_save_workspace_checked_result(const char *token,const P4MachineSettings *candidate,
    const P4MachineSettings *expected,P4StorageCommit *commit,PipNcDiagnostic *error);
bool p4_runtime_save_workspace_checked(const char *token,const P4MachineSettings *candidate,
    const P4MachineSettings *expected,PipNcDiagnostic *error);
bool p4_runtime_files_begin(bool mutating,PipNcDiagnostic *error);
bool p4_runtime_files_try_read(PipNcDiagnostic *error);
/* GUI mutation admission: exact live owner/epoch, atomically quiet/no-job. */
bool p4_runtime_files_begin_checked(const char *token,uint64_t epoch,bool mutating,PipNcDiagnostic *error);
/* CARD program writes require the current epoch and a quiet controller. */
bool p4_runtime_program_file_write_begin(uint64_t epoch,PipNcDiagnostic *error);
void p4_runtime_files_end(bool mutating);
bool p4_runtime_clear_program(const char *token,PipNcDiagnostic *error);
/* Withdraw an unsubmitted preparation without releasing the browser owner. */
void p4_runtime_cancel_program_preparation(const char *token,uint64_t epoch,uint64_t id);
bool p4_runtime_abort_program(const char *token,uint64_t epoch,uint64_t id,PipNcDiagnostic *error);
/* UI/HTTP callers never access live CPU1 plan arrays. */
bool p4_runtime_prepare_program(const char *token,const char *source,const char *name,double percent,PipNcDiagnostic *error);
/* Last accepted compiler request for this still-owned epoch. Does not arm RUN. */
uint64_t p4_runtime_program_preparation_id(const char *token,uint64_t epoch);
/* CPU0 copies the original compiler tool context before returning. NULL is
 * the existing API behavior; a non-NULL empty object is explicitly no tool. */
bool p4_runtime_prepare_program_context(const char *token,const char *source,const char *name,double percent,
    const cJSON *compile_context,PipNcDiagnostic *error);
/* Native preparation receives only data. Takes the tool snapshot's ownership
 * on success. The caller owns it if the admission fails. */
bool p4_runtime_prepare_program_snapshot(const char *token,const char *source,const char *name,double percent,
    const cJSON *compile_context,cJSON *tools,PipNcDiagnostic tools_error,PipNcDiagnostic *error);
char *p4_runtime_program_document(void);
/* CPU0-owned frozen JSON + matching metadata captured under one program lock.
 * NULL on missing data/copy failure; caller frees a successful text copy. */
char *p4_runtime_program_document_bound(P4RuntimeSnapshot *snapshot);
bool p4_runtime_override(const char *token,uint64_t epoch,uint64_t id,double percent,PipNcDiagnostic *error);
