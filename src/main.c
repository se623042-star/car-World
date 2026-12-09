#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

PSP_MODULE_INFO("IsoDrive", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#define BUF_W 512
#define SCR_W 480
#define SCR_H 272
#define STEER_SIGN 1.0f   /* 左右が逆なら -1.0f */
#define RGB(r,g,b) ((255u<<24)|((unsigned)(b)<<16)|((unsigned)(g)<<8)|(unsigned)(r))

typedef struct { unsigned color; float x, y, z; } V3;
typedef struct { unsigned color; short x, y, z; } V2;

typedef struct {
    const char *name;
    int hp, kg;
    unsigned color;
    float len, wid, hei;
} Car;

/* 車データ（今は仮。次の段階でcars.csvから読み込みます） */
static Car cars[] = {
    {"FR Coupe A",     230, 1200, RGB(220, 30, 30), 4.2f, 1.7f, 1.3f},
    {"Rotary Coupe B", 280, 1250, RGB(240,200, 20), 4.3f, 1.8f, 1.2f},
    {"AWD Turbo C",    330, 1500, RGB( 30, 80,220), 4.5f, 1.8f, 1.4f},
    {"Kei Sports D",    64,  700, RGB(250,250,250), 3.4f, 1.5f, 1.2f},
    {"Hatch E",        200, 1050, RGB( 30,180, 60), 4.0f, 1.7f, 1.4f},
    {"Sedan F",        300, 1600, RGB( 90, 90, 90), 4.8f, 1.8f, 1.4f},
    {"Supercar G",     570, 1700, RGB(255,120,  0), 4.4f, 1.9f, 1.2f},
};
#define NCARS ((int)(sizeof(cars)/sizeof(cars[0])))

static unsigned int __attribute__((aligned(16))) list[262144];
static V3 carbox[36] __attribute__((aligned(16)));
static V3 bldbox[36] __attribute__((aligned(16)));
static V3 grid[2 * 2 * 51] __attribute__((aligned(16)));

static int exit_cb(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

static unsigned shade(unsigned c, float f) {
    unsigned r = (c & 0xFF), g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF;
    r = (unsigned)(r * f); g = (unsigned)(g * f); b = (unsigned)(b * f);
    return RGB(r, g, b);
}

/* 底面y=0、高さ1、幅1、奥行1(z中心)の箱。+z面が前（白っぽく）*/
static void build_box(V3 *out, unsigned col) {
    static const int face[6][4] = {
        {0,2,6,4}, {1,3,7,5}, {0,1,5,4}, {2,3,7,6}, {0,1,3,2}, {4,5,7,6}
    };
    static const float sh[6] = {0.7f, 0.7f, 0.3f, 1.0f, 0.5f, 0.85f};
    int n = 0;
    for (int f = 0; f < 6; f++) {
        unsigned c = (f == 5) ? RGB(230, 240, 255) : shade(col, sh[f]);
        int q[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; k++) {
            int i = face[f][q[k]];
            out[n].color = c;
            out[n].x = (i & 1) ? 0.5f : -0.5f;
            out[n].y = (i & 2) ? 1.0f : 0.0f;
            out[n].z = (i & 4) ? 0.5f : -0.5f;
            n++;
        }
    }
}

static void build_grid(void) {
    int n = 0;
    for (int i = 0; i <= 50; i++) {
        float p = -500.0f + i * 20.0f;
        unsigned c = (i % 5 == 0) ? RGB(90, 140, 90) : RGB(50, 90, 50);
        grid[n++] = (V3){c, p, 0, -500}; grid[n++] = (V3){c, p, 0, 500};
        grid[n++] = (V3){c, -500, 0, p}; grid[n++] = (V3){c, 500, 0, p};
    }
}

static void rect(int x, int y, int w, int h, unsigned c) {
    V2 *v = sceGuGetMemory(2 * sizeof(V2));
    v[0] = (V2){c, x, y, 0};
    v[1] = (V2){c, x + w, y + h, 0};
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}

static void init_gu(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)0x88000, BUF_W);
    sceGuDepthBuffer((void *)0x110000, BUF_W);
    sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

int main(void) {
    int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);

    init_gu();
    build_grid();
    build_box(bldbox, RGB(120, 120, 130));
    int sel = 0;
    build_box(carbox, cars[sel].color);
    sceKernelDcacheWritebackAll();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    float px = 0, pz = 0, heading = 0, speed = 0;
    unsigned prev = 0;
    const float dt = 1.0f / 60.0f;
    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        Car *car = &cars[sel];

        /* 車種切替 L/R */
        unsigned pressed = pad.Buttons & ~prev;
        prev = pad.Buttons;
        if (pressed & (PSP_CTRL_RTRIGGER | PSP_CTRL_LTRIGGER)) {
            sel = (pressed & PSP_CTRL_RTRIGGER) ? (sel + 1) % NCARS : (sel + NCARS - 1) % NCARS;
            build_box(carbox, cars[sel].color);
            sceKernelDcacheWritebackAll();
            car = &cars[sel];
        }

        /* 性能（馬力と重量から算出） */
        float top = 30.0f + car->hp * 0.06f;           /* m/s */
        float acc = (float)car->hp / car->kg * 25.0f;  /* m/s^2 */
        float grip = 1.0f + 300.0f / car->kg;

        /* 入力 */
        float steer = 0;
        float lx = ((int)pad.Lx - 128) / 128.0f;
        if (fabsf(lx) > 0.2f) steer = lx;
        if (pad.Buttons & PSP_CTRL_LEFT)  steer = -1;
        if (pad.Buttons & PSP_CTRL_RIGHT) steer = 1;

        if (pad.Buttons & PSP_CTRL_CROSS) {
            speed += acc * (1.0f - fmaxf(speed, 0) / top) * dt;
        } else if (pad.Buttons & PSP_CTRL_SQUARE) {
            speed -= (speed > 0 ? 25.0f : 6.0f) * dt;
            if (speed < -10) speed = -10;
        } else {
            float f = 2.5f * dt;
            if (speed > f) speed -= f; else if (speed < -f) speed += f; else speed = 0;
        }

        float k = fminf(1.0f, fabsf(speed) / 8.0f);
        float dir = (speed >= 0) ? 1.0f : -1.0f;
        heading += STEER_SIGN * steer * grip * 0.9f * k * dir * dt;

        px += sinf(heading) * speed * dt;
        pz += cosf(heading) * speed * dt;
        if (px > 490) px = 490; if (px < -490) px = -490;
        if (pz > 490) pz = 490; if (pz < -490) pz = -490;

        /* ---- 描画 ---- */
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFF203020);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        sceGuEnable(GU_DEPTH_TEST);

        sceGumMatrixMode(GU_PROJECTION);
        sceGumLoadIdentity();
        sceGumOrtho(-24.0f, 24.0f, -13.6f, 13.6f, -1000.0f, 1000.0f);

        /* isoカメラ：X軸35度 + Y軸45度、車を追従 */
        sceGumMatrixMode(GU_VIEW);
        sceGumLoadIdentity();
        ScePspFVector3 t = {-px, 0, -pz};
        sceGumRotateX(0.615f);
        sceGumRotateY(0.785f);
        sceGumTranslate(&t);

        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();
        sceGumDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                        sizeof(grid) / sizeof(grid[0]), 0, grid);

        /* ビル（目印） */
        for (int i = 0; i < 40; i++) {
            float bx = ((i * 73) % 50 - 25) * 20.0f + 10.0f;
            float bz = ((i * 131) % 50 - 25) * 20.0f + 10.0f;
            if (fabsf(bx) < 30 && fabsf(bz) < 30) continue;
            ScePspFVector3 bp = {bx, 0, bz};
            ScePspFVector3 bs = {8.0f + (i % 4) * 2, 6.0f + (i % 7) * 4, 8.0f + (i % 3) * 3};
            sceGumLoadIdentity();
            sceGumTranslate(&bp);
            sceGumScale(&bs);
            sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                            36, 0, bldbox);
        }

        /* 自車 */
        ScePspFVector3 cp = {px, 0, pz};
        ScePspFVector3 cs = {car->wid, car->hei, car->len};
        sceGumLoadIdentity();
        sceGumTranslate(&cp);
        sceGumRotateY(heading);
        sceGumScale(&cs);
        sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                        36, 0, carbox);

        /* ---- 2D：左下ミニマップ ---- */
        sceGuDisable(GU_DEPTH_TEST);
        sceGuEnable(GU_BLEND);
        rect(4, SCR_H - 94, 90, 90, 0xB0202020);
        sceGuDisable(GU_BLEND);
        int mx = 4 + 45 + (int)(px * 0.09f);
        int my = SCR_H - 94 + 45 - (int)(pz * 0.09f);
        int fx = mx + (int)(sinf(heading) * 6);
        int fy = my - (int)(cosf(heading) * 6);
        rect(fx - 1, fy - 1, 3, 3, RGB(255, 255, 255));
        rect(mx - 2, my - 2, 5, 5, RGB(255, 40, 40));

        /* 速度バー（右下） */
        int bw = (int)(fabsf(speed) / top * 100.0f);
        rect(SCR_W - 110, SCR_H - 16, 102, 10, RGB(30, 30, 30));
        rect(SCR_W - 109, SCR_H - 15, bw, 8, RGB(255, 200, 0));

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    return 0;
}