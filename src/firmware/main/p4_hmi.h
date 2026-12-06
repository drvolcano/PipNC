#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"

enum {
#define P4_HMI_OFFSET(name, offset) P4_HMI_##name = offset,
#define P4_HMI_PERMISSION(name, key)
#include "p4_hmi_layout.def"
#undef P4_HMI_OFFSET
#undef P4_HMI_PERMISSION
};

enum { P4_HMI_HEADER_SIZE = 4, P4_HMI_HELLO = 1, P4_HMI_STATE, P4_HMI_MESSAGE, P4_HMI_TOUCH, P4_HMI_TOUCH_XY };
typedef struct { uint8_t bytes[P4_HMI_STATUS_SIZE]; } P4HmiStatus;

static inline void p4_hmi_put(uint8_t *dst, uint64_t value, size_t width){
    for(size_t i=0;i<width;i++){dst[i]=(uint8_t)value;value>>=8;}
}
static inline uint64_t p4_hmi_get(const uint8_t *src, size_t width){
    uint64_t value=0;
    while(width)value=(value<<8)|src[--width];
    return value;
}

void p4_hmi_header(uint8_t *dst, uint8_t kind);
bool p4_hmi_version_matches(const uint8_t *src, size_t length);
size_t p4_hmi_encode(uint8_t *dst, size_t capacity, const cJSON *message, const P4HmiStatus *status);
cJSON *p4_hmi_decode(const uint8_t *src, size_t length);
