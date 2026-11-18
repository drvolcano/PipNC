/* Host-only benchmark shim; separate from the raw-port test stubs. */
#ifndef PIPNC_BENCH_STUB_ESP_HEAP_CAPS_H
#define PIPNC_BENCH_STUB_ESP_HEAP_CAPS_H
#include <stddef.h>
#define MALLOC_CAP_INTERNAL 1U
#define MALLOC_CAP_8BIT 2U
#define MALLOC_CAP_SPIRAM 4U
void *heap_caps_calloc(size_t,size_t,unsigned);void heap_caps_free(void *);
size_t heap_caps_get_free_size(unsigned);size_t heap_caps_get_largest_free_block(unsigned);
#endif
