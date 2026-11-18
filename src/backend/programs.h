#ifndef PIPNC_NATIVE_PROGRAMS_H
#define PIPNC_NATIVE_PROGRAMS_H
#include <cjson/cJSON.h>
#include <stddef.h>
#include <stdbool.h>
#include "diagnostic.h"
/* Optional CPU0 cooperation hook. Configure once before concurrent workers;
 * callbacks must not change compiler inputs/JSON or call the compiler again.
 * NULL keeps the existing fast compiler/printer path. Never used by RT motion. */
void native_program_set_yield(void (*yield)(void));
/* Unformatted cJSON-compatible bytes, preserving order/string/number/raw
 * semantics without modifying the input. Uses the cJSON allocation hooks;
 * caller releases with cJSON_free, as for cJSON_PrintUnformatted. With a hook,
 * cooperates during node walks/output copies and avoids per-number allocation.
 * Returns NULL for invalid JSON nodes, allocation failure or >INT_MAX output.
 */
char *native_program_json_print(const cJSON *value);
/* Same ownership, ordering, escaping and raw-token semantics, but finite
 * numbers always use %.17g (including -0), nonfinite numbers print as null.
 * Always iterative, including with a NULL cooperation hook. Does not modify
 * the input or allocate raw nodes/tokens for individual numbers. This is an
 * output-only format; compiler document-key formatting remains unchanged. */
char *native_program_json_print_precise(const cJSON *value);
/* Identical precise formatter into caller-owned storage (capacity includes
 * the terminating NUL). Never grows/frees that storage or mutates the tree.
 * Traversal scratch still uses the existing cJSON hooks. written may be NULL;
 * otherwise it is the byte count excluding NUL on success, zero on failure.
 * On failure buffer[0] is cleared if capacity>0; no partial JSON is sendable.
 * The output buffer must not alias input strings/tree storage. */
bool native_program_json_write_precise(const cJSON *value,char *buffer,size_t capacity,size_t *written);
/* Pure bounded compiler/generator. Returned tree belongs to caller; no motion. */
cJSON *native_program_request(const char *action, const cJSON *data, const cJSON *tool_table,
                              const cJSON *profile, char *error, size_t error_size);
/* Same parser/math/geometry, with locale-neutral first-cause diagnostics.
 * Clears *diagnostic on entry, does not allocate or format a legacy error.
 * Document keys are identical. Typed success uses duration_estimate.note_codes
 * and drawing_message instead of localized notes/drawing_note; legacy output
 * remains unchanged. diagnostic may be NULL without changing typed semantics. */
cJSON *native_program_request_diagnostic(const char *action,const cJSON *data,
    const cJSON *tool_table,const cJSON *profile,PipNcDiagnostic *diagnostic);
/* Exact-stop path timing. Invalid movement/profile returns NAN duration.
 * Position sampling follows geometric distance, including helical arcs.
 * For dwell/events xyz is an in/out current position and remains unchanged. */
double native_segment_duration(const cJSON *block, const cJSON *profile);
double native_segment_fraction(const cJSON *block, const cJSON *profile, double elapsed);
void native_segment_position(const cJSON *block, const cJSON *profile, double elapsed, double xyz[3]);
#endif
