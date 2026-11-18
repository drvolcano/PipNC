#pragma once
#include <stdbool.h>
#include <stdint.h>

#define P4_HOSTED_CPU0_TASK_RECORDS 16U
#define P4_HOSTED_CPU0_TASK_NAME 16U
typedef struct {
    char name[P4_HOSTED_CPU0_TASK_NAME];
    uint32_t priority,stack_bytes;
    int32_t affinity_core,observed_core;
    bool created,started;
} P4HostedCpu0Task;
typedef struct {
    bool installed;
    uint32_t created,started,create_failures,affinity_failures,records_dropped,record_count;
    P4HostedCpu0Task tasks[P4_HOSTED_CPU0_TASK_RECORDS];
} P4HostedCpu0Snapshot;

/* CPU0 diagnostic copy only. No scheduling, allocation or lease side effect.
 * The getter must remain referenced by the application so that the linker
 * retains the early-constructor object. Records are boot-lifetime, bounded;
 * successful creation can return after the new, higher-priority task starts. */
void p4_hosted_cpu0_snapshot(P4HostedCpu0Snapshot *out);
