/* ui.c - see ui.h */
#include "ui.h"
#include <math.h>
#include <string.h>

static uint32_t *fb;

void ui_set_target(uint32_t *target)
{
    fb = target;
}

/* a: 0..256 */
static inline uint32_t blend(uint32_t d, uint32_t c, int a)
{
    uint32_t rb = ((((c & 0xFF00FFu) * (uint32_t)a) + ((d & 0xFF00FFu) * (uint32_t)(256 - a))) >> 8) & 0xFF00FFu;
    uint32_t g = ((((c & 0x00FF00u) * (uint32_t)a) + ((d & 0x00FF00u) * (uint32_t)(256 - a))) >> 8) & 0x00FF00u;
    return 0xFF000000u | rb | g;
}

static inline void plot(int x, int y, uint32_t c, int a)
{
    uint32_t *p;
    if ((unsigned)x >= UI_W || (unsigned)y >= UI_H || a <= 0) return;
    p = fb + y * UI_STRIDE + x;
    *p = a >= 256 ? c : blend(*p, c, a);
}

void ui_clear(uint32_t color)
{
    int x, y;
    for (y = 0; y < UI_H; y++) {
        uint32_t *row = fb + y * UI_STRIDE;
        for (x = 0; x < UI_W; x++) row[x] = color;
    }
}

void ui_rect(int x, int y, int w, int h, uint32_t color)
{
    int i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    for (j = 0; j < h; j++) {
        uint32_t *row = fb + (y + j) * UI_STRIDE + x;
        for (i = 0; i < w; i++) row[i] = color;
    }
}

void ui_shade(int x, int y, int w, int h, uint32_t color, int alpha)
{
    int i, j, a = alpha + (alpha >> 7);
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) plot(x + i, y + j, color, a);
}

/* Coverage (0..256) of pixel (px,py) by a rounded rectangle. */
static int rr_cover(float px, float py, float x, float y, float w, float h, float r)
{
    float cx, cy, dx, dy, d, c;
    if (px < x - 1 || py < y - 1 || px > x + w || py > y + h) return 0;
    cx = px < x + r ? x + r : (px > x + w - r ? x + w - r : px);
    cy = py < y + r ? y + r : (py > y + h - r ? y + h - r : py);
    dx = px - cx;
    dy = py - cy;
    if (dx == 0 && dy == 0) {
        /* straight edges */
        float ex = px - x + 0.5f, ey = py - y + 0.5f;
        float fx = x + w - px - 0.5f + 1, fy = y + h - py - 0.5f + 1;
        float m = ex;
        if (ey < m) m = ey;
        if (fx < m) m = fx;
        if (fy < m) m = fy;
        c = m;
    } else {
        d = sqrtf(dx * dx + dy * dy);
        c = r - d + 0.5f;
    }
    if (c <= 0) return 0;
    if (c >= 1) return 256;
    return (int)(c * 256);
}

void ui_round_rect(int x, int y, int w, int h, int r, uint32_t color)
{
    ui_round_rect_a(x, y, w, h, r, color, 255);
}

void ui_round_rect_a(int x, int y, int w, int h, int r, uint32_t color, int alpha)
{
    int i, j, A = alpha + (alpha >> 7);
    float pr = (float)r;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    pr = (float)r;
    for (j = 0; j < h; j++) {
        int py = y + j;
        int corner_row = j < r || j >= h - r;
        if ((unsigned)py >= UI_H) continue;
        if (!corner_row && A >= 256) {
            ui_rect(x, py, w, 1, color);
            continue;
        }
        for (i = 0; i < w; i++) {
            int px = x + i;
            int corner = corner_row && (i < r || i >= w - r);
            if (!corner) {
                plot(px, py, color, A);
            } else {
                plot(px, py, color, (rr_cover((float)px + 0.5f, (float)py + 0.5f,
                                              (float)x, (float)y, (float)w, (float)h, pr) * A) >> 8);
            }
        }
    }
}

void ui_round_frame(int x, int y, int w, int h, int r, int t, uint32_t color)
{
    int i, j;
    for (j = -1; j <= h; j++) {
        for (i = -1; i <= w; i++) {
            float px = (float)(x + i) + 0.5f, py = (float)(y + j) + 0.5f;
            int outer = rr_cover(px, py, (float)x, (float)y, (float)w, (float)h, (float)r);
            int inner = rr_cover(px, py, (float)(x + t), (float)(y + t), (float)(w - 2 * t),
                                 (float)(h - 2 * t), (float)(r > t ? r - t : 0));
            int a = outer - inner;
            if (a > 0) plot(x + i, y + j, color, a);
        }
    }
}

void ui_circle(int cx, int cy, int r, uint32_t color)
{
    int x, y;
    for (y = -r - 1; y <= r + 1; y++) {
        for (x = -r - 1; x <= r + 1; x++) {
            float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
            float c = (float)r - sqrtf(fx * fx + fy * fy) + 0.5f;
            if (c <= 0) continue;
            plot(cx + x, cy + y, color, c >= 1 ? 256 : (int)(c * 256));
        }
    }
}

void ui_capsule(float x0, float y0, float x1, float y1, float r, uint32_t color, int alpha)
{
    int minx = (int)floorf((x0 < x1 ? x0 : x1) - r - 1), maxx = (int)ceilf((x0 > x1 ? x0 : x1) + r + 1);
    int miny = (int)floorf((y0 < y1 ? y0 : y1) - r - 1), maxy = (int)ceilf((y0 > y1 ? y0 : y1) + r + 1);
    float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
    int x, y;
    for (y = miny; y <= maxy; y++) {
        for (x = minx; x <= maxx; x++) {
            float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
            float t = len2 > 0 ? (px * vx + py * vy) / len2 : 0;
            float dx, dy, c;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            dx = px - t * vx;
            dy = py - t * vy;
            c = r - sqrtf(dx * dx + dy * dy) + 0.5f;
            if (c <= 0) continue;
            plot(x, y, color, ((c >= 1 ? 256 : (int)(c * 256)) * (alpha + 1)) >> 8);
        }
    }
}

/* 12 spokes, like the iOS activity indicator */
void ui_spinner(int cx, int cy, int size, int frame, uint32_t color)
{
    static const float dir[12][2] = {
        {0.0f, -1.0f}, {0.5f, -0.866f}, {0.866f, -0.5f}, {1.0f, 0.0f},
        {0.866f, 0.5f}, {0.5f, 0.866f}, {0.0f, 1.0f}, {-0.5f, 0.866f},
        {-0.866f, 0.5f}, {-1.0f, 0.0f}, {-0.866f, -0.5f}, {-0.5f, -0.866f}
    };
    float r0 = size * 0.27f, r1 = size * 0.47f, th = size * 0.06f;
    int i;
    for (i = 0; i < 12; i++) {
        int age = ((frame - i) % 12 + 12) % 12;      /* 0 = newest */
        int a = 255 - age * 17;
        if (a < 50) a = 50;
        ui_capsule(cx + dir[i][0] * r0, cy + dir[i][1] * r0, cx + dir[i][0] * r1, cy + dir[i][1] * r1,
                   th, color, a);
    }
}

void ui_check(int x, int y, int size, uint32_t color)
{
    float s = (float)size, t = s * 0.09f;
    ui_capsule(x + s * 0.12f, y + s * 0.52f, x + s * 0.40f, y + s * 0.80f, t, color, 255);
    ui_capsule(x + s * 0.40f, y + s * 0.80f, x + s * 0.88f, y + s * 0.22f, t, color, 255);
}

/* ------------------------------------------------------------ text */

static int utf8_next(const char **ps)
{
    const unsigned char *s = (const unsigned char *)*ps;
    int c = s[0];
    if (c < 0x80) {
        *ps += 1;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && s[1]) {
        *ps += 2;
        return ((c & 0x1F) << 6) | (s[1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && s[1] && s[2]) {
        *ps += 3;
        return ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    }
    *ps += 1;
    return '?';
}

static const UiGlyph *glyph(const UiFont *f, int cp)
{
    int i;
    if (cp >= 32 && cp < 127) return &f->glyphs[cp - 32];
    for (i = 95; i < f->count; i++)
        if (f->glyphs[i].cp == cp) return &f->glyphs[i];
    return &f->glyphs['?' - 32];
}

int ui_text(const UiFont *f, int x, int y, uint32_t color, const char *s)
{
    int pen = x;
    while (*s) {
        const UiGlyph *g = glyph(f, utf8_next(&s));
        const unsigned char *a = ui_font_alpha + g->off;
        int i, j;
        for (j = 0; j < g->h; j++) {
            int py = y + g->yoff + j;
            if ((unsigned)py >= UI_H) continue;
            for (i = 0; i < g->w; i++) {
                int v = a[j * g->w + i];
                if (v) plot(pen + g->xoff + i, py, color, v + (v >> 7));
            }
        }
        pen += g->adv;
    }
    return pen - x;
}

int ui_text_width(const UiFont *f, const char *s)
{
    int w = 0;
    while (*s) w += glyph(f, utf8_next(&s))->adv;
    return w;
}

int ui_text_aligned(const UiFont *f, int x, int y, int w, int align, uint32_t color, const char *s)
{
    int tw = ui_text_width(f, s);
    if (align == ALIGN_CENTER) x += (w - tw) / 2;
    else if (align == ALIGN_RIGHT) x += w - tw;
    return ui_text(f, x, y, color, s);
}

int ui_text_wrap(const UiFont *f, int x, int y, int w, uint32_t color, const char *s)
{
    char line[256], word[128];
    int lines = 0;
    line[0] = 0;
    while (*s) {
        int n = 0;
        while (*s == ' ') s++;
        while (*s && *s != ' ' && n < (int)sizeof(word) - 1) word[n++] = *s++;
        word[n] = 0;
        if (!n) break;
        {
            char test[384];
            if (line[0]) {
                strcpy(test, line);
                strcat(test, " ");
                strcat(test, word);
            } else {
                strcpy(test, word);
            }
            if (line[0] && ui_text_width(f, test) > w) {
                ui_text(f, x, y + lines * f->line_h, color, line);
                lines++;
                strcpy(line, word);
            } else if (strlen(test) < sizeof(line)) {
                strcpy(line, test);
            }
        }
    }
    if (line[0]) {
        ui_text(f, x, y + lines * f->line_h, color, line);
        lines++;
    }
    return lines * f->line_h;
}

/* ------------------------------------------------------------ key hints */

static int key_width(const char *key)
{
    if (!strcmp(key, "(x)") || !strcmp(key, "(o)")) return 18;
    return ui_text_width(FONT_SMALL, key) + 12;
}

int ui_hint_width(const char *key, const char *label)
{
    return key_width(key) + 5 + ui_text_width(FONT_SMALL, label);
}

int ui_hint(int x, int y, const char *key, const char *label)
{
    int kw = key_width(key);
    ui_round_rect(x, y, kw, 18, 9, C_FILL);
    if (!strcmp(key, "(x)")) {
        ui_capsule(x + 5.5f, y + 5.5f, x + 12.5f, y + 12.5f, 1.1f, C_TEXT, 255);
        ui_capsule(x + 12.5f, y + 5.5f, x + 5.5f, y + 12.5f, 1.1f, C_TEXT, 255);
    } else if (!strcmp(key, "(o)")) {
        ui_circle(x + 9, y + 9, 5, C_TEXT);
        ui_circle(x + 9, y + 9, 3, C_FILL);
    } else {
        ui_text(FONT_SMALL, x + 6, y + 2, C_TEXT, key);
    }
    ui_text(FONT_SMALL, x + kw + 5, y + 2, C_TEXT2, label);
    return kw + 5 + ui_text_width(FONT_SMALL, label);
}
