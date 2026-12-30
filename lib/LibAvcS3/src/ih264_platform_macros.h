#ifndef _IH264_PLATFORM_MACROS_H_
#define _IH264_PLATFORM_MACROS_H_

#include <stdint.h>

#define CLIP_U8(x)  CLIP3(0, UINT8_MAX, (x))
#define CLIP_S8(x)  CLIP3(INT8_MIN, INT8_MAX, (x))
#define CLIP_U10(x) CLIP3(0, 1023, (x))
#define CLIP_S10(x) CLIP3(-512, 511, (x))
#define CLIP_U11(x) CLIP3(0, 2047, (x))
#define CLIP_S11(x) CLIP3(-1024, 1023, (x))
#define CLIP_U12(x) CLIP3(0, 4095, (x))
#define CLIP_S12(x) CLIP3(-2048, 2047, (x))
#define CLIP_U16(x) CLIP3(0, UINT16_MAX, (x))
#define CLIP_S16(x) CLIP3(INT16_MIN, INT16_MAX, (x))
#define CLIP_U32(x) CLIP3(0, UINT32_MAX, (x))
#define CLIP_S32(x) CLIP3(INT32_MIN, INT32_MAX, (x))

#define SHL(x,y) (((y) < 32) ? ((x) << (y)) : 0)
#define SHR(x,y) (((y) < 32) ? ((x) >> (y)) : 0)
#define SHR_NEG(val,shift)  ((shift > 0) ? (val >> shift) : (val << (-shift)))
#define SHL_NEG(val,shift)  ((shift < 0) ? (val >> (-shift)) : (val << shift))

#define ITT_BIG_ENDIAN(x) __builtin_bswap32(x)
#define NOP(nop_cnt) { UWORD32 nop_i; for (nop_i = 0; nop_i < (nop_cnt); nop_i++) __asm__ volatile("nop"); }
#define PLD(a)

static __inline UWORD32 CLZ(UWORD32 u4_word) {
    return u4_word ? (UWORD32)__builtin_clz(u4_word) : 31U;
}

static __inline UWORD32 CTZ(UWORD32 u4_word) {
    return u4_word ? (UWORD32)__builtin_ctz(u4_word) : 31U;
}

#define DATA_SYNC() __sync_synchronize()
#define INLINE inline
#define PREFETCH(ptr, type)

#define MEM_ALIGN8  __attribute__((aligned(8)))
#define MEM_ALIGN16 __attribute__((aligned(16)))
#define MEM_ALIGN32 __attribute__((aligned(32)))

#endif /* _IH264_PLATFORM_MACROS_H_ */
