/*
 * PSP Stream loader (EBOOT.PBP).
 *
 * The PSP links a module's network (and video decoder) functions when the
 * module is loaded. So this small program loads those modules first, then
 * loads and starts the real app (pspstream_app.prx, in the same folder).
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <psputility.h>
#include <psputility_modules.h>
#include <psputility_netmodules.h>

#include <string.h>

PSP_MODULE_INFO("PSPStreamLoader", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(256);

#define APP_NAME "pspstream_app.prx"

static int exit_callback(int arg1, int arg2, void *common)
{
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
    int thid = sceKernelCreateThread("loader_callbacks", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

/* Tries the 6.xx way first, then the old way. Returns the last result. */
static int load_net(int module_new, int module_old)
{
    int r = sceUtilityLoadModule(module_new);
    if (r < 0) {
        int r2 = sceUtilityLoadNetModule(module_old);
        if (r2 >= 0) r = r2;
    }
    return r;
}

int main(int argc, char *argv[])
{
    char path[256];
    int net_common, net_inet, status = 0;
    SceUID mod;

    setup_callbacks();
    pspDebugScreenInit();
    pspDebugScreenPrintf("\n  PSP Stream - pornesc...\n");

    net_common = load_net(PSP_MODULE_NET_COMMON, PSP_NET_MODULE_COMMON);
    net_inet = load_net(PSP_MODULE_NET_INET, PSP_NET_MODULE_INET);
    /* the video decoder (Media Engine), used for hardware JPEG decoding;
       if it does not load, the app decodes in software */
    sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);

    /* the app sits next to this EBOOT.PBP */
    strcpy(path, "ms0:/PSP/GAME/PSPStream/" APP_NAME);
    if (argc > 0 && argv[0] && strlen(argv[0]) < sizeof(path) - sizeof(APP_NAME)) {
        char *slash;
        strcpy(path, argv[0]);
        slash = strrchr(path, '/');
        if (slash) strcpy(slash + 1, APP_NAME);
    }

    mod = sceKernelLoadModule(path, 0, NULL);
    if (mod >= 0) mod = sceKernelStartModule(mod, strlen(path) + 1, path, &status, NULL);

    if (mod < 0) {
        pspDebugScreenPrintf("\n  Nu pot porni aplicatia (0x%08X).\n\n", (unsigned)mod);
        pspDebugScreenPrintf("  Fisier cautat:\n  %s\n\n", path);
        pspDebugScreenPrintf("  Verifica sa fie in acelasi folder cu\n  EBOOT.PBP.\n\n");
        pspDebugScreenPrintf("  Retea: 0x%08X  0x%08X\n\n", (unsigned)net_common, (unsigned)net_inet);
        pspDebugScreenPrintf("  Fa o poza la ecran si trimite-o.\n  Apasa HOME ca sa iesi.\n");
    }

    /* the app runs in its own threads; this one just waits */
    sceKernelSleepThread();
    return 0;
}
