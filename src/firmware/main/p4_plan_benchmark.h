#pragma once
#include "p4_control.h"
#include "p4_settings.h"
#include "p4_program_timing.h"
/* A CPU0 preparation measurement, never execution/settling or a hardware
 * qualification. All reference/HOLD/offset values are private synthetic input.
 * The fixed work origin is machine XYZ200/200/62.5; original hard bounds/rates
 * still apply. A live operator POS box is deliberately not under test here. */
typedef struct {
    bool ready,rolling,total_known;
    P4MessageId message_id;
    uint32_t successor_message_id;
    uint32_t source_bytes,motion_count,event_count,window_segments;
    uint32_t stream_bytes,event_bytes,buffer_bytes;
    int64_t synthetic_start_count[3];
    double planned_seconds,buffered_seconds;
    char key[65];
    PipNcDiagnostic error;
    P4ProgramTiming timing;
    bool successor_checked,successor_required,successor_ready,successor_clock_valid;
    uint32_t successor_batches;
    uint64_t successor_us;
} P4PlanBenchmarkResult;
/* Clock injection is p4_program_set_clock(), configured once by the caller.
 * Uses actual p4_program_prepare(admit=true,100%). Frees every local allocation
 * before returning. buffer_bytes covers bounded stream/event buffers, NOT IR/source or peak
 * heap memory. ready denotes initial lookahead after complete analytic preflight,
 * never a fully materialized speed plan for the whole source. A subsequent
 * diagnostic times only CPU0 preparation from that READY until the first next
 * window is published (max128 batches of32 items, max10s with a valid clock).
 * No start/step/feedback or execution is simulated. Initial timing/ready remain
 * intact if that probe fails; return value includes successor success when
 * required. No global job/controller, allocator hook or SDK access occurs. */
bool p4_plan_benchmark_run(P4PlanBenchmarkResult *out,const char *source,
    const P4MachineSettings *machine,const P4ControlConfig *config);
