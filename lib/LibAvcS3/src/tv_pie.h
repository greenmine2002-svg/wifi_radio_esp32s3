#pragma once
#include <stdint.h>
#include <string.h>
extern int tv_copy_ok, tv_dc_ok;
void tv_pie_init(void);
void tv_copy_rows(const uint8_t*, uint8_t*, int, int, int, int);
void tv_dc8(const uint8_t*, uint8_t*, int, int, uint32_t, uint32_t);

static inline int tv_copy(const uint8_t *src, uint8_t *dst, int ss, int ds, int h, int w) {
    if (!tv_copy_ok || (w != 16 && w != 8) || h < 2 || ss < w || ds < w ||
        (((uintptr_t)dst | (uintptr_t)ds) & (w-1))) return 0;
    if (((uintptr_t)src | (uintptr_t)ss) & (w-1)) {
        if (ss < 32 || h < 4) return 0;
        // Two 16-byte reads around each misaligned row must stay inside
        // the allocation even on tightly bounded, unpadded reference blocks.
        memcpy(dst, src, w);
        memcpy(dst + (h-1)*ds, src + (h-1)*ss, w);
        src += ss;
        dst += ds;
        h -= 2;
    }
    tv_copy_rows(src, dst, ss, ds, h, w);
    return 1;
}

static inline int tv_add8(uint8_t *p, uint8_t *d, int ss, int ds, int k) {
    if (!k && p == d && ss == ds) return 1;
    if (!tv_dc_ok || k < -128 || k > 127 ||
        (((uintptr_t)p | (uintptr_t)d | (uintptr_t)ss | (uintptr_t)ds) & 7)) return 0;
    tv_dc8(p, d, ss, ds, (uint32_t)(uint8_t)k * 0x01010101u, 0x80808080u);
    return 1;
}
