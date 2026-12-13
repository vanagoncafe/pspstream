/*
 * jpeg.c - small baseline JPEG decoder used by PSP Stream.
 * Written for speed on the PSP's 333 MHz CPU: fixed-point math only,
 * 9-bit Huffman lookup tables and an IDCT that skips zero coefficients.
 */
#include "jpeg.h"
#include <string.h>

#define MAX_COMP 3

typedef struct {
    uint16_t fast[512];      /* (length << 8) | symbol for codes up to 9 bits */
    int32_t maxcode[18];
    int32_t valptr[17];
    int32_t mincode[17];
    uint8_t vals[256];
    int present;
} Huff;

typedef struct {
    int id, h, v, tq;
    int td, ta;              /* DC / AC Huffman table numbers */
    int dcpred;
    int sx, sy;              /* 1 if this component is subsampled 2x */
    uint8_t buf[256];        /* samples of the current MCU, stride 8*h */
} Comp;

typedef struct {
    const uint8_t *p, *end;
    uint32_t bits;
    int cnt;
    int marker;
    uint16_t qt[4][64];
    int qt_present[4];
    Huff dc[4], ac[4];
    Comp comp[MAX_COMP];
    int ncomp;
    int width, height;
    int hmax, vmax;
    int restart;
    int ns;
    int order[MAX_COMP];
} Dec;

static Dec g_dec;

/* zig-zag position -> natural (row-major) position; padded for safety */
static const uint8_t zz[80] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63
};

/* M[x][u] = 4096 * 0.5 * C(u) * cos((2x+1) u pi / 16) */
static const int32_t M[8][8] = {
    {  1448,   2009,   1892,   1703,   1448,   1138,    784,    400},
    {  1448,   1703,    784,   -400,  -1448,  -2009,  -1892,  -1138},
    {  1448,   1138,   -784,  -2009,  -1448,    400,   1892,   1703},
    {  1448,    400,  -1892,  -1138,   1448,   1703,   -784,  -2009},
    {  1448,   -400,  -1892,   1138,   1448,  -1703,   -784,   2009},
    {  1448,  -1138,   -784,   2009,  -1448,   -400,   1892,  -1703},
    {  1448,  -1703,    784,    400,  -1448,   2009,  -1892,   1138},
    {  1448,  -2009,   1892,  -1703,   1448,  -1138,    784,   -400}
};

static int tables_ready = 0;
static int32_t t_cr_r[256], t_cb_b[256], t_cb_g[256], t_cr_g[256];

static void init_tables(void)
{
    int i;
    if (tables_ready) return;
    for (i = 0; i < 256; i++) {
        int c = i - 128;
        t_cr_r[i] = (91881 * c + 32768) >> 16;    /* 1.402    */
        t_cb_b[i] = (116130 * c + 32768) >> 16;   /* 1.772    */
        t_cb_g[i] = -22554 * c;                   /* 0.344136 */
        t_cr_g[i] = -46802 * c + 32768;           /* 0.714136 */
    }
    tables_ready = 1;
}

static inline uint32_t clamp8(int v)
{
    return v < 0 ? 0u : (v > 255 ? 255u : (uint32_t)v);
}

/* ---------------------------------------------------------------- bits */

static void fill(Dec *d)
{
    while (d->cnt <= 24) {
        uint32_t b = 0;
        if (!d->marker && d->p < d->end) {
            b = *d->p;
            if (b == 0xFF) {
                uint32_t nx = (d->p + 1 < d->end) ? d->p[1] : 0xD9;
                if (nx == 0x00) {
                    d->p += 2;                  /* stuffed 0xFF */
                } else {
                    d->marker = (int)nx;        /* stop at the marker */
                    b = 0;
                }
            } else {
                d->p++;
            }
        }
        d->bits |= b << (24 - d->cnt);
        d->cnt += 8;
    }
}

/* keeps corrupted data from overflowing the fixed-point IDCT */
static inline int32_t clampc(int32_t v)
{
    return v < -4095 ? -4095 : (v > 4095 ? 4095 : v);
}

static inline int get_bits(Dec *d, int n)
{
    uint32_t v;
    if (d->cnt < n) fill(d);
    v = d->bits >> (32 - n);
    d->bits <<= n;
    d->cnt -= n;
    return (int)v;
}

static inline int extend(int v, int s)
{
    return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v;
}

static int build_huff(Huff *h, const uint8_t *counts, const uint8_t *vals, int nvals)
{
    int code = 0, k = 0, l, i;
    memset(h, 0, sizeof(*h));
    memcpy(h->vals, vals, (size_t)nvals);
    for (l = 1; l <= 16; l++) {
        int n = counts[l - 1];
        h->valptr[l] = k;
        h->mincode[l] = code;
        if (n) {
            for (i = 0; i < n; i++) {
                if (k >= nvals) return -1;
                if (l <= 9) {
                    int shift = 9 - l, j;
                    int base = code << shift;
                    if (base + (1 << shift) > 512) return -1;
                    for (j = 0; j < (1 << shift); j++)
                        h->fast[base + j] = (uint16_t)((l << 8) | vals[k]);
                }
                code++;
                k++;
            }
            h->maxcode[l] = code - 1;
        } else {
            h->maxcode[l] = -1;
        }
        if (code > (1 << l)) return -1;
        code <<= 1;
    }
    h->maxcode[17] = 0x7fffffff;
    h->present = 1;
    return 0;
}

static inline int huff_decode(Dec *d, const Huff *h)
{
    int l;
    uint32_t e;
    if (d->cnt < 16) fill(d);
    e = h->fast[d->bits >> (32 - 9)];
    if (e) {
        l = (int)(e >> 8);
        d->bits <<= l;
        d->cnt -= l;
        return (int)(e & 0xFF);
    }
    for (l = 10; l <= 16; l++) {
        int code = (int)(d->bits >> (32 - l));
        if (code <= h->maxcode[l]) {
            d->bits <<= l;
            d->cnt -= l;
            return h->vals[h->valptr[l] + code - h->mincode[l]];
        }
    }
    return -1;
}

/* ---------------------------------------------------------------- IDCT */

static void idct8x8(const int32_t *coef, uint8_t *out, int stride)
{
    int32_t tmp[64];
    int maxv[8];
    int u, v, x, y, maxu = -1;

    for (u = 0; u < 8; u++) {
        int mv = -1;
        for (v = 7; v >= 0; v--) {
            if (coef[v * 8 + u]) { mv = v; break; }
        }
        maxv[u] = mv;
        if (mv >= 0) maxu = u;
    }

    if (maxu < 0) {
        for (y = 0; y < 8; y++) memset(out + y * stride, 128, 8);
        return;
    }

    /* columns */
    for (u = 0; u <= maxu; u++) {
        int mv = maxv[u];
        if (mv < 0) {
            for (y = 0; y < 8; y++) tmp[y * 8 + u] = 0;
        } else if (mv == 0) {
            int32_t t = (coef[u] * 1448 + 256) >> 9;
            for (y = 0; y < 8; y++) tmp[y * 8 + u] = t;
        } else {
            for (y = 0; y < 8; y++) {
                int32_t s = 0;
                const int32_t *m = M[y];
                for (v = 0; v <= mv; v++) s += m[v] * coef[v * 8 + u];
                tmp[y * 8 + u] = (s + 256) >> 9;
            }
        }
    }

    /* rows */
    for (y = 0; y < 8; y++) {
        const int32_t *t = tmp + y * 8;
        uint8_t *o = out + y * stride;
        if (maxu == 0) {
            int32_t s = ((t[0] * 1448 + (1 << 14)) >> 15) + 128;
            memset(o, (int)clamp8(s), 8);
            continue;
        }
        for (x = 0; x < 8; x++) {
            const int32_t *m = M[x];
            int32_t s = 0;
            for (u = 0; u <= maxu; u++) s += m[u] * t[u];
            o[x] = (uint8_t)clamp8(((s + (1 << 14)) >> 15) + 128);
        }
    }
}

/* ---------------------------------------------------------------- scan */

static int decode_block(Dec *d, Comp *c, int32_t *coef)
{
    const Huff *dc = &d->dc[c->td];
    const Huff *ac = &d->ac[c->ta];
    const uint16_t *q = d->qt[c->tq];
    int t, k;

    memset(coef, 0, 64 * sizeof(int32_t));
    t = huff_decode(d, dc);
    if (t < 0 || t > 15) return -1;
    if (t) c->dcpred = clampc(c->dcpred + extend(get_bits(d, t), t));
    coef[0] = clampc(c->dcpred * q[0]);

    for (k = 1; k < 64;) {
        int rs = huff_decode(d, ac), r, s;
        if (rs < 0) return -1;
        r = rs >> 4;
        s = rs & 15;
        if (s == 0) {
            if (r != 15) break;          /* end of block */
            k += 16;
            continue;
        }
        k += r;
        if (k > 63) return -1;
        coef[zz[k]] = clampc(clampc(extend(get_bits(d, s), s)) * q[k]);
        k++;
    }
    return 0;
}

static int handle_restart(Dec *d)
{
    int i;
    d->bits = 0;
    d->cnt = 0;
    while (d->p + 1 < d->end &&
           !(d->p[0] == 0xFF && d->p[1] >= 0xD0 && d->p[1] <= 0xD7))
        d->p++;
    if (d->p + 1 >= d->end) return -1;
    d->p += 2;
    d->marker = 0;
    for (i = 0; i < d->ncomp; i++) d->comp[i].dcpred = 0;
    return 0;
}

static void emit_color(Dec *d, uint32_t *out, int stride, int x0, int y0, int w, int h)
{
    const Comp *cy = &d->comp[0], *cb = &d->comp[1], *cr = &d->comp[2];
    const int sty = 8 * cy->h, stb = 8 * cb->h, str = 8 * cr->h;
    int x, y;
    for (y = 0; y < h; y++) {
        const uint8_t *ry = cy->buf + (y >> cy->sy) * sty;
        const uint8_t *rb = cb->buf + (y >> cb->sy) * stb;
        const uint8_t *rr = cr->buf + (y >> cr->sy) * str;
        uint32_t *o = out + (y0 + y) * stride + x0;
        for (x = 0; x < w; x++) {
            int Y = ry[x >> cy->sx];
            int Cb = rb[x >> cb->sx];
            int Cr = rr[x >> cr->sx];
            int r = Y + t_cr_r[Cr];
            int g = Y + ((t_cb_g[Cb] + t_cr_g[Cr]) >> 16);
            int b = Y + t_cb_b[Cb];
            o[x] = 0xFF000000u | (clamp8(b) << 16) | (clamp8(g) << 8) | clamp8(r);
        }
    }
}

static void emit_gray(Dec *d, uint32_t *out, int stride, int x0, int y0, int w, int h)
{
    const Comp *c = &d->comp[0];
    int x, y;
    for (y = 0; y < h; y++) {
        const uint8_t *r = c->buf + y * 8 * c->h;
        uint32_t *o = out + (y0 + y) * stride + x0;
        for (x = 0; x < w; x++) o[x] = 0xFF000000u | (uint32_t)r[x] * 0x010101u;
    }
}

static int decode_scan(Dec *d, uint32_t *out, int stride, int max_w, int max_h)
{
    int32_t coef[64];
    const int mcuw = 8 * d->hmax, mcuh = 8 * d->vmax;
    const int mcux = (d->width + mcuw - 1) / mcuw;
    const int mcuy = (d->height + mcuh - 1) / mcuh;
    const int ow = d->width < max_w ? d->width : max_w;
    const int oh = d->height < max_h ? d->height : max_h;
    int restart_left = d->restart;
    int mx, my, i;

    for (my = 0; my < mcuy; my++) {
        int y0 = my * mcuh;
        if (y0 >= oh) break;             /* rest of the image is not shown */
        for (mx = 0; mx < mcux; mx++) {
            int x0 = mx * mcuw;
            if (d->restart) {
                if (restart_left == 0) {
                    if (handle_restart(d) < 0) return JPEG_ERR_DATA;
                    restart_left = d->restart;
                }
                restart_left--;
            }
            for (i = 0; i < d->ns; i++) {
                Comp *c = &d->comp[d->order[i]];
                int bx, by;
                for (by = 0; by < c->v; by++) {
                    for (bx = 0; bx < c->h; bx++) {
                        if (decode_block(d, c, coef) < 0) return JPEG_ERR_DATA;
                        idct8x8(coef, c->buf + by * 8 * (8 * c->h) + bx * 8, 8 * c->h);
                    }
                }
            }
            if (x0 < ow) {
                int w = ow - x0 < mcuw ? ow - x0 : mcuw;
                int h = oh - y0 < mcuh ? oh - y0 : mcuh;
                if (d->ncomp == 3) emit_color(d, out, stride, x0, y0, w, h);
                else emit_gray(d, out, stride, x0, y0, w, h);
            }
        }
    }
    return JPEG_OK;
}

/* ---------------------------------------------------------------- headers */

static int parse_dqt(Dec *d, const uint8_t *s, int len)
{
    while (len > 0) {
        int pq = s[0] >> 4, tq = s[0] & 15, k;
        if (tq > 3) return JPEG_ERR_BAD_TABLE;
        s++; len--;
        if (pq == 0) {
            if (len < 64) return JPEG_ERR_TRUNCATED;
            for (k = 0; k < 64; k++) d->qt[tq][k] = s[k];
            s += 64; len -= 64;
        } else {
            if (len < 128) return JPEG_ERR_TRUNCATED;
            for (k = 0; k < 64; k++) d->qt[tq][k] = (uint16_t)((s[2 * k] << 8) | s[2 * k + 1]);
            s += 128; len -= 128;
        }
        d->qt_present[tq] = 1;
    }
    return JPEG_OK;
}

static int parse_dht(Dec *d, const uint8_t *s, int len)
{
    while (len > 0) {
        int tc, th, total = 0, i;
        if (len < 17) return JPEG_ERR_TRUNCATED;
        tc = s[0] >> 4;
        th = s[0] & 15;
        if (tc > 1 || th > 3) return JPEG_ERR_BAD_TABLE;
        for (i = 0; i < 16; i++) total += s[1 + i];
        if (total > 256 || len < 17 + total) return JPEG_ERR_BAD_TABLE;
        if (build_huff(tc ? &d->ac[th] : &d->dc[th], s + 1, s + 17, total) < 0)
            return JPEG_ERR_BAD_TABLE;
        s += 17 + total;
        len -= 17 + total;
    }
    return JPEG_OK;
}

static int parse_sof(Dec *d, const uint8_t *s, int len)
{
    int i;
    if (len < 6) return JPEG_ERR_TRUNCATED;
    if (s[0] != 8) return JPEG_ERR_UNSUPPORTED;
    d->height = (s[1] << 8) | s[2];
    d->width = (s[3] << 8) | s[4];
    d->ncomp = s[5];
    if (d->width <= 0 || d->height <= 0) return JPEG_ERR_UNSUPPORTED;
    if (d->ncomp != 1 && d->ncomp != 3) return JPEG_ERR_UNSUPPORTED;
    if (len < 6 + 3 * d->ncomp) return JPEG_ERR_TRUNCATED;
    d->hmax = d->vmax = 1;
    for (i = 0; i < d->ncomp; i++) {
        Comp *c = &d->comp[i];
        c->id = s[6 + 3 * i];
        c->h = s[7 + 3 * i] >> 4;
        c->v = s[7 + 3 * i] & 15;
        c->tq = s[8 + 3 * i];
        if (c->h < 1 || c->h > 2 || c->v < 1 || c->v > 2 || c->tq > 3)
            return JPEG_ERR_UNSUPPORTED;
        if (c->h > d->hmax) d->hmax = c->h;
        if (c->v > d->vmax) d->vmax = c->v;
    }
    for (i = 0; i < d->ncomp; i++) {
        Comp *c = &d->comp[i];
        c->sx = (c->h < d->hmax) ? 1 : 0;
        c->sy = (c->v < d->vmax) ? 1 : 0;
    }
    return JPEG_OK;
}

static int parse_sos(Dec *d, const uint8_t *s, int len)
{
    int i, j;
    if (len < 1) return JPEG_ERR_TRUNCATED;
    d->ns = s[0];
    if (len < 1 + 2 * d->ns) return JPEG_ERR_TRUNCATED;
    if (d->ns != d->ncomp) return JPEG_ERR_UNSUPPORTED;   /* one interleaved scan only */
    for (i = 0; i < d->ns; i++) {
        int cs = s[1 + 2 * i], t = s[2 + 2 * i];
        int idx = -1;
        for (j = 0; j < d->ncomp; j++) if (d->comp[j].id == cs) idx = j;
        if (idx < 0) return JPEG_ERR_DATA;
        d->comp[idx].td = t >> 4;
        d->comp[idx].ta = t & 15;
        if (d->comp[idx].td > 3 || d->comp[idx].ta > 3) return JPEG_ERR_BAD_TABLE;
        if (!d->dc[d->comp[idx].td].present || !d->ac[d->comp[idx].ta].present)
            return JPEG_ERR_BAD_TABLE;
        if (!d->qt_present[d->comp[idx].tq]) return JPEG_ERR_BAD_TABLE;
        d->comp[idx].dcpred = 0;
        d->order[i] = idx;
    }
    if (d->ncomp == 1) {
        /* a single-component scan always uses 8x8 MCUs */
        d->comp[0].h = d->comp[0].v = 1;
        d->comp[0].sx = d->comp[0].sy = 0;
        d->hmax = d->vmax = 1;
    }
    return JPEG_OK;
}

static int is_sof(int m)
{
    return m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
}

/* Walks the markers. If out is NULL, stops after the frame header. */
static int run(const uint8_t *data, int size, uint32_t *out, int stride,
               int max_w, int max_h, int *w, int *h)
{
    Dec *d = &g_dec;
    const uint8_t *p = data, *end = data + size;
    int sof_seen = 0, r;

    memset(d, 0, sizeof(*d));
    init_tables();
    if (size < 4 || p[0] != 0xFF || p[1] != 0xD8) return JPEG_ERR_NOT_JPEG;
    p += 2;

    for (;;) {
        int m, len;
        while (p < end && *p != 0xFF) p++;
        while (p < end && *p == 0xFF) p++;
        if (p >= end) return JPEG_ERR_TRUNCATED;
        m = *p++;
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (m == 0xD9) return JPEG_ERR_TRUNCATED;
        if (p + 2 > end) return JPEG_ERR_TRUNCATED;
        len = (p[0] << 8) | p[1];
        if (len < 2 || p + len > end) return JPEG_ERR_TRUNCATED;

        if (m == 0xDB) {
            if ((r = parse_dqt(d, p + 2, len - 2)) != JPEG_OK) return r;
        } else if (m == 0xC4) {
            if ((r = parse_dht(d, p + 2, len - 2)) != JPEG_OK) return r;
        } else if (m == 0xC0 || m == 0xC1) {
            if ((r = parse_sof(d, p + 2, len - 2)) != JPEG_OK) return r;
            sof_seen = 1;
            if (w) *w = d->width;
            if (h) *h = d->height;
            if (!out) return JPEG_OK;
        } else if (m == 0xC2 || m == 0xC6 || m == 0xCA || m == 0xCE) {
            return JPEG_ERR_PROGRESSIVE;
        } else if (is_sof(m)) {
            return JPEG_ERR_UNSUPPORTED;
        } else if (m == 0xDD) {
            if (len < 4) return JPEG_ERR_TRUNCATED;
            d->restart = (p[2] << 8) | p[3];
        } else if (m == 0xDA) {
            if (!sof_seen) return JPEG_ERR_DATA;
            if ((r = parse_sos(d, p + 2, len - 2)) != JPEG_OK) return r;
            d->p = p + len;
            d->end = end;
            d->bits = 0;
            d->cnt = 0;
            d->marker = 0;
            return decode_scan(d, out, stride, max_w, max_h);
        }
        p += len;
    }
}

int jpeg_info(const uint8_t *data, int size, int *width, int *height)
{
    return run(data, size, 0, 0, 0, 0, width, height);
}

int jpeg_decode(const uint8_t *data, int size, uint32_t *out, int stride,
                int max_w, int max_h)
{
    return run(data, size, out, stride, max_w, max_h, 0, 0);
}

const char *jpeg_error_string(int code)
{
    switch (code) {
    case JPEG_OK: return "ok";
    case JPEG_ERR_NOT_JPEG: return "nu este JPEG";
    case JPEG_ERR_TRUNCATED: return "imagine incompleta";
    case JPEG_ERR_PROGRESSIVE: return "JPEG progresiv (nesuportat)";
    case JPEG_ERR_UNSUPPORTED: return "format JPEG nesuportat";
    case JPEG_ERR_BAD_TABLE: return "tabel JPEG invalid";
    case JPEG_ERR_DATA: return "date JPEG corupte";
    default: return "eroare necunoscuta";
    }
}
