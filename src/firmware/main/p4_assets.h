#ifndef PIPNC_P4_ASSETS_H
#define PIPNC_P4_ASSETS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *route;
    const char *content_type;
    const unsigned char *data;
    size_t size;
    const char *content_encoding; /* NULL (identity) or "gzip". */
    const char *etag;             /* Quoted strong ETag of the selected bytes. */
    const char *identity_sha256;  /* Same decoded GUI content in either variant. */
} P4Asset;

/* Immutable flash-only lookup: no allocation, filesystem, decoding or HTTP calls.
 * uri may contain a query suffix; the exact path is allowlisted. No path escapes,
 * percent decoding or aliases beyond the original Pi routes are accepted.
 * Caller must negotiate Accept-Encoding before passing accept_gzip=true, send
 * Content-Encoding when non-NULL, Vary: Accept-Encoding and the exact byte size.
 * On false, out is zeroed. Returned slices/strings remain valid for firmware life. */
bool p4_assets_find(const char *uri, bool accept_gzip, P4Asset *out);
size_t p4_assets_count(void);
const uint8_t *p4_assets_version(void);
const char *p4_assets_source_sha256(void);
const char *p4_assets_payload_sha256(void);

#endif
