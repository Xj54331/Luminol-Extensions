/* Offline interoperability shim. Never included in the actual plugin. */
#include "crypto.h"
#if defined(_WIN32)
#define EXPOSE __declspec(dllexport)
#else
#define EXPOSE __attribute__((visibility("default")))
#endif
EXPOSE int init(const uint8_t *s, const uint8_t *e, unsigned n) { return ls_rng_init(s, e, n); }
EXPOSE int fresh(uint8_t *p, unsigned n) { return ls_random(p, n); }
EXPOSE int pair(uint8_t *p) { return ls_keypair(p); }
EXPOSE int agree(const uint8_t *p, const uint8_t *ctx) { return ls_agree(p, ctx); }
EXPOSE int seal(uint8_t *o, const uint8_t *s, unsigned n) { return ls_seal(o, s, n); }
EXPOSE int unseal(uint8_t *o, const uint8_t *s, unsigned n) { return ls_open(o, s, n); }
EXPOSE int sample(const uint8_t *k, uint8_t *o, const uint8_t *s, unsigned n) { return ls_sample_seal(k, o, s, n); }
EXPOSE void clear_keys(void) { ls_crypto_clear(); }
EXPOSE void finish(void) { ls_crypto_shutdown(); }
#if defined(LS_ARM_CRYPTO_TEST)
__attribute__((section(".text.s5_plugin_entry")))
int s5_plugin_entry(void) { return 0; }
#endif
