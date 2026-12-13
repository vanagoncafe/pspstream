/* scale.c - see scale.h. Fixed-point, two colour channels per multiply. */
#include "scale.h"

static inline uint32_t lerp(uint32_t p, uint32_t q, uint32_t w)
{
    uint32_t iw = 256 - w;
    uint32_t rb = (((p & 0xFF00FFu) * iw + (q & 0xFF00FFu) * w) >> 8) & 0xFF00FFu;
    uint32_t g = (((p & 0x00FF00u) * iw + (q & 0x00FF00u) * w) >> 8) & 0x00FF00u;
    return 0xFF000000u | rb | g;
}

/* Maps destination index i to a source position in 1/256 pixels (pixel centres aligned). */
static void axis(int dn, int sn, int *idx, uint8_t *frac)
{
    int i;
    for (i = 0; i < dn; i++) {
        int f = (int)(((long long)(2 * i + 1) * sn * 256) / (2 * dn)) - 128;
        if (f < 0) f = 0;
        if (f > (sn - 1) * 256) f = (sn - 1) * 256;
        idx[i] = f >> 8;
        frac[i] = (uint8_t)(f & 255);
        if (idx[i] >= sn - 1) {          /* last pixel: use the pair (n-2, n-1) */
            idx[i] = sn - 2;
            frac[i] = 255;
        }
    }
}

void scale_bilinear(const uint32_t *src, int sw, int sh, int sstride,
                    uint32_t *dst, int dw, int dh, int dstride)
{
    static int xi[512], yi[512];
    static uint8_t xf[512], yf[512];
    int x, y;
    if (sw < 2 || sh < 2 || dw > 512 || dh > 512) return;
    axis(dw, sw, xi, xf);
    axis(dh, sh, yi, yf);
    for (y = 0; y < dh; y++) {
        const uint32_t *r0 = src + yi[y] * sstride;
        const uint32_t *r1 = r0 + sstride;
        uint32_t wy = yf[y];
        uint32_t *o = dst + y * dstride;
        for (x = 0; x < dw; x++) {
            int sx = xi[x];
            uint32_t wx = xf[x];
            uint32_t top = lerp(r0[sx], r0[sx + 1], wx);
            uint32_t bot = lerp(r1[sx], r1[sx + 1], wx);
            o[x] = lerp(top, bot, wy);
        }
    }
}

void scale_nearest(const uint32_t *src, int sw, int sh, int sstride,
                   uint32_t *dst, int dw, int dh, int dstride)
{
    static int xi[512];
    int x, y, last_sy = -1;
    if (sw < 1 || sh < 1 || dw > 512) return;
    for (x = 0; x < dw; x++) xi[x] = (int)(((long long)(2 * x + 1) * sw) / (2 * dw));
    for (y = 0; y < dh; y++) {
        int sy = (int)(((long long)(2 * y + 1) * sh) / (2 * dh));
        uint32_t *o = dst + y * dstride;
        if (sy == last_sy) {                 /* repeated row: copy the one above */
            const uint32_t *prev = o - dstride;
            for (x = 0; x < dw; x++) o[x] = prev[x];
        } else {
            const uint32_t *r = src + sy * sstride;
            for (x = 0; x < dw; x++) o[x] = r[xi[x]];
        }
        last_sy = sy;
    }
}
