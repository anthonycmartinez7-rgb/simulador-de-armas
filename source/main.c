// Taller B-N - ensamblaje de piezas en la mesa de trabajo (Wii homebrew)
// Todo en blanco, negro y grises. Las piezas se dibujan con rectangulos (sin imagenes).
//
// Controles:
//   Wiimote (puntero): A = agarrar/arrastrar, B = girar, 1 = mostrar/ocultar plano
//   Nunchuk: stick mueve el cursor, Z = agarrar, C = girar
//   Classic: stick o cruceta, A = agarrar, B = girar, Y = plano
//   HOME = volver al menu

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SW 640
#define SH 480
#define META_ARMAS 5
#define NUM_PIEZAS 7

#define DEFAULT_FIFO_SIZE (256 * 1024)

// 1 = mostrar mensajes de arranque (solo para diagnosticar), 0 = ocultos
#define DEBUG_ARRANQUE 0

static void step(const char *m) {
#if DEBUG_ARRANQUE
    printf("%s\n", m);
    for (int i = 0; i < 90; i++) VIDEO_WaitVSync();
#else
    (void)m;
    for (int i = 0; i < 15; i++) VIDEO_WaitVSync(); // pausa corta, sin texto
#endif
}

// ------------------------------------------------------------------
//  Video / GX
// ------------------------------------------------------------------
static void *xfb[2] = { NULL, NULL };
static int fb = 0;
static GXRModeObj *rmode = NULL;

static void initVideo(void) {
    VIDEO_Init();
    rmode = VIDEO_GetPreferredMode(NULL);
    xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    console_init(xfb[0], 20, 20, rmode->fbWidth, rmode->xfbHeight,
                 rmode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb[fb]);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
    printf("\x1b[2;0H");
    step("1 - video listo");

    void *fifo = memalign(32, DEFAULT_FIFO_SIZE);
    memset(fifo, 0, DEFAULT_FIFO_SIZE);
    GX_Init(fifo, DEFAULT_FIFO_SIZE);
    step("2 - GX_Init listo");

    GXColor bg = { 24, 28, 34, 255 };
    GX_SetCopyClear(bg, 0x00ffffff);

    f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
    u32 xfbHeight = GX_SetDispCopyYScale(yscale);
    GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
    GX_SetDispCopyDst(rmode->fbWidth, xfbHeight);
    GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
    GX_SetFieldMode(rmode->field_rendering,
                    ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    GX_CopyDisp(xfb[fb], GX_TRUE);
    GX_SetDispCopyGamma(GX_GM_1_0);

    // Solo dibujamos formas 2D con color
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetNumChans(1);
    GX_SetNumTexGens(0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

    // Pantalla logica de 640x480
    Mtx44 proj;
    guOrtho(proj, 0, 480, 0, 640, 0, 300);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);
    Mtx mv;
    guMtxIdentity(mv);
    GX_LoadPosMtxImm(mv, GX_PNMTX0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);

    // Transparencia (sombras, brillos)
    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    step("3 - configuracion GX completa");
}

static void present(void) {
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(xfb[fb], GX_TRUE);
    GX_DrawDone();
    fb ^= 1;
    VIDEO_SetNextFramebuffer(xfb[fb]);
    VIDEO_Flush();
    VIDEO_WaitVSync();
}



// ------------------------------------------------------------------
//  Primitivas
// ------------------------------------------------------------------
static GXColor G(int v) { GXColor c = { (u8)v, (u8)v, (u8)v, 255 }; return c; }
static GXColor GA(int v, int a) { GXColor c = { (u8)v, (u8)v, (u8)v, (u8)a }; return c; }
#define C_BLACK G(10)

static void rectG(float x, float y, float w, float h, GXColor top, GXColor bot) {
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2f32(x, y);         GX_Color4u8(top.r, top.g, top.b, top.a);
    GX_Position2f32(x + w, y);     GX_Color4u8(top.r, top.g, top.b, top.a);
    GX_Position2f32(x + w, y + h); GX_Color4u8(bot.r, bot.g, bot.b, bot.a);
    GX_Position2f32(x, y + h);     GX_Color4u8(bot.r, bot.g, bot.b, bot.a);
    GX_End();
}
static void rect(float x, float y, float w, float h, GXColor c) { rectG(x, y, w, h, c, c); }

static void contorno(float x, float y, float w, float h, float t, GXColor c) {
    rect(x, y, w, t, c);
    rect(x, y + h - t, w, t, c);
    rect(x, y, t, h, c);
    rect(x + w - t, y, t, h, c);
}

static void lineQ(float x1, float y1, float x2, float y2, float t, GXColor c) {
    float dx = x2 - x1, dy = y2 - y1;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.001f) return;
    float nx = -dy / len * t / 2, ny = dx / len * t / 2;
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2f32(x1 + nx, y1 + ny); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x2 + nx, y2 + ny); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x2 - nx, y2 - ny); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x1 - nx, y1 - ny); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_End();
}

static void disco(float cx, float cy, float r, GXColor c) {
    int n = 20 + (int)(r * 0.8f);
    if (n > 60) n = 60;
    GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, n + 2);
    GX_Position2f32(cx, cy); GX_Color4u8(c.r, c.g, c.b, c.a);
    for (int i = 0; i <= n; i++) {
        float a = 2.0f * (float)M_PI * i / n;
        GX_Position2f32(cx + cosf(a) * r, cy + sinf(a) * r);
        GX_Color4u8(c.r, c.g, c.b, c.a);
    }
    GX_End();
}

// Fuente 5x7: A-Z, 0-9, ':', '-', '!', '>', '<'
static const u8 font[46][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // A
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // B
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, // C
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, // D
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, // E
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // F
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, // G
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // H
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, // I
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, // J
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, // K
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // L
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, // M
    {0x11,0x11,0x19,0x15,0x13,0x11,0x11}, // N
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, // O
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // P
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, // Q
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // R
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, // S
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // T
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, // U
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // V
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, // W
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // X
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, // Y
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // Z
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // 0
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 1
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, // 2
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, // 3
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // 4
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 5
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // 6
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 7
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // 8
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 9
    {0x00,0x04,0x00,0x00,0x00,0x04,0x00}, // :
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, // -
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, // !
    {0x10,0x08,0x04,0x02,0x04,0x08,0x10}, // >
    {0x01,0x02,0x04,0x08,0x04,0x02,0x01}, // <
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, // .
    {0x19,0x19,0x02,0x04,0x08,0x13,0x13}, // %
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, // /
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, // +
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, // ?
};

static int glyphIndex(char ch) {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= '0' && ch <= '9') return 26 + (ch - '0');
    switch (ch) {
        case ':': return 36;
        case '-': return 37;
        case '!': return 38;
        case '>': return 39;
        case '<': return 40;
        case '.': return 41;
        case '%': return 42;
        case '/': return 43;
        case '+': return 44;
        case '?': return 45;
    }
    return -1;
}

static void text(float x, float y, float s, const char *str, GXColor c) {
    for (; *str; str++, x += 6 * s) {
        int g = glyphIndex(*str);
        if (g < 0) continue;
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (font[g][row] & (0x10 >> col))
                    rect(x + col * s, y + row * s, s, s, c);
    }
}

static float textWidth(const char *str, float s) { return strlen(str) * 6 * s - s; }
static void textCenter(float y, float s, const char *str, GXColor c) {
    text(320.0f - textWidth(str, s) / 2.0f, y, s, str, c);
}
static void textS(float x, float y, float s, const char *str, GXColor c) {
    text(x + s * 0.5f, y + s * 0.5f, s, str, C_BLACK);
    text(x, y, s, str, c);
}
static void textCenterS(float y, float s, const char *str, GXColor c) {
    textS(320.0f - textWidth(str, s) / 2.0f, y, s, str, c);
}



// ------------------------------------------------------------------
//  Piezas: cada una es una lista de rectangulos (arte del original)
// ------------------------------------------------------------------
enum { P_CERROJO, P_CARGADOR, P_REC_INF, P_REC_SUP, P_CANON, P_CULATA, P_MIRA };

static const char *NOMBRES[NUM_PIEZAS] = {
    "CERROJO", "CARGADOR", "RECEPTOR INFERIOR", "RECEPTOR SUPERIOR", "CANON", "CULATA", "MIRA"
};

typedef struct { short x, y, w, h; u8 v; } Op;

typedef struct {
    int tex_w, tex_h;     // medidas del dibujo original
    int draw_w, draw_h;   // medidas en pantalla
    int x, y;             // posicion
    int rot;              // 0 = horizontal, 1 = vertical
    int acoplada;         // 1 = encajada
    int flash;            // destello al encajar
    Op ops[420];
    int nops;
} Pieza;

static Pieza piezas[NUM_PIEZAS];

static void FillRectI8(Pieza *p, int x, int y, int rw, int rh, u8 val) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + rw > p->tex_w ? p->tex_w : x + rw;
    int y1 = y + rh > p->tex_h ? p->tex_h : y + rh;
    if (x1 <= x0 || y1 <= y0 || p->nops >= 420) return;
    Op *o = &p->ops[p->nops++];
    o->x = (short)x0; o->y = (short)y0; o->w = (short)(x1 - x0); o->h = (short)(y1 - y0); o->v = val;
}
static void SetPx(Pieza *p, int x, int y, u8 val) { FillRectI8(p, x, y, 1, 1, val); }
static void BorderI8(Pieza *p, int x, int y, int rw, int rh, int t, u8 val) {
    FillRectI8(p, x, y, rw, t, val);
    FillRectI8(p, x, y + rh - t, rw, t, val);
    FillRectI8(p, x, y, t, rh, val);
    FillRectI8(p, x + rw - t, y, t, rh, val);
}

static void Init(Pieza *p, int tw, int th, int dw, int dh) {
    memset(p, 0, sizeof(*p));
    p->tex_w = tw; p->tex_h = th; p->draw_w = dw; p->draw_h = dh;
}

static void GenerarPiezas(void) {
    Pieza *P;
    int w, h;

    // 0: Cerrojo / mecanismo interno
    P = &piezas[P_CERROJO]; Init(P, 96, 24, 48, 12); w = 96; h = 24;
    FillRectI8(P, 2, 4, w - 4, h - 8, 120);
    FillRectI8(P, 2, 4, w - 4, 3, 225);
    FillRectI8(P, 2, h - 7, w - 4, 3, 55);
    BorderI8(P, 2, 4, w - 4, h - 8, 2, 245);
    for (int x = 16; x <= 74; x += 8) FillRectI8(P, x, 7, 3, 10, 210);
    FillRectI8(P, w - 12, 2, 8, 20, 185);

    // 1: Cargador interno / inferior
    P = &piezas[P_CARGADOR]; Init(P, 44, 56, 22, 28); w = 44; h = 56;
    FillRectI8(P, 4, 2, w - 8, h - 4, 85);
    FillRectI8(P, 4, 2, 4, h - 4, 195);
    FillRectI8(P, w - 8, 2, 4, h - 4, 45);
    BorderI8(P, 4, 2, w - 8, h - 4, 2, 245);
    for (int y = 10; y <= 42; y += 8) FillRectI8(P, 10, y, w - 20, 3, 165);
    FillRectI8(P, 2, h - 8, w - 4, 6, 215);

    // 2: Receptor inferior
    P = &piezas[P_REC_INF]; Init(P, 192, 64, 96, 32); w = 192; h = 64;
    FillRectI8(P, 4, 4, w - 8, 32, 95);
    FillRectI8(P, 4, 4, w - 8, 6, 190);
    FillRectI8(P, 4, 30, w - 8, 6, 42);
    BorderI8(P, 4, 4, w - 8, 32, 2, 245);
    for (int i = 0; i < 24; i++) {
        int gx = 44 - (i / 3), gy = 36 + i;
        FillRectI8(P, gx, gy, 24, 1, (i % 2 == 0) ? 145 : 70);
        SetPx(P, gx, gy, 235);
        SetPx(P, gx + 23, gy, 215);
    }
    FillRectI8(P, 38, 58, 24, 4, 225);
    FillRectI8(P, 72, 36, 36, 20, 30);
    BorderI8(P, 72, 36, 36, 20, 2, 220);
    FillRectI8(P, 86, 40, 5, 12, 245);
    FillRectI8(P, 22, 14, 8, 8, 240);
    FillRectI8(P, 162, 14, 8, 8, 240);

    // 3: Receptor superior
    P = &piezas[P_REC_SUP]; Init(P, 192, 40, 96, 20); w = 192; h = 40;
    FillRectI8(P, 4, 8, w - 8, h - 12, 115);
    FillRectI8(P, 4, 8, w - 8, 4, 215);
    FillRectI8(P, 4, h - 8, w - 8, 4, 48);
    BorderI8(P, 4, 8, w - 8, h - 12, 2, 245);
    for (int x = 24; x <= 160; x += 12) FillRectI8(P, x, 2, 6, 6, 225);
    FillRectI8(P, 76, 16, 44, 16, 28);
    BorderI8(P, 76, 16, 44, 16, 2, 195);
    FillRectI8(P, 84, 22, 28, 4, 160);

    // 4: Canon
    P = &piezas[P_CANON]; Init(P, 168, 32, 84, 16); w = 168; h = 32;
    FillRectI8(P, 0, 8, w - 20, 16, 105);
    FillRectI8(P, 0, 8, w - 20, 4, 225);
    FillRectI8(P, 0, 20, w - 20, 4, 45);
    FillRectI8(P, 4, 14, w - 28, 4, 175);
    FillRectI8(P, 36, 4, 8, 24, 185);
    BorderI8(P, 36, 4, 8, 24, 2, 245);
    FillRectI8(P, 104, 4, 8, 24, 185);
    BorderI8(P, 104, 4, 8, 24, 2, 245);
    FillRectI8(P, w - 20, 4, 20, 24, 80);
    BorderI8(P, w - 20, 4, 20, 24, 2, 245);
    FillRectI8(P, w - 10, 8, 6, 6, 20);
    FillRectI8(P, w - 10, 18, 6, 6, 20);

    // 5: Culata
    P = &piezas[P_CULATA]; Init(P, 128, 72, 64, 36); w = 128; h = 72;
    FillRectI8(P, w - 16, 4, 14, 64, 150);
    BorderI8(P, w - 16, 4, 14, 64, 2, 245);
    FillRectI8(P, 4, 12, w - 18, 10, 110);
    FillRectI8(P, 4, 12, w - 18, 2, 230);
    BorderI8(P, 4, 12, w - 18, 10, 2, 210);
    for (int x = 4; x < w - 16; x += 2) {      // diagonal del apoyo (cada 2 px: mismo aspecto, menos rectangulos)
        int y = 40 + ((x - 4) * 20) / (w - 20);
        FillRectI8(P, x, y, 4, 8, 130);
        SetPx(P, x, y, 225);
    }
    FillRectI8(P, 56, 22, 8, 36, 165);
    BorderI8(P, 56, 22, 8, 36, 2, 240);

    // 6: Mira
    P = &piezas[P_MIRA]; Init(P, 72, 44, 36, 22); w = 72; h = 44;
    FillRectI8(P, 8, h - 8, w - 16, 6, 175);
    FillRectI8(P, 16, 24, 6, 14, 135);
    FillRectI8(P, w - 22, 24, 6, 14, 135);
    FillRectI8(P, 4, 6, w - 8, 20, 95);
    FillRectI8(P, 4, 6, w - 8, 4, 220);
    BorderI8(P, 4, 6, w - 8, 20, 2, 245);
    FillRectI8(P, 28, 10, 16, 12, 195);
    FillRectI8(P, 32, 14, 8, 4, 25);
}

static void GetPiezaSize(const Pieza *p, int *ow, int *oh) {
    if (p->rot) { *ow = p->draw_h; *oh = p->draw_w; }
    else        { *ow = p->draw_w; *oh = p->draw_h; }
}

// Posicion exacta de cada pieza respecto al receptor inferior (bx, by)
static void GetPosicionExacta(int idx, int bx, int by, int *ox, int *oy) {
    switch (idx) {
        case P_REC_INF: *ox = bx;       *oy = by;      break;
        case P_CERROJO: *ox = bx + 24;  *oy = by - 10; break;
        case P_CARGADOR:*ox = bx + 56;  *oy = by + 14; break;
        case P_REC_SUP: *ox = bx;       *oy = by - 16; break;
        case P_CANON:   *ox = bx + 94;  *oy = by - 12; break;
        case P_CULATA:  *ox = bx - 62;  *oy = by - 8;  break;
        default:        *ox = bx + 28;  *oy = by - 36; break;   // mira
    }
}

// modo 0 = normal, 1 = sombra, 2 = plano (fantasma). f = escala del conjunto
static void drawPieza(const Pieza *p, int rot, float ox, float oy, float f, int modo) {
    float s = (float)p->draw_w / p->tex_w * f;
    for (int i = 0; i < p->nops; i++) {
        int x = p->ops[i].x, y = p->ops[i].y, w = p->ops[i].w, h = p->ops[i].h;
        if (rot) { int nx = p->tex_h - y - h, ny = x; int nw = h, nh = w; x = nx; y = ny; w = nw; h = nh; }
        float x0 = floorf(ox + x * s + 0.5f), x1 = floorf(ox + (x + w) * s + 0.5f);
        float y0 = floorf(oy + y * s + 0.5f), y1 = floorf(oy + (y + h) * s + 0.5f);
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        GXColor c = (modo == 1) ? G(10) : (modo == 2) ? G(26 + p->ops[i].v * 0.20f) : G(p->ops[i].v);
        rect(x0, y0, x1 - x0, y1 - y0, c);
    }
}

// ------------------------------------------------------------------
//  Estado del juego
// ------------------------------------------------------------------
enum { S_MENU, S_AYUDA, S_JUEGO, S_VICTORIA };
static int estado = S_MENU;
static int opcionMenu = 0;
static int dificultad = 1;                 // 0 facil, 1 normal, 2 dificil
static const char *DIF_NOMBRES[3] = { "FACIL", "NORMAL", "DIFICIL" };

static int baseX, baseY;                   // ancla del receptor inferior
static int agarrada = -1, offX = 0, offY = 0;
static int armasEntregadas = 0;
static int guias = 1;                      // plano de guia visible
static char msg[64] = "";
static int msgT = 0;
static u64 tInicio = 0;
static u32 tiempos[META_ARMAS];
static u32 uiFrame = 0;

static float curX = 320, curY = 240;
static bool irValida = false;

static const int ENTREGA_X = SW - 112 - 24, ENTREGA_Y = (SH - 112) / 2 + 12, ENTREGA_W = 112, ENTREGA_H = 112;

static void setMsg(const char *m) { snprintf(msg, sizeof(msg), "%s", m); msgT = 150; }

static bool completa(void) {
    for (int i = 0; i < NUM_PIEZAS; i++) if (!piezas[i].acoplada) return false;
    return true;
}
static int contarUnidas(void) {
    int n = 0;
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].acoplada) n++;
    return n;
}

// Orden de ensamblaje: base, interior, carcasa y accesorios
static bool requisitos(int i, const char **falta) {
    const char *f = NULL;
    switch (i) {
    case P_CERROJO: case P_CARGADOR: case P_CULATA:
        if (!piezas[P_REC_INF].acoplada) f = "PRIMERO: RECEPTOR INFERIOR";
        break;
    case P_REC_SUP:
        if (!piezas[P_CERROJO].acoplada || !piezas[P_CARGADOR].acoplada) f = "PRIMERO: CERROJO Y CARGADOR";
        break;
    case P_CANON: case P_MIRA:
        if (!piezas[P_REC_SUP].acoplada) f = "PRIMERO: RECEPTOR SUPERIOR";
        break;
    default: break;
    }
    if (falta) *falta = f;
    return f == NULL;
}

static void colocarAcopladas(void) {
    for (int i = 0; i < NUM_PIEZAS; i++) {
        if (!piezas[i].acoplada) continue;
        GetPosicionExacta(i, baseX, baseY, &piezas[i].x, &piezas[i].y);
        piezas[i].rot = 0;
    }
}

static void limitarBase(void) {
    // el arma ocupa desde bx-62 hasta bx+178 y desde by-36 hasta by+42
    if (baseX < 26 + 62) baseX = 26 + 62;
    if (baseX > SW - 26 - 178) baseX = SW - 26 - 178;
    if (baseY < 66 + 36) baseY = 66 + 36;
    if (baseY > SH - 64 - 42) baseY = SH - 64 - 42;
}

static void limitarPieza(Pieza *p) {
    int pw, ph;
    GetPiezaSize(p, &pw, &ph);
    if (p->x < 26) p->x = 26;
    if (p->x > SW - 26 - pw) p->x = SW - 26 - pw;
    if (p->y < 66) p->y = 66;
    if (p->y > SH - 64 - ph) p->y = SH - 64 - ph;
}

static bool solapa(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

static void sortear(void) {
    for (int i = 0; i < NUM_PIEZAS; i++) {
        piezas[i].acoplada = 0;
        piezas[i].flash = 0;
        piezas[i].rot = (dificultad == 0) ? 0 : (rand() % 2);
        int pw, ph;
        GetPiezaSize(&piezas[i], &pw, &ph);
        int x = 30, y = 70;
        for (int intento = 0; intento < 80; intento++) {
            x = 30 + rand() % (SW - 60 - pw);
            y = 68 + rand() % (SH - 140 - ph);
            bool ok = !solapa(x, y, pw, ph, baseX - 70, baseY - 48, 258, 100)
                   && !solapa(x, y, pw, ph, ENTREGA_X - 6, ENTREGA_Y - 6, ENTREGA_W + 12, ENTREGA_H + 12);
            for (int j = 0; j < i && ok; j++) {
                int qw, qh;
                GetPiezaSize(&piezas[j], &qw, &qh);
                if (solapa(x - 4, y - 4, pw + 8, ph + 8, piezas[j].x, piezas[j].y, qw, qh)) ok = false;
            }
            if (ok) break;
        }
        piezas[i].x = x; piezas[i].y = y;
    }
}

static void nuevaArma(void) {
    baseX = SW / 2 - 70;
    baseY = SH / 2 + 14;
    agarrada = -1;
    sortear();
    tInicio = gettime();
    setMsg("ARRASTRA LAS PIEZAS A SU LUGAR");
}

static void iniciarContrato(void) {
    armasEntregadas = 0;
    guias = (dificultad != 2);
    for (int i = 0; i < META_ARMAS; i++) tiempos[i] = 0;
    nuevaArma();
    estado = S_JUEGO;
}

static u32 msActual(void) { return ticks_to_millisecs(gettime() - tInicio); }
static u32 msTotal(void) {
    u32 t = 0;
    for (int i = 0; i < armasEntregadas; i++) t += tiempos[i];
    return t + (estado == S_JUEGO ? msActual() : 0);
}
static void fmtTiempo(char *out, size_t n, u32 ms) {
    unsigned s = (unsigned)(ms / 1000);
    snprintf(out, n, "%02u:%02u", s / 60, s % 60);
}

// ------------------------------------------------------------------
//  Entrada: Wiimote (puntero), Nunchuk o Classic
// ------------------------------------------------------------------
typedef struct { bool agarrar, agarrarMant, girar, plano, confirmar, home, arriba, abajo, izq, der; } Entrada;

#define EXPT_NUNCHUK 1
#define EXPT_CLASSIC 2

static void stickXY(float ang, float mag, float *x, float *y) {
    if (mag < 0.2f) { *x = 0; *y = 0; return; }
    if (mag > 1.0f) mag = 1.0f;
    float r = ang * (float)M_PI / 180.0f;
    *x = sinf(r) * mag;
    *y = -cosf(r) * mag;
}

static void leerEntrada(Entrada *in) {
    WPAD_ScanPads();
    u32 dn = WPAD_ButtonsDown(0), h = WPAD_ButtonsHeld(0);
    u32 type = 0;
    WPAD_Probe(0, &type);
    WPADData *wd = WPAD_Data(0);

    irValida = (wd && wd->ir.valid);
    if (irValida) {
        curX = wd->ir.x; curY = wd->ir.y;
    } else {
        float mx = 0, my = 0;
        if (h & (WPAD_BUTTON_LEFT  | WPAD_CLASSIC_BUTTON_LEFT))  mx -= 1;
        if (h & (WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT)) mx += 1;
        if (h & (WPAD_BUTTON_UP    | WPAD_CLASSIC_BUTTON_UP))    my -= 1;
        if (h & (WPAD_BUTTON_DOWN  | WPAD_CLASSIC_BUTTON_DOWN))  my += 1;
        float sx = 0, sy = 0;
        if (wd && type == EXPT_NUNCHUK) stickXY(wd->exp.nunchuk.js.ang, wd->exp.nunchuk.js.mag, &sx, &sy);
        if (wd && type == EXPT_CLASSIC) stickXY(wd->exp.classic.ljs.ang, wd->exp.classic.ljs.mag, &sx, &sy);
        curX += (mx + sx) * 6.0f;
        curY += (my + sy) * 6.0f;
    }
    if (curX < 0) curX = 0;
    if (curX > SW - 1) curX = SW - 1;
    if (curY < 0) curY = 0;
    if (curY > SH - 1) curY = SH - 1;

    const u32 gA = WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_Z | WPAD_CLASSIC_BUTTON_A;
    const u32 gB = WPAD_BUTTON_B | WPAD_NUNCHUK_BUTTON_C | WPAD_CLASSIC_BUTTON_B;
    in->agarrar = (dn & gA) != 0;
    in->agarrarMant = (h & gA) != 0;
    in->girar = (dn & gB) != 0;
    in->plano = (dn & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_Y)) != 0;
    in->confirmar = (dn & (gA | WPAD_BUTTON_PLUS | WPAD_BUTTON_1)) != 0;
    in->home = (dn & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) != 0;
    in->arriba = (dn & (WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_UP)) != 0;
    in->abajo = (dn & (WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN)) != 0;
    in->izq = (dn & (WPAD_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_LEFT)) != 0;
    in->der = (dn & (WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT)) != 0;
}

// ------------------------------------------------------------------
//  Dibujo
// ------------------------------------------------------------------
static void panel(float x, float y, float w, float h, int top, int bot, int borde, float grosor) {
    rectG(x, y, w, h, G(top), G(bot));
    contorno(x, y, w, h, grosor, G(borde));
}

static void drawMesa(void) {
    rectG(0, 0, SW, SH, G(30), G(16));
    rectG(22, 60, SW - 44, SH - 82, G(50), G(34));
    // vetas de metal cepillado (siempre las mismas)
    for (u32 k = 0; k < 150; k++) {
        u32 h1 = k * 2654435761u, h2 = (k ^ 0x9E3779B9u) * 2246822519u;
        float y = 62 + (float)((h1 >> 8) % (SH - 90));
        float x = 24 + (float)((h2 >> 5) % 260);
        float w = 90 + (float)((h2 >> 17) % 330);
        rect(x, y, w, 1, (k & 1) ? GA(255, 9) : GA(0, 20));
    }
    // cuadricula tenue de plano
    for (int x = 22 + 40; x < SW - 22; x += 40) rect((float)x, 60, 1, SH - 82, GA(255, 6));
    for (int y = 60 + 40; y < SH - 22; y += 40) rect(22, (float)y, SW - 44, 1, GA(255, 6));
    // luz suave arriba y sombra abajo
    rectG(22, 60, SW - 44, 40, GA(255, 14), GA(255, 0));
    rectG(22, SH - 80, SW - 44, 58, GA(0, 0), GA(0, 60));
    // marco y tornillos
    contorno(18, 18, SW - 36, SH - 36, 3, G(225));
    contorno(22, 60, SW - 44, SH - 82, 1, G(110));
    const float tx[4] = { 34, SW - 34, 34, SW - 34 }, ty[4] = { 72, 72, SH - 34, SH - 34 };
    for (int i = 0; i < 4; i++) {
        disco(tx[i] + 1, ty[i] + 2, 7, GA(0, 90));
        disco(tx[i], ty[i], 6, G(150));
        disco(tx[i], ty[i], 4.5f, G(70));
        lineQ(tx[i] - 3, ty[i] - 3 + (i & 1) * 6, tx[i] + 3, ty[i] + 3 - (i & 1) * 6, 1.4f, G(200));
    }
}

static void drawHud(void) {
    panel(18, 18, SW - 36, 38, 44, 22, 225, 3);
    char a[40], b[40], c[24], t[16];
    snprintf(a, sizeof(a), "ARMA %d/%d", armasEntregadas + (estado == S_JUEGO ? 1 : 0) > META_ARMAS ? META_ARMAS : armasEntregadas + 1, META_ARMAS);
    snprintf(b, sizeof(b), "PIEZAS %d/%d", contarUnidas(), NUM_PIEZAS);
    fmtTiempo(t, sizeof(t), msActual());
    snprintf(c, sizeof(c), "TIEMPO %s", t);
    textS(32, 30, 2, a, G(250));
    textCenterS(30, 2, b, G(235));
    textS(SW - 32 - textWidth(c, 2), 30, 2, c, G(250));
}

static void drawEntrega(bool lista) {
    float x = ENTREGA_X, y = ENTREGA_Y, w = ENTREGA_W, h = ENTREGA_H;
    float pulso = lista ? 0.5f + 0.5f * sinf(uiFrame * 0.12f) : 0;
    rectG(x, y, w, h, G(lista ? 60 + (int)(pulso * 30) : 34), G(lista ? 36 : 22));
    contorno(x, y, w, h, lista ? 4 : 2, G(lista ? 255 : 150));
    // franja de aviso (rayas diagonales)
    rect(x + 2, y + 2, w - 4, 10, G(22));
    for (float xx = x + 4; xx < x + w - 10; xx += 14) lineQ(xx, y + 12, xx + 9, y + 2, 5, G(lista ? 235 : 130));
    textS(x + (w - textWidth("ENTREGA", 2)) / 2, y + 20, 2, "ENTREGA", G(lista ? 255 : 190));
    // flecha hacia abajo
    float cx = x + w / 2, cy = y + 68;
    rect(cx - 6, cy - 14, 12, 18, G(lista ? 245 : 120));
    GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, 3);
    GX_Position2f32(cx - 16, cy + 3);  GX_Color4u8(lista ? 245 : 120, lista ? 245 : 120, lista ? 245 : 120, 255);
    GX_Position2f32(cx + 16, cy + 3);  GX_Color4u8(lista ? 245 : 120, lista ? 245 : 120, lista ? 245 : 120, 255);
    GX_Position2f32(cx, cy + 22);      GX_Color4u8(lista ? 245 : 120, lista ? 245 : 120, lista ? 245 : 120, 255);
    GX_End();
}

static void drawCursor(void) {
    float x = curX, y = curY;
    GXColor w = G(255), k = G(0);
    // cruz con borde negro
    rect(x - 11, y - 3, 22, 6, k); rect(x - 3, y - 11, 6, 22, k);
    rect(x - 10, y - 2, 20, 4, w); rect(x - 2, y - 10, 4, 20, w);
    rect(x - 2, y - 2, 4, 4, k);
    if (!irValida) contorno(x - 13, y - 13, 26, 26, 1, GA(255, 140));
}

static int ordenDibujo(int *ord) {
    int n = 0;
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].acoplada) ord[n++] = i;
    for (int i = 0; i < NUM_PIEZAS; i++) if (!piezas[i].acoplada && i != agarrada) ord[n++] = i;
    if (agarrada >= 0 && !piezas[agarrada].acoplada) ord[n++] = agarrada;
    return n;
}

static int piezaBajoCursor(int margen) {
    int ord[NUM_PIEZAS];
    int n = ordenDibujo(ord);
    for (int k = n - 1; k >= 0; k--) {
        Pieza *p = &piezas[ord[k]];
        int pw, ph;
        GetPiezaSize(p, &pw, &ph);
        if (curX >= p->x - margen && curX <= p->x + pw + margen && curY >= p->y - margen && curY <= p->y + ph + margen)
            return ord[k];
    }
    return -1;
}

static void drawJuego(void) {
    drawMesa();
    drawHud();

    // guias del bastidor
    for (int i = 0; i < NUM_PIEZAS; i++) {
        if (piezas[i].acoplada) continue;
        int ox, oy;
        GetPosicionExacta(i, baseX, baseY, &ox, &oy);
        bool ok = requisitos(i, NULL);
        if (guias) drawPieza(&piezas[i], 0, ox, oy, 1.0f, 2);
        contorno(ox - 1, oy - 1, piezas[i].draw_w + 2, piezas[i].draw_h + 2, 1, G(ok ? 150 : 62));
    }

    bool lista = completa();
    drawEntrega(lista);

    int hover = (agarrada < 0) ? piezaBajoCursor(6) : -1;
    int ord[NUM_PIEZAS];
    int n = ordenDibujo(ord);
    for (int k = 0; k < n; k++) {
        Pieza *p = &piezas[ord[k]];
        int pw, ph;
        GetPiezaSize(p, &pw, &ph);
        bool alzada = (ord[k] == agarrada);
        drawPieza(p, p->rot, p->x + (alzada ? 5 : 3), p->y + (alzada ? 7 : 4), 1.0f, 1);
        drawPieza(p, p->rot, p->x, p->y, 1.0f, 0);
        if (p->flash > 0) contorno(p->x - 3, p->y - 3, pw + 6, ph + 6, 2, G(120 + p->flash * 6));
        else if (ord[k] == hover || alzada) contorno(p->x - 3, p->y - 3, pw + 6, ph + 6, 1, GA(255, 190));
    }

    // mensajes y ayuda
    if (msgT > 0) {
        float w = textWidth(msg, 2) + 24;
        rect(SW / 2 - w / 2, SH - 66, w, 22, GA(0, 200));
        contorno(SW / 2 - w / 2, SH - 66, w, 22, 1, G(190));
        textCenterS(SH - 62, 2, msg, G(255));
    } else if (lista) {
        textCenterS(SH - 62, 2, "ARMA COMPLETA: LLEVALA A LA ZONA DE ENTREGA", G(255));
    }
    textCenterS(SH - 44, 1.5f, "A: AGARRAR   B: GIRAR   1: PLANO   HOME: MENU", G(170));

    // pieza bajo el cursor
    int hp = (agarrada >= 0) ? agarrada : hover;
    if (hp >= 0 && !piezas[hp].acoplada) {
        textS(30, SH - 82, 1.5f, NOMBRES[hp], G(215));
    }
    drawCursor();
}

static void botonMenu(float y, const char *txt, bool sel) {
    float x = 44, w = 320, h = 52;
    rectG(x, y, w, h, G(sel ? 84 : 40), G(sel ? 44 : 22));
    rectG(x, y, w, h / 2, GA(255, sel ? 40 : 18), GA(255, 4));
    contorno(x, y, w, h, sel ? 3 : 2, G(sel ? 250 : 125));
    if (sel) rect(x - 10, y, 6, h, G(250));
    textS(x + 16, y + (h - 14) / 2, 2, txt, G(sel ? 255 : 205));
}

static void drawArmaPreview(float bx, float by, float f) {
    for (int i = 0; i < NUM_PIEZAS; i++) {
        int ox, oy;
        GetPosicionExacta(i, 0, 0, &ox, &oy);
        drawPieza(&piezas[i], 0, bx + ox * f + 3, by + oy * f + 4, f, 1);
    }
    for (int i = 0; i < NUM_PIEZAS; i++) {
        int ox, oy;
        GetPosicionExacta(i, 0, 0, &ox, &oy);
        drawPieza(&piezas[i], 0, bx + ox * f, by + oy * f, f, 0);
    }
}

static void fondoPantalla(void) {
    rectG(0, 0, SW, SH, G(28), G(14));
    for (int i = 0; i < 16; i++) rect((float)(i * 40), 0, 40, SH, (i & 1) ? GA(255, 5) : GA(0, 10));
    contorno(18, 18, SW - 36, SH - 36, 3, G(225));
    contorno(24, 24, SW - 48, SH - 48, 1, G(125));
}

static void drawMenu(void) {
    fondoPantalla();
    panel(36, 40, SW - 72, 70, 52, 26, 215, 2);
    textS(52, 52, 3, "TALLER MECANICO B-N", G(250));
    textS(52, 84, 2, "MESA DE ENSAMBLAJE // META: 5 ARMAS", G(175));

    char dif[40];
    snprintf(dif, sizeof(dif), "02. DIFICULTAD: %s", DIF_NOMBRES[dificultad]);
    botonMenu(135, "01. JUGAR", opcionMenu == 0);
    botonMenu(200, dif, opcionMenu == 1);
    botonMenu(265, "03. COMO JUGAR", opcionMenu == 2);
    botonMenu(330, "04. SALIR", opcionMenu == 3);

    // ficha tecnica con el arma armada
    float px = 394, py = 132, pw = 222, ph = 252;
    panel(px, py, pw, ph, 36, 20, 180, 2);
    textS(px + 14, py + 10, 2, "FICHA TECNICA", G(235));
    rect(px + 14, py + 30, pw - 28, 2, G(140));
    drawArmaPreview(px + 62, py + 100, 0.85f);
    textS(px + 14, py + 156, 1.5f, "PIEZAS: 07", G(215));
    textS(px + 14, py + 172, 1.5f, "ENTREGAS: 5", G(215));
    char l[40];
    snprintf(l, sizeof(l), "DIFICULTAD: %s", DIF_NOMBRES[dificultad]);
    textS(px + 14, py + 188, 1.5f, l, G(215));
    textS(px + 14, py + 204, 1.5f, dificultad == 0 ? "PIEZAS SIN GIRAR" : "PIEZAS GIRADAS", G(175));
    textS(px + 14, py + 220, 1.5f, dificultad == 2 ? "SIN PLANO DE GUIA" : "CON PLANO DE GUIA", G(175));

    textCenterS(SH - 62, 2, "APUNTA Y PULSA A PARA ELEGIR", G(215));
    textCenterS(SH - 44, 1.5f, "CRUCETA O PUNTERO: ELEGIR   HOME: SALIR", G(150));
    drawCursor();
}

static void drawAyuda(void) {
    fondoPantalla();
    panel(36, 40, SW - 72, 56, 52, 26, 215, 2);
    textS(52, 56, 3, "COMO JUGAR", G(250));
    static const char *L[] = {
        "MANTEN A SOBRE UNA PIEZA Y ARRASTRALA",
        "B GIRA LA PIEZA: SOLO ENCAJA EN HORIZONTAL",
        "1 MUESTRA U OCULTA EL PLANO DE GUIA",
        "ORDEN: BASE, INTERIOR, CARCASA, ACCESORIOS",
        "CON EL ARMA COMPLETA, LLEVALA A ENTREGA",
        "ARRASTRAR UNA PIEZA ENCAJADA MUEVE TODA",
        "NUNCHUK: STICK MUEVE, Z AGARRA, C GIRA",
        "CLASSIC: STICK, A AGARRA, B GIRA, Y PLANO",
        "SIN PUNTERO: LA CRUCETA MUEVE EL CURSOR",
    };
    for (int i = 0; i < 9; i++) {
        rect(52, 122 + i * 30, 6, 6, G(210));
        textS(70, 118 + i * 30, 2, L[i], G(i < 6 ? 235 : 185));
    }
    textCenterS(SH - 62, 2, "A / B / 1: VOLVER", G(215));
    drawCursor();
}

static void drawVictoria(void) {
    fondoPantalla();
    panel(36, 40, SW - 72, 80, 56, 28, 235, 3);
    textCenterS(52, 3, "CONTRATO COMPLETADO", G(255));
    textCenterS(88, 2, "5/5 ARMAS ENSAMBLADAS Y ENTREGADAS", G(205));

    panel(60, 140, 330, 230, 36, 20, 190, 2);
    textS(76, 152, 2, "TIEMPOS", G(235));
    rect(76, 174, 298, 2, G(140));
    for (int i = 0; i < META_ARMAS; i++) {
        char t[16], l[32];
        fmtTiempo(t, sizeof(t), tiempos[i]);
        snprintf(l, sizeof(l), "ARMA %d   %s", i + 1, t);
        textS(76, 188 + i * 24, 2, l, G(215));
    }
    char t[16], l[40];
    fmtTiempo(t, sizeof(t), msTotal());
    rect(76, 312, 298, 2, G(140));
    snprintf(l, sizeof(l), "TOTAL     %s", t);
    textS(76, 326, 2, l, G(255));

    unsigned seg = (unsigned)(msTotal() / 1000);
    const char *rango = (seg <= 120) ? "S" : (seg <= 200) ? "A" : (seg <= 320) ? "B" : "C";
    panel(420, 140, 180, 230, 36, 20, 190, 2);
    textCenterS(152, 2, "RANGO", G(235));
    {   // letra grande centrada en el panel de la derecha
        float s = 14, w = textWidth(rango, s);
        textS(510 - w / 2, 200, s, rango, G(255));
    }
    snprintf(l, sizeof(l), "DIF: %s", DIF_NOMBRES[dificultad]);
    textS(510 - textWidth(l, 1.5f) / 2, 330, 1.5f, l, G(185));

    textCenterS(SH - 78, 2, "A / +: NUEVO CONTRATO DE 5 ARMAS", G(255));
    textCenterS(SH - 54, 2, "B: VOLVER AL MENU PRINCIPAL", G(185));
    drawCursor();
}

// ------------------------------------------------------------------
//  Logica
// ------------------------------------------------------------------
static bool enRect(float x, float y, float w, float h) {
    return curX >= x && curX <= x + w && curY >= y && curY <= y + h;
}

static void actualizarMenu(const Entrada *in) {
    if (in->arriba && opcionMenu > 0) opcionMenu--;
    if (in->abajo && opcionMenu < 3) opcionMenu++;
    if (irValida) {
        for (int i = 0; i < 4; i++)
            if (enRect(44, 135 + i * 65, 320, 52)) opcionMenu = i;
    }
    if (in->home) exit(0);
    if (in->confirmar || in->izq || in->der) {
        if (opcionMenu == 0 && in->confirmar) iniciarContrato();
        else if (opcionMenu == 1) dificultad = (dificultad + (in->izq ? 2 : 1)) % 3;
        else if (opcionMenu == 2 && in->confirmar) estado = S_AYUDA;
        else if (opcionMenu == 3 && in->confirmar) exit(0);
    }
}

static void actualizarJuego(const Entrada *in) {
    uiFrame++;
    if (msgT > 0) msgT--;
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].flash > 0) piezas[i].flash--;

    if (in->home) { estado = S_MENU; return; }
    if (in->plano) guias = !guias;

    // girar la pieza agarrada o la que esta bajo el cursor (alrededor de su centro)
    if (in->girar) {
        int i = (agarrada >= 0) ? agarrada : piezaBajoCursor(6);
        if (i >= 0 && !piezas[i].acoplada) {
            int w0, h0, w1, h1;
            GetPiezaSize(&piezas[i], &w0, &h0);
            piezas[i].rot = !piezas[i].rot;
            GetPiezaSize(&piezas[i], &w1, &h1);
            piezas[i].x += (w0 - w1) / 2;
            piezas[i].y += (h0 - h1) / 2;
            limitarPieza(&piezas[i]);
            if (i == agarrada) { offX = (int)curX - piezas[i].x; offY = (int)curY - piezas[i].y; }
        }
    }

    if (in->agarrar && agarrada < 0) {
        int i = piezaBajoCursor(6);
        if (i >= 0) {
            agarrada = i;
            offX = (int)curX - piezas[i].x;
            offY = (int)curY - piezas[i].y;
        }
    }

    if (agarrada >= 0 && in->agarrarMant) {
        Pieza *p = &piezas[agarrada];
        int dx = ((int)curX - offX) - p->x;
        int dy = ((int)curY - offY) - p->y;
        if (p->acoplada) {                     // mover toda el arma
            baseX += dx; baseY += dy;
            limitarBase();
            colocarAcopladas();
        } else {
            p->x += dx; p->y += dy;
            limitarPieza(p);
            int ox, oy;
            GetPosicionExacta(agarrada, baseX, baseY, &ox, &oy);
            if (abs(p->x - ox) <= 18 && abs(p->y - oy) <= 18) {
                const char *falta = NULL;
                if (p->rot != 0) {
                    setMsg("GIRA LA PIEZA CON B");
                } else if (!requisitos(agarrada, &falta)) {
                    setMsg(falta);
                } else {
                    p->x = ox; p->y = oy;
                    p->acoplada = 1;
                    p->flash = 14;
                    agarrada = -1;
                    if (completa()) setMsg("ARMA COMPLETA!");
                    else setMsg("PIEZA ENCAJADA");
                }
            }
        }
    } else if (agarrada >= 0 && !in->agarrarMant) {
        if (completa()) {
            Pieza *p = &piezas[agarrada];
            int pw, ph;
            GetPiezaSize(p, &pw, &ph);
            int cx = p->x + pw / 2, cy = p->y + ph / 2;
            if (cx >= ENTREGA_X && cx <= ENTREGA_X + ENTREGA_W && cy >= ENTREGA_Y && cy <= ENTREGA_Y + ENTREGA_H) {
                tiempos[armasEntregadas] = msActual();
                armasEntregadas++;
                agarrada = -1;
                if (armasEntregadas >= META_ARMAS) estado = S_VICTORIA;
                else nuevaArma();
                return;
            }
        }
        agarrada = -1;
    }
}

int main(void) {
    initVideo();

    WPAD_Init();
    step("4 - WPAD_Init listo");
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, SW, SH);
    step("5 - puntero listo");

    GenerarPiezas();
    srand((unsigned)gettime());

    int frames = 0;
    Entrada in;
    while (1) {
        leerEntrada(&in);
        frames++;
        if (frames < 45) { memset(&in, 0, sizeof(in)); }   // ignora el boton con el que se abrio el juego
        uiFrame++;

        switch (estado) {
        case S_MENU:
            actualizarMenu(&in);
            if (estado == S_MENU) drawMenu(); else if (estado == S_AYUDA) drawAyuda(); else drawJuego();
            break;
        case S_AYUDA:
            if (in.confirmar || in.girar || in.home || in.plano) estado = S_MENU;
            drawAyuda();
            break;
        case S_JUEGO:
            actualizarJuego(&in);
            if (estado == S_JUEGO) drawJuego(); else if (estado == S_MENU) drawMenu(); else drawVictoria();
            break;
        case S_VICTORIA:
            if (in.confirmar) iniciarContrato();
            else if (in.girar || in.home) estado = S_MENU;
            if (estado == S_VICTORIA) drawVictoria(); else if (estado == S_MENU) drawMenu(); else drawJuego();
            break;
        }
        present();
    }
    return 0;
}
