#ifndef PIPNC_P4_UI_STATE_H
#define PIPNC_P4_UI_STATE_H

#include "cJSON.h"
#include "p4_runtime.h"
#include "p4_settings.h"
#include "p4_ui_commands.h"
#include "p4_ui_connections.h"
#include "p4_hmi.h"

/* CPU0-only original Pi GUI state projection. Does not modify any input,
 * mint grants, read live plan buffers, perform I/O or enable outputs.
 * The caller supplies one coherent copied runtime/config snapshot and a
 * monotonically increasing per-connection sequence. query_ticket, if nonempty,
 * is that socket's private HTTP-RPC context (NOT its native owner token or a
 * manual-input grant). The I/O owner appends separately minted manual_input.
 * UI7: every page gets the common live/safety basis. Session view+monotone
 * view_id add only the requested POS/CODE/CAT/CORE data. tools is an empty
 * subscription marker (content remains tools_read RPC); PAR emits a small
 * change_token on entry/change, acknowledged only after successful send.
 * MAN/TOUCH/HLP/PROG use view=none. No per-cycle parameter hashing or file I/O.
 * CORE receive_timing uses the master's stage mask: unmeasured last phases,
 * AL results and pre-cleanup fault times are null, not fabricated zeros.
 * Phase maxima refer to the current explicit bus commission, not wire latency.
 * No native owner/gesture token or network credential is serialized.
 * Unknown/stale process values are null; raw diagnostic snapshots carry their
 * own fresh/process_data_valid flags. NULL means invalid arguments/OOM.
 * controller.permissions contains operation-specific {allowed,reason} hints
 * from this copied snapshot (250 ms). Frontends add only their connection,
 * view/draft and exact ongoing-gesture/run binding. These hints never replace
 * independent native admission or its stricter 10-ms process-data bound.
 * controller.diagnostics.primary is the single machine {message,severity,source}
 * decision; legacy state.message and diagnostics.detail are aliases. Parser /
 * storage validation strings remain separate from the native message catalog.
 * Caller owns a successful tree and releases it with cJSON_Delete(). */
cJSON *p4_ui_state(const P4RuntimeSnapshot *runtime,
                   const P4MachineSettings *machine,
                   const P4UiSession *session,
                   uint64_t sequence,uint64_t now_us,const char *query_ticket);
/* Same pure mapper with an optional active-connection snapshot. It is used
 * only for CORE; NULL produces connections:null, a supplied empty snapshot[]. */
cJSON *p4_ui_state_with_connections(const P4RuntimeSnapshot *runtime,
                   const P4MachineSettings *machine,const P4UiSession *session,
                   uint64_t sequence,uint64_t now_us,const char *query_ticket,
                   const P4UiConnections *connections);

/* Fixed HMI image plus optional/variable fields for the binary connection. */
cJSON *p4_ui_hmi_state(const P4RuntimeSnapshot *runtime,
                    const P4MachineSettings *machine,const P4UiSession *session,
                    uint64_t sequence,uint64_t now_us,const char *query_ticket,
                    const P4UiConnections *connections,P4HmiStatus *status);

/* Same base program projection for program_read/Start/control replies. Does
 * not include source/preview or manufacture a pending/native identity. The
 * caller may overlay its separately bound accepted-request/run metadata after
 * projection; it must not adopt a preceding native run's position or source. */
cJSON *p4_ui_state_program(const P4RuntimeSnapshot *runtime,
                           const P4MachineSettings *machine,
                           const P4UiSession *session,uint64_t now_us);

#endif
