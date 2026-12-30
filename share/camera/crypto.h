#ifndef S5_LUMISHARE_CRYPTO_H
#define S5_LUMISHARE_CRYPTO_H
/* SPDX-License-Identifier: GPL-3.0-only
 * Lyra sender integration. BearSSL implements all primitives (third_party).
 * Single foreground session. Do not call from interrupts or concurrently.
 * The caller supplies at least 32 bytes from a verified system random source
 * and fresh per-load personalization. Never repeat a seed + personalization. */
#include <stdint.h>
#include <string.h>
#include "bearssl.h"

static br_hmac_drbg_context lsc_rng;
static unsigned lsc_rng_ready;
static struct {
    uint8_t scalar[32];
    unsigned has_scalar, established;
    br_aes_ct_ctr_keys aes;
    br_gcm_context gcm;
    br_hkdf_context hkdf;
} lsc_state;

static inline void lsc_zero(void *p, size_t n) {
    volatile uint8_t *d = (volatile uint8_t *)p;
    while (n--) *d++ = 0;
}
static inline void ls_crypto_clear(void) {
    lsc_zero(&lsc_state, sizeof(lsc_state));
}
static inline void ls_crypto_shutdown(void) {
    ls_crypto_clear();
    lsc_zero(&lsc_rng, sizeof(lsc_rng));
    lsc_rng_ready = 0;
}

static inline int ls_rng_init(const uint8_t seed[32], const uint8_t *extra, unsigned n) {
    unsigned nz = 0;
    if (!seed || (n && !extra) || n > 65535u) return 0;
    for (unsigned i = 0; i < 32; ++i) nz |= seed[i];
    if (!nz) return 0;
    /* Mixing in another seed does not rewind the previous DRBG stream. */
    if (lsc_rng_ready) {
        br_hmac_drbg_update(&lsc_rng, seed, 32);
    } else {
        br_hmac_drbg_init(&lsc_rng, &br_sha256_vtable, seed, 32);
    }
    if (n) br_hmac_drbg_update(&lsc_rng, extra, n);
    lsc_rng_ready = 1;
    return 1;
}
static inline int ls_random(uint8_t *out, unsigned n) {
    if (!lsc_rng_ready || !out || !n || n > 65535u) return 0;
    br_hmac_drbg_generate(&lsc_rng, out, n);
    return 1;
}

static inline int ls_keypair(uint8_t pub[65]) {
    br_ec_private_key sk;
    ls_crypto_clear();
    if (!lsc_rng_ready || !pub) return 0;
    if (br_ec_keygen(&lsc_rng.vtable, &br_ec_p256_m31, &sk,
                     lsc_state.scalar, BR_EC_secp256r1) != 32 ||
        br_ec_compute_pub(&br_ec_p256_m31, NULL, pub, &sk) != 65) {
        ls_crypto_clear();
        return 0;
    }
    lsc_state.has_scalar = 1;
    return 1;
}

static inline int ls_agree(const uint8_t peer[65], const uint8_t context[64]) {
    /* Public HKDF salt specified by the standard Lyra session in anDrop.
     * context = sender nonce (32 bytes) || receiver nonce (32 bytes). */
    static const uint8_t salt[32] = {
        0x5e,0xd5,0xa3,0xf8,0x36,0xf6,0xb5,0x4f,0x7b,0x1e,0xfa,0xd0,0x27,0x14,0xd5,0x17,
        0x7b,0x8a,0x1f,0x0f,0x19,0xe3,0x69,0xcc,0x0b,0xe8,0xd9,0x8b,0xa6,0x29,0x73,0x17
    };
    uint8_t point[65], key[32];
    int ok = 0;
    if (!peer || !context || !lsc_state.has_scalar || peer[0] != 4) goto done;
    memcpy(point, peer, 65);
    if (br_ec_p256_m31.mul(point, 65, lsc_state.scalar, 32, BR_EC_secp256r1) != 1) goto done;
    br_hkdf_init(&lsc_state.hkdf, &br_sha256_vtable, salt, sizeof(salt));
    br_hkdf_inject(&lsc_state.hkdf, point + 1, 32);
    br_hkdf_flip(&lsc_state.hkdf);
    if (br_hkdf_produce(&lsc_state.hkdf, context, 64, key, sizeof(key)) != sizeof(key)) goto done;
    br_aes_ct_ctr_init(&lsc_state.aes, key, sizeof(key));
    br_gcm_init(&lsc_state.gcm, &lsc_state.aes.vtable, br_ghash_ctmul32);
    ok = 1;
done:
    lsc_zero(point, sizeof(point));
    lsc_zero(key, sizeof(key));
    lsc_zero(&lsc_state.hkdf, sizeof(lsc_state.hkdf));
    lsc_zero(lsc_state.scalar, sizeof(lsc_state.scalar));
    lsc_state.has_scalar = 0;
    lsc_state.established = (unsigned)ok;
    if (!ok) ls_crypto_clear();
    return ok;
}

/* Distinct buffers. The caller reserves n+28 bytes for seal and n-28 for open.
 * n is the input length in both cases. The wire order is IV || body || tag. */
static inline int ls_seal(uint8_t *out, const uint8_t *plain, unsigned n) {
    if (!lsc_state.established || !out || (!plain && n) || n > 65535u - 28u) return 0;
    if (!ls_random(out, 12)) return 0;
    if (n) memcpy(out + 12, plain, n);
    br_gcm_reset(&lsc_state.gcm, out, 12);
    br_gcm_flip(&lsc_state.gcm);
    br_gcm_run(&lsc_state.gcm, 1, out + 12, n);
    br_gcm_get_tag(&lsc_state.gcm, out + 12 + n);
    return 1;
}
static inline int ls_open(uint8_t *out, const uint8_t *sealed, unsigned n) {
    if (!lsc_state.established || !out || !sealed || n < 28u || n > 65535u) return 0;
    unsigned len = n - 28;
    if (len) memcpy(out, sealed + 12, len);
    br_gcm_reset(&lsc_state.gcm, sealed, 12);
    br_gcm_flip(&lsc_state.gcm);
    br_gcm_run(&lsc_state.gcm, 0, out, len);
    if (!br_gcm_check_tag(&lsc_state.gcm, sealed + 12 + len)) {
        lsc_zero(out, len);
        ls_crypto_clear();
        return 0;
    }
    return 1;
}

/* The separate stream key is used only after acceptance for one JPEG.
 * The caller supplies a 16-byte data key from the authenticated offer. */
static inline int ls_sample_seal(const uint8_t key[16], uint8_t *out,
                                 const uint8_t *plain, unsigned n) {
    if (!lsc_state.established || !key || !out || !plain || !n || n > 12400u) return 0;
    if (!ls_random(out, 12)) return 0;
    static br_aes_ct_ctr_keys stream_aes;
    static br_gcm_context stream_gcm;
    br_aes_ct_ctr_init(&stream_aes, key, 16);
    br_gcm_init(&stream_gcm, &stream_aes.vtable, br_ghash_ctmul32);
    memcpy(out + 12, plain, n);
    br_gcm_reset(&stream_gcm, out, 12);
    br_gcm_flip(&stream_gcm);
    br_gcm_run(&stream_gcm, 1, out + 12, n);
    br_gcm_get_tag(&stream_gcm, out + 12 + n);
    lsc_zero(&stream_gcm, sizeof(stream_gcm));
    lsc_zero(&stream_aes, sizeof(stream_aes));
    return 1;
}
#endif
