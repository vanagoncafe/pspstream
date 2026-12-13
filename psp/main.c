/*
 * PSP Stream - shows the phone's screen on the PSP and sends the PSP's
 * buttons back to the phone. Runs as a homebrew app on custom firmware,
 * started by the small loader in loader.c.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <psppower.h>
#include <psputility.h>
#include <psputility_modules.h>
#include <psputility_netmodules.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <pspge.h>
#include <pspjpeg.h>

#include <stdio.h>
#include <string.h>

#include "jpeg.h"
#include "scale.h"
#include "screens.h"
#include "stream.h"
#include "ui.h"

PSP_MODULE_INFO("PSPStream", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(6144);

#define SCR_W 480
#define SCR_H 272
#define BUF_W 512
#define FB_BYTES (BUF_W * SCR_H * 4)

/* PSP apctl states */
#define APCTL_DISCONNECTED 0
#define APCTL_GOT_IP 4
/* sceNetApctlGetInfo codes */
#define APCTL_INFO_IP 8
#define APCTL_INFO_GATEWAY 10
#define APCTL_INFO_PRIMDNS 11

#define SENT_BUTTONS (PSP_CTRL_SELECT | PSP_CTRL_START | PSP_CTRL_UP | PSP_CTRL_RIGHT | \
                      PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | \
                      PSP_CTRL_TRIANGLE | PSP_CTRL_CIRCLE | PSP_CTRL_CROSS | PSP_CTRL_SQUARE)

static volatile int g_running = 1;
static volatile uint32_t g_phone_ip = 0;     /* network byte order */
static volatile int g_net_ok = 0;
static volatile int g_tcp_sock = -1;
static volatile uint32_t g_last_frame_us = 0;
static volatile int g_watchdog_hit = 0;   /* the watchdog closed the connection */
/* How long the phone may stay silent. Pictures need it fast; in controller
 * mode the buttons travel apart (UDP), so a slow keep-alive is no problem:
 * a lost packet on the PSP's old Wi-Fi can take several seconds to resend. */
#define WATCHDOG_PICTURES_US 5000000u
#define WATCHDOG_CONTROLLER_US 45000000u
static volatile uint32_t g_watchdog_us = WATCHDOG_PICTURES_US;
static volatile uint32_t g_watchdog_hit_s = 5;
static uint8_t *g_vram;                      /* cached VRAM address */
static char g_cfg_path[256] = "pspstream.cfg";

static uint8_t g_frame[STREAM_MAX_FRAME] __attribute__((aligned(64)));
static uint32_t g_small[BUF_W * SCR_H] __attribute__((aligned(64)));   /* software check / reduced */
static uint32_t g_hw_buf[BUF_W * SCR_H] __attribute__((aligned(64)));  /* hardware decoder output */

/* ------------------------------------------------------------ system */

static int exit_callback(int arg1, int arg2, void *common)
{
    g_running = 0;
    sceKernelExitGame();
    return 0;
}

static int callback_thread(SceSize args, void *argp)
{
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void)
{
    int thid = sceKernelCreateThread("callbacks", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

static uint32_t now_us(void)
{
    return sceKernelGetSystemTimeLow();
}

/* ------------------------------------------------------------ display */

#define NUM_FB 3

static int g_shown = 0;                  /* buffer most recently handed to the display */
static int g_drawing = 1;
static uint32_t g_swap_t = 0, g_swap_prev_t = 0;

static uint32_t *fb_cached(int i)
{
    return (uint32_t *)(g_vram + i * FB_BYTES);
}

/*
 * Returns a hidden buffer to draw into. With three buffers, the one we draw
 * into was replaced on screen one swap ago; it is free once a vertical blank
 * has passed since then, which is almost always the case.
 */
static uint32_t *frame_begin(void)
{
    g_drawing = (g_shown + 1) % NUM_FB;
    if (now_us() - g_swap_prev_t < 17000u) sceDisplayWaitVblankStart();
    return fb_cached(g_drawing);
}

/* Shows what was drawn since frame_begin(). */
static void frame_end(void)
{
    sceKernelDcacheWritebackInvalidateAll();
    sceDisplaySetFrameBuf(g_vram + g_drawing * FB_BYTES, BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
                          PSP_DISPLAY_SETBUF_NEXTFRAME);
    g_shown = g_drawing;
    g_swap_prev_t = g_swap_t;
    g_swap_t = now_us();
}

static void clear_fbs(void)
{
    sceKernelDcacheWritebackInvalidateAll();
    memset((void *)((uint32_t)g_vram | 0x40000000), 0, NUM_FB * FB_BYTES);
}

/* Waits until one of the buttons in mask is newly pressed. */
static uint32_t wait_buttons(uint32_t mask)
{
    SceCtrlData pad;
    uint32_t prev = 0xFFFFFFFF;
    while (g_running) {
        uint32_t pressed;
        sceCtrlPeekBufferPositive(&pad, 1);
        pressed = pad.Buttons & ~prev & mask;
        prev = pad.Buttons;
        if (pressed) return pressed;
        sceDisplayWaitVblankStart();
    }
    return 0;
}

static void idle_forever(void)
{
    while (g_running) sceKernelDelayThread(100000);
}

/* ------------------------------------------------------------ settings */

static int g_pref_id = -1;
static char g_code[8] = "";          /* 6-digit pairing code, "" = not set */

static void setup_cfg_path(int argc, char *argv[])
{
    if (argc > 0 && argv[0]) {
        char *slash;
        strncpy(g_cfg_path, argv[0], sizeof(g_cfg_path) - 20);
        g_cfg_path[sizeof(g_cfg_path) - 20] = 0;
        slash = strrchr(g_cfg_path, '/');
        if (slash) strcpy(slash + 1, "pspstream.cfg");
        else strcpy(g_cfg_path, "pspstream.cfg");
    }
}

static int valid_code(const char *c)
{
    int i;
    if (strlen(c) != 6) return 0;
    for (i = 0; i < 6; i++)
        if (c[i] < '0' || c[i] > '9') return 0;
    return 1;
}

static void load_prefs(void)
{
    FILE *f = fopen(g_cfg_path, "r");
    g_pref_id = -1;
    g_code[0] = 0;
    if (f) {
        char code[16] = "";
        if (fscanf(f, "%d %15s", &g_pref_id, code) < 1) g_pref_id = -1;
        if (valid_code(code)) strcpy(g_code, code);
        fclose(f);
    }
}

static void save_prefs(void)
{
    FILE *f = fopen(g_cfg_path, "w");
    if (f) {
        fprintf(f, "%d %s\n", g_pref_id, g_code[0] ? g_code : "-");
        fclose(f);
    }
}

/* ------------------------------------------------------------ pairing code */

/* Lets the user type the 6-digit code shown in the phone app. */
static void enter_code(const char *why)
{
    int digits[6] = {0, 0, 0, 0, 0, 0}, pos = 0, i;
    if (valid_code(g_code))
        for (i = 0; i < 6; i++) digits[i] = g_code[i] - '0';

    while (g_running) {
        uint32_t b;
        scr_code(frame_begin(), digits, pos, why);
        frame_end();
        b = wait_buttons(PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_CROSS);
        if (b & PSP_CTRL_UP) digits[pos] = (digits[pos] + 1) % 10;
        else if (b & PSP_CTRL_DOWN) digits[pos] = (digits[pos] + 9) % 10;
        else if (b & PSP_CTRL_LEFT) pos = (pos + 5) % 6;
        else if (b & PSP_CTRL_RIGHT) pos = (pos + 1) % 6;
        else if (b & PSP_CTRL_CROSS) {
            for (i = 0; i < 6; i++) g_code[i] = (char)('0' + digits[i]);
            g_code[6] = 0;
            save_prefs();
            return;
        }
        why = NULL;
    }
}

/* ------------------------------------------------------------ Wi-Fi */

typedef struct {
    int id;
    char name[64];
} NetCfg;

static NetCfg g_cfgs[10];
static int g_ncfg = 0;

static void list_configs(void)
{
    int i;
    g_ncfg = 0;
    for (i = 1; i <= 10 && g_ncfg < 10; i++) {
        netData data;
        if (sceUtilityCheckNetParam(i) != 0) continue;
        memset(&data, 0, sizeof(data));
        sceUtilityGetNetParam(i, PSP_NETPARAM_NAME, &data);
        g_cfgs[g_ncfg].id = i;
        strncpy(g_cfgs[g_ncfg].name, data.asString, sizeof(g_cfgs[g_ncfg].name) - 1);
        g_cfgs[g_ncfg].name[sizeof(g_cfgs[g_ncfg].name) - 1] = 0;
        g_ncfg++;
    }
}

static const char *config_name(int id)
{
    int i;
    for (i = 0; i < g_ncfg; i++)
        if (g_cfgs[i].id == id) return g_cfgs[i].name;
    return "Wi-Fi";
}

/* Returns a saved connection number, asking only when there is a choice. */
static int choose_config(int preferred, int ask)
{
    const char *names[10];
    int ids[10], sel = 0, i;

    list_configs();
    if (g_ncfg == 0) {
        scr_no_configs(frame_begin());
        frame_end();
        idle_forever();
        return -1;
    }
    for (i = 0; i < g_ncfg; i++) {
        names[i] = g_cfgs[i].name;
        ids[i] = g_cfgs[i].id;
        if (ids[i] == preferred) sel = i;
    }
    if (g_ncfg == 1) return ids[0];
    if (!ask && preferred > 0 && ids[sel] == preferred) return preferred;

    while (g_running) {
        uint32_t b;
        scr_wifi_list(frame_begin(), names, ids, g_ncfg, sel, preferred);
        frame_end();
        b = wait_buttons(PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_CROSS);
        if (b & PSP_CTRL_UP) sel = (sel + g_ncfg - 1) % g_ncfg;
        else if (b & PSP_CTRL_DOWN) sel = (sel + 1) % g_ncfg;
        else if (b & PSP_CTRL_CROSS) return ids[sel];
    }
    return -1;
}

static const char *state_name(int s)
{
    switch (s) {
    case 0: return "Pornesc…";
    case 1: return "Caut rețeaua…";
    case 2: return "Mă alătur rețelei…";
    case 3: return "Aștept adresa IP…";
    case 4: return "Conectat";
    case 5: return "Autentificare…";
    case 6: return "Schimb de chei…";
    default: return "…";
    }
}

/* Result of every start-up step, shown on screen if something fails. */
static int g_net_codes[7];
static const char *const g_net_steps[7] = {
    "Încarc modulul COMMON (metoda nouă)",
    "Încarc modulul COMMON (metoda veche)",
    "Încarc modulul INET (metoda nouă)",
    "Încarc modulul INET (metoda veche)",
    "sceNetInit",
    "sceNetInetInit",
    "sceNetApctlInit",
};

/* Returns 0, or the number of the step that failed (4..6). */
static int net_init(void)
{
    int i;
    for (i = 0; i < 7; i++) g_net_codes[i] = 0;

    /* normally the loader has loaded these already; this is a fallback */
    g_net_codes[0] = sceUtilityLoadModule(PSP_MODULE_NET_COMMON);
    if (g_net_codes[0] < 0) g_net_codes[1] = sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
    g_net_codes[2] = sceUtilityLoadModule(PSP_MODULE_NET_INET);
    if (g_net_codes[2] < 0) g_net_codes[3] = sceUtilityLoadNetModule(PSP_NET_MODULE_INET);

    if ((g_net_codes[4] = sceNetInit(128 * 1024, 42, 4 * 1024, 42, 4 * 1024)) < 0) return 4;
    if ((g_net_codes[5] = sceNetInetInit()) < 0) return 5;
    if ((g_net_codes[6] = sceNetApctlInit(0x8000, 48)) < 0) return 6;
    return 0;
}

static void apctl_string(int code, char *out, int outlen)
{
    char info[512];
    memset(info, 0, sizeof(info));
    if (sceNetApctlGetInfo(code, (void *)info) < 0) info[0] = 0;
    info[sizeof(info) - 1] = 0;
    strncpy(out, info, (size_t)outlen - 1);
    out[outlen - 1] = 0;
}

static int connect_wifi(int id, char *ip, char *gw)
{
    int state = 0, active = 0, spin = 0;
    uint32_t start = now_us();

    if (sceNetApctlConnect(id) < 0) return -1;
    while (g_running) {
        if (sceNetApctlGetState(&state) < 0) return -2;
        scr_wifi_connecting(frame_begin(), config_name(id), state_name(state), spin++);
        frame_end();
        if (state == APCTL_GOT_IP) break;
        if (state != APCTL_DISCONNECTED) active = 1;
        else if (active) return -3;
        if (now_us() - start > 30000000u) return -4;
        sceKernelDelayThread(80000);
    }
    apctl_string(APCTL_INFO_IP, ip, 32);
    apctl_string(APCTL_INFO_GATEWAY, gw, 32);
    /* the phone is the gateway; on a hotspot it is also the DNS server */
    if (stream_parse_ip(gw) == 0 || strcmp(gw, "0.0.0.0") == 0)
        apctl_string(APCTL_INFO_PRIMDNS, gw, 32);
    return 0;
}

/* ------------------------------------------------------------ input */

static volatile int g_udp_sent = 0;
static volatile int g_udp_err = 0;
static volatile int g_toggle_req = 0;    /* SELECT + START held: switch controller mode */

#define PSP_COMBO 0x80000000u            /* tells the phone: SELECT is part of our combo */
static uint8_t g_token[8];
static volatile int g_token_ok = 0;      /* set while a paired session runs */

static int input_thread(SceSize args, void *argp)
{
    int sock = -1, fired = 0;
    uint32_t hold_t = 0;
    uint8_t pkt[STREAM_INPUT_SIZE];
    SceCtrlData pad;

    while (g_running) {
        uint32_t buttons;
        sceCtrlPeekBufferPositive(&pad, 1);
        buttons = pad.Buttons & SENT_BUTTONS;

        /*
         * SELECT + START belongs to this app: START is not sent while SELECT
         * is held, and the phone is told not to turn SELECT into "Back".
         * Held for about a second, it switches controller mode.
         */
        if ((buttons & (PSP_CTRL_SELECT | PSP_CTRL_START)) == (PSP_CTRL_SELECT | PSP_CTRL_START)) {
            uint32_t t = now_us();
            if (!hold_t) hold_t = t;
            else if (!fired && t - hold_t > 900000u) {
                g_toggle_req = 1;
                fired = 1;
            }
            buttons |= PSP_COMBO;
        } else {
            hold_t = 0;
            fired = 0;
        }
        if (buttons & PSP_CTRL_SELECT) buttons &= ~(uint32_t)PSP_CTRL_START;
        /* L + R + SELECT shows the speed on the PSP: keep it out of the game too */
        if ((buttons & (PSP_CTRL_SELECT | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) ==
            (PSP_CTRL_SELECT | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
            buttons &= ~(uint32_t)(PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER);
            buttons |= PSP_COMBO;
        }

        if (g_net_ok && g_phone_ip && g_token_ok) {
            if (sock < 0) sock = stream_udp_open();
            if (sock >= 0) {
                stream_input_packet(pkt, buttons, pad.Lx, pad.Ly, g_token);
                if (stream_udp_send(sock, g_phone_ip, STREAM_UDP_PORT, pkt, STREAM_INPUT_SIZE) < 0) {
                    g_udp_err++;
                    stream_udp_close(sock);
                    sock = -1;
                } else {
                    g_udp_sent++;
                }
            }
        } else if (sock >= 0) {
            stream_udp_close(sock);
            sock = -1;
        }

        /* if the phone stops answering, unblock the main thread */
        {
            int t = g_tcp_sock;
            uint32_t lf = g_last_frame_us;
            if (t >= 0 && lf && now_us() - lf > g_watchdog_us) {
                g_last_frame_us = 0;
                g_watchdog_hit_s = g_watchdog_us / 1000000u;
                g_watchdog_hit = 1;
                stream_shutdown(t);
            }
        }
        sceKernelDelayThread(16000);
    }
    stream_udp_close(sock);
    return 0;
}

/* ------------------------------------------------------------ hardware JPEG */

/*
 * The PSP's Media Engine can decode JPEG much faster than the CPU. Its API
 * is poorly documented, so on the first picture we decode with both and
 * compare: if the hardware picture is not right (layout or colours), we
 * simply keep using our own decoder.
 */
static int g_hw = 0;              /* 0 = not tested yet, 1 = in use, -1 = off */
static int g_hw_inited = 0, g_hw_w = 0, g_hw_h = 0;
static int g_hw_stride = 0;       /* pixels per row in g_hw_buf */
static int g_hw_swap = 0;         /* 1 if red and blue come out swapped */
static int g_hw_fail = 0;

static int hw_prepare(int w, int h)
{
    if (!g_hw_inited) {
        if (sceJpegInitMJpeg() < 0) return -1;
        g_hw_inited = 1;
    }
    if (g_hw_w != w || g_hw_h != h) {
        if (g_hw_w) sceJpegDeleteMJpeg();
        g_hw_w = g_hw_h = 0;
        if (sceJpegCreateMJpeg(w, h) < 0) return -1;
        g_hw_w = w;
        g_hw_h = h;
    }
    return 0;
}

static int hw_decode(const uint8_t *data, int len, int w, int h)
{
    int r;
    if (hw_prepare(w, h) < 0) return -1;
    sceKernelDcacheWritebackInvalidateAll();
    r = sceJpegDecodeMJpeg((u8 *)data, (SceSize)len, (u8 *)g_hw_buf, 0);
    sceKernelDcacheWritebackInvalidateAll();
    return r < 0 ? -1 : 0;
}

static int px_diff(uint32_t a, uint32_t b)
{
    int d = 0, i;
    for (i = 0; i < 24; i += 8) {
        int x = (int)((a >> i) & 255) - (int)((b >> i) & 255);
        d += x < 0 ? -x : x;
    }
    return d;
}

static uint32_t swap_rb(uint32_t p)
{
    return (p & 0xFF00FF00u) | ((p >> 16) & 0xFF) | ((p & 0xFF) << 16);
}

/* Decides on the first picture (and after a size change) whether to use the hardware. */
static void hw_check(const uint8_t *data, int len, int w, int h)
{
    static const int strides[2] = {0, BUF_W};
    int s, swap;
    g_hw = -1;
    memset(g_hw_buf, 0, sizeof(g_hw_buf));
    if (hw_decode(data, len, w, h) < 0) return;
    if (jpeg_decode(data, len, g_small, BUF_W, w, h) != JPEG_OK) return;
    for (s = 0; s < 2; s++) {
        int stride = strides[s] ? strides[s] : w;
        for (swap = 0; swap < 2; swap++) {
            long total = 0;
            int i;
            for (i = 0; i < 300; i++) {
                int x = (i * 37 + 11) % w, y = (i * 53 + 7) % h;
                uint32_t hwp = g_hw_buf[y * stride + x];
                total += px_diff(swap ? swap_rb(hwp) : hwp, g_small[y * BUF_W + x]);
            }
            if (total / (300 * 3) < 12) {      /* average difference under 12 levels */
                g_hw = 1;
                g_hw_stride = stride;
                g_hw_swap = swap;
                return;
            }
        }
    }
}

/* ------------------------------------------------------------ streaming */

/*
 * Controller mode: no pictures, the PSP only sends its buttons and the
 * game is played on the phone's screen. One 'F' request is outstanding when
 * this starts; on return exactly one 'F' is outstanding again.
 * Returns 0 when pictures should resume, < 0 if the connection broke.
 */
/*
 * The PSP is only a gamepad. only = 1 when the phone/tablet sends no
 * pictures at all ("Doar controller"): then SELECT + START does nothing.
 */
static int controller_mode(Stream *s, int only)
{
    int pending = only ? 0 : 1, len;
    uint32_t next_k = 0, tick_t = 0;

    /* Same CPU speed and power ticks as when showing pictures: changing the
     * clock or letting the PSP doze while Wi-Fi is busy can break the link. */
    if (stream_command(s, 'C') < 0) return -10;
    g_watchdog_us = WATCHDOG_CONTROLLER_US;
    scr_controller(frame_begin(), only);
    frame_end();

    while (g_running) {
        uint32_t t = now_us();
        if (g_toggle_req) {
            g_toggle_req = 0;
            if (!only) break;
        }
        if ((int)(t - next_k) >= 0) {
            if (stream_command(s, 'K') < 0) return -10;
            pending++;
            next_k = t + 1000000u;                      /* keep-alive once a second */
        }
        while (pending > 0) {                           /* answers; pictures are dropped */
            len = stream_receive(s);
            if (len < 0 && len != STREAM_CONTROLLER_ONLY) return len;
            g_last_frame_us = now_us();
            pending--;
        }
        if (t - tick_t > 1000000u) {
            scePowerTick(0);                            /* stay fully awake */
            tick_t = t;
        }
        sceKernelDelayThread(50000);
    }

    g_watchdog_us = WATCHDOG_PICTURES_US;
    g_last_frame_us = now_us();
    if (only) return 0;                                 /* HOME: the app is closing */
    if (stream_command(s, 'V') < 0 || stream_request(s) < 0) return -10;
    return 0;
}

/*
 * Shows pictures until the connection breaks; returns why it stopped.
 * Only one picture is requested at a time, and the next request goes out
 * before decoding the current one, so the phone always sends its newest
 * screen and nothing waits in a queue (less lag).
 */
static int play(Stream *s)
{
    const uint32_t combo = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT;
    int last_w = -1, last_h = -1, show_stats = 0, errors = 0;
    int fps = 0, kbs = 0, dec_ms = 0, net_ms = 0, frames = 0;
    uint32_t bytes = 0, dec_sum = 0, net_sum = 0, stat_t0 = now_us(), tick_t = 0, prev_buttons = 0;
    char stats[128] = "";
    SceCtrlData pad;

    clear_fbs();
    g_toggle_req = 0;
    while (g_running) {
        uint32_t t0 = now_us(), t1, t2;
        int len = stream_receive(s), w, h, r;
        t1 = now_us();
        if (len == STREAM_CONTROLLER_ONLY) {            /* "Doar controller" on the phone/tablet */
            r = controller_mode(s, 1);
            if (r < 0) return r;
            continue;
        }
        if (len < 0) return len;
        g_last_frame_us = t1;
        if (stream_request(s) < 0) return -10;

        sceCtrlPeekBufferPositive(&pad, 1);
        if ((pad.Buttons & combo) == combo && (prev_buttons & combo) != combo) show_stats ^= 1;
        prev_buttons = pad.Buttons;
        if (t1 - tick_t > 1000000u) {
            scePowerTick(0);
            tick_t = t1;
        }
        bytes += (uint32_t)len;
        if (t1 - stat_t0 >= 1000000u) {
            fps = frames;
            kbs = (int)(bytes / 1024);
            dec_ms = frames ? (int)(dec_sum / frames / 1000) : 0;
            net_ms = frames ? (int)(net_sum / frames / 1000) : 0;
            snprintf(stats, sizeof(stats), "%d fps · %d KB/s · decodare %d ms (%s) · rețea %d ms%s",
                     fps, kbs, dec_ms, g_hw == 1 ? "hardware" : "software", net_ms, errors ? " · erori" : "");
            frames = 0;
            bytes = 0;
            dec_sum = 0;
            net_sum = 0;
            stat_t0 = t1;
        }
        if (g_toggle_req) {
            g_toggle_req = 0;
            r = controller_mode(s, 0);
            if (r < 0) return r;
            clear_fbs();
            last_w = last_h = -1;
            continue;
        }
        if (len == 0) continue;            /* picture did not change */

        if (jpeg_info(s->buf, len, &w, &h) != JPEG_OK) {
            errors++;
            continue;
        }
        if (w > SCR_W) w = SCR_W;
        if (h > SCR_H) h = SCR_H;
        if (w != last_w || h != last_h) {
            clear_fbs();
            last_w = w;
            last_h = h;
        }

        if (w != g_hw_w || h != g_hw_h) {
            if (g_hw == 1 || g_hw == 0) g_hw = 0;   /* new size: check again */
        }
        if (g_hw == 0) hw_check(s->buf, len, w, h);

        {
            uint32_t *back;
            const uint32_t *pic = NULL;      /* hardware picture, if used */
            int pic_stride = 0;
            r = JPEG_OK;
            if (g_hw == 1) {
                if (hw_decode(s->buf, len, w, h) == 0) {
                    pic = g_hw_buf;
                    pic_stride = g_hw_stride;
                    g_hw_fail = 0;
                    if (g_hw_swap) {
                        int i, n = pic_stride * h;
                        for (i = 0; i < n; i++) g_hw_buf[i] = swap_rb(g_hw_buf[i]);
                    }
                } else if (++g_hw_fail > 10) {
                    g_hw = -1;                     /* keeps failing: software only */
                }
            }
            back = frame_begin();
            if (w >= SCR_W - 8 || h >= SCR_H - 8) {
                uint32_t *dst = back + ((SCR_H - h) / 2) * BUF_W + (SCR_W - w) / 2;
                if (pic) {
                    int y;
                    for (y = 0; y < h; y++) memcpy(dst + y * BUF_W, pic + y * pic_stride, (size_t)w * 4);
                } else {
                    r = jpeg_decode(s->buf, len, dst, BUF_W, w, h);
                }
            } else {
                /* reduced size: stretch to fill the screen */
                int dw = SCR_W, dh = SCR_W * h / w;
                if (dh > SCR_H) {
                    dh = SCR_H;
                    dw = SCR_H * w / h;
                }
                if (!pic) {
                    r = jpeg_decode(s->buf, len, g_small, BUF_W, w, h);
                    pic = g_small;
                    pic_stride = BUF_W;
                }
                if (r == JPEG_OK)
                    scale_nearest(pic, w, h, pic_stride, back + ((SCR_H - dh) / 2) * BUF_W + (SCR_W - dw) / 2,
                                  dw, dh, BUF_W);
            }
            if (r != JPEG_OK) {
                errors++;
                continue;
            }
            if (show_stats && stats[0]) scr_stats(back, stats);
            frame_end();
        }
        t2 = now_us();
        frames++;
        net_sum += t1 - t0;
        dec_sum += t2 - t1;
    }
    return 0;
}

static const char *stop_reason(int r)
{
    switch (r) {
    case -2: return g_watchdog_hit ? "telefonul n-a mai răspuns" : "legătura s-a rupt";
    case -3: return "date greșite de la telefon";
    case -4: return "imagine prea mare";
    case -5: return "a răspuns alt program, nu PSP Stream";
    case -6: return "cod de asociere greșit";
    case -7: return "prea multe coduri greșite, telefonul așteaptă un minut";
    case -10: return "nu pot trimite către telefon";
    default: return "legătura s-a închis";
    }
}

static void run_stream(const char *ip, const char *gw)
{
    Stream s;
    WaitInfo wi;
    int last_reason = 0, attempts = 0, spin = 0, last_err = 0;
    uint32_t next_try = 0, last_secs = 0;
    char bad[40] = "", diag[96] = "", reason[96] = "";

    s.buf = g_frame;
    s.sock = -1;
    s.bad[0] = 0;
    s.err = 0;

    while (g_running) {
        int state = 0, r;
        SceCtrlData pad;
        if (sceNetApctlGetState(&state) < 0 || state != APCTL_GOT_IP) return;

        /* waiting screen with a turning spinner */
        wi.psp_ip = ip;
        wi.phone_ip = gw;
        wi.code = g_code;
        if (last_reason == -2 && !g_watchdog_hit)      /* a socket error: show its code */
            snprintf(reason, sizeof(reason), "%s · după %u s · cod %d", stop_reason(last_reason),
                     (unsigned)last_secs, last_err);
        else if (last_reason == -2)
            snprintf(reason, sizeof(reason), "%s %u s · după %u s", stop_reason(last_reason),
                     (unsigned)g_watchdog_hit_s, (unsigned)last_secs);
        else if (last_reason)
            snprintf(reason, sizeof(reason), "%s · după %u s", stop_reason(last_reason), (unsigned)last_secs);
        wi.last_reason = last_reason ? reason : NULL;
        wi.bad = bad;
        wi.diag = attempts ? diag : NULL;
        wi.spin = spin++;
        scr_wait(frame_begin(), &wi);
        frame_end();
        scePowerTick(0);

        sceCtrlPeekBufferPositive(&pad, 1);
        if (pad.Buttons & PSP_CTRL_SELECT) {
            enter_code(NULL);
            continue;
        }

        if ((int)(now_us() - next_try) < 0) {
            sceKernelDelayThread(90000);
            continue;
        }
        next_try = now_us() + 1000000u;

        r = stream_connect(&s, g_phone_ip, STREAM_TCP_PORT);
        attempts++;
        snprintf(diag, sizeof(diag), "Încercări %d · rezultat %d/%d · butoane trimise %d",
                 attempts, r, s.err, g_udp_sent);
        if (r != 0) continue;

        g_last_frame_us = now_us();
        g_watchdog_hit = 0;
        g_watchdog_us = WATCHDOG_PICTURES_US;
        g_tcp_sock = s.sock;
        s.err = 0;
        uint32_t session_t0 = now_us();
        r = stream_handshake(&s, g_code);
        if (r == 0) {
            memcpy(g_token, s.token, 8);
            g_token_ok = 1;
            r = stream_request(&s) == 0 ? play(&s) : -10;
            g_token_ok = 0;
            g_watchdog_us = WATCHDOG_PICTURES_US;
        }
        g_tcp_sock = -1;
        last_secs = (now_us() - session_t0) / 1000000u;
        last_err = s.err;
        strcpy(bad, s.bad);
        stream_close(&s);
        last_reason = r;
        if (r == -6) {
            enter_code("Codul nu se potrivește. Uită-te în aplicația de pe telefon.");
            continue;
        }
        next_try = now_us() + (r == -7 ? 10000000u : (r == -5 ? 3000000u : 500000u));
    }
}

/* ------------------------------------------------------------ main */

int main(int argc, char *argv[])
{
    int preferred, ask = 1, r, thid;

    setup_callbacks();
    scePowerSetClockFrequency(333, 333, 166);
    g_vram = (uint8_t *)sceGeEdramGetAddr();
    sceDisplaySetMode(0, SCR_W, SCR_H);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    setup_cfg_path(argc, argv);

    scr_start(frame_begin(), "Pornesc rețeaua…", 0);
    frame_end();
    if ((r = net_init()) != 0) {
        scr_net_failed(frame_begin(), r, g_net_steps, g_net_codes);
        frame_end();
        idle_forever();
        return 0;
    }

    thid = sceKernelCreateThread("input", input_thread, 0x12, 0x4000, PSP_THREAD_ATTR_USER, NULL);
    if (thid >= 0) sceKernelStartThread(thid, 0, NULL);

    load_prefs();
    if (!valid_code(g_code)) enter_code(NULL);
    preferred = g_pref_id;
    while (g_running) {
        char ip[32], gw[32];
        int id = choose_config(preferred, ask);
        if (id < 0) break;
        if (id != g_pref_id) {
            g_pref_id = id;
            save_prefs();
        }
        preferred = id;

        r = connect_wifi(id, ip, gw);
        if (r < 0) {
            uint32_t b;
            sceNetApctlDisconnect();
            scr_wifi_failed(frame_begin(), config_name(id), r);
            frame_end();
            b = wait_buttons(PSP_CTRL_CROSS | PSP_CTRL_CIRCLE);
            ask = (b & PSP_CTRL_CIRCLE) ? 1 : 0;
            continue;
        }
        ask = 0;
        g_phone_ip = stream_parse_ip(gw);
        g_net_ok = 1;
        run_stream(ip, gw);
        g_net_ok = 0;
        sceNetApctlDisconnect();
        sceKernelDelayThread(500000);
    }
    sceKernelExitGame();
    return 0;
}
