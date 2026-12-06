#include "p4_assets.h"

#include <stdint.h>
#include <string.h>

typedef struct {
    const char *route, *mime;
    size_t offset, size, gzip_offset, gzip_size;
    const char *etag, *gzip_etag, *sha256;
} P4AssetIndex;

/* Generated into the build directory; never generated into frontend/. */
#include "p4_assets_index.h"

extern const unsigned char p4_assets_start[] __asm__("_binary_pipnc_assets_bin_start");
extern const unsigned char p4_assets_end[] __asm__("_binary_pipnc_assets_bin_end");

const uint8_t *p4_assets_version(void){
    static const uint8_t version[3]={P4_ASSETS_HMI_VERSION};
    return version;
}
size_t p4_assets_count(void) { return sizeof(p4_asset_index)/sizeof(*p4_asset_index); }
const char *p4_assets_source_sha256(void) { return P4_ASSETS_SOURCE_SHA256; }
const char *p4_assets_payload_sha256(void) { return P4_ASSETS_BLOB_SHA256; }

bool p4_assets_find(const char *uri, bool accept_gzip, P4Asset *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!uri || uri[0] != '/') return false;
    size_t length = 0;
    while (length < 1024 && uri[length] && uri[length] != '?') {
        if (uri[length] == '#') return false;
        ++length;
    }
    if (length == 1024) return false;
    uintptr_t start = (uintptr_t)p4_assets_start, end = (uintptr_t)p4_assets_end;
    if (end < start || end-start != P4_ASSETS_BLOB_SIZE) return false;
    for (size_t i = 0; i < p4_assets_count(); ++i) {
        const P4AssetIndex *entry = &p4_asset_index[i];
        if (strlen(entry->route) != length || memcmp(uri, entry->route, length)) continue;
        bool compressed = accept_gzip && entry->gzip_size != 0;
        size_t offset = compressed ? entry->gzip_offset : entry->offset;
        size_t size = compressed ? entry->gzip_size : entry->size;
        if (!size || offset > P4_ASSETS_BLOB_SIZE || size > P4_ASSETS_BLOB_SIZE-offset) return false;
        *out = (P4Asset){entry->route, entry->mime, p4_assets_start+offset, size,
                        compressed ? "gzip" : NULL,
                        compressed ? entry->gzip_etag : entry->etag, entry->sha256};
        return true;
    }
    return false;
}
