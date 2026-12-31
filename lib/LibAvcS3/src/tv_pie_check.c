#include "tv_pie.h"
#include <stdio.h>
#include "esp_heap_caps.h"
int tv_copy_ok, tv_dc_ok;

// Run before worker creation. Compare every byte, including row padding.
static int try_copy(uint8_t *s, uint8_t *d, uint8_t *ref) {
    for (int w=8; w<=16; w+=8)
    for (int x=0; x<16; x++)
    for (int h=4; h<=16; h*=2) {
        memset(d, 0x5a, 512);
        memset(ref, 0x5a, 512);
        for (int j=0; j<h; j++) memcpy(ref+j*32, s+x+j*48, w);
        if (!tv_copy(s+x,d,48,32,h,w) || memcmp(d,ref,512)) return 0;
    }
    return 1;
}
static int try_dc(uint8_t *s, uint8_t *d, uint8_t *ref) {
    for (int k=-128; k<128; k++) {
        memset(d, 0x5a, 512);
        memset(ref, 0x5a, 512);
        for (int j=0; j<8; ++j) for (int i=0; i<8; ++i) {
            int v = k + s[48*j+i];
            ref[32*j+i] = v < 0 ? 0 : v > 255 ? 255 : v;
        }
        if (!tv_add8(s,d,48,32,k) || memcmp(d,ref,512)) return 0;
    }
    return 1;
}
void tv_pie_init(void) {
    static int tested;
    if (tested) return;
    uint8_t *s = heap_caps_aligned_alloc(16, 2048, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s) return;
    for (int i=0; i<1024; ++i) s[i]=(uint8_t)(i*149);
    tv_copy_ok = tv_dc_ok = 1;
    tv_copy_ok = try_copy(s, s+1024, s+1536);
    tv_dc_ok = try_dc(s, s+1024, s+1536);
    heap_caps_free(s);
    printf("[TVPIE] copy=%d dc=%d\n",tv_copy_ok,tv_dc_ok);
    tested=1;
}
