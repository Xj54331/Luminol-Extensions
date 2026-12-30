/* Freestanding plugin only. BearSSL uses the standard C memory operations.
 * Compile with -ffreestanding -fno-builtin. Hosted tests use system libc. */
#if defined(__arm__) && !__STDC_HOSTED__
#include <stdint.h>
#include <string.h>
void *memcpy(void *dest, const void *src, size_t n) {
    unsigned char *d = dest;
    const unsigned char *s = src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dest;
}
void *memmove(void *dest, const void *src, size_t n) {
    unsigned char *d = dest;
    const unsigned char *s = src;
    if ((uintptr_t)d < (uintptr_t)s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else if (d != s) {
        while (n) { --n; d[n] = s[n]; }
    }
    return dest;
}
void *memset(void *dest, int c, size_t n) {
    unsigned char *d = dest;
    for (size_t i = 0; i < n; i++) d[i] = (unsigned char)c;
    return dest;
}
#endif
