#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"
#include "p4_ui_commands.h"

/* CPU0 bulk-worker RPCs for the original GUI. The caller serializes requests,
 * validates the JSON wire representation (including escaped NUL), and binds
 * the live session before dispatch and again before delivering the result.
 * No HTTP I/O, 1-ms control work, program attachment or ownership claim occurs
 * here. Explicit controller_start/controller_shadow request stopped-bus
 * lifecycle operations through the current owner session. Returned data belongs
 * to the caller.
 *
 * Read/compile are observational, including for observer sessions.
 * program_compile returns bound analytic IR metadata with drawing_available
 * false/empty drawing arrays, the exact explicit compile_context object and
 * preview_context snapshots of the exact tool table/compiler profile;
 * it does not build a drawing or a full motion plan. CAM source generation
 * belongs to the browser; no generator RPC is accepted here.
 * Mutations additionally require this session's current native owner/epoch and
 * stationary, output-free runtime. The existing runtime SD/configuration guards
 * remain authoritative and may require a fully closed master.
 *
 * SD program RPCs: list{} -> {programs:[...]}; load{name} -> {name,source};
 * save{name,source} -> {name,saved:true}; delete{name} -> {name,deleted:true}.
 * Names/text/transaction recovery use p4_files, never arbitrary paths.
 */
bool p4_ui_query_handles(const char *action);
cJSON *p4_ui_query(const P4UiSession *session,const char *action,const cJSON *data,
                   PipNcDiagnostic *error);
