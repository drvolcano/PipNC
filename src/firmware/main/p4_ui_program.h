#pragma once
#include "p4_ui_commands.h"

/* Root reserves the connection's native broker sequence and submits atomically.
 * No web caller supplies a raw PDO or bypasses runtime/controller admission. */
typedef bool (*P4UiSubmitFn)(const char *owner_token,uint64_t epoch,
    const P4ControlRequest *request,PipNcDiagnostic *error);

/* Source/preparation/read requests run on the CPU0 bulk worker. The bounded
 * pause/resume/abort/override requests also run on the CPU0 WS dispatcher;
 * they never read a source document, access SD or plan a trajectory.
 * tick/project/closed may run on that dispatcher. Only private POD metadata is locked;
 * JSON, SD, runtime calls and callbacks are never inside that critical section.
 * One explicit Start binds one preparation ID/epoch/source key/browser token.
 * A prepared result can produce exactly one initial PROGRAM request. */
bool p4_ui_program_handles(const char *action);
cJSON *p4_ui_program_request(const P4UiSession *session,const char *action,
    const cJSON *data,P4UiSubmitFn submit,PipNcDiagnostic *error);
void p4_ui_program_tick(P4UiSubmitFn submit,uint64_t now_us);
/* Called after sending the accepted Start's RPC reply on its original socket.
 * Preparation alone cannot arm RUN. A failed send cancels this pending Start.
 * This is a successful server send, not proof of receipt by the operator. */
void p4_ui_program_reply(const char *owner_token,bool delivered);
void p4_ui_program_closed(const char *owner_token);
/* Apply after p4_ui_state's base program projection, also for observers.
 * Accepted pending jobs expose a stable GUI run label; old native ID/pose/line
 * never become the pending job. false means projection allocation failure. */
bool p4_ui_program_project(cJSON *program,const P4UiSession *session);
