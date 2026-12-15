#include "crypto.h"
#include "utils.h"
#include "openssl/crypto.h"
#include "openssl/rand.h"

#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonDigest.h>
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SALT_PK "UxPlay-Persistent-Not-Secure-Public-Key"

/* Swift CryptoKit entrypoints (implemented in AirPlayCryptoShim.swift) */
extern int32_t swift_x25519_generate(uint8_t *priv32, uint8_t *pub32);
extern int32_t swift_x25519_derive(const uint8_t *priv32, const uint8_t *peer_pub32, uint8_t *secret32);
extern int32_t swift_ed25519_from_seed(const uint8_t *seed32, uint8_t *pub32);
extern int32_t swift_ed25519_sign(const uint8_t *seed32, const uint8_t *msg, size_t msg_len, uint8_t *sig64);
extern int32_t swift_ed25519_verify(const uint8_t *pub32, const uint8_t *msg, size_t msg_len, const uint8_t *sig64);
extern int32_t swift_aes128_gcm_encrypt(const uint8_t *key16, const uint8_t *iv16,
                                        const uint8_t *pt, int32_t pt_len,
                                        uint8_t *ct, uint8_t *tag16);
extern int32_t swift_aes128_gcm_decrypt(const uint8_t *key16, const uint8_t *iv16,
                                        const uint8_t *ct, int32_t ct_len,
                                        const uint8_t *tag16, uint8_t *pt);

/* ---------- AES-128-CTR and AES-128-CBC ---------- */

struct aes_ctx_s {
    CCCryptorRef ref;
    uint8_t key[AES_128_BLOCK_SIZE];
    uint8_t iv[AES_128_BLOCK_SIZE];
    uint8_t counter[AES_128_BLOCK_SIZE];
    uint8_t keystream[AES_128_BLOCK_SIZE];
    uint8_t block_offset;
    aes_direction_t direction;
    bool is_ctr;
};

static void ctr_increment(uint8_t ctr[16]) {
    for (int i = 15; i >= 0; i--) {
        if (++ctr[i] != 0) break;
    }
}

aes_ctx_t *aes_ctr_init(const uint8_t *key, const uint8_t *iv) {
    aes_ctx_t *ctx = (aes_ctx_t *)calloc(1, sizeof(aes_ctx_t));
    assert(ctx != NULL);
    memcpy(ctx->key, key, AES_128_BLOCK_SIZE);
    memcpy(ctx->iv, iv, AES_128_BLOCK_SIZE);
    memcpy(ctx->counter, iv, AES_128_BLOCK_SIZE);
    ctx->block_offset = 0;
    ctx->direction = AES_ENCRYPT;
    ctx->is_ctr = true;
    CCCryptorStatus st = CCCryptorCreate(
        kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode,
        ctx->key, AES_128_BLOCK_SIZE, NULL, &ctx->ref);
    assert(st == kCCSuccess);
    return ctx;
}

static void aes_ctr_xor(aes_ctx_t *ctx, const uint8_t *in, uint8_t *out, int len) {
    if (!ctx || len <= 0) return;
    for (int i = 0; i < len; i++) {
        if (ctx->block_offset == 0) {
            size_t moved = 0;
            CCCryptorStatus st = CCCryptorUpdate(
                ctx->ref, ctx->counter, AES_128_BLOCK_SIZE,
                ctx->keystream, AES_128_BLOCK_SIZE, &moved);
            assert(st == kCCSuccess && moved == AES_128_BLOCK_SIZE);
            ctr_increment(ctx->counter);
        }
        out[i] = (uint8_t)(in[i] ^ ctx->keystream[ctx->block_offset]);
        ctx->block_offset = (uint8_t)((ctx->block_offset + 1) & 15);
    }
}

void aes_ctr_encrypt(aes_ctx_t *ctx, const uint8_t *in, uint8_t *out, int len) {
    aes_ctr_xor(ctx, in, out, len);
}

void aes_ctr_decrypt(aes_ctx_t *ctx, const uint8_t *in, uint8_t *out, int len) {
    aes_ctr_xor(ctx, in, out, len);
}

void aes_ctr_start_fresh_block(aes_ctx_t *ctx) {
    if (!ctx) return;
    /* Since ctr_increment already ran when the current keystream block was generated,
     * setting block_offset = 0 discards any remaining bytes in the partial block
     * and starts cleanly on the next 16-byte counter block. */
    ctx->block_offset = 0;
}

void aes_ctr_reset(aes_ctx_t *ctx) {
    if (!ctx) return;
    memcpy(ctx->counter, ctx->iv, AES_128_BLOCK_SIZE);
    ctx->block_offset = 0;
}

void aes_ctr_destroy(aes_ctx_t *ctx) {
    if (ctx) {
        if (ctx->ref) CCCryptorRelease(ctx->ref);
        OPENSSL_cleanse(ctx, sizeof(*ctx));
        free(ctx);
    }
}

aes_ctx_t *aes_cbc_init(const uint8_t *key, const uint8_t *iv, aes_direction_t direction) {
    aes_ctx_t *ctx = (aes_ctx_t *)calloc(1, sizeof(aes_ctx_t));
    assert(ctx != NULL);
    memcpy(ctx->key, key, AES_128_BLOCK_SIZE);
    memcpy(ctx->iv, iv, AES_128_BLOCK_SIZE);
    ctx->direction = direction;
    ctx->is_ctr = false;
    CCOperation op = (direction == AES_ENCRYPT) ? kCCEncrypt : kCCDecrypt;
    CCCryptorStatus st = CCCryptorCreate(
        op, kCCAlgorithmAES, 0 /* no padding */,
        ctx->key, AES_128_BLOCK_SIZE, ctx->iv, &ctx->ref);
    assert(st == kCCSuccess);
    return ctx;
}

void aes_cbc_encrypt(aes_ctx_t *ctx, const uint8_t *in, uint8_t *out, int len) {
    assert(ctx && ctx->direction == AES_ENCRYPT);
    if (len <= 0) return;
    size_t moved = 0;
    CCCryptorStatus st = CCCryptorUpdate(ctx->ref, in, (size_t)len, out, (size_t)len + 16, &moved);
    assert(st == kCCSuccess);
}

void aes_cbc_decrypt(aes_ctx_t *ctx, const uint8_t *in, uint8_t *out, int len) {
    assert(ctx && ctx->direction == AES_DECRYPT);
    if (len <= 0) return;
    size_t moved = 0;
    CCCryptorStatus st = CCCryptorUpdate(ctx->ref, in, (size_t)len, out, (size_t)len + 16, &moved);
    assert(st == kCCSuccess);
}

void aes_cbc_reset(aes_ctx_t *ctx) {
    if (!ctx || !ctx->ref) return;
    CCCryptorStatus st = CCCryptorReset(ctx->ref, ctx->iv);
    if (st != kCCSuccess) {
        CCCryptorRelease(ctx->ref);
        CCOperation op = (ctx->direction == AES_ENCRYPT) ? kCCEncrypt : kCCDecrypt;
        st = CCCryptorCreate(op, kCCAlgorithmAES, 0, ctx->key, AES_128_BLOCK_SIZE, ctx->iv, &ctx->ref);
        assert(st == kCCSuccess);
    }
}

void aes_cbc_destroy(aes_ctx_t *ctx) {
    aes_ctr_destroy(ctx);
}

/* ---------- X25519 (via Swift CryptoKit) ---------- */

struct x25519_key_s {
    uint8_t priv[X25519_KEY_SIZE];
    uint8_t pub[X25519_KEY_SIZE];
    bool has_priv;
};

x25519_key_t *x25519_key_generate(void) {
    x25519_key_t *key = (x25519_key_t *)calloc(1, sizeof(x25519_key_t));
    assert(key != NULL);
    int32_t rc = swift_x25519_generate(key->priv, key->pub);
    assert(rc == 0);
    key->has_priv = true;
    return key;
}

x25519_key_t *x25519_key_from_raw(const unsigned char data[X25519_KEY_SIZE]) {
    x25519_key_t *key = (x25519_key_t *)calloc(1, sizeof(x25519_key_t));
    assert(key != NULL);
    memcpy(key->pub, data, X25519_KEY_SIZE);
    key->has_priv = false;
    return key;
}

void x25519_key_get_raw(unsigned char data[X25519_KEY_SIZE], const x25519_key_t *key) {
    assert(key != NULL);
    memcpy(data, key->pub, X25519_KEY_SIZE);
}

void x25519_key_destroy(x25519_key_t *key) {
    if (key) {
        OPENSSL_cleanse(key, sizeof(*key));
        free(key);
    }
}

void x25519_derive_secret(unsigned char secret[X25519_KEY_SIZE],
                          const x25519_key_t *ours, const x25519_key_t *theirs) {
    assert(ours && ours->has_priv && theirs);
    int32_t rc = swift_x25519_derive(ours->priv, theirs->pub, secret);
    assert(rc == 0);
}

/* ---------- AES-128-GCM (16-byte IV, via Swift CryptoKit) ---------- */

int gcm_encrypt(const unsigned char *plaintext, int plaintext_len, unsigned char *ciphertext,
                unsigned char *key, unsigned char *iv, unsigned char *tag) {
    return (int)swift_aes128_gcm_encrypt(key, iv, plaintext, (int32_t)plaintext_len, ciphertext, tag);
}

int gcm_decrypt(unsigned char *ciphertext, int ciphertext_len, unsigned char *plaintext,
                unsigned char *key, unsigned char *iv, unsigned char *tag) {
    return (int)swift_aes128_gcm_decrypt(key, iv, ciphertext, (int32_t)ciphertext_len, tag, plaintext);
}

/* ---------- Ed25519 (via Swift CryptoKit) ---------- */

struct ed25519_key_s {
    uint8_t priv[ED25519_KEY_SIZE];
    uint8_t pub[ED25519_KEY_SIZE];
    bool has_priv;
};

ed25519_key_t *ed25519_key_generate(const char *device_id, const char *keyfile, int *result) {
    if (result) *result = 0;
    ed25519_key_t *key = (ed25519_key_t *)calloc(1, sizeof(ed25519_key_t));
    assert(key != NULL);

    bool use_keyfile = (keyfile && keyfile[0] != '\0');
    bool loaded = false;
    if (use_keyfile) {
        FILE *f = fopen(keyfile, "rb");
        if (f) {
            if (fread(key->priv, 1, ED25519_KEY_SIZE, f) == ED25519_KEY_SIZE) {
                loaded = true;
            }
            fclose(f);
        }
        if (!loaded) {
            assert(RAND_bytes(key->priv, ED25519_KEY_SIZE) == 1);
            FILE *fw = fopen(keyfile, "wb");
            if (fw) {
                fwrite(key->priv, 1, ED25519_KEY_SIZE, fw);
                fclose(fw);
                if (result) *result = 1;
            }
        }
    } else {
        uint8_t hash[CC_SHA512_DIGEST_LENGTH];
        CC_SHA512_CTX ctx;
        CC_SHA512_Init(&ctx);
        CC_SHA512_Update(&ctx, SALT_PK, (CC_LONG)strlen(SALT_PK));
        if (device_id) {
            CC_SHA512_Update(&ctx, device_id, (CC_LONG)strlen(device_id));
        }
        CC_SHA512_Final(hash, &ctx);
        memcpy(key->priv, hash, ED25519_KEY_SIZE);
    }

    int32_t rc = swift_ed25519_from_seed(key->priv, key->pub);
    assert(rc == 0);
    key->has_priv = true;
    return key;
}

ed25519_key_t *ed25519_key_from_raw(const unsigned char data[ED25519_KEY_SIZE]) {
    ed25519_key_t *key = (ed25519_key_t *)calloc(1, sizeof(ed25519_key_t));
    assert(key != NULL);
    memcpy(key->pub, data, ED25519_KEY_SIZE);
    key->has_priv = false;
    return key;
}

void ed25519_key_get_raw(unsigned char data[ED25519_KEY_SIZE], const ed25519_key_t *key) {
    assert(key != NULL);
    memcpy(data, key->pub, ED25519_KEY_SIZE);
}

ed25519_key_t *ed25519_key_copy(const ed25519_key_t *key) {
    assert(key != NULL);
    ed25519_key_t *copy = (ed25519_key_t *)calloc(1, sizeof(ed25519_key_t));
    assert(copy != NULL);
    memcpy(copy, key, sizeof(ed25519_key_t));
    return copy;
}

void ed25519_key_destroy(ed25519_key_t *key) {
    if (key) {
        OPENSSL_cleanse(key, sizeof(*key));
        free(key);
    }
}

void ed25519_sign(unsigned char *signature, size_t signature_len,
                  const unsigned char *data, size_t data_len,
                  const ed25519_key_t *key) {
    assert(key && key->has_priv && signature && signature_len >= 64);
    int32_t rc = swift_ed25519_sign(key->priv, data, data_len, signature);
    assert(rc == 0);
}

int ed25519_verify(const unsigned char *signature, size_t signature_len,
                   const unsigned char *data, size_t data_len,
                   const ed25519_key_t *key) {
    if (!key || !signature || signature_len != 64) return 0;
    return (int)swift_ed25519_verify(key->pub, data, data_len, signature);
}

/* ---------- SHA-512 ---------- */

struct sha_ctx_s {
    CC_SHA512_CTX ctx;
};

sha_ctx_t *sha_init(void) {
    sha_ctx_t *s = (sha_ctx_t *)calloc(1, sizeof(sha_ctx_t));
    assert(s != NULL);
    CC_SHA512_Init(&s->ctx);
    return s;
}

void sha_update(sha_ctx_t *ctx, const uint8_t *in, int len) {
    if (ctx && in && len > 0) {
        CC_SHA512_Update(&ctx->ctx, in, (CC_LONG)len);
    }
}

void sha_final(sha_ctx_t *ctx, uint8_t *out, unsigned int *len) {
    assert(ctx && out);
    CC_SHA512_Final(out, &ctx->ctx);
    if (len) *len = CC_SHA512_DIGEST_LENGTH;
}

void sha_reset(sha_ctx_t *ctx) {
    if (ctx) CC_SHA512_Init(&ctx->ctx);
}

void sha_destroy(sha_ctx_t *ctx) {
    if (ctx) {
        OPENSSL_cleanse(ctx, sizeof(*ctx));
        free(ctx);
    }
}

/* ---------- MD5 ---------- */

struct md5_ctx_s {
    CC_MD5_CTX ctx;
};

md5_ctx_t *md5_init(void) {
    md5_ctx_t *m = (md5_ctx_t *)calloc(1, sizeof(md5_ctx_t));
    assert(m != NULL);
    CC_MD5_Init(&m->ctx);
    return m;
}

void md5_update(md5_ctx_t *ctx, const uint8_t *in, int len) {
    if (ctx && in && len > 0) {
        CC_MD5_Update(&ctx->ctx, in, (CC_LONG)len);
    }
}

void md5_final(md5_ctx_t *ctx, uint8_t *out, unsigned int *len) {
    assert(ctx && out);
    CC_MD5_Final(out, &ctx->ctx);
    if (len) *len = CC_MD5_DIGEST_LENGTH;
}

void md5_reset(md5_ctx_t *ctx) {
    if (ctx) CC_MD5_Init(&ctx->ctx);
}

void md5_destroy(md5_ctx_t *ctx) {
    if (ctx) {
        OPENSSL_cleanse(ctx, sizeof(*ctx));
        free(ctx);
    }
}

char *get_md5(char *string) {
    unsigned char hash[CC_MD5_DIGEST_LENGTH] = {0};
    md5_ctx_t *ctx = md5_init();
    md5_update(ctx, (const unsigned char *)string, (int)strlen(string));
    md5_final(ctx, hash, NULL);
    md5_destroy(ctx);
    return utils_hex_to_string(hash, CC_MD5_DIGEST_LENGTH);
}

/* ---------- Random + Base64 ---------- */

int get_random_bytes(unsigned char *buf, int num) {
    return RAND_bytes(buf, num);
}

static const char kB64Table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void pk_to_base64(const unsigned char *pk, int pk_len, char *pk_base64, int len) {
    memset(pk_base64, 0, (size_t)len);
    int out_len = 4 * ((pk_len + 2) / 3);
    assert(len > out_len);
    int j = 0;
    for (int i = 0; i < pk_len; i += 3) {
        uint32_t a = pk[i];
        uint32_t b = (i + 1 < pk_len) ? pk[i + 1] : 0;
        uint32_t c = (i + 2 < pk_len) ? pk[i + 2] : 0;
        uint32_t triple = (a << 16) | (b << 8) | c;
        pk_base64[j++] = kB64Table[(triple >> 18) & 0x3F];
        pk_base64[j++] = kB64Table[(triple >> 12) & 0x3F];
        pk_base64[j++] = (i + 1 < pk_len) ? kB64Table[(triple >> 6) & 0x3F] : '=';
        pk_base64[j++] = (i + 2 < pk_len) ? kB64Table[triple & 0x3F] : '=';
    }
    pk_base64[j] = '\0';
}

static int b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int airplay_b64_decode(const char *b64_in, unsigned char *out, size_t out_cap) {
    if (!b64_in || !out) return -1;
    size_t len = strcspn(b64_in, "\r\n \t");
    if (len == 0) return -1;
    size_t pad = (4 - (len % 4)) % 4;
    if (pad == 3) return -1;

    char padded[256];
    if (len + pad >= sizeof(padded)) return -1;
    memcpy(padded, b64_in, len);
    memset(padded + len, '=', pad);
    size_t total = len + pad;

    size_t out_pos = 0;
    for (size_t i = 0; i < total; i += 4) {
        int v0 = b64_val((unsigned char)padded[i]);
        int v1 = b64_val((unsigned char)padded[i + 1]);
        int v2 = (padded[i + 2] == '=') ? 0 : b64_val((unsigned char)padded[i + 2]);
        int v3 = (padded[i + 3] == '=') ? 0 : b64_val((unsigned char)padded[i + 3]);
        if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) return -1;
        uint32_t triple = ((uint32_t)v0 << 18) | ((uint32_t)v1 << 12) | ((uint32_t)v2 << 6) | (uint32_t)v3;
        if (out_pos >= out_cap) return -1;
        out[out_pos++] = (uint8_t)((triple >> 16) & 0xFF);
        if (padded[i + 2] != '=') {
            if (out_pos >= out_cap) return -1;
            out[out_pos++] = (uint8_t)((triple >> 8) & 0xFF);
        }
        if (padded[i + 3] != '=') {
            if (out_pos >= out_cap) return -1;
            out[out_pos++] = (uint8_t)(triple & 0xFF);
        }
    }
    return (int)out_pos;
}
