/* screens.c - see screens.h */
#include "screens.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

#define MARGIN 16
#define CARD_W (UI_W - 2 * MARGIN)
#define FOOTER_Y 247

static void header(const char *title, const char *subtitle)
{
    ui_clear(C_BG);
    ui_text(FONT_TITLE, 20, 10, C_TEXT, title);
    if (subtitle) ui_text_wrap(FONT_BODY, 20, 44, UI_W - 40, C_TEXT2, subtitle);
}

static void card(int y, int h)
{
    ui_round_rect(MARGIN, y, CARD_W, h, 11, C_CARD);
}

static void separator(int y)
{
    ui_rect(MARGIN + 14, y, CARD_W - 14, 1, C_SEP);
}

/* Up to three hints, centered at the bottom. */
static void footer(const char *k1, const char *l1, const char *k2, const char *l2,
                   const char *k3, const char *l3)
{
    const char *k[3] = {k1, k2, k3}, *l[3] = {l1, l2, l3};
    int i, total = 0, n = 0, x;
    for (i = 0; i < 3; i++) {
        if (!k[i]) continue;
        total += ui_hint_width(k[i], l[i]);
        n++;
    }
    total += (n - 1) * 18;
    x = (UI_W - total) / 2;
    for (i = 0; i < 3; i++) {
        if (!k[i]) continue;
        x += ui_hint(x, FOOTER_Y, k[i], l[i]) + 18;
    }
}

/* A row with a label on the left and a grey value on the right. */
static void value_row(int y, const char *label, const char *value)
{
    ui_text(FONT_BODY, MARGIN + 14, y + 7, C_TEXT, label);
    ui_text_aligned(FONT_BODY, MARGIN, y + 7, CARD_W - 14, ALIGN_RIGHT, C_TEXT2, value);
}

void scr_start(uint32_t *fb, const char *msg, int spin)
{
    ui_set_target(fb);
    header("PSP Stream", NULL);
    ui_spinner(UI_W / 2, 122, 30, spin, C_TEXT2);
    ui_text_aligned(FONT_BODY, 0, 148, UI_W, ALIGN_CENTER, C_TEXT2, msg);
}

void scr_code(uint32_t *fb, const int digits[6], int pos, const char *error)
{
    const int bw = 46, bh = 56, gap = 10, mid = 14;
    int i, x = (UI_W - (6 * bw + 4 * gap + mid + gap)) / 2, y = 96;
    ui_set_target(fb);
    header("Cod de asociere",
           "Introdu codul de 6 cifre afișat sus în aplicația PSP Stream de pe telefon. "
           "Îl introduci o singură dată.");
    for (i = 0; i < 6; i++) {
        char d[2] = {(char)('0' + digits[i]), 0};
        ui_round_rect(x, y, bw, bh, 12, C_CARD);
        if (i == pos) {
            ui_round_frame(x, y, bw, bh, 12, 2, C_BLUE);
            ui_text_aligned(FONT_SMALL, x, y - 16, bw, ALIGN_CENTER, C_BLUE, "↑");
            ui_text_aligned(FONT_SMALL, x, y + bh + 3, bw, ALIGN_CENTER, C_BLUE, "↓");
        }
        ui_text_aligned(FONT_DIGIT, x, y + (bh - FONT_DIGIT->line_h) / 2, bw, ALIGN_CENTER,
                        i == pos ? C_BLUE : C_TEXT, d);
        x += bw + (i == 2 ? gap + mid : gap);
    }
    if (error) ui_text_aligned(FONT_BODY, 0, 180, UI_W, ALIGN_CENTER, C_RED, error);
    footer("↑↓", "Schimbă cifra", "←→", "Mută", "(x)", "Gata");
}

void scr_wifi_list(uint32_t *fb, const char *const names[], const int ids[], int n, int sel, int current_id)
{
    const int rh = 30, visible = 5, y0 = 74;
    int first = sel - 2, i, rows;
    char right[32];
    ui_set_target(fb);
    header("Wi-Fi", "Alege conexiunea salvată pentru hotspotul telefonului.");
    if (first > n - visible) first = n - visible;
    if (first < 0) first = 0;
    rows = n - first < visible ? n - first : visible;
    card(y0, rows * rh);
    for (i = 0; i < rows; i++) {
        int k = first + i, y = y0 + i * rh;
        if (i) separator(y);
        if (k == sel) ui_round_rect(MARGIN + 4, y + 3, CARD_W - 8, rh - 6, 8, C_BLUE_SOFT);
        ui_text(FONT_BODY, MARGIN + 14, y + 7, k == sel ? C_BLUE : C_TEXT, names[k]);
        if (ids[k] == current_id) {
            ui_check(MARGIN + CARD_W - 32, y + 6, 18, C_BLUE);
        } else {
            snprintf(right, sizeof(right), "Conexiunea %d", ids[k]);
            ui_text_aligned(FONT_SMALL, MARGIN, y + 9, CARD_W - 14, ALIGN_RIGHT, C_TEXT2, right);
        }
    }
    footer("↑↓", "Alege", "(x)", "Conectează", NULL, NULL);
}

void scr_wifi_connecting(uint32_t *fb, const char *name, const char *state, int spin)
{
    char line[96];
    ui_set_target(fb);
    header("Wi-Fi", NULL);
    card(56, 64);
    ui_spinner(MARGIN + 28, 88, 24, spin, C_TEXT2);
    snprintf(line, sizeof(line), "Mă conectez la „%s”", name);
    ui_text(FONT_HEAD, MARGIN + 54, 70, C_TEXT, line);
    ui_text(FONT_SMALL, MARGIN + 54, 92, C_TEXT2, state);
    footer("HOME", "Ieșire", NULL, NULL, NULL, NULL);
}

static void alert_icon(int cx, int cy, uint32_t color)
{
    ui_circle(cx, cy, 12, color);
    ui_capsule((float)cx, cy - 6.0f, (float)cx, cy + 1.5f, 1.6f, C_WHITE, 255);
    ui_circle(cx, cy + 6, 2, C_WHITE);
}

void scr_wifi_failed(uint32_t *fb, const char *name, int code)
{
    char line[96];
    ui_set_target(fb);
    header("Wi-Fi", NULL);
    card(56, 118);
    alert_icon(MARGIN + 28, 84, C_RED);
    ui_text(FONT_HEAD, MARGIN + 54, 68, C_TEXT, "Nu m-am putut conecta");
    snprintf(line, sizeof(line), "la „%s” (eroare %d)", name, code);
    ui_text(FONT_SMALL, MARGIN + 54, 89, C_TEXT2, line);
    separator(112);
    ui_text(FONT_BODY, MARGIN + 14, 122, C_TEXT, "•  Hotspotul telefonului e pornit (2,4 GHz, fără parolă)");
    ui_text(FONT_BODY, MARGIN + 14, 146, C_TEXT, "•  Comutatorul WLAN al PSP-ului e ridicat");
    footer("(x)", "Încearcă din nou", "(o)", "Altă conexiune", NULL, NULL);
}

void scr_no_configs(uint32_t *fb)
{
    ui_set_target(fb);
    header("Wi-Fi", NULL);
    card(56, 96);
    alert_icon(MARGIN + 28, 84, C_ORANGE);
    ui_text(FONT_HEAD, MARGIN + 54, 68, C_TEXT, "Nicio conexiune salvată");
    ui_text_wrap(FONT_BODY, MARGIN + 54, 92, CARD_W - 70, C_TEXT2,
                 "Mergi în Settings → Network Settings → Infrastructure Mode și creează una "
                 "pentru hotspotul telefonului (Security: None).");
    footer("HOME", "Ieșire", NULL, NULL, NULL, NULL);
}

void scr_net_failed(uint32_t *fb, int failed_step, const char *const steps[], const int codes[])
{
    char hex[16];
    int i, y = 56;
    ui_set_target(fb);
    header("Eroare de rețea", NULL);
    card(y, (failed_step + 1) * 26 + 8);
    for (i = 0; i <= failed_step; i++) {
        int ry = y + 4 + i * 26;
        if (i) separator(ry);
        snprintf(hex, sizeof(hex), "0x%08X", (unsigned)codes[i]);
        ui_text(FONT_SMALL, MARGIN + 14, ry + 7, i == failed_step ? C_RED : C_TEXT, steps[i]);
        ui_text_aligned(FONT_SMALL, MARGIN, ry + 7, CARD_W - 14, ALIGN_RIGHT,
                        i == failed_step ? C_RED : C_TEXT2, hex);
    }
    ui_text(FONT_BODY, 20, y + (failed_step + 1) * 26 + 18, C_TEXT2, "Fă o poză la ecran și trimite-o.");
    footer("HOME", "Ieșire", NULL, NULL, NULL, NULL);
}

void scr_wait(uint32_t *fb, const WaitInfo *w)
{
    char masked[16], line[128];
    int pill_w;
    ui_set_target(fb);
    header("PSP Stream", NULL);

    /* status chip, top right */
    pill_w = ui_text_width(FONT_SMALL, "Wi-Fi conectat") + 30;
    ui_round_rect(UI_W - 20 - pill_w, 17, pill_w, 22, 11, UI_RGB(227, 247, 232));
    ui_circle(UI_W - 20 - pill_w + 13, 28, 4, C_GREEN);
    ui_text(FONT_SMALL, UI_W - 20 - pill_w + 22, 21, UI_RGB(30, 130, 60), "Wi-Fi conectat");

    card(52, 3 * 28);
    value_row(52, "Telefon", w->phone_ip);
    separator(80);
    value_row(80, "PSP", w->psp_ip);
    separator(108);
    snprintf(masked, sizeof(masked), "•••• %c%c", w->code[4], w->code[5]);
    value_row(108, "Cod de asociere", masked);

    card(146, 58);
    ui_spinner(MARGIN + 28, 175, 24, w->spin, C_TEXT2);
    ui_text(FONT_HEAD, MARGIN + 54, 157, C_TEXT, "Aștept telefonul…");
    ui_text(FONT_SMALL, MARGIN + 54, 179, C_TEXT2, "Pe telefon: PSP Stream → Pornește transmisia");

    if (w->last_reason) {
        if (w->bad && w->bad[0]) snprintf(line, sizeof(line), "Ultima oprire: %s [%s]", w->last_reason, w->bad);
        else snprintf(line, sizeof(line), "Ultima oprire: %s", w->last_reason);
        ui_text(FONT_SMALL, 22, 210, C_RED, line);
    }
    if (w->diag) ui_text(FONT_SMALL, 22, 226, C_TEXT2, w->diag);
    footer("SELECT", "Schimbă codul", "L+R+SELECT", "Viteză", "HOME", "Ieșire");
}

void scr_controller(uint32_t *fb, int only)
{
    const uint32_t dim = UI_RGB(110, 110, 115), dimmer = UI_RGB(72, 72, 76);
    int cx = UI_W / 2, y = 70;
    ui_set_target(fb);
    ui_clear(UI_RGB(0, 0, 0));
    /* a simple gamepad outline */
    ui_round_rect(cx - 40, y, 80, 34, 17, dimmer);
    ui_round_rect(cx - 37, y + 3, 74, 28, 14, UI_RGB(0, 0, 0));
    ui_capsule(cx - 24.0f, y + 17.0f, cx - 14.0f, y + 17.0f, 2.0f, dimmer, 255);
    ui_capsule(cx - 19.0f, y + 12.0f, cx - 19.0f, y + 22.0f, 2.0f, dimmer, 255);
    ui_circle(cx + 15, y + 13, 3, dimmer);
    ui_circle(cx + 23, y + 20, 3, dimmer);
    ui_text_aligned(FONT_HEAD, 0, y + 50, UI_W, ALIGN_CENTER, dim, "Mod controller");
    ui_text_aligned(FONT_BODY, 0, y + 74, UI_W, ALIGN_CENTER, dimmer, "Jocul rămâne pe ecranul telefonului sau al tabletei.");
    ui_text_aligned(FONT_SMALL, 0, y + 112, UI_W, ALIGN_CENTER, dimmer,
                    only ? "Imaginea e oprită din aplicația PSP Stream („Doar controller”)."
                         : "Ține SELECT + START o secundă ca să revii la imagine.");
    ui_text_aligned(FONT_SMALL, 0, y + 130, UI_W, ALIGN_CENTER, dimmer,
                    "Poți stinge lumina ținând apăsat butonul de ecran al PSP-ului.");
}

void scr_stats(uint32_t *fb, const char *text)
{
    int w = ui_text_width(FONT_SMALL, text) + 20;
    ui_set_target(fb);
    ui_round_rect_a(8, 8, w, 22, 11, UI_RGB(0, 0, 0), 150);
    ui_text(FONT_SMALL, 18, 12, C_WHITE, text);
}
