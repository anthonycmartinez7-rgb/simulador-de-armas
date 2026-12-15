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

static bool dentro(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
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
            bool ok = !solapa(x, y, pw, ph, baseX - 70, baseY - 44, 256, 94)
                   && !solapa(x, y, pw, ph, ENTREGA_X - 8, ENTREGA_Y - 8, ENTREGA_W + 16, ENTREGA_H + 16);
            for (int j = 0; ok && j < i; j++) {
                int qw, qh;
                GetPiezaSize(&piezas[j], &qw, &qh);
                if (solapa(x, y, pw, ph, piezas[j].x - 4, piezas[j].y - 4, qw + 8, qh + 8)) ok = false;
            }
            if (ok) break;
        }
        piezas[i].x = x;
        piezas[i].y = y;
    }
}

static void iniciarTaller(void) {
    armasEntregadas = 0;
    agarrada = -1;
    baseX = BASE_X0; baseY = BASE_Y0;
    memset(tiempos, 0, sizeof(tiempos));
    sortear();
    tInicio = gettime();
    msg[0] = 0; msgT = 0;
    setMsg("ARMA LAS 7 PIEZAS EN EL BANCO");
    estado = S_JUEGO;
}

static u32 tiempoActual(void) { return (u32)ticks_to_millisecs(gettime() - tInicio); }

static void fmtTiempo(char *out, size_t n, u32 ms) {
    snprintf(out, n, "%u.%u S", (unsigned)(ms / 1000), (unsigned)((ms % 1000) / 100));
}

static void entregarArma(void) {
    tiempos[armasEntregadas] = tiempoActual();
    armasEntregadas++;
    if (armasEntregadas >= META_ARMAS) { estado = S_VICTORIA; return; }
    baseX = BASE_X0; baseY = BASE_Y0;
    sortear();
    tInicio = gettime();
    setMsg("ARMA ENTREGADA! SIGUE CON LA PROXIMA");
}

// ------------------------------------------------------------------
//  Entrada unificada (Wiimote / Nunchuk / Classic)
// ------------------------------------------------------------------
static int inA, inAHeld, inB, inOne, inHome, inUp, inDn, inLf, inRt, inFire, inReload;
static float stX, stY;

static void leerEntrada(void) {
    u32 d = WPAD_ButtonsDown(0), h = WPAD_ButtonsHeld(0);
    WPADData *wd = WPAD_Data(0);
    const u32 mA = WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_Z | WPAD_CLASSIC_BUTTON_A;
    const u32 mB = WPAD_BUTTON_B | WPAD_NUNCHUK_BUTTON_C | WPAD_CLASSIC_BUTTON_B;

    inA     = (d & mA) != 0;
    inAHeld = (h & mA) != 0;
    inB     = (d & mB) != 0;
    inOne   = (d & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_Y)) != 0;
    inHome  = (d & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) != 0;
    inUp    = (d & (WPAD_BUTTON_UP    | WPAD_CLASSIC_BUTTON_UP)) != 0;
    inDn    = (d & (WPAD_BUTTON_DOWN  | WPAD_CLASSIC_BUTTON_DOWN)) != 0;
    inLf    = (d & (WPAD_BUTTON_LEFT  | WPAD_CLASSIC_BUTTON_LEFT)) != 0;
    inRt    = (d & (WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT)) != 0;
    inFire  = (h & (WPAD_BUTTON_B | WPAD_NUNCHUK_BUTTON_Z | WPAD_CLASSIC_BUTTON_A | WPAD_CLASSIC_BUTTON_ZR)) != 0;
    inReload = (d & (WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_C | WPAD_CLASSIC_BUTTON_X)) != 0;

    stX = 0; stY = 0;
    joystick_t *js = NULL;
    if (wd->exp.type == WPAD_EXP_NUNCHUK) js = &wd->exp.nunchuk.js;
    else if (wd->exp.type == WPAD_EXP_CLASSIC) js = &wd->exp.classic.ljs;
    if (js && js->mag > 0.15f) {
        stX = sinf(js->ang * (float)M_PI / 180.0f) * js->mag;
        stY = -cosf(js->ang * (float)M_PI / 180.0f) * js->mag;
    }

    irValida = wd->ir.valid != 0;
    if (irValida) { curX = wd->ir.x; curY = wd->ir.y; }
    else          { curX += stX * 8.0f; curY += stY * 8.0f; }
    if (curX < 0) curX = 0;
    if (curX > SW - 1) curX = SW - 1;
    if (curY < 0) curY = 0;
    if (curY > SH - 1) curY = SH - 1;
}

static void dibujarCursor(bool agarrando) {
    sombraSuave(curX + 3, curY + 6, 11, 6, 150);
    disco(curX, curY, 10, G(10));
    disco(curX, curY, 8, G(240));
    disco(curX, curY, 4, agarrando ? G(240) : G(25));
}

// ------------------------------------------------------------------
//  TALLER: logica
// ------------------------------------------------------------------
static void soltarPieza(int i) {
    Pieza *p = &piezas[i];
    int ex, ey;
    GetPosicionExacta(i, baseX, baseY, &ex, &ey);
    int tol = (dificultad == 0) ? 26 : (dificultad == 1) ? 18 : 11;
    int dx = abs(p->x - ex), dy = abs(p->y - ey);
    if (dx > tol * 2 || dy > tol * 2) return;           // lejos: simplemente se suelta

    const char *falta = NULL;
    if (!requisitos(i, &falta)) { setMsg(falta); return; }
    if (p->rot != 0) { setMsg("GIRA LA PIEZA CON B"); return; }
    if (dx > tol || dy > tol) { setMsg("ACERCATE MAS A LA POSICION"); return; }

    p->acoplada = 1;
    p->flash = 18;
    p->x = ex; p->y = ey;
    if (completa()) setMsg("ARMA LISTA! LLEVALA A ENTREGA");
    else setMsg("ENCAJADA!");
}

static void tallerUpdate(void) {
    if (msgT > 0) msgT--;
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].flash > 0) piezas[i].flash--;

    if (inHome) { agarrada = -1; estado = S_MENU; return; }
    if (inOne) guias ^= 1;

    if (agarrada < 0) {
        if (!inA) return;
        if (completa()) {
            if (dentro(curX, curY, baseX - 62, baseY - 36, 240, 78)) {
                agarrada = 100; offX = (int)curX - baseX; offY = (int)curY - baseY;
            }
        } else {
            for (int i = NUM_PIEZAS - 1; i >= 0; i--) {
                Pieza *p = &piezas[i];
                if (p->acoplada) continue;
                int pw, ph;
                GetPiezaSize(p, &pw, &ph);
                if (dentro(curX, curY, p->x, p->y, pw, ph)) {
                    agarrada = i; offX = (int)curX - p->x; offY = (int)curY - p->y;
                    break;
                }
            }
        }
        return;
    }

    if (agarrada == 100) {                              // arrastrando el arma completa
        baseX = (int)curX - offX; baseY = (int)curY - offY;
        limitarBase();
        colocarAcopladas();
        if (!inAHeld) {
            agarrada = -1;
            if (solapa(baseX - 62, baseY - 36, 240, 78, ENTREGA_X, ENTREGA_Y, ENTREGA_W, ENTREGA_H))
                entregarArma();
        }
        return;
    }

    Pieza *p = &piezas[agarrada];                       // arrastrando una pieza
    if (inB) {
        p->rot ^= 1;
        int pw, ph;
        GetPiezaSize(p, &pw, &ph);
        offX = pw / 2; offY = ph / 2;
    }
    p->x = (int)curX - offX;
    p->y = (int)curY - offY;
    limitarPieza(p);
    if (!inAHeld) {
        int i = agarrada;
        agarrada = -1;
        soltarPieza(i);
    }
}

// ------------------------------------------------------------------
//  TALLER: dibujo
// ------------------------------------------------------------------
static void dibujarPiezaSombreada(const Pieza *p, int dx, int dy) {
    drawPieza(p, p->rot, p->x + dx, p->y + dy, 1.0f, 1);
    drawPieza(p, p->rot, p->x, p->y, 1.0f, 0);
}

static void tallerDraw(void) {
    char b[64];

    // mesa de trabajo
    rectG(0, 0, SW, SH, G(66), G(34));
    for (int x = 0; x < SW; x += 40) rect(x, 56, 1, SH - 112, GA(255, 12));
    for (int y = 56; y < SH - 56; y += 40) rect(0, y, SW, 1, GA(255, 12));

    // banco de ensamble (zona fija)
    rect(BASE_X0 - 70, BASE_Y0 - 44, 256, 94, GA(0, 70));
    contorno(BASE_X0 - 70, BASE_Y0 - 44, 256, 94, 2, GA(255, 60));
    text(BASE_X0 - 64, BASE_Y0 + 56, 2, "BANCO DE ENSAMBLE", G(110));

    // zona de entrega
    float pulso = completa() ? 0.5f + 0.5f * sinf(uiFrame * 0.15f) : 0.0f;
    panel(ENTREGA_X, ENTREGA_Y, ENTREGA_W, ENTREGA_H, G(40), G(20), G(110 + (int)(pulso * 135)));
    dibujarFusil(ENTREGA_X + 33, ENTREGA_Y + 62, 0.4f, 2);
    text(ENTREGA_X + (ENTREGA_W - textWidth("ENTREGA", 2)) / 2, ENTREGA_Y + 10, 2, "ENTREGA", G(200));
    text(ENTREGA_X + (ENTREGA_W - textWidth(">>>", 2)) / 2, ENTREGA_Y + ENTREGA_H - 24, 2, ">>>", G(150 + (int)(pulso * 100)));

    // plano de guia (solo piezas que ya se pueden poner)
    if (guias && !completa()) {
        for (int i = 0; i < NUM_PIEZAS; i++) {
            if (piezas[i].acoplada || !requisitos(i, NULL)) continue;
            int ex, ey;
            GetPosicionExacta(i, baseX, baseY, &ex, &ey);
            drawPieza(&piezas[i], 0, (float)ex, (float)ey, 1.0f, 2);
        }
    }

    // piezas sueltas (con sombra)
    for (int i = 0; i < NUM_PIEZAS; i++) {
        Pieza *p = &piezas[i];
        if (p->acoplada || i == agarrada) continue;
        dibujarPiezaSombreada(p, 4, 5);
    }

    // arma ensamblada: primero todas las sombras, luego las piezas
    int off = (agarrada == 100) ? 9 : 3;
    if (contarUnidas() > 0) {
        sombraSuave(baseX + 58, baseY + 46 + off, 120, 9, agarrada == 100 ? 120 : 90);
        for (int k = 0; k < NUM_PIEZAS; k++) {
            Pieza *p = &piezas[ORDEN_FUSIL[k]];
            if (p->acoplada) drawPieza(p, 0, p->x + off, p->y + off + 1, 1.0f, 1);
        }
        for (int k = 0; k < NUM_PIEZAS; k++) {
            Pieza *p = &piezas[ORDEN_FUSIL[k]];
            if (!p->acoplada) continue;
            drawPieza(p, 0, (float)p->x, (float)p->y, 1.0f, 0);
            if (p->flash > 0) rect(p->x, p->y, p->draw_w, p->draw_h, GA(255, p->flash * 10));
        }
    }

    // pieza en la mano (sombra mas lejana: "levantada")
    if (agarrada >= 0 && agarrada < NUM_PIEZAS) {
        Pieza *p = &piezas[agarrada];
        int pw, ph;
        GetPiezaSize(p, &pw, &ph);
        sombraSuave(p->x + pw / 2 + 8, p->y + ph + 12, pw * 0.7f, 8, 110);
        dibujarPiezaSombreada(p, 9, 12);
    }

    // barra superior
    rectG(0, 0, SW, 52, G(30), G(12));
    rect(0, 52, SW, 3, G(120));
    rectG(0, 55, SW, 10, GA(0, 130), GA(0, 0));
    snprintf(b, sizeof(b), "ARMAS: %d/%d", armasEntregadas, META_ARMAS);
    textS(20, 15, 3, b, G(255));
    char t[24];
    fmtTiempo(t, sizeof(t), tiempoActual());
    snprintf(b, sizeof(b), "TIEMPO: %s", t);
    textCenterS(15, 3, b, G(220));
    textS(SW - 20 - textWidth(DIF_NOMBRES[dificultad], 3), 15, 3, DIF_NOMBRES[dificultad], G(180));

    // barra inferior
    rectG(0, SH - 74, SW, 14, GA(0, 0), GA(0, 130));
    rectG(0, SH - 60, SW, 60, G(18), G(30));
    rect(0, SH - 60, SW, 3, G(120));
    if (msgT > 0) {
        textCenterS(SH - 44, 3, msg, G(255));
    } else if (agarrada >= 0 && agarrada < NUM_PIEZAS) {
        textCenterS(SH - 44, 3, NOMBRES[agarrada], G(240));
    } else {
        textCenter(SH - 40, 2, "A: AGARRAR   B: GIRAR   1: PLANO   HOME: MENU", G(170));
    }

    dibujarCursor(agarrada >= 0);
}

// ------------------------------------------------------------------
//  MENU / AYUDA / VICTORIA
// ------------------------------------------------------------------
static void menuFrame(void);
static void combateIniciar(void);

static void menuFrame(void) {
    char opc[4][32];
    snprintf(opc[0], 32, "TALLER");
    snprintf(opc[1], 32, "COMBATE");
    snprintf(opc[2], 32, "DIFICULTAD: %s", DIF_NOMBRES[dificultad]);
    snprintf(opc[3], 32, "AYUDA");

    if (irValida)
        for (int i = 0; i < 4; i++)
            if (dentro(curX, curY, 150, 262 + i * 42, 340, 36)) opcionMenu = i;
    if (inUp) opcionMenu = (opcionMenu + 3) % 4;
    if (inDn) opcionMenu = (opcionMenu + 1) % 4;
    if (opcionMenu == 2) {
        if (inLf && dificultad > 0) dificultad--;
        if (inRt && dificultad < 2) dificultad++;
    }
    if (inHome) { exit(0); }
    if (inA) {
        switch (opcionMenu) {
            case 0: iniciarTaller(); return;
            case 1: combateIniciar(); return;
            case 2: dificultad = (dificultad + 1) % 3; break;
            case 3: estado = S_AYUDA; return;
        }
    }

    // dibujo
    rectG(0, 0, SW, SH, G(46), G(10));
    sombraSuave(320, 250, 220, 18, 150);
    dibujarFusil(229, 160, 1.6f, 1);          // sombra del fusil
    dibujarFusil(223, 154, 1.6f, 0);
    textCenterS(24, 7, "TALLER B-N", G(255));
    textCenterS(82, 3, "ENSAMBLE Y COMBATE", G(170));

    for (int i = 0; i < 4; i++) {
        bool sel = (i == opcionMenu);
        panel(150, 262 + i * 42, 340, 36, sel ? G(150) : G(55), sel ? G(95) : G(28), sel ? G(255) : G(110));
        textCenterS(262 + i * 42 + 8, 3, opc[i], sel ? G(255) : G(190));
        if (sel) { textS(162, 262 + i * 42 + 8, 3, ">", G(255)); }
    }
    char b[48];
    snprintf(b, sizeof(b), "ARMAS LISTAS: %d", armasEntregadas);
    textCenter(436, 2, b, G(140));
    textCenter(456, 2, "A: ELEGIR   HOME: SALIR", G(110));
    dibujarCursor(false);
}

static void ayudaFrame(void) {
    if (inHome || inA || inB) { estado = S_MENU; return; }
    rectG(0, 0, SW, SH, G(46), G(10));
    textCenterS(24, 5, "AYUDA", G(255));
    panel(30, 80, 580, 346, G(48), G(24), G(120));
    static const char *L[] = {
        "TALLER:",
        "A/Z: AGARRAR     B/C: GIRAR PIEZA",
        "1/Y: MOSTRAR U OCULTAR EL PLANO",
        "ORDEN: BASE - INTERIOR - CARCASA - EXTRAS",
        "ARRASTRA EL ARMA LISTA A ENTREGA",
        "",
        "COMBATE:",
        "B/Z: DISPARAR     A/C/X: RECARGAR",
        "CABEZA = BAJA INSTANTANEA",
        "MAS ARMAS ENTREGADAS = MAS CARGADORES",
        "",
        "HOME: VOLVER",
    };
    for (int i = 0; i < 12; i++) {
        bool titulo = (L[i][0] != 0 && L[i][strlen(L[i]) - 1] == ':');
        textS(50, 96 + i * 26, 2, L[i], titulo ? G(255) : G(190));
    }
    dibujarCursor(false);
}

static void victoriaFrame(void) {
    if (inA) { combateIniciar(); return; }
    if (inOne || inHome) { estado = S_MENU; return; }
    rectG(0, 0, SW, SH, G(52), G(10));
    textCenterS(30, 5, "TALLER COMPLETADO!", G(255));
    panel(130, 100, 380, 250, G(48), G(22), G(160));
    u32 total = 0;
    char b[48], t[24];
    for (int i = 0; i < META_ARMAS; i++) {
        fmtTiempo(t, sizeof(t), tiempos[i]);
        snprintf(b, sizeof(b), "ARMA %d: %s", i + 1, t);
        textS(160, 120 + i * 32, 3, b, G(220));
        total += tiempos[i];
    }
    fmtTiempo(t, sizeof(t), total);
    snprintf(b, sizeof(b), "TOTAL: %s", t);
    textCenterS(300, 3, b, G(255));
    dibujarFusil(223, 410, 0.9f, 1);
    dibujarFusil(220, 407, 0.9f, 0);
    textCenterS(418, 3, "A: IR A COMBATE   1: MENU", G(210));
    dibujarCursor(false);
}

// ------------------------------------------------------------------
//  COMBATE (soldado en el campo)
// ------------------------------------------------------------------
#define MAX_ENEM  8
#define CMAG      30      // balas por cargador
#define HORIZ     250     // linea del horizonte

typedef struct {
    int vivo, hp, cd, flash, fx;
    float x, z, vx, vz;
} Enem;

static Enem enem[MAX_ENEM];
static int cHp, cMun, cCarg, cRecarga, cBajas, cPuntos, cCabezas;
static int cSpawn, cFin, cFinT, cDano, cCadencia, cRetro, cDisparoFx, cRumble;

static void combateIniciar(void) {
    memset(enem, 0, sizeof(enem));
    cHp = 100;
    cMun = CMAG;
    cCarg = 1 + armasEntregadas * 2;          // cada arma del taller = 2 cargadores
    cRecarga = 0; cBajas = 0; cPuntos = 0; cCabezas = 0;
    cSpawn = 60; cFin = 0; cFinT = 0; cDano = 0;
    cCadencia = 0; cRetro = 0; cDisparoFx = 0; cRumble = 0;
    curX = 320; curY = 200;
    estado = S_COMBATE;
}

static void combateSalir(void) {
    WPAD_Rumble(0, 0);
    estado = S_MENU;
}

// profundidad z: 0 lejos, 1 cerca
static void enemGeom(const Enem *e, float *cx, float *fy, float *w, float *h) {
    float sc = 0.35f + e->z * 1.1f;
    *w  = 34.0f * sc;
    *h  = 80.0f * sc;
    *cx = 320.0f + e->x * (120.0f + e->z * 320.0f);
    *fy = HORIZ + 5.0f + e->z * 150.0f;
}

static void combateDisparar(void) {
    int best = -1, cabeza = 0;
    float bestZ = -1.0f;
    for (int i = 0; i < MAX_ENEM; i++) {
        if (!enem[i].vivo) continue;
        float cx, fy, w, h;
        enemGeom(&enem[i], &cx, &fy, &w, &h);
        float top = fy - h;
        bool hCab = dentro(curX, curY, cx - w * 0.22f, top, w * 0.44f, h * 0.24f);
        bool hCue = dentro(curX, curY, cx - w * 0.5f, top + h * 0.24f, w, h * 0.76f);
        if ((hCab || hCue) && enem[i].z > bestZ) {
            best = i; bestZ = enem[i].z; cabeza = hCab;
        }
    }
    if (best < 0) return;
    Enem *e = &enem[best];
    e->flash = 4;
    e->hp -= cabeza ? 99 : 1;
    if (e->hp <= 0) {
        e->vivo = 0;
        cBajas++;
        if (cabeza) cCabezas++;
        cPuntos += (cabeza ? 150 : 100) + (int)((1.0f - e->z) * 100.0f);
    } else {
        cPuntos += 10;
    }
}

static void combateActualizar(void) {
    if (cDano > 0) cDano--;
    if (cRetro > 0) cRetro--;
    if (cDisparoFx > 0) cDisparoFx--;
    if (cCadencia > 0) cCadencia--;
    if (cRumble > 0 && --cRumble == 0) WPAD_Rumble(0, 0);

    // recarga
    if (cRecarga > 0) {
        if (--cRecarga == 0) cMun = CMAG;
    } else if ((inReload && cMun < CMAG && cCarg > 0) || (cMun == 0 && cCarg > 0)) {
        cCarg--;
        cRecarga = 100;
    }

    // disparo
    if (inFire && cRecarga == 0 && cMun > 0 && cCadencia == 0) {
        cMun--;
        cCadencia = 6;
        cRetro = 5;
        cDisparoFx = 3;
        cRumble = 4;
        WPAD_Rumble(0, 1);
        combateDisparar();
    }

    // aparicion de enemigos
    if (--cSpawn <= 0) {
        for (int i = 0; i < MAX_ENEM; i++) {
            if (enem[i].vivo) continue;
            Enem *e = &enem[i];
            memset(e, 0, sizeof(*e));
            e->vivo = 1;
            e->hp = 2 + (dificultad == 2 ? 1 : 0);
            e->x = ((rand() % 1400) / 1000.0f) - 0.7f;
            e->vx = ((rand() % 200) - 100) / 40000.0f;
            e->vz = 0.0012f + dificultad * 0.0004f + cBajas * 0.00002f;
            e->cd = 50 + rand() % 40;
            break;
        }
        int t = 90 - dificultad * 20 - (cBajas * 2 > 40 ? 40 : cBajas * 2);
        if (t < 25) t = 25;
        cSpawn = t + rand() % 40;
    }

    // movimiento y disparos enemigos
    for (int i = 0; i < MAX_ENEM; i++) {
        Enem *e = &enem[i];
        if (!e->vivo) continue;
        if (e->flash > 0) e->flash--;
        if (e->fx > 0) e->fx--;
        e->x += e->vx;
        if (e->x < -0.7f) { e->x = -0.7f; e->vx = -e->vx; }
        if (e->x >  0.7f) { e->x =  0.7f; e->vx = -e->vx; }
        if (e->z < 0.75f) {
            e->z += e->vz;
        } else if (--e->cd <= 0) {
            e->cd = 80 - dificultad * 15 + rand() % 30;
            e->fx = 4;
            cHp -= 5 + dificultad * 2;
            cDano = 14;
        }
    }

    if (cHp <= 0) { cHp = 0; cFin = 1; }
    else if (cMun == 0 && cCarg == 0 && cRecarga == 0) cFin = 2;
    if (cFin) WPAD_Rumble(0, 0);
}

static void dibujarEnem(const Enem *e) {
    float cx, fy, w, h;
    enemGeom(e, &cx, &fy, &w, &h);
    float top = fy - h;
    int c = e->flash > 0 ? 235 : 90;

    // sombras: contacto suave + silueta proyectada hacia atras/derecha
    sombraSuave(cx, fy, w * 0.75f, h * 0.06f + 2, 170);
    quad(cx - w * 0.35f, fy, cx + w * 0.35f, fy,
         cx + w * 0.35f + h * 0.55f, fy - h * 0.10f, cx - w * 0.35f + h * 0.55f, fy - h * 0.10f, GA(0, 85));

    rect(cx - w * 0.30f, fy - h * 0.38f, w * 0.24f, h * 0.38f, G((int)(c * 0.6f)));      // piernas
    rect(cx + w * 0.06f, fy - h * 0.38f, w * 0.24f, h * 0.38f, G((int)(c * 0.6f)));
    rect(cx - w * 0.50f, fy - h * 0.76f, w, h * 0.40f, G(c));                            // torso
    rect(cx - w * 0.50f, fy - h * 0.76f, w, h * 0.05f + 1, G(c > 200 ? 255 : 130));      // luz sobre el hombro
    rect(cx - w * 0.64f, fy - h * 0.74f, w * 0.14f, h * 0.32f, G((int)(c * 0.8f)));      // brazos
    rect(cx + w * 0.50f, fy - h * 0.74f, w * 0.14f, h * 0.32f, G((int)(c * 0.8f)));
    rect(cx + w * 0.30f, fy - h * 0.60f, w * 0.55f, h * 0.06f + 1, G(20));               // arma
    rect(cx - w * 0.22f, top + h * 0.04f, w * 0.44f, h * 0.20f, G(c > 200 ? 255 : 150)); // cabeza
    rect(cx - w * 0.28f, top, w * 0.56f, h * 0.10f, G(35));                              // casco
    if (e->fx > 0) disco(cx + w * 0.9f, fy - h * 0.58f, w * 0.14f + 2, G(255));          // fogonazo
}

static void dibujarMira(float x, float y, GXColor c) {
    rect(x - 14, y - 1, 9, 2, c);
    rect(x + 5,  y - 1, 9, 2, c);
    rect(x - 1, y - 14, 2, 9, c);
    rect(x - 1, y + 5,  2, 9, c);
    rect(x - 1, y - 1, 2, 2, c);
}

static void dibujarArmaCombate(void) {
    const float f = 1.7f;
    float gx = 190.0f - cRetro * 2.0f;
    float gy = 410.0f + cRetro * 1.5f + (cRecarga > 0 ? 30.0f : 0.0f);
    sombraSuave(gx + 130, gy + 80, 200, 14, 120);
    dibujarFusil(gx + 9, gy + 10, f, 1);       // sombra del arma
    dibujarFusil(gx, gy, f, 0);
    if (cDisparoFx > 0) {
        float mx = gx + 178.0f * f, my = gy - 4.0f * f;
        lineQ(mx, my, curX, curY, 2, GA(240, 150));
        disco(mx + 8, my, 16, GA(255, 200));
        disco(mx + 8, my, 8, G(255));
    }
}

static void dibujarEscena(void) {
    rectG(0, 0, SW, HORIZ, G(60), G(150));                    // cielo
    rect(40, HORIZ - 38, 120, 38, G(95));                     // montanas
    rect(90, HORIZ - 60, 70, 60, G(85));
    rect(330, HORIZ - 28, 160, 28, G(100));
    rect(450, HORIZ - 50, 90, 50, G(88));
    rectG(0, HORIZ, SW, SH - HORIZ, G(75), G(25));            // suelo
    rectG(0, HORIZ, SW, 14, GA(0, 90), GA(0, 0));             // sombra del horizonte
    for (int x = -400; x <= 1040; x += 160)
        lineQ(320, HORIZ, (float)x, SH, 2, G(50));
    for (int i = 1; i <= 4; i++)
        rect(0, HORIZ + i * i * 12, SW, 2, G(55));

    // enemigos de lejos a cerca
    int idx[MAX_ENEM], n = 0;
    for (int i = 0; i < MAX_ENEM; i++) if (enem[i].vivo) idx[n++] = i;
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (enem[idx[b]].z < enem[idx[a]].z) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    for (int k = 0; k < n; k++) dibujarEnem(&enem[idx[k]]);

    dibujarArmaCombate();

    dibujarMira(curX + 1, curY + 1, G(10));                   // mira con sombra
    dibujarMira(curX, curY, G(255));

    if (cDano > 0) rect(0, 0, SW, SH, GA(230, cDano * 8));    // golpe recibido
}

static void dibujarHud(void) {
    char b[48];
    rect(0, 0, SW, 44, GA(0, 160));
    rectG(0, 44, SW, 8, GA(0, 90), GA(0, 0));
    snprintf(b, sizeof(b), "BAJAS: %d", cBajas);
    textS(20, 14, 3, b, G(255));
    snprintf(b, sizeof(b), "PUNTOS: %d", cPuntos);
    textS(220, 14, 3, b, G(220));
    text(400, 6, 2, "SALUD", G(200));
    contorno(400, 22, 200, 16, 2, G(230));
    rect(402, 24, 196.0f * cHp / 100.0f, 12, G(cHp > 30 ? 220 : 130));

    rect(0, SH - 34, 320, 34, GA(0, 160));
    snprintf(b, sizeof(b), "MUN: %02d  CARG: %d", cMun, cCarg);
    textS(16, SH - 27, 3, b, G(255));
    if (cRecarga > 0) textCenterS(200, 4, "RECARGANDO...", G(255));
    else if (cMun == 0 && cCarg == 0) textCenterS(200, 4, "SIN MUNICION!", G(255));
}

static void dibujarFin(void) {
    char b[48];
    rect(0, 0, SW, SH, GA(0, 175));
    textCenterS(90, 6, cFin == 1 ? "CAISTE EN COMBATE" : "SIN MUNICION", G(255));
    snprintf(b, sizeof(b), "BAJAS: %d", cBajas);
    textCenterS(190, 4, b, G(240));
    snprintf(b, sizeof(b), "CABEZAS: %d", cCabezas);
    textCenterS(235, 4, b, G(200));
    snprintf(b, sizeof(b), "PUNTOS: %d", cPuntos);
    textCenterS(280, 4, b, G(240));
    if (cFinT > 45) textCenterS(370, 3, "A: REPETIR   1: MENU", G(200));
}

static void combateFrame(void) {
    if (curY < 44) curY = 44;                 // la mira no entra en la barra superior
    if (inHome) { combateSalir(); return; }

    if (!cFin) {
        combateActualizar();
    } else {
        cFinT++;
        if (cFinT > 45) {
            if (inA) { combateIniciar(); return; }
            if (inOne) { combateSalir(); return; }
        }
    }
    dibujarEscena();
    dibujarHud();
    if (cFin) dibujarFin();
}

// ------------------------------------------------------------------
//  main
// ------------------------------------------------------------------
int main(int argc, char **argv) {
    (void)argc; (void)argv;
    initVideo();

    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, SW, SH);
    step("4 - mandos listos");

    srand((unsigned)gettime());
    GenerarPiezas();
    step("5 - piezas generadas");

    while (1) {
        WPAD_ScanPads();
        leerEntrada();
        uiFrame++;

        switch (estado) {
            case S_MENU:     menuFrame();     break;
            case S_AYUDA:    ayudaFrame();    break;
            case S_JUEGO:    tallerUpdate();
                             if (estado == S_JUEGO) tallerDraw();
                             break;
            case S_VICTORIA: victoriaFrame(); break;
            case S_COMBATE:  combateFrame();  break;
        }
        present();
    }
    return 0;
}
