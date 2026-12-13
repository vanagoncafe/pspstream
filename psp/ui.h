/*
 * ui.h - small drawing library for the PSP app's screens: antialiased
 * text (Inter font), rounded cards, circles, an iOS-style spinner.
 * Draws into a 32-bit framebuffer (PSP 8888 format, 512 pixels per row).
 * Pure C, so the screens can also be rendered on a PC for previews.
 */
#ifndef PSPSTREAM_UI_H
#define PSPSTREAM_UI_H

#include <stdint.h>

#define UI_W 480
#define UI_H 272
#define UI_STRIDE 512

/* PSP pixel: 0xAABBGGRR */
#define UI_RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

/* iOS-like palette (light) */
#define C_BG        UI_RGB(242, 242, 247)
#define C_CARD      UI_RGB(255, 255, 255)
#define C_TEXT      UI_RGB(0, 0, 0)
#define C_TEXT2     UI_RGB(142, 142, 147)
#define C_SEP       UI_RGB(218, 218, 222)
#define C_FILL      UI_RGB(229, 229, 234)
#define C_BLUE      UI_RGB(0, 122, 255)
#define C_BLUE_SOFT UI_RGB(229, 241, 255)
#define C_GREEN     UI_RGB(52, 199, 89)
#define C_RED       UI_RGB(255, 59, 48)
#define C_ORANGE    UI_RGB(255, 149, 0)
#define C_WHITE     UI_RGB(255, 255, 255)

typedef struct {
    uint16_t cp;            /* Unicode code point */
    int8_t xoff, yoff;      /* bitmap position relative to pen / line top */
    uint8_t w, h, adv;
    uint32_t off;           /* offset in ui_font_alpha */
} UiGlyph;

typedef struct {
    int line_h, ascent, count;
    const UiGlyph *glyphs;
} UiFont;

extern const unsigned char ui_font_alpha[];
extern const UiFont font_title_data, font_head_data, font_body_data, font_small_data, font_digit_data;
#define FONT_TITLE (&font_title_data)
#define FONT_HEAD  (&font_head_data)
#define FONT_BODY  (&font_body_data)
#define FONT_SMALL (&font_small_data)
#define FONT_DIGIT (&font_digit_data)

#define ALIGN_LEFT 0
#define ALIGN_CENTER 1
#define ALIGN_RIGHT 2

void ui_set_target(uint32_t *fb);
void ui_clear(uint32_t color);
void ui_rect(int x, int y, int w, int h, uint32_t color);
void ui_round_rect(int x, int y, int w, int h, int r, uint32_t color);
void ui_round_rect_a(int x, int y, int w, int h, int r, uint32_t color, int alpha);
void ui_round_frame(int x, int y, int w, int h, int r, int thickness, uint32_t color);
void ui_circle(int cx, int cy, int r, uint32_t color);
void ui_capsule(float x0, float y0, float x1, float y1, float r, uint32_t color, int alpha);
void ui_spinner(int cx, int cy, int size, int frame, uint32_t color);
void ui_check(int x, int y, int size, uint32_t color);
/* darkens/tints a rectangle, alpha 0..255 */
void ui_shade(int x, int y, int w, int h, uint32_t color, int alpha);

/* Text. y is the top of the line. Returns the width drawn. UTF-8. */
int ui_text(const UiFont *f, int x, int y, uint32_t color, const char *s);
int ui_text_width(const UiFont *f, const char *s);
int ui_text_aligned(const UiFont *f, int x, int y, int w, int align, uint32_t color, const char *s);
/* Word-wraps into width w; returns the height used. */
int ui_text_wrap(const UiFont *f, int x, int y, int w, uint32_t color, const char *s);

/* Small grey key cap followed by a label, e.g. [X] Gata. Returns width. */
int ui_hint(int x, int y, const char *key, const char *label);
int ui_hint_width(const char *key, const char *label);

#endif
