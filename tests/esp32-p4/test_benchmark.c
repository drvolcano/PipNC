/* Reproducible host behavior/allocation test of the UNCHANGED real P4 benchmark.
 * Run from the repository root (no ESP-IDF, device, network or flash access):
 *
 * cc -std=c11 -O2 -Wall -Wextra -Werror -Itests/esp32-p4/bench_stubs \
 *   src/firmware/main/p4_benchmark.c tests/esp32-p4/test_benchmark.c \
 *   -lm -o /tmp/pipnc-test-p4-benchmark && /tmp/pipnc-test-p4-benchmark
 *
 * clang -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
 *   -fno-omit-frame-pointer -Itests/esp32-p4/bench_stubs \
 *   src/firmware/main/p4_benchmark.c tests/esp32-p4/test_benchmark.c \
 *   -lm -o /tmp/pipnc-test-p4-benchmark-asan && /tmp/pipnc-test-p4-benchmark-asan
 *
 * The mock heap has deterministic capacities/failure injection; vTaskDelay is
 * deliberately a no-op. Core timing and sizeof output are HOST measurements,
 * never ESP32 performance, PSRAM latency, fragmentation or 1-ms qualification.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <assert.h>
#include "../../src/firmware/main/p4_benchmark.h"
typedef struct {size_t bytes;unsigned caps;} Allocation;
static size_t internal_used,psram_used;
static unsigned fail_cap;
void *heap_caps_calloc(size_t n,size_t size,unsigned cap){
    if(cap&fail_cap)return NULL;
    size_t bytes=n*size;Allocation *a=calloc(1,sizeof(*a)+bytes);assert(a);a->bytes=bytes;a->caps=cap;
    if(cap&1U)internal_used+=bytes;else psram_used+=bytes;
    return a+1;
}
void heap_caps_free(void *p){if(!p)return;Allocation *a=(Allocation *)p-1;if(a->caps&1U)internal_used-=a->bytes;else psram_used-=a->bytes;free(a);}
size_t heap_caps_get_free_size(unsigned cap){return(cap&1U?1024U*1024U-internal_used:32U*1024U*1024U-psram_used);}
size_t heap_caps_get_largest_free_block(unsigned cap){return heap_caps_get_free_size(cap);}
int64_t esp_timer_get_time(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return(int64_t)t.tv_sec*1000000+t.tv_nsec/1000;}
void vTaskDelay(unsigned ticks){(void)ticks;}
int main(void){
    P4BenchmarkResult r;p4_benchmark_run(&r);
    printf("HOST only: pass%u code%u checks%u ticks%u/%u/%u pieces%u prepare%u size%u small%u diagnostic=%u\n",r.passed,r.error_code,r.checks,r.motion_ticks,r.path_ticks,r.trajectory_ticks,r.pieces,r.prepare.calls,r.trajectory_state_bytes,r.small_internal_bytes,r.error.id);
    assert(r.passed&&r.checks>90000&&r.segments==4&&r.pieces>4&&r.trajectory_ticks>1000&&r.final_endpoint_error_mm<=.011);
    assert(internal_used==0&&psram_used==0);
    fail_cap=1;p4_benchmark_run(&r);assert(!r.passed&&r.error_code==1&&r.error.id==PIPNC_DIAG_BENCH_INTERNAL_MEMORY);assert(internal_used==0&&psram_used==0);
    fail_cap=4;p4_benchmark_run(&r);assert(!r.passed&&r.error_code==2&&r.error.id==PIPNC_DIAG_BENCH_PLAN_MEMORY);assert(internal_used==0&&psram_used==0);
    p4_benchmark_run(NULL);puts("HOST behavioral and allocation-failure checks passed; no ESP32 timing claim.");
}
