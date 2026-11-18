#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"
#include "../../backend/diagnostic.h"
#include "p4_runtime.h"
#include "p4_storage_commit.h"

enum { P4_UI_VERSION = 12 };

/* Per actual WebSocket connection. Never serialize the native owner token.
 * The I/O layer owns connection lifetime; command handling is CPU0 only. */
typedef struct {
    char token[33];
    uint64_t born_us;
} P4UiGrant;
typedef enum { P4_UI_MANUAL_NONE, P4_UI_MANUAL_JOG, P4_UI_MANUAL_TOUCH } P4UiManualKind;
typedef struct {
    P4UiManualKind kind;
    int axis;
    char token[97];
    uint64_t native_id,sequence,input_until_us,after_command_id;
    bool started,released;
    double desired_velocity,sent_velocity;
    bool stopping,handwheel,coasting;
    uint64_t wheel_grip;
    double wheel_displacement_mm,wheel_p,wheel_v,wheel_d,wheel_filter_ms;
} P4UiManual;
typedef enum { P4_UI_VIEW_NONE,P4_UI_VIEW_POS,P4_UI_VIEW_CODE,P4_UI_VIEW_TOOLS,
               P4_UI_VIEW_PAR,P4_UI_VIEW_CAT,P4_UI_VIEW_CORE } P4UiView;
typedef struct {uint64_t view_id,epoch,limits_revision;bool machine_valid,pending;} P4UiParPublished;
typedef struct {
    bool authenticated,observer,ready,ui_version_mismatch;
    bool input_locked; /* Own lease continues; reject only new motion starts. */
    P4UiView view;uint64_t view_id;
    P4UiParPublished published_par;
    uint64_t epoch,broker_sequence,client_sequence;
    char owner_token[33];
    P4UiManual manual;
    P4UiGrant grants[32];
    unsigned next_grant;
    uint64_t last_heartbeat_us;
    char ended_tokens[32][97];
    unsigned next_ended;
} P4UiSession;

void p4_ui_commands_init(P4UiSession *session,bool authenticated,bool observer,uint64_t epoch);
void p4_ui_commands_epoch(uint64_t epoch,char out[33]);
/* Page-only subscriptions never acquire/renew/release native authority.
 * view_id is strictly increasing within this session/epoch; close resets it. */
static inline const char *p4_ui_view_name(P4UiView view){
    static const char *const names[]={"none","pos","code","tools","par","cat","core"};
    return view>=P4_UI_VIEW_NONE&&view<=P4_UI_VIEW_CORE?names[view]:"none";
}
/* Confirm only a successfully sent state's PAR change marker. No native call. */
void p4_ui_commands_state_sent(P4UiSession *session,const P4RuntimeSnapshot *snapshot,uint64_t view_id);
/* Handles ready/view/heartbeat and original Pi type:command messages; returns a
 * factual error on rejection. The caller creates original ack/error frames. */
bool p4_ui_commands_handle(P4UiSession *session,const cJSON *message,uint64_t now_us,PipNcDiagnostic *error);
bool p4_ui_commands_handle_result(P4UiSession *session,const cJSON *message,uint64_t now_us,
    P4StorageCommit *commit,PipNcDiagnostic *error);
void p4_ui_commands_tick(P4UiSession *session,const P4RuntimeSnapshot *snapshot,uint64_t now_us);
void p4_ui_commands_grant(P4UiSession *session,const uint8_t random[16],uint64_t now_us,char out[33]);
void p4_ui_commands_close(P4UiSession *session);
/* Persistent POS commands belong on the bulk worker, never the HTTPD loop. */
bool p4_ui_commands_bulk(const cJSON *message);
bool p4_ui_commands_owned(const P4UiSession *session);
