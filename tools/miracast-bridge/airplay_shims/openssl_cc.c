#include "openssl/crypto.h"
#include "openssl/sha.h"
#include "openssl/rand.h"
#include "openssl/evp.h"
#include "openssl/hmac.h"

#include <CommonCrypto/CommonDigest.h>
#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonHMAC.h>
#include <Security/SecRandom.h>
#include <stdlib.h>
#include <string.h>

void OPENSSL_cleanse(void *ptr, size_t len) {
    if (ptr && len > 0) {
        memset_s(ptr, len, 0, len);
    }
}

int CRYPTO_memcmp(const void *a, const void *b, size_t len) {
    const volatile uint8_t *pa = (const volatile uint8_t *)a;
    const volatile uint8_t *pb = (const volatile uint8_t *)b;
    uint8_t diff = 0;
    for (size_t i = 0; i < len; i++) {
        diff |= (uint8_t)(pa[i] ^ pb[i]);
    }
    return diff != 0 ? 1 : 0;
}

int RAND_bytes(unsigned char *buf, int num) {
    if (!buf || num < 0) return 0;
    if (num == 0) return 1;
    return SecRandomCopyBytes(kSecRandomDefault, (size_t)num, buf) == errSecSuccess ? 1 : 0;
}

enum {
    SHIM_MD_SHA1 = 1,
    SHIM_MD_MD5 = 2,
    SHIM_MD_SHA512 = 3
};

struct shim_evp_md_s {
    int alg;
};

static const struct shim_evp_md_s g_md_sha1   = { SHIM_MD_SHA1 };
static const struct shim_evp_md_s g_md_md5    = { SHIM_MD_MD5 };
static const struct shim_evp_md_s g_md_sha512 = { SHIM_MD_SHA512 };

const EVP_MD *EVP_sha1(void)   { return &g_md_sha1; }
const EVP_MD *EVP_md5(void)    { return &g_md_md5; }
const EVP_MD *EVP_sha512(void) { return &g_md_sha512; }

struct shim_evp_md_ctx_s {
    int alg;
    union {
        CC_SHA1_CTX sha1;
        CC_MD5_CTX md5;
        CC_SHA512_CTX sha512;
    } u;
};

EVP_MD_CTX *EVP_MD_CTX_new(void) {
    return (EVP_MD_CTX *)calloc(1, sizeof(EVP_MD_CTX));
}

void EVP_MD_CTX_free(EVP_MD_CTX *ctx) {
    if (ctx) {
        OPENSSL_cleanse(ctx, sizeof(*ctx));
        free(ctx);
    }
}

int EVP_DigestInit_ex(EVP_MD_CTX *ctx, const EVP_MD *type, void *impl) {
    (void)impl;
    if (!ctx || !type) return 0;
    ctx->alg = type->alg;
    switch (ctx->alg) {
    case SHIM_MD_SHA1:   return CC_SHA1_Init(&ctx->u.sha1);
    case SHIM_MD_MD5:    return CC_MD5_Init(&ctx->u.md5);
    case SHIM_MD_SHA512: return CC_SHA512_Init(&ctx->u.sha512);
    default: return 0;
    }
}

int EVP_DigestUpdate(EVP_MD_CTX *ctx, const void *d, size_t cnt) {
    if (!ctx || (!d && cnt > 0)) return 0;
    switch (ctx->alg) {
    case SHIM_MD_SHA1:   return CC_SHA1_Update(&ctx->u.sha1, d, (CC_LONG)cnt);
    case SHIM_MD_MD5:    return CC_MD5_Update(&ctx->u.md5, d, (CC_LONG)cnt);
    case SHIM_MD_SHA512: return CC_SHA512_Update(&ctx->u.sha512, d, (CC_LONG)cnt);
    default: return 0;
    }
}

int EVP_DigestFinal_ex(EVP_MD_CTX *ctx, unsigned char *md, unsigned int *s) {
    if (!ctx || !md) return 0;
    switch (ctx->alg) {
    case SHIM_MD_SHA1:
        if (!CC_SHA1_Final(md, &ctx->u.sha1)) return 0;
        if (s) *s = CC_SHA1_DIGEST_LENGTH;
        return 1;
    case SHIM_MD_MD5:
        if (!CC_MD5_Final(md, &ctx->u.md5)) return 0;
        if (s) *s = CC_MD5_DIGEST_LENGTH;
        return 1;
    case SHIM_MD_SHA512:
        if (!CC_SHA512_Final(md, &ctx->u.sha512)) return 0;
        if (s) *s = CC_SHA512_DIGEST_LENGTH;
        return 1;
    default:
        return 0;
    }
}

struct shim_evp_cipher_s {
    int alg;
};
static const struct shim_evp_cipher_s g_aes_128_ecb = { 1 };
const EVP_CIPHER *EVP_aes_128_ecb(void) { return &g_aes_128_ecb; }

struct shim_evp_cipher_ctx_s {
    CCCryptorRef ref;
};

EVP_CIPHER_CTX *EVP_CIPHER_CTX_new(void) {
    return (EVP_CIPHER_CTX *)calloc(1, sizeof(EVP_CIPHER_CTX));
}

void EVP_CIPHER_CTX_free(EVP_CIPHER_CTX *ctx) {
    if (ctx) {
        if (ctx->ref) CCCryptorRelease(ctx->ref);
        free(ctx);
    }
}

int EVP_DecryptInit_ex(EVP_CIPHER_CTX *ctx, const EVP_CIPHER *type, void *impl,
                       const unsigned char *key, const unsigned char *iv) {
    (void)impl; (void)iv;
    if (!ctx || !type || !key) return 0;
    if (ctx->ref) {
        CCCryptorRelease(ctx->ref);
        ctx->ref = NULL;
    }
    CCCryptorStatus st = CCCryptorCreate(
        kCCDecrypt, kCCAlgorithmAES, kCCOptionECBMode,
        key, kCCKeySizeAES128, NULL, &ctx->ref);
    return st == kCCSuccess ? 1 : 0;
}

int EVP_CIPHER_CTX_set_padding(EVP_CIPHER_CTX *ctx, int pad) {
    (void)ctx; (void)pad;
    /* No padding is already configured in CCCryptorCreate(kCCOptionECBMode) */
    return 1;
}

int EVP_DecryptUpdate(EVP_CIPHER_CTX *ctx, unsigned char *out, int *outl,
                      const unsigned char *in, int inl) {
    if (!ctx || !ctx->ref || !out || !outl || !in || inl < 0) return 0;
    size_t moved = 0;
    CCCryptorStatus st = CCCryptorUpdate(ctx->ref, in, (size_t)inl, out, (size_t)inl + 16, &moved);
    if (st != kCCSuccess) return 0;
    *outl = (int)moved;
    return 1;
}

int EVP_DecryptFinal_ex(EVP_CIPHER_CTX *ctx, unsigned char *outm, int *outl) {
    if (!ctx || !ctx->ref || !outl) return 0;
    size_t moved = 0;
    CCCryptorStatus st = CCCryptorFinal(ctx->ref, outm, 16, &moved);
    if (st != kCCSuccess) return 0;
    *outl = (int)moved;
    return 1;
}

unsigned char *HMAC(const EVP_MD *evp_md, const void *key, int key_len,
                    const unsigned char *d, size_t n,
                    unsigned char *md, unsigned int *md_len) {
    if (!evp_md || !key || !md) return NULL;
    CCHmacAlgorithm alg;
    unsigned int out_len;
    switch (evp_md->alg) {
    case SHIM_MD_SHA1:   alg = kCCHmacAlgSHA1;   out_len = CC_SHA1_DIGEST_LENGTH; break;
    case SHIM_MD_MD5:    alg = kCCHmacAlgMD5;    out_len = CC_MD5_DIGEST_LENGTH; break;
    case SHIM_MD_SHA512: alg = kCCHmacAlgSHA512; out_len = CC_SHA512_DIGEST_LENGTH; break;
    default: return NULL;
    }
    CCHmac(alg, key, (size_t)key_len, d, n, md);
    if (md_len) *md_len = out_len;
    return md;
}
