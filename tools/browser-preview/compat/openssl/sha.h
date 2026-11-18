/* OpenSSL API adapter only; SHA-256 is the unmodified Mbed TLS library. */
#ifndef PIPNC_BROWSER_OPENSSL_SHA_H
#define PIPNC_BROWSER_OPENSSL_SHA_H
#include <stddef.h>
#include <mbedtls/sha256.h>
#define SHA256_DIGEST_LENGTH 32
typedef mbedtls_sha256_context SHA256_CTX;
static inline int SHA256_Init(SHA256_CTX *ctx) {
    if(!ctx)return 0;
    mbedtls_sha256_init(ctx);
    return mbedtls_sha256_starts(ctx,0)==0;
}
static inline int SHA256_Update(SHA256_CTX *ctx,const void *data,size_t size) {
    return ctx&&(!size||data)&&mbedtls_sha256_update(ctx,data,size)==0;
}
static inline int SHA256_Final(unsigned char *digest,SHA256_CTX *ctx) {
    if(!ctx)return 0;
    int ok=digest&&mbedtls_sha256_finish(ctx,digest)==0;
    mbedtls_sha256_free(ctx);
    return ok;
}
static inline unsigned char *SHA256(const unsigned char *data,size_t size,unsigned char *digest) {
    return digest&&mbedtls_sha256(data,size,digest,0)==0?digest:NULL;
}
#endif
