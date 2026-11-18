#ifndef PIPNC_P4_BENCHMARK_H
#define PIPNC_P4_BENCHMARK_H
#include <stdint.h>
#include "../../backend/diagnostic.h"
/* Algorithm throughput only: fixed simulated dt, no outputs or EtherCAT calls.
 * us measurements include timer overhead; they are not 1-ms schedulability proof. */
typedef struct {
    uint32_t calls, max_us, calls_at_or_over_1ms;
    double mean_us, rms_us;
} P4BenchmarkTiming;
typedef struct {
    uint32_t internal_free, internal_largest, psram_free, psram_largest;
} P4BenchmarkHeap;
typedef struct {
    uint32_t version, passed, error_code, checks, total_us;
    uint32_t pointer_bytes, double_bytes, motion_axis_bytes, homing_cycle_bytes;
    uint32_t path_state_bytes, trajectory_state_bytes, events_state_bytes;
    uint32_t trajectory_hot_prefix_bytes, events_hot_prefix_bytes;
    uint32_t small_internal_bytes, plan_alloc_bytes, segments, pieces;
    uint32_t motion_ticks, path_ticks, trajectory_ticks, prepare_budget;
    P4BenchmarkHeap before, after;
    P4BenchmarkTiming timer_empty, motion3, path, prepare, trajectory;
    double maximum_following_mm, final_endpoint_error_mm, planned_seconds;
    PipNcDiagnostic error;
} P4BenchmarkResult;
void p4_benchmark_run(P4BenchmarkResult *out);
#endif
