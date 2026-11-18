#pragma once
#include <stdbool.h>
#include <stdint.h>
/* CPU0 wall time, including cooperative scheduling. NULL clock leaves zeros;
 * clock_valid=false also identifies a negative/backwards diagnostic clock. */
typedef struct {
    uint64_t compiler_us,resolved_us,lookahead_us,total_us;
    bool clock_valid;
} P4ProgramTiming;
