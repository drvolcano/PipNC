#pragma once
#include "p4_control.h"
#include "p4_settings.h"
#include "p4_program_timing.h"
#include "p4_stream.h"
#include "cJSON.h"
#define P4_PROGRAM_SOURCE_MAX 524288U
/* CPU0 owns source/document and the sole rolling producer. CPU1 executes only
 * published windows. Keep this generation pinned until CPU1 detach and the
 * producer's cancellation acknowledgement; never mutate a live window. */
typedef struct P4ProgramSource P4ProgramSource;
typedef struct {
    P4Stream *stream;
    ProgramEventsState *events;
    /* Stable heap-owned IR/segment callback context: this struct may move. */
    P4ProgramSource *source;
    cJSON *document;
    uint64_t id,epoch,limits_revision;
    int64_t origin_count[3],start_count[3],offset_count[3];
    P4Message message; /* Kernel/runtime reason; parser validation stays in error. */
    char name[96],key[65],tools_key[65],tools_revision[65];
    PipNcDiagnostic error;
    int initial_tool;
    unsigned motion_count,event_count;
    bool ready,handed_off;
    double estimated_seconds;
    P4ProgramTiming timing;
} P4Program;
void p4_program_dispose(P4Program *program);
/* Single CPU0 producer, bounded work only. Caller pins this generation through
 * return; cancellation/CPU1 detach and producer_done precede final disposal. */
int p4_program_produce_step(P4Program *program,unsigned budget);
/* CPU0 analytic source view; no allocation. Runtime/source pin is required. */
bool p4_program_segment(const P4Program *program,unsigned index,TrajectorySegment *segment);
/* Optional CPU0 preparation yield; set once before starting any preparer.
 * Never called by execution or CPU1. NULL leaves portable host use unchanged. */
void p4_program_set_yield(void (*yield)(void));
/* Configure once before concurrent preparers; never used by RT execution. */
void p4_program_set_clock(int64_t (*clock_fn)(void));
/* Read-only CPU0 diagnostic access to that same once-configured hook. */
int64_t (*p4_program_clock(void))(void);
/* CPU0 diagnostics may use the existing optional preparation-yield policy. */
void p4_program_cooperate(void);
/* Shared immutable compiler profile for read-only GUI compilation and RUN.
 * Caller owns the returned JSON. The exact same values bind document_key. */
cJSON *p4_program_profile(const P4MachineSettings *machine);
/* Exact immutable geometry inputs for the browser's shared-C preview. Kept
 * outside compile_context: these are display snapshots, never command input.
 * tools may be NULL; profile is required. Caller owns the returned object. */
cJSON *p4_program_preview_context(const cJSON *tools,const cJSON *profile);
/* CPU0 only, never a drive request. admit=false compiles compact source/key
 * metadata without a drawing. admit=true validates all analytic geometry and
 * prepares only the first bounded lookahead. CPU0 must keep producing during
 * execution. The caller rechecks REF/origin/limits/start at CPU1 admission. */
bool p4_program_prepare(P4Program *program,const char *source,const char *name,
    uint64_t id,const P4MachineSettings *machine,const P4ControlConfig *control,
    const P4ControlSnapshot *snapshot,bool admit,double override_percent);
/* Same lifecycle; tools are synchronously read, never mutated or retained.
 * initial_tool0 means no initial selection; a positive number is checked by
 * the SAME source-bound compiler against tools/revision. G41/G42 are consumed
 * there and never applied again in trajectory planning. Zero-init once. */
bool p4_program_prepare_with_tools(P4Program *program,const char *source,const char *name,
    uint64_t id,const P4MachineSettings *machine,const P4ControlConfig *control,
    const P4ControlSnapshot *snapshot,bool admit,double override_percent,
    const cJSON *tools,int initial_tool);
/* Non-NULL context is the complete original compiler tool context, including
 * an explicitly empty object. Only preview_tool_diameter/tool_number/
 * tool_revision are accepted; values are copied unchanged and validated by
 * the same compiler. No selected-tool default is added in this mode. NULL
 * preserves prepare_with_tools semantics and document_key exactly. */
bool p4_program_prepare_with_context(P4Program *program,const char *source,const char *name,
    uint64_t id,const P4MachineSettings *machine,const P4ControlConfig *control,
    const P4ControlSnapshot *snapshot,bool admit,double override_percent,
    const cJSON *tools,int initial_tool,const cJSON *compile_context);
/* CPU1 admission precheck, bounded O(3), no allocation/JSON/hash. Requires the
 * captured epoch/limits/origin and unchanged start within2counterquanta plus
 * current stationary REF/HOLD. The plan ID must exceed the current command
 * high-water mark. The owner STILL validates fresh operational input, source/
 * tool selection and native trajectory config before attach. Call before RUN,
 * never as a periodic execution check. */
bool p4_program_binding_matches(const P4Program *program,const P4ControlSnapshot *snapshot);
const char *p4_program_source(const P4Program *program);
