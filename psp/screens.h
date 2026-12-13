/* screens.h - the PSP app's screens, drawn with ui.c (iOS-like look). */
#ifndef PSPSTREAM_SCREENS_H
#define PSPSTREAM_SCREENS_H

#include <stdint.h>

typedef struct {
    const char *psp_ip;
    const char *phone_ip;
    const char *code;          /* 6 digits */
    const char *last_reason;   /* NULL when there is none */
    const char *bad;           /* hex of an unexpected answer, may be "" */
    const char *diag;          /* small diagnostic line */
    int spin;                  /* spinner frame */
} WaitInfo;

void scr_start(uint32_t *fb, const char *msg, int spin);
void scr_code(uint32_t *fb, const int digits[6], int pos, const char *error);
void scr_wifi_list(uint32_t *fb, const char *const names[], const int ids[], int n, int sel, int current_id);
void scr_wifi_connecting(uint32_t *fb, const char *name, const char *state, int spin);
void scr_wifi_failed(uint32_t *fb, const char *name, int code);
void scr_no_configs(uint32_t *fb);
void scr_net_failed(uint32_t *fb, int failed_step, const char *const steps[], const int codes[]);
void scr_wait(uint32_t *fb, const WaitInfo *w);
/* Black, dim screen shown while the PSP is only a controller. */
void scr_controller(uint32_t *fb, int only);
/* Small dark pill drawn over a video frame. */
void scr_stats(uint32_t *fb, const char *text);

#endif
