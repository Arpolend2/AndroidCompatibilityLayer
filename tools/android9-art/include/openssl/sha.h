/*
 * The three SHA-1 functions of BoringSSL's openssl/sha.h that dex2oat calls (the build ID of what it writes,
 * art/dex2oat/linker/elf_writer_quick.cc), for a build with no libcrypto: tools/android9-art/sha1.cc.
 */
#ifndef MEGLER_OPENSSL_SHA_H
#define MEGLER_OPENSSL_SHA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHA_DIGEST_LENGTH 20

typedef struct sha_state_st {
    uint32_t h[5];
    uint64_t length;      /* bytes so far */
    uint8_t block[64];
    size_t used;          /* bytes of block filled */
} SHA_CTX;

int SHA1_Init(SHA_CTX *ctx);
int SHA1_Update(SHA_CTX *ctx, const void *data, size_t len);
int SHA1_Final(uint8_t out[SHA_DIGEST_LENGTH], SHA_CTX *ctx);

#ifdef __cplusplus
}
#endif

#endif
