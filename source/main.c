// Taller B-N - ensamblaje de armas + combate (Wii homebrew)
// Todo en blanco, negro y grises. Las piezas se dibujan con rectangulos (sin imagenes).
//
// TALLER
//   Wiimote (puntero): A = agarrar/arrastrar, B = girar, 1 = mostrar/ocultar plano
//   Nunchuk: stick mueve el cursor, Z = agarrar, C = girar
//   Classic: stick mueve el cursor, A = agarrar, B = girar, Y = plano
// COMBATE
//   Wiimote: puntero apunta, B = disparar (mantener = automatico), A = recargar
//   Nunchuk: stick mueve la mira, Z = disparar, C = recargar
//   Classic: stick mueve la mira, A o ZR = disparar, X = recargar
// HOME = volver al menu (en el menu: salir)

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

// Cuadrilatero libre (para sombras proyectadas)
static void quad(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, GXColor c) {
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2f32(x1, y1); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x2, y2); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x3, y3); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x4, y4); GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_End();
}

// Sombra suave: elipse negra, opaca en el centro y transparente en el borde
static void sombraSuave(float cx, float cy, float rx, float ry, int alpha) {
    const int n = 28;
    GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, n + 2);
    GX_Position2f32(cx, cy); GX_Color4u8(0, 0, 0, (u8)alpha);
    for (int i = 0; i <= n; i++) {
        float a = 2.0f * (float)M_PI * i / n;
        GX_Position2f32(cx + cosf(a) * rx, cy + sinf(a) * ry);
        GX_Color4u8(0, 0, 0, 0);
    }
    GX_End();
}

// Panel con sombra paralela
static void panel(float x, float y, float w, float h, GXColor top, GXColor bot, GXColor borde) {
    rect(x + 4, y + 5, w, h, GA(0, 110));
    rectG(x, y, w, h, top, bot);
    contorno(x, y, w, h, 2, borde);
}

// Fuente 5x7: A-Z, 0-9, ':', '-', '!', '>', '<', '.', '%', '/', '+', '?'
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
//  Piezas: cada una es una lista de rectangulos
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
    for (int x = 4; x < w - 16; x += 2) {      // diagonal del apoyo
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

// Orden de dibujo del fusil completo
static const int ORDEN_FUSIL[NUM_PIEZAS] = { P_CULATA, P_REC_INF, P_CARGADOR, P_CERROJO, P_REC_SUP, P_CANON, P_MIRA };

// Fusil completo en posicion (gx,gy) = ancla del receptor inferior, escala f
static void dibujarFusil(float gx, float gy, float f, int modo) {
    for (int k = 0; k < NUM_PIEZAS; k++) {
        int ox, oy;
        GetPosicionExacta(ORDEN_FUSIL[k], 0, 0, &ox, &oy);
        drawPieza(&piezas[ORDEN_FUSIL[k]], 0, gx + ox * f, gy + oy * f, f, modo);
    }
}

// ------------------------------------------------------------------
//  Estado del juego
// ------------------------------------------------------------------
enum { S_MENU, S_AYUDA, S_JUEGO, S_VICTORIA, S_COMBATE };
static int estado = S_MENU;
static int opcionMenu = 0;
static int dificultad = 1;                 // 0 facil, 1 normal, 2 dificil
static const char *DIF_NOMBRES[3] = { "FACIL", "NORMAL", "DIFICIL" };

#define BASE_X0 210
#define BASE_Y0 262

static int baseX = BASE_X0, baseY = BASE_Y0;   // ancla del receptor inferior
static int agarrada = -1, offX = 0, offY = 0;  // -1 nada, 0..6 pieza, 100 = arma completa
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
static bool req
