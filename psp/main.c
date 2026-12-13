/*
 * PSP Stream - shows the phone's screen on the PSP and sends the PSP's
 * buttons back to the phone. Runs as a homebrew app on custom firmware.
 */
#include <pspkernel.h>
#include <pspdebug.h>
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

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "jpeg.h"
#include "stream.h"

PSP_MODULE_INFO("PSPStream", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(8192);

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

#define COLOR_TITLE 0xFF30B0FF
#define COLOR_TEXT  0xFFFFFFFF
#define COLOR_DIM   0xFFAAAAAA
#define COLOR_SEL   0xFF40FF40
#define COLOR_BAD   0xFF4040FF

static volatile int g_running = 1;
static volatile uint32_t g_phone_ip = 0;     /* network byte order */
static volatile int g_net_ok = 0;
static volatile int g_tcp_sock = -1;
static volatile uint32_t g_last_frame_us = 0;
static uint8_t *g_vram;                      /* cached VRAM address */
static char g_cfg_path[256] = "pspstream.cfg";

static uint8_t g_frame[STREAM_MAX_FRAME] __attribute__((aligned(64)));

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

/* ------------------------------------------------------------ screen */

static uint32_t *fb_cached(int i)
{
    return (uint32_t *)(g_vram + i * FB_BYTES);
}

static void show_fb(int i)
{
    sceDisplaySetFrameBuf(g_vram + i * FB_BYTES, BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888,
                          PSP_DISPLAY_SETBUF_NEXTFRAME);
}

static void clear_fbs(void)
{
    sceKernelDcacheWritebackInvalidateAll();
    memset((void *)((uint32_t)g_vram | 0x40000000), 0, 2 * FB_BYTES);
}

/* Clears the screen and prints the title. Everything after it is text. */
static void status_begin(void)
{
    sceKernelDcacheWritebackInvalidateAll();
    pspDebugScreenSetOffset(0);
    pspDebugScreenSetBackColor(0xFF000000);
    pspDebugScreenClear();
    show_fb(0);
    pspDebugScreenSetXY(0, 1);
    pspDebugScreenSetTextColor(COLOR_TITLE);
    pspDebugScreenPrintf("  PSP Stream - jocul de pe telefon, pe PSP\n\n");
    pspDebugScreenSetTextColor(COLOR_TEXT);
}

static void say(uint32_t color, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pspDebugScreenSetTextColor(color);
    pspDebugScreenPrintf("%s", buf);
    pspDebugScreenSetTextColor(COLOR_TEXT);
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

static int g_pref_id = -1;
static char g_code[8] = "";          /* 6-digit pairing code, "" = not set */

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
        status_begin();
        if (why) say(COLOR_BAD, "  %s\n\n", why);
        say(COLOR_TEXT, "  Introdu codul de 6 cifre afisat in aplicatia\n"
                        "  PSP Stream de pe telefon:\n\n        ");
        for (i = 0; i < 6; i++)
            say(i == pos ? COLOR_SEL : COLOR_TEXT, i == pos ? "[%d]" : " %d ", digits[i]);
        say(COLOR_DIM, "\n\n  SUS / JOS = schimba cifra\n"
                       "  STANGA / DREAPTA = alta cifra\n"
                       "  X = gata\n\n"
                       "  Codul se tine minte; il introduci o singura data.\n");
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
    }
}

/* ------------------------------------------------------------ Wi-Fi */

typedef struct {
    int id;
    char name[64];
} NetCfg;

static int list_configs(NetCfg *cfg, int max)
{
    int i, n = 0;
    for (i = 1; i <= 10 && n < max; i++) {
        netData data;
        if (sceUtilityCheckNetParam(i) != 0) continue;
        memset(&data, 0, sizeof(data));
        sceUtilityGetNetParam(i, PSP_NETPARAM_NAME, &data);
        cfg[n].id = i;
        strncpy(cfg[n].name, data.asString, sizeof(cfg[n].name) - 1);
        cfg[n].name[sizeof(cfg[n].name) - 1] = 0;
        n++;
    }
    return n;
}

/* Returns a saved connection number, asking only when there is a choice. */
static int choose_config(int preferred, int ask)
{
    NetCfg cfg[10];
    int n = list_configs(cfg, 10), sel = 0, i;

    if (n == 0) {
        status_begin();
        say(COLOR_BAD, "  Nu exista nicio conexiune Wi-Fi salvata.\n\n");
        say(COLOR_TEXT, "  Mergi in Settings > Network Settings >\n"
                        "  Infrastructure Mode si creeaza una pentru\n"
                        "  hotspotul telefonului (Security: None).\n\n"
                        "  Apasa HOME ca sa iesi.\n");
        idle_forever();
        return -1;
    }
    for (i = 0; i < n; i++)
        if (cfg[i].id == preferred) sel = i;
    if (n == 1) return cfg[0].id;
    if (!ask && preferred > 0 && cfg[sel].id == preferred) return preferred;

    while (g_running) {
        uint32_t b;
        status_begin();
        say(COLOR_TEXT, "  Alege conexiunea la hotspotul telefonului:\n\n");
        for (i = 0; i < n; i++)
            say(i == sel ? COLOR_SEL : COLOR_TEXT, "  %s %d. %s\n",
                i == sel ? ">" : " ", cfg[i].id, cfg[i].name);
        say(COLOR_DIM, "\n  SUS / JOS = alege      X = conecteaza\n");
        b = wait_buttons(PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_CROSS);
        if (b & PSP_CTRL_UP) sel = (sel + n - 1) % n;
        else if (b & PSP_CTRL_DOWN) sel = (sel + 1) % n;
        else if (b & PSP_CTRL_CROSS) return cfg[sel].id;
    }
    return -1;
}

static const char *state_name(int s)
{
    switch (s) {
    case 0: return "deconectat";
    case 1: return "caut reteaua";
    case 2: return "ma alatur retelei";
    case 3: return "astept adresa IP";
    case 4: return "conectat";
    case 5: return "autentificare";
    case 6: return "schimb de chei";
    default: return "?";
    }
}

/* Result of every start-up step, shown on screen if something fails. */
static int g_net_codes[7];
static const char *const g_net_steps[7] = {
    "incarc modulul COMMON (metoda noua)",
    "incarc modulul COMMON (metoda veche)",
    "incarc modulul INET (metoda noua)",
    "incarc modulul INET (metoda veche)",
    "sceNetInit",
    "sceNetInetInit",
    "sceNetApctlInit",
};

/* Returns 0, or the number of the step that failed (4..6). */
static int net_init(void)
{
    int i;
    for (i = 0; i < 7; i++) g_net_codes[i] = 0;

    /* Firmware 6.xx prefers sceUtilityLoadModule; the old call is a fallback. */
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
    int state = 0, last = -1, active = 0;
    uint32_t start = now_us();

    if (sceNetApctlConnect(id) < 0) return -1;
    while (g_running) {
        if (sceNetApctlGetState(&state) < 0) return -2;
        if (state != last) {
            status_begin();
            say(COLOR_TEXT, "  Ma conectez la Wi-Fi (conexiunea %d)...\n\n", id);
            say(COLOR_DIM, "  Stare: %s\n", state_name(state));
            last = state;
        }
        if (state == APCTL_GOT_IP) break;
        if (state != APCTL_DISCONNECTED) active = 1;
        else if (active) return -3;
        if (now_us() - start > 30000000u) return -4;
        sceKernelDelayThread(50000);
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
static uint8_t g_token[8];
static volatile int g_token_ok = 0;      /* set while a paired session runs */

static int input_thread(SceSize args, void *argp)
{
    int sock = -1;
    uint8_t pkt[STREAM_INPUT_SIZE];
    SceCtrlData pad;

    while (g_running) {
        sceCtrlPeekBufferPositive(&pad, 1);
        if (g_net_ok && g_phone_ip && g_token_ok) {
            if (sock < 0) sock = stream_udp_open();
            if (sock >= 0) {
                stream_input_packet(pkt, pad.Buttons & SENT_BUTTONS, pad.Lx, pad.Ly, g_token);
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
            if (t >= 0 && lf && now_us() - lf > 5000000u) {
                g_last_frame_us = 0;
                stream_shutdown(t);
            }
        }
        sceKernelDelayThread(16000);
    }
    stream_udp_close(sock);
    return 0;
}

/* ------------------------------------------------------------ streaming */

/* Shows frames until the connection breaks. Returns why it stopped. */
static int play(Stream *s)
{
    const uint32_t combo = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT;
    int back = 1, last_w = -1, last_h = -1, show_stats = 0, last_err = 0;
    int fps = 0, kbs = 0, frames = 0;
    uint32_t bytes = 0, stat_t0 = now_us(), swap_t = 0, tick_t = 0, prev_buttons = 0;
    SceCtrlData pad;

    clear_fbs();
    while (g_running) {
        int len = stream_receive(s), w, h, r;
        uint32_t t = now_us();
        if (len < 0) return len;
        g_last_frame_us = t;
        if (stream_request(s) < 0) return -10;

        sceCtrlPeekBufferPositive(&pad, 1);
        if ((pad.Buttons & combo) == combo && (prev_buttons & combo) != combo) show_stats ^= 1;
        prev_buttons = pad.Buttons;
        if (t - tick_t > 1000000u) {
            scePowerTick(0);
            tick_t = t;
        }
        bytes += (uint32_t)len;
        if (t - stat_t0 >= 1000000u) {
            fps = frames;
            kbs = (int)(bytes / 1024);
            frames = 0;
            bytes = 0;
            stat_t0 = t;
        }
        if (len == 0) continue;            /* picture did not change */

        if (jpeg_info(s->buf, len, &w, &h) != JPEG_OK) {
            last_err++;
            continue;
        }
        if (w > SCR_W) w = SCR_W;
        if (h > SCR_H) h = SCR_H;
        if (w != last_w || h != last_h) {
            clear_fbs();
            last_w = w;
            last_h = h;
        }

        /* the buffer we draw into must have left the screen */
        if (now_us() - swap_t < 17000u) sceDisplayWaitVblankStart();
        r = jpeg_decode(s->buf, len, fb_cached(back) + ((SCR_H - h) / 2) * BUF_W + (SCR_W - w) / 2,
                        BUF_W, w, h);
        sceKernelDcacheWritebackInvalidateAll();
        if (r != JPEG_OK) {
            last_err++;
            continue;
        }
        frames++;
        if (show_stats) {
            pspDebugScreenSetOffset(back * FB_BYTES);
            pspDebugScreenSetXY(0, 0);
            pspDebugScreenSetTextColor(COLOR_SEL);
            pspDebugScreenPrintf(" %2d fps  %3d KB/s  %dx%d  erori:%d ", fps, kbs, w, h, last_err);
            pspDebugScreenSetOffset(0);
        }
        show_fb(back);
        swap_t = now_us();
        back ^= 1;
    }
    return 0;
}

static const char *stop_reason(int r)
{
    switch (r) {
    case -2: return "telefonul nu mai raspunde";
    case -3: return "date gresite de la telefon";
    case -4: return "imagine prea mare";
    case -5: return "a raspuns alt program, nu PSP Stream";
    case -6: return "cod de asociere gresit";
    case -7: return "prea multe coduri gresite, telefonul asteapta un minut";
    case -10: return "nu pot trimite catre telefon";
    default: return "legatura s-a inchis";
    }
}

static void draw_wait_screen(const char *ip, const char *gw, int last_reason, const char *bad)
{
    status_begin();
    say(COLOR_SEL, "  Conectat la Wi-Fi.\n\n");
    say(COLOR_DIM, "  IP-ul PSP-ului: %s\n  IP-ul telefonului: %s\n\n", ip, gw);
    if (last_reason) {
        say(COLOR_BAD, "  Ultima oprire: %s.", stop_reason(last_reason));
        if (bad && bad[0]) say(COLOR_BAD, " [%s]", bad);
        say(COLOR_BAD, "\n\n");
    }
    say(COLOR_TEXT, "  Astept aplicatia PSP Stream de pe telefon...\n\n");
    say(COLOR_DIM, "  Pe telefon: deschide PSP Stream si apasa\n"
                   "  \"Porneste transmisia\".\n\n"
                   "  Cod de asociere salvat: %s\n"
                   "  SELECT = schimba codul.\n\n"
                   "  In joc: L + R + SELECT arata viteza.\n"
                   "  HOME = iesire.\n", g_code);
}

static void run_stream(const char *ip, const char *gw)
{
    Stream s;
    int last_reason = 0, drawn = 0, attempts = 0;
    char bad[40] = "";
    s.buf = g_frame;
    s.sock = -1;
    s.bad[0] = 0;
    s.err = 0;

    while (g_running) {
        int state = 0, r;
        if (sceNetApctlGetState(&state) < 0 || state != APCTL_GOT_IP) return;

        /* draw once; redrawing every second made the screen flicker */
        if (!drawn) {
            draw_wait_screen(ip, gw, last_reason, bad);
            drawn = 1;
        }
        scePowerTick(0);

        {
            SceCtrlData pad;
            sceCtrlPeekBufferPositive(&pad, 1);
            if (pad.Buttons & PSP_CTRL_SELECT) {
                enter_code(NULL);
                drawn = 0;
                continue;
            }
        }

        r = stream_connect(&s, g_phone_ip, STREAM_TCP_PORT);
        attempts++;
        pspDebugScreenSetOffset(0);
        pspDebugScreenSetXY(2, 30);
        pspDebugScreenSetTextColor(COLOR_DIM);
        pspDebugScreenPrintf("Incerc:%d rez:%d/%d UDP ok:%d err:%d    ",
                             attempts, r, s.err, g_udp_sent, g_udp_err);
        if (r != 0) {
            sceKernelDelayThread(1000000);
            continue;
        }
        g_last_frame_us = now_us();
        g_tcp_sock = s.sock;
        r = stream_handshake(&s, g_code);
        if (r == 0) {
            memcpy(g_token, s.token, 8);
            g_token_ok = 1;
            if (stream_request(&s) == 0 && stream_request(&s) == 0) r = play(&s);
            else r = -10;
            g_token_ok = 0;
        }
        g_tcp_sock = -1;
        strcpy(bad, s.bad);
        stream_close(&s);
        last_reason = r;
        drawn = 0;
        if (r == -6) {
            enter_code("Codul nu se potriveste. Uita-te in aplicatia de pe telefon.");
            continue;
        }
        sceKernelDelayThread(r == -7 ? 10000000 : (r == -5 ? 3000000 : 500000));
    }
}

/* ------------------------------------------------------------ main */

int main(int argc, char *argv[])
{
    int preferred, ask = 1, r, thid;

    setup_callbacks();
    scePowerSetClockFrequency(333, 333, 166);
    g_vram = (uint8_t *)sceGeEdramGetAddr();
    pspDebugScreenInitEx((void *)((uint32_t)g_vram | 0x40000000), PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    setup_cfg_path(argc, argv);

    status_begin();
    say(COLOR_TEXT, "  Pornesc reteaua...\n");
    if ((r = net_init()) != 0) {
        int i;
        status_begin();
        say(COLOR_BAD, "  Nu am putut porni reteaua (pasul %d).\n\n", r);
        for (i = 0; i <= r; i++)
            say(i == r ? COLOR_BAD : COLOR_DIM, "  %d. %-36s 0x%08X\n",
                i, g_net_steps[i], (unsigned)g_net_codes[i]);
        say(COLOR_TEXT, "\n  Fa o poza la ecran si trimite-o.\n  Apasa HOME ca sa iesi.\n");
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
            status_begin();
            say(COLOR_BAD, "  Nu m-am putut conecta la Wi-Fi (%d).\n\n", r);
            say(COLOR_TEXT, "  Verifica:\n"
                            "  - hotspotul telefonului e pornit (2,4 GHz)\n"
                            "  - comutatorul WLAN al PSP-ului e sus\n\n");
            say(COLOR_DIM, "  X = incearca din nou    O = alta conexiune\n");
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
