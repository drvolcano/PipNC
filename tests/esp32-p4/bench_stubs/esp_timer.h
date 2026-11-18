/* Host-only benchmark shim; separate from the raw-port test stubs. */
#ifndef PIPNC_BENCH_STUB_ESP_TIMER_H
#define PIPNC_BENCH_STUB_ESP_TIMER_H
#include <stdint.h>
int64_t esp_timer_get_time(void);
#endif
