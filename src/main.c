#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspdisplay.h>

PSP_MODULE_INFO("IsoDrive", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

static int exit_cb(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

int main(void) {
    int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);

    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    int x = 30, y = 15, f = 0;
    SceCtrlData pad;
    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        if (++f % 3 == 0) {
            if ((pad.Buttons & PSP_CTRL_LEFT)  && x > 0)  x--;
            if ((pad.Buttons & PSP_CTRL_RIGHT) && x < 57) x++;
            if ((pad.Buttons & PSP_CTRL_UP)    && y > 0)  y--;
            if ((pad.Buttons & PSP_CTRL_DOWN)  && y < 32) y++;
        }
        pspDebugScreenClear();
        pspDebugScreenSetXY(x, y);
        pspDebugScreenPrintf("[CAR]");
        sceDisplayWaitVblankStart();
    }
    return 0;
}