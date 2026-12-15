#ifndef SHIM_OPENSSL_HMAC_H
#define SHIM_OPENSSL_HMAC_H

#include <stddef.h>
#include "evp.h"

#ifdef __cplusplus
extern "C" {
#endif

unsigned char *HMAC(const EVP_MD *evp_md, const void *key, int key_len,
                    const unsigned char *d, size_t n,
                    unsigned char *md, unsigned int *md_len);

#ifdef __cplusplus
}
#endif

#endif
