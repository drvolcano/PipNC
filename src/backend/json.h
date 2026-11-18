#ifndef PIPNC_NATIVE_JSON_H
#define PIPNC_NATIVE_JSON_H

#include <cjson/cJSON.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* cJSON's default printer may use 15 digits for epsilon-equal doubles. That
 * loses exact stored coordinates and breaks browser confirmation round trips.
 * Convert numbers on an exclusively owned output tree to 17-digit JSON tokens.
 * The caller must discard this tree after printing; never apply to live state.
 */
static inline bool native_json_precise_numbers(cJSON *value) {
    if (!value || (value->type & cJSON_IsReference))
        return false;
    if (cJSON_IsNumber(value)) {
        char token[32];
        int length = isfinite(value->valuedouble)
                         ? snprintf(token, sizeof(token), "%.17g", value->valuedouble)
                         : snprintf(token, sizeof(token), "null");
        if (length < 0 || (size_t)length >= sizeof(token))
            return false;
        char *raw = cJSON_malloc((size_t)length + 1);
        if (!raw)
            return false;
        memcpy(raw, token, (size_t)length + 1);
        value->valuestring = raw;
        value->type = (value->type & cJSON_StringIsConst) | cJSON_Raw;
    }
    for (cJSON *child = value->child; child; child = child->next)
        if (!native_json_precise_numbers(child))
            return false;
    return true;
}

#endif
