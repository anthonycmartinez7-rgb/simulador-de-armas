// Taller B-N - ensamblaje de armas + mision en la trinchera (Wii homebrew)
// Todo en blanco, negro y grises. Las piezas se dibujan con rectangulos (sin imagenes).
//
// FLUJO: MENU -> TALLER (5 armas: pistola, subfusil, fusil, ametralladora, francotirador)
//        -> BRIEFING automatico -> COMBATE en la trinchera con el equipo preparado
//
// TALLER
//   Wiimote (puntero): A = agarrar/arrastrar, B = girar pieza, 1 = mostrar/ocultar plano
//   Nunchuk: stick mueve el cursor, Z = agarrar, C = girar
//   Classic: stick mueve el cursor, A = agarrar, B = girar, Y = plano
//   1) arrastra la pieza a su sitio   2) agarra la herramienta indicada y manten A sobre la pieza
// COMBATE (NUNCHUK OBLIGATORIO)
//   Stick = moverte por la trinchera | Wiimote puntero = apuntar | B = disparar | A = recargar
//   Z (mantener) = agacharte tras el parapeto | C o cruceta = cambiar de arma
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
#define NUM_HERR 4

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

// degradado horizontal (izquierda -> derecha)
static void rectGH(float x, float y, float w, float h, GXColor l, GXColor r) {
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2f32(x, y);         GX_Color4u8(l.r, l.g, l.b, l.a);
    GX_Position2f32(x + w, y);     GX_Color4u8(r.r, r.g, r.b, r.a);
    GX_Position2f32(x + w, y + h); GX_Color4u8(r.r, r.g, r.b, r.a);
    GX_Position2f32(x, y + h);     GX_Color4u8(l.r, l.g, l.b, l.a);
    GX_End();
}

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

static void elipse(float cx, float cy, float rx, float ry, GXColor c) {
    const int n = 24;
    GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, n + 2);
    GX_Position2f32(cx, cy); GX_Color4u8(c.r, c.g, c.b, c.a);
    for (int i = 0; i <= n; i++) {
        float a = 2.0f * (float)M_PI * i / n;
        GX_Position2f32(cx + cosf(a) * rx, cy + sinf(a) * ry);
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

// numero pseudo-aleatorio estable (0..1) a partir de un entero: sirve para texturas fijas
static float hrand(u32 n) {
    n = n * 1664525u + 1013904223u;
    n ^= n >> 13;
    n *= 1274126177u;
    n ^= n >> 16;
    return (float)(n & 0xFFFF) / 65535.0f;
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
    int draw_w, draw_h;   // medidas en pantalla (escala 1)
    float esc;            // escala segun el arma que se esta armando
    int usada;            // 1 = esta pieza forma parte del arma actual
    int x, y;             // posicion
    int rot;              // 0 = horizontal, 1 = vertical
    int acoplada;         // 1 = encajada en su sitio
    int fijada;           // 1 = fijada con su herramienta
    int prog;             // progreso de fijado
    int flash;            // destello al fijar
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
    p->esc = 1.0f; p->usada = 1;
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
    int w = (int)(p->draw_w * p->esc + 0.5f);
    int h = (int)(p->draw_h * p->esc + 0.5f);
    if (p->rot) { *ow = h; *oh = w; }
    else        { *ow = w; *oh = h; }
}

// modo 0 = normal, 1 = sombra, 2 = plano (fantasma). f = escala total de dibujo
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
//  Armas: 5 modelos armados con las mismas piezas (distinto tamano y disposicion)
// ------------------------------------------------------------------
typedef struct {
    const char *nombre;
    int usa[NUM_PIEZAS];              // que piezas lleva
    float k, c, n, s, m; int cx;      // escalas: receptor, cargador, canon, culata, mira / posicion del cargador
    int mag, reserva, cad, autom, danio, rec, par, disp;   // datos de combate
    int bx0, by0, bx1, by1;           // caja del arma (se calcula)
    float esc[NUM_PIEZAS];            // escala de cada pieza (se calcula)
    int ox[NUM_PIEZAS], oy[NUM_PIEZAS];  // posicion de cada pieza respecto al receptor inferior
} Arma;

//                    CER CAR INF SUP CAN CUL MIR
static Arma ARMAS[META_ARMAS] = {
    { "PISTOLA",        {0, 1, 1, 1, 1, 0, 1}, 0.70f, 1.10f, 0.30f, 0.00f, 0.60f,  6,  12, 3, 14, 0, 2,  55,  45,  0 },
    { "SUBFUSIL",       {1, 1, 1, 1, 1, 1, 1}, 0.85f, 1.25f, 0.60f, 0.60f, 0.70f, 44,  32, 3,  4, 1, 1,  80,  70,  8 },
    { "FUSIL",          {1, 1, 1, 1, 1, 1, 1}, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 56,  30, 3,  7, 1, 3, 100,  90,  4 },
    { "AMETRALLADORA",  {1, 1, 1, 1, 1, 1, 1}, 1.10f, 1.60f, 1.30f, 1.10f, 0.80f, 50, 100, 2,  3, 1, 2, 210, 110, 10 },
    { "FRANCOTIRADOR",  {1, 1, 1, 1, 1, 1, 1}, 1.00f, 0.70f, 1.60f, 1.00f, 1.40f, 50,   5, 4, 50, 0, 6, 130, 100,  0 },
};

static void calcLayouts(void) {
    for (int a = 0; a < META_ARMAS; a++) {
        Arma *A = &ARMAS[a];
        float k = A->k, c = A->c, n = A->n, s = A->s, m = A->m;
        float esc[NUM_PIEZAS], ox[NUM_PIEZAS], oy[NUM_PIEZAS];
        esc[P_REC_INF] = k;  ox[P_REC_INF] = 0;              oy[P_REC_INF] = 0;
        esc[P_REC_SUP] = k;  ox[P_REC_SUP] = 0;              oy[P_REC_SUP] = -16 * k;
        esc[P_CERROJO] = k;  ox[P_CERROJO] = 24 * k;         oy[P_CERROJO] = -10 * k;
        esc[P_CARGADOR] = c; ox[P_CARGADOR] = A->cx * k;     oy[P_CARGADOR] = 14 * k;
        esc[P_CANON] = n;    ox[P_CANON] = 94 * k;           oy[P_CANON] = -4 * k - 8 * n;
        esc[P_CULATA] = s;   ox[P_CULATA] = 2 * k - 64 * s;  oy[P_CULATA] = -8 * k + 18 * (k - s);
        esc[P_MIRA] = m;     ox[P_MIRA] = 28 * k;            oy[P_MIRA] = -14 * k - 22 * m;
        int x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999;
        for (int i = 0; i < NUM_PIEZAS; i++) {
            A->esc[i] = esc[i];
            A->ox[i] = (int)floorf(ox[i] + 0.5f);
            A->oy[i] = (int)floorf(oy[i] + 0.5f);
            if (!A->usa[i]) continue;
            int pw = (int)(piezas[i].draw_w * esc[i] + 0.5f), ph = (int)(piezas[i].draw_h * esc[i] + 0.5f);
            if (A->ox[i] < x0) x0 = A->ox[i];
            if (A->oy[i] < y0) y0 = A->oy[i];
            if (A->ox[i] + pw > x1) x1 = A->ox[i] + pw;
            if (A->oy[i] + ph > y1) y1 = A->oy[i] + ph;
        }
        A->bx0 = x0; A->by0 = y0; A->bx1 = x1; A->by1 = y1;
    }
}

// Orden de dibujo del arma completa
static const int ORDEN_FUSIL[NUM_PIEZAS] = { P_CULATA, P_REC_INF, P_CARGADOR, P_CERROJO, P_REC_SUP, P_CANON, P_MIRA };

// Arma 'a' completa con el ancla del receptor inferior en (gx,gy), escala f
static void dibujarFusil(int a, float gx, float gy, float f, int modo) {
    const Arma *A = &ARMAS[a];
    for (int k = 0; k < NUM_PIEZAS; k++) {
        int i = ORDEN_FUSIL[k];
        if (!A->usa[i]) continue;
        drawPieza(&piezas[i], 0, gx + A->ox[i] * f, gy + A->oy[i] * f, f * A->esc[i], modo);
    }
}

// Arma centrada en (cx,cy), ajustada a un ancho maximo
static void dibujarArmaCentrada(int a, float cx, float cy, float maxw, int modo) {
    const Arma *A = &ARMAS[a];
    float w = (float)(A->bx1 - A->bx0);
    float f = maxw / w;
    if (f > 2.0f) f = 2.0f;
    float gx = cx - (A->bx0 + A->bx1) * 0.5f * f;
    float gy = cy - (A->by0 + A->by1) * 0.5f * f;
    dibujarFusil(a, gx, gy, f, modo);
}

// ------------------------------------------------------------------
//  Herramientas (cada pieza se fija con una herramienta concreta)
// ------------------------------------------------------------------
enum { H_DESTORNILLADOR, H_LLAVE, H_MARTILLO, H_LIMA };
static const char *HERR_NOMBRES[NUM_HERR] = { "DESTORNILLADOR", "LLAVE", "MARTILLO", "LIMA" };
static const int HERR_REQ[NUM_PIEZAS] = {
    [P_CERROJO] = H_LIMA, [P_CARGADOR] = H_MARTILLO, [P_REC_INF] = H_LLAVE, [P_REC_SUP] = H_DESTORNILLADOR,
    [P_CANON] = H_LLAVE, [P_CULATA] = H_DESTORNILLADOR, [P_MIRA] = H_LIMA
};
#define TOOL_W 90
#define TOOL_H 26

static GXColor tc(int sombra, int v) { return sombra ? G(10) : G(v); }

// punta de trabajo = borde izquierdo, centro vertical
static void herramienta(int t, float x, float y, float f, int sombra) {
#define R(a, b, c, d, v) rect(x + (a) * f, y + (b) * f, (c) * f, (d) * f, tc(sombra, v))
    switch (t) {
    case H_DESTORNILLADOR:
        R(0, 12, 10, 2, 215);
        R(10, 11, 38, 4, 185);
        R(10, 11, 38, 1, 235);
        R(44, 8, 6, 10, 140);
        R(50, 5, 40, 16, 70);
        R(50, 5, 40, 3, 125);
        for (int i = 0; i < 5; i++) R(56 + i * 7, 5, 2, 16, 40);
        break;
    case H_LLAVE:
        R(0, 2, 22, 7, 170); R(0, 17, 22, 7, 170); R(16, 2, 8, 22, 170);
        R(0, 2, 22, 2, 235); R(0, 17, 22, 2, 235);
        R(22, 9, 68, 8, 150); R(22, 9, 68, 2, 225); R(22, 15, 68, 2, 70);
        R(80, 11, 6, 4, 55);
        break;
    case H_MARTILLO:
        R(0, 1, 24, 24, 150); R(0, 1, 24, 4, 235); R(0, 21, 24, 4, 65);
        R(24, 9, 66, 8, 105); R(24, 9, 66, 2, 170);
        R(66, 8, 24, 10, 55);
        break;
    default: // LIMA
        R(0, 8, 70, 10, 175); R(0, 8, 70, 2, 235);
        for (int i = 0; i < 14; i++) R(4 + i * 5, 11, 2, 5, 105);
        R(70, 6, 20, 14, 70); R(70, 6, 20, 2, 125);
        break;
    }
#undef R
}

// ------------------------------------------------------------------
//  Estado del juego
// ------------------------------------------------------------------
enum { S_MENU, S_AYUDA, S_JUEGO, S_BRIEF, S_COMBATE };
static int estado = S_MENU;
static int opcionMenu = 0;
static int dificultad = 1;                 // 0 facil, 1 normal, 2 dificil
static const char *DIF_NOMBRES[3] = { "FACIL", "NORMAL", "DIFICIL" };

#define BASE_X0 210
#define BASE_Y0 262
#define RACK_X 26
#define RACK_Y 70
#define RACK_P 104
#define MESA_Y0 106            // las piezas no bajan de aqui hacia arriba (debajo del riel de herramientas)

static int baseX = BASE_X0, baseY = BASE_Y0;   // ancla del receptor inferior
static int armaAct = 0;                        // arma que se esta armando
static int agarrada = -1, offX = 0, offY = 0;  // -1 nada, 0..6 pieza, 100 arma completa, 200+t herramienta
static int armasEntregadas = 0;
static int guias = 1;                          // plano de guia visible
static char msg[64] = "";
static int msgT = 0;
static u64 tInicio = 0;
static u32 tiempos[META_ARMAS];
static int bonusMag[META_ARMAS];
static u32 uiFrame = 0;

static float curX = 320, curY = 240;
static bool irValida = false;

static const int ENTREGA_X = SW - 112 - 24, ENTREGA_Y = (SH - 112) / 2 + 12, ENTREGA_W = 112, ENTREGA_H = 112;

static void setMsg(const char *m) { snprintf(msg, sizeof(msg), "%s", m); msgT = 150; }

static bool completa(void) {
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].usada && !piezas[i].fijada) return false;
    return true;
}
static int contarAcopladas(void) {
    int n = 0;
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].usada && piezas[i].acoplada) n++;
    return n;
}

static void GetPosicionExacta(int idx, int bx, int by, int *ox, int *oy) {
    *ox = bx + ARMAS[armaAct].ox[idx];
    *oy = by + ARMAS[armaAct].oy[idx];
}

// Orden de ensamblaje: base, interior, carcasa y accesorios (hay que FIJAR cada paso)
static bool requisitos(int i, const char **falta) {
    const char *f = NULL;
    switch (i) {
    case P_CERROJO: case P_CARGADOR: case P_CULATA:
        if (!piezas[P_REC_INF].fijada) f = "FIJA ANTES: RECEPTOR INFERIOR";
        break;
    case P_REC_SUP: {
        bool c = piezas[P_CERROJO].usada && !piezas[P_CERROJO].fijada;
        bool g = piezas[P_CARGADOR].usada && !piezas[P_CARGADOR].fijada;
        if (c && g) f = "FIJA ANTES: CERROJO Y CARGADOR";
        else if (c) f = "FIJA ANTES: CERROJO";
        else if (g) f = "FIJA ANTES: CARGADOR";
        break;
    }
    case P_CANON: case P_MIRA:
        if (!piezas[P_REC_SUP].fijada) f = "FIJA ANTES: RECEPTOR SUPERIOR";
        break;
    default: break;
    }
    if (falta) *falta = f;
    return f == NULL;
}

static void colocarAcopladas(void) {
    for (int i = 0; i < NUM_PIEZAS; i++) {
        if (!piezas[i].usada || !piezas[i].acoplada) continue;
        GetPosicionExacta(i, baseX, baseY, &piezas[i].x, &piezas[i].y);
        piezas[i].rot = 0;
    }
}

static void limitarBase(void) {
    const Arma *A = &ARMAS[armaAct];
    if (baseX + A->bx0 < 26) baseX = 26 - A->bx0;
    if (baseX + A->bx1 > SW - 26) baseX = SW - 26 - A->bx1;
    if (baseY + A->by0 < MESA_Y0) baseY = MESA_Y0 - A->by0;
    if (baseY + A->by1 > SH - 64) baseY = SH - 64 - A->by1;
}

static void limitarPieza(Pieza *p) {
    int pw, ph;
    GetPiezaSize(p, &pw, &ph);
    if (p->x < 26) p->x = 26;
    if (p->x > SW - 26 - pw) p->x = SW - 26 - pw;
    if (p->y < MESA_Y0) p->y = MESA_Y0;
    if (p->y > SH - 64 - ph) p->y = SH - 64 - ph;
}

static bool solapa(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

static bool dentro(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

// reparte las piezas del arma actual sobre la mesa
static void sortear(void) {
    armaAct = armasEntregadas;
    const Arma *A = &ARMAS[armaAct];
    for (int i = 0; i < NUM_PIEZAS; i++) {
        Pieza *p = &piezas[i];
        p->usada = A->usa[i];
        p->esc = A->esc[i] > 0.0f ? A->esc[i] : 1.0f;
        p->acoplada = 0; p->fijada = 0; p->prog = 0; p->flash = 0;
        p->rot = (dificultad == 0) ? 0 : (rand() % 2);
        if (!p->usada) continue;
        int pw, ph;
        GetPiezaSize(p, &pw, &ph);
        int x = 30, y = MESA_Y0 + 2;
        for (int intento = 0; intento < 100; intento++) {
            x = 30 + rand() % (SW - 60 - pw);
            y = MESA_Y0 + 2 + rand() % (SH - 64 - MESA_Y0 - 8 - ph);
            bool ok = !solapa(x, y, pw, ph, baseX + A->bx0 - 8, baseY + A->by0 - 8, A->bx1 - A->bx0 + 16, A->by1 - A->by0 + 16)
                   && !solapa(x, y, pw, ph, ENTREGA_X - 8, ENTREGA_Y - 8, ENTREGA_W + 16, ENTREGA_H + 16);
            for (int j = 0; ok && j < i; j++) {
                if (!piezas[j].usada) continue;
                int qw, qh;
                GetPiezaSize(&piezas[j], &qw, &qh);
                if (solapa(x, y, pw, ph, piezas[j].x - 4, piezas[j].y - 4, qw + 8, qh + 8)) ok = false;
            }
            if (ok) break;
        }
        p->x = x;
        p->y = y;
    }
}

static void iniciarTaller(void) {
    armasEntregadas = 0;
    agarrada = -1;
    baseX = BASE_X0; baseY = BASE_Y0;
    memset(tiempos, 0, sizeof(tiempos));
    memset(bonusMag, 0, sizeof(bonusMag));
    sortear();
    tInicio = gettime();
    msg[0] = 0; msgT = 0;
    setMsg("ENCAJA LAS PIEZAS Y FIJALAS");
    estado = S_JUEGO;
}

static u32 tiempoActual(void) { return (u32)ticks_to_millisecs(gettime() - tInicio); }

static void fmtTiempo(char *out, size_t n, u32 ms) {
    snprintf(out, n, "%u.%u S", (unsigned)(ms / 1000), (unsigned)((ms % 1000) / 100));
}

static void iniciarBrief(void);

static void entregarArma(void) {
    tiempos[armasEntregadas] = tiempoActual();
    armasEntregadas++;
    if (armasEntregadas >= META_ARMAS) { iniciarBrief(); return; }   // pasa solo al campo de batalla
    baseX = BASE_X0; baseY = BASE_Y0;
    sortear();
    tInicio = gettime();
    setMsg("ARMA ENTREGADA! SIGUE LA PROXIMA");
}

// ------------------------------------------------------------------
//  Entrada unificada (Wiimote / Nunchuk / Classic)
// ------------------------------------------------------------------
static int inA, inAHeld, inB, inOne, inTwo, inHome, inUp, inDn, inLf, inRt;
static int inFire, inFireDown, inReload, inZ, inC, hayNunchuk;
static float stX, stY;

static void leerEntrada(void) {
    u32 d = WPAD_ButtonsDown(0), h = WPAD_ButtonsHeld(0);
    WPADData *wd = WPAD_Data(0);
    u32 ext = 0;
    WPAD_Probe(0, &ext);
    hayNunchuk = (ext == WPAD_EXP_NUNCHUK);

    const u32 mA = WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_Z | WPAD_CLASSIC_BUTTON_A;
    const u32 mB = WPAD_BUTTON_B | WPAD_NUNCHUK_BUTTON_C | WPAD_CLASSIC_BUTTON_B;

    inA     = (d & mA) != 0;
    inAHeld = (h & mA) != 0;
    inB     = (d & mB) != 0;
    inOne   = (d & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_Y)) != 0;
    inTwo   = (d & WPAD_BUTTON_2) != 0;
    inHome  = (d & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) != 0;
    inUp    = (d & (WPAD_BUTTON_UP    | WPAD_CLASSIC_BUTTON_UP)) != 0;
    inDn    = (d & (WPAD_BUTTON_DOWN  | WPAD_CLASSIC_BUTTON_DOWN)) != 0;
    inLf    = (d & (WPAD_BUTTON_LEFT  | WPAD_CLASSIC_BUTTON_LEFT)) != 0;
    inRt    = (d & (WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT)) != 0;

    // combate (Nunchuk)
    inFire     = (h & WPAD_BUTTON_B) != 0;
    inFireDown = (d & WPAD_BUTTON_B) != 0;
    inReload   = (d & WPAD_BUTTON_A) != 0;
    inZ        = (h & WPAD_NUNCHUK_BUTTON_Z) != 0;
    inC        = (d & WPAD_NUNCHUK_BUTTON_C) != 0;

    stX = 0; stY = 0;
    joystick_t *js = NULL;
    if (ext == WPAD_EXP_NUNCHUK) js = &wd->exp.nunchuk.js;
    else if (ext == WPAD_EXP_CLASSIC) js = &wd->exp.classic.ljs;
    if (js && js->mag > 0.15f) {
        stX = sinf(js->ang * (float)M_PI / 180.0f) * js->mag;
        stY = -cosf(js->ang * (float)M_PI / 180.0f) * js->mag;
    }

    irValida = wd->ir.valid != 0;
    if (irValida) { curX = wd->ir.x; curY = wd->ir.y; }
    else if (estado != S_COMBATE) { curX += stX * 8.0f; curY += stY * 8.0f; }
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
//  Mesa de madera vieja (tablas, veta, nudos, clavos, rayones, manchas)
// ------------------------------------------------------------------
static void dibujarMesa(void) {
    const int y0 = 56, filas = 7, rh = 52;
    for (int r = 0; r < filas; r++) {
        float y = (float)(y0 + r * rh);
        float junta = 150.0f + hrand(r * 7 + 1) * 340.0f;
        for (int b = 0; b < 2; b++) {
            float x = b ? junta : 0.0f, w = b ? SW - junta : junta;
            int base = 56 + (int)(hrand(r * 13 + b * 5 + 3) * 18.0f);
            rectG(x, y, w, (float)rh, G(base + 5), G(base - 7));
            // veta: lineas largas y finas
            for (int g = 0; g < 8; g++) {
                u32 s = (u32)(r * 977 + b * 131 + g * 31 + 5);
                float gy = y + 4 + hrand(s) * (rh - 8);
                float gx = x + hrand(s + 1) * w * 0.4f;
                float gw = w * (0.35f + hrand(s + 2) * 0.6f);
                if (gx + gw > x + w) gw = x + w - gx;
                rect(gx, gy, gw, 1, (g & 1) ? GA(255, 15) : GA(0, 42));
            }
            // nudo
            if (hrand((u32)(r * 57 + b * 11 + 9)) > 0.62f) {
                float kx = x + w * (0.2f + 0.6f * hrand((u32)(r * 31 + b + 5)));
                float ky = y + rh * 0.5f + (hrand((u32)(r * 17 + b)) - 0.5f) * 14.0f;
                elipse(kx, ky, 14, 7, GA(0, 45));
                elipse(kx, ky, 10, 5, GA(0, 60));
                elipse(kx, ky, 5, 2.5f, GA(0, 95));
            }
        }
        // bordes de tabla: luz arriba, sombra abajo, junta y clavos
        rect(0, y, SW, 1, GA(255, 34));
        rect(0, y + rh - 2, SW, 2, GA(0, 150));
        rect(junta - 1, y, 2, (float)rh, GA(0, 150));
        float cy = y + rh * 0.5f;
        float cl[4] = { 12.0f, junta - 10.0f, junta + 10.0f, SW - 12.0f };
        for (int i = 0; i < 4; i++) {
            disco(cl[i] + 1, cy + 1, 2.8f, GA(0, 120));
            disco(cl[i], cy, 2.5f, G(30));
            rect(cl[i] - 1, cy - 1, 1.5f, 1.5f, G(130));
        }
    }
    // rayones
    for (int i = 0; i < 24; i++) {
        u32 s = (u32)(i * 53 + 7);
        float x = hrand(s) * SW, y = 60 + hrand(s + 1) * 350.0f;
        float ang = hrand(s + 2) * 3.14159f, len = 14 + hrand(s + 3) * 50.0f;
        float ex = x + cosf(ang) * len, ey = y + sinf(ang) * len;
        lineQ(x, y, ex, ey, 1, GA(255, 22));
        lineQ(x, y + 1, ex, ey + 1, 1, GA(0, 38));
    }
    // manchas de aceite y marca de vaso
    sombraSuave(120, 330, 55, 22, 60);
    sombraSuave(560, 120, 40, 26, 50);
    sombraSuave(330, 395, 70, 18, 45);
    for (int i = 0; i < 18; i++) {
        float a0 = 2.0f * (float)M_PI * i / 18, a1 = 2.0f * (float)M_PI * (i + 1) / 18;
        lineQ(430 + cosf(a0) * 13, 385 + sinf(a0) * 8, 430 + cosf(a1) * 13, 385 + sinf(a1) * 8, 2, GA(0, 55));
    }
    // desgaste en los bordes
    rectG(0, 56, SW, 36, GA(0, 100), GA(0, 0));
    rectG(0, 420 - 36, SW, 36, GA(0, 0), GA(0, 110));
    rectGH(0, 56, 36, 364, GA(0, 90), GA(0, 0));
    rectGH(SW - 36, 56, 36, 364, GA(0, 0), GA(0, 90));
}

// ------------------------------------------------------------------
//  TALLER: logica
// ------------------------------------------------------------------
static int herrTarget = -1;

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
    p->x = ex; p->y = ey;
    setMsg("ENCAJADA! AHORA FIJALA CON SU HERRAMIENTA");
}

static void tallerUpdate(void) {
    if (msgT > 0) msgT--;
    for (int i = 0; i < NUM_PIEZAS; i++) {
        Pieza *p = &piezas[i];
        if (p->flash > 0) p->flash--;
        if (p->prog > 0 && !(agarrada >= 200 && herrTarget == i)) { p->prog -= 2; if (p->prog < 0) p->prog = 0; }
    }

    if (inHome) { agarrada = -1; estado = S_MENU; return; }
    if (inOne) guias ^= 1;

    const Arma *A = &ARMAS[armaAct];

    if (agarrada < 0) {
        if (!inA) return;
        for (int t = 0; t < NUM_HERR; t++) {            // herramientas del riel
            if (dentro(curX, curY, RACK_X + t * RACK_P - 4, RACK_Y - 4, TOOL_W + 8, TOOL_H + 8)) {
                agarrada = 200 + t; herrTarget = -1; return;
            }
        }
        if (completa()) {
            if (dentro(curX, curY, baseX + A->bx0, baseY + A->by0, A->bx1 - A->bx0, A->by1 - A->by0)) {
                agarrada = 100; offX = (int)curX - baseX; offY = (int)curY - baseY;
            }
        } else {
            for (int i = NUM_PIEZAS - 1; i >= 0; i--) {
                Pieza *p = &piezas[i];
                if (!p->usada || p->acoplada) continue;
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

    if (agarrada >= 200) {                              // herramienta en la mano
        int t = agarrada - 200;
        herrTarget = -1;
        for (int i = 0; i < NUM_PIEZAS; i++) {
            Pieza *p = &piezas[i];
            if (!p->usada || !p->acoplada || p->fijada) continue;
            int pw, ph;
            GetPiezaSize(p, &pw, &ph);
            if (dentro(curX, curY, p->x - 8, p->y - 8, pw + 16, ph + 16)) { herrTarget = i; break; }
        }
        if (herrTarget >= 0) {
            Pieza *p = &piezas[herrTarget];
            if (HERR_REQ[herrTarget] == t) {
                int need = (dificultad == 0) ? 25 : (dificultad == 1) ? 40 : 60;
                if (++p->prog >= need) {
                    p->fijada = 1; p->flash = 18; p->prog = 0; herrTarget = -1;
                    setMsg(completa() ? "ARMA LISTA! LLEVALA A ENTREGA" : "PIEZA FIJADA!");
                }
            } else if (msgT <= 0 || strcmp(msg, "HERRAMIENTA INCORRECTA") != 0) {
                setMsg("HERRAMIENTA INCORRECTA");
            }
        }
        if (!inAHeld) { agarrada = -1; herrTarget = -1; }
        return;
    }

    if (agarrada == 100) {                              // arrastrando el arma completa
        baseX = (int)curX - offX; baseY = (int)curY - offY;
        limitarBase();
        colocarAcopladas();
        if (!inAHeld) {
            agarrada = -1;
            if (solapa(baseX + A->bx0, baseY + A->by0, A->bx1 - A->bx0, A->by1 - A->by0,
                       ENTREGA_X, ENTREGA_Y, ENTREGA_W, ENTREGA_H))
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
    drawPieza(p, p->rot, (float)(p->x + dx), (float)(p->y + dy), p->esc, 1);
    drawPieza(p, p->rot, (float)p->x, (float)p->y, p->esc, 0);
}

static void tallerDraw(void) {
    char b[64];
    const Arma *A = &ARMAS[armaAct];

    dibujarMesa();

    // banco de ensamble (zona fija)
    rect(BASE_X0 + A->bx0 - 8, BASE_Y0 + A->by0 - 8, A->bx1 - A->bx0 + 16, A->by1 - A->by0 + 16, GA(0, 60));
    contorno(BASE_X0 + A->bx0 - 8, BASE_Y0 + A->by0 - 8, A->bx1 - A->bx0 + 16, A->by1 - A->by0 + 16, 2, GA(255, 50));

    // riel de herramientas
    panel(RACK_X - 12, RACK_Y - 8, NUM_HERR * RACK_P + 4, TOOL_H + 16, G(36), G(20), G(100));
    for (int t = 0; t < NUM_HERR; t++) {
        float tx = (float)(RACK_X + t * RACK_P), ty = (float)RACK_Y;
        if (agarrada == 200 + t) herramienta(t, tx, ty, 1.0f, 1);          // hueco vacio
        else { herramienta(t, tx + 3, ty + 4, 1.0f, 1); herramienta(t, tx, ty, 1.0f, 0); }
    }

    // zona de entrega
    float pulso = completa() ? 0.5f + 0.5f * sinf(uiFrame * 0.15f) : 0.0f;
    panel((float)ENTREGA_X, (float)ENTREGA_Y, (float)ENTREGA_W, (float)ENTREGA_H, G(40), G(20), G(110 + (int)(pulso * 135)));
    dibujarArmaCentrada(armaAct, ENTREGA_X + ENTREGA_W * 0.5f, ENTREGA_Y + 62.0f, 90.0f, 2);
    text(ENTREGA_X + (ENTREGA_W - textWidth("ENTREGA", 2)) / 2, ENTREGA_Y + 10, 2, "ENTREGA", G(200));
    text(ENTREGA_X + (ENTREGA_W - textWidth(">>>", 2)) / 2, ENTREGA_Y + ENTREGA_H - 24, 2, ">>>", G(150 + (int)(pulso * 100)));

    // plano de guia (solo piezas que ya se pueden poner)
    if (guias && !completa()) {
        for (int i = 0; i < NUM_PIEZAS; i++) {
            Pieza *p = &piezas[i];
            if (!p->usada || p->acoplada || !requisitos(i, NULL)) continue;
            int ex, ey;
            GetPosicionExacta(i, baseX, baseY, &ex, &ey);
            drawPieza(p, 0, (float)ex, (float)ey, p->esc, 2);
        }
    }

    // piezas sueltas (con sombra)
    for (int i = 0; i < NUM_PIEZAS; i++) {
        Pieza *p = &piezas[i];
        if (!p->usada || p->acoplada || i == agarrada) continue;
        dibujarPiezaSombreada(p, 4, 5);
    }

    // arma ensamblada: primero las sombras, luego las piezas
    int off = (agarrada == 100) ? 9 : 3;
    if (contarAcopladas() > 0) {
        sombraSuave(baseX + (A->bx0 + A->bx1) * 0.5f + off, baseY + A->by1 + 4 + off, (A->bx1 - A->bx0) * 0.55f, 9, agarrada == 100 ? 120 : 90);
        for (int k = 0; k < NUM_PIEZAS; k++) {
            Pieza *p = &piezas[ORDEN_FUSIL[k]];
            if (p->usada && p->acoplada) drawPieza(p, 0, (float)(p->x + off), (float)(p->y + off + 1), p->esc, 1);
        }
        for (int k = 0; k < NUM_PIEZAS; k++) {
            Pieza *p = &piezas[ORDEN_FUSIL[k]];
            if (!p->usada || !p->acoplada) continue;
            int pw, ph;
            GetPiezaSize(p, &pw, &ph);
            drawPieza(p, 0, (float)p->x, (float)p->y, p->esc, 0);
            if (!p->fijada) rect((float)p->x, (float)p->y, (float)pw, (float)ph, GA(0, 55));   // sin fijar: algo apagada
            if (p->flash > 0) rect((float)p->x, (float)p->y, (float)pw, (float)ph, GA(255, p->flash * 10));
        }
        // piezas por fijar: icono de la herramienta que necesitan + barra de progreso
        for (int i = 0; i < NUM_PIEZAS; i++) {
            Pieza *p = &piezas[i];
            if (!p->usada || !p->acoplada || p->fijada) continue;
            int pw, ph;
            GetPiezaSize(p, &pw, &ph);
            float bob = sinf(uiFrame * 0.12f + i) * 3.0f;
            float ix = p->x + pw * 0.5f - TOOL_W * 0.25f, iy = p->y - 22 + bob;
            if (iy < 60) iy = (float)(p->y + ph + 6);
            herramienta(HERR_REQ[i], ix + 2, iy + 3, 0.5f, 1);
            herramienta(HERR_REQ[i], ix, iy, 0.5f, 0);
            if (p->prog > 0) {
                int need = (dificultad == 0) ? 25 : (dificultad == 1) ? 40 : 60;
                rect((float)p->x, p->y + ph + 3.0f, (float)pw, 6, GA(0, 170));
                rect(p->x + 1.0f, p->y + ph + 4.0f, (pw - 2) * (float)p->prog / need, 4, G(245));
            }
        }
    }

    // pieza en la mano (sombra mas lejana: levantada)
    if (agarrada >= 0 && agarrada < NUM_PIEZAS) {
        Pieza *p = &piezas[agarrada];
        int pw, ph;
        GetPiezaSize(p, &pw, &ph);
        sombraSuave(p->x + pw / 2 + 8.0f, p->y + ph + 12.0f, pw * 0.7f, 8, 110);
        dibujarPiezaSombreada(p, 9, 12);
    }

    // herramienta en la mano (la punta es el cursor)
    if (agarrada >= 200) {
        float sh = 0.0f;
        if (herrTarget >= 0 && HERR_REQ[herrTarget] == agarrada - 200) sh = sinf(uiFrame * 0.9f) * 2.5f;
        float tx = curX + sh, ty = curY - TOOL_H * 0.5f + sh * 0.5f;
        sombraSuave(tx + 44 + 6, ty + TOOL_H + 12, 44, 6, 100);
        herramienta(agarrada - 200, tx + 7, ty + 10, 1.0f, 1);
        herramienta(agarrada - 200, tx, ty, 1.0f, 0);
    }

    // barra superior
    rectG(0, 0, SW, 52, G(30), G(12));
    rect(0, 52, SW, 3, G(120));
    rectG(0, 55, SW, 10, GA(0, 130), GA(0, 0));
    snprintf(b, sizeof(b), "ARMA %d/%d: %s", armaAct + 1, META_ARMAS, A->nombre);
    textS(16, 8, 2, b, G(255));
    char t[24];
    fmtTiempo(t, sizeof(t), tiempoActual());
    snprintf(b, sizeof(b), "TIEMPO: %s", t);
    textS(16, 29, 2, b, G(200));
    snprintf(b, sizeof(b), "PIEZAS FIJADAS: %d", 0);
    int fij = 0, tot = 0;
    for (int i = 0; i < NUM_PIEZAS; i++) if (piezas[i].usada) { tot++; if (piezas[i].fijada) fij++; }
    snprintf(b, sizeof(b), "FIJADAS: %d/%d", fij, tot);
    textS(SW - 16 - textWidth(b, 2), 8, 2, b, G(230));
    textS(SW - 16 - textWidth(DIF_NOMBRES[dificultad], 2), 29, 2, DIF_NOMBRES[dificultad], G(160));

    // barra inferior
    rectG(0, SH - 74, SW, 14, GA(0, 0), GA(0, 130));
    rectG(0, SH - 60, SW, 60, G(18), G(30));
    rect(0, SH - 60, SW, 3, G(120));
    if (msgT > 0) {
        textCenterS(SH - 44, 2.5f, msg, G(255));
    } else if (agarrada >= 200) {
        textCenterS(SH - 44, 3, HERR_NOMBRES[agarrada - 200], G(240));
    } else if (agarrada >= 0 && agarrada < NUM_PIEZAS) {
        snprintf(b, sizeof(b), "%s - USA: %s", NOMBRES[agarrada], HERR_NOMBRES[HERR_REQ[agarrada]]);
        textCenterS(SH - 42, 2, b, G(240));
    } else {
        textCenter(SH - 40, 2, "A: AGARRAR   B: GIRAR   1: PLANO   HOME: MENU", G(170));
    }

    dibujarCursor(agarrada >= 0);
}

// ------------------------------------------------------------------
//  COMBATE: soldado en la trinchera
// ------------------------------------------------------------------
#define MAX_ENEM  10
#define WORLD_W   1600     // largo de la trinchera
#define HORIZ     250      // linea del horizonte
#define PAR_ALTO  360      // altura del parapeto (de pie)
#define PAR_BAJO  150      // altura del parapeto (agachado)

typedef struct {
    int vivo, hp, cd, flash, fx, tipo;
    float x, z, zs, vx, vz;
} Enem;

static Enem enem[MAX_ENEM];
static int wMun[META_ARMAS], wRes[META_ARMAS];
static int cArma, cSwitch;
static float cX, cCover;
static int cHp, cRecarga, cBajas, cPuntos, cCabezas, cObj;
static int cSpawn, cFin, cFinT, cDano, cCadencia, cRetro, cDisparoFx, cRumble;

static float parapetoY(void) { return PAR_ALTO - (PAR_ALTO - PAR_BAJO) * cCover; }

static void combateIniciar(void) {
    memset(enem, 0, sizeof(enem));
    for (int a = 0; a < META_ARMAS; a++) {
        wMun[a] = ARMAS[a].mag;
        wRes[a] = ARMAS[a].reserva + bonusMag[a];
    }
    cArma = 2;
    cSwitch = 0;
    cX = WORLD_W * 0.5f; cCover = 0;
    cHp = 100; cRecarga = 0; cBajas = 0; cPuntos = 0; cCabezas = 0;
    cObj = 20 + dificultad * 10;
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
    float ts = e->tipo ? 1.25f : 1.0f;
    float sc = (0.35f + e->z * 1.1f) * ts;
    *w  = 34.0f * sc;
    *h  = 80.0f * sc;
    *cx = 320.0f + (e->x - cX) * (0.3f + 0.7f * e->z);
    *fy = HORIZ + 5.0f + e->z * 150.0f;
}

static void combateDisparar(float px, float py) {
    const Arma *A = &ARMAS[cArma];
    int best = -1, cabeza = 0;
    float bestZ = -1.0f;
    for (int i = 0; i < MAX_ENEM; i++) {
        if (!enem[i].vivo) continue;
        float cx, fy, w, h;
        enemGeom(&enem[i], &cx, &fy, &w, &h);
        float top = fy - h;
        bool hCab = dentro(px, py, cx - w * 0.22f, top, w * 0.44f, h * 0.24f);
        bool hCue = dentro(px, py, cx - w * 0.5f, top + h * 0.24f, w, h * 0.76f);
        if ((hCab || hCue) && enem[i].z > bestZ) {
            best = i; bestZ = enem[i].z; cabeza = hCab;
        }
    }
    if (best < 0) return;
    Enem *e = &enem[best];
    e->flash = 4;
    e->hp -= cabeza ? A->danio * 4 : A->danio;
    if (e->hp <= 0) {
        e->vivo = 0;
        cBajas++;
        if (cabeza) cCabezas++;
        cPuntos += (cabeza ? 150 : 100) + (e->tipo ? 100 : 0) + (int)((1.0f - e->z) * 100.0f);
    } else {
        cPuntos += 10;
    }
}

static void combateActualizar(void) {
    if (cDano > 0) cDano--;
    if (cRetro > 0) cRetro--;
    if (cDisparoFx > 0) cDisparoFx--;
    if (cCadencia > 0) cCadencia--;
    if (cSwitch > 0) cSwitch--;
    if (cRumble > 0 && --cRumble == 0) WPAD_Rumble(0, 0);

    // cobertura (Z) y movimiento por la trinchera (stick)
    float target = inZ ? 1.0f : 0.0f;
    cCover += (target - cCover) * 0.25f;
    if (fabsf(target - cCover) < 0.03f) cCover = target;
    cX += stX * 4.5f * (1.0f - cCover);
    if (cX < 0) cX = 0;
    if (cX > WORLD_W) cX = WORLD_W;

    // cambio de arma
    if (cSwitch == 0) {
        if (inC || inRt) { cArma = (cArma + 1) % META_ARMAS; cSwitch = 18; cRecarga = 0; }
        else if (inLf)   { cArma = (cArma + META_ARMAS - 1) % META_ARMAS; cSwitch = 18; cRecarga = 0; }
    }
    const Arma *A = &ARMAS[cArma];

    // recarga
    if (cRecarga > 0) {
        if (--cRecarga == 0) { wRes[cArma]--; wMun[cArma] = A->mag; }
    } else if (cSwitch == 0 && wRes[cArma] > 0 && ((inReload && wMun[cArma] < A->mag) || wMun[cArma] == 0)) {
        cRecarga = A->rec;
    }

    // disparo
    bool quiere = A->autom ? inFire : inFireDown;
    if (quiere && cRecarga == 0 && cSwitch == 0 && cCover < 0.3f && wMun[cArma] > 0 && cCadencia == 0) {
        wMun[cArma]--;
        cCadencia = A->cad;
        cRetro = 3 + A->danio;
        cDisparoFx = 3;
        cRumble = (A->danio > 2) ? 8 : 4;
        WPAD_Rumble(0, 1);
        float px = curX + (float)(rand() % (2 * A->disp + 1) - A->disp);
        float py = curY + (float)(rand() % (2 * A->disp + 1) - A->disp);
        combateDisparar(px, py);
    }

    // aparicion de enemigos
    int vivos = 0;
    for (int i = 0; i < MAX_ENEM; i++) if (enem[i].vivo) vivos++;
    int maxVivos = 3 + dificultad + cBajas / 8;
    if (maxVivos > MAX_ENEM) maxVivos = MAX_ENEM;
    if (--cSpawn <= 0) {
        if (vivos < maxVivos) {
            for (int i = 0; i < MAX_ENEM; i++) {
                if (enem[i].vivo) continue;
                Enem *e = &enem[i];
                memset(e, 0, sizeof(*e));
                e->vivo = 1;
                e->tipo = (cBajas >= 8 && rand() % 4 == 0) ? 1 : 0;
                e->hp = (e->tipo ? 14 : 6) + (dificultad == 2 ? 2 : 0);
                float ex = (rand() % 10 < 6) ? cX + (float)(rand() % 1000 - 500) : (float)(rand() % WORLD_W);
                if (ex < 0) ex = 0;
                if (ex > WORLD_W) ex = WORLD_W;
                e->x = ex;
                e->zs = 0.72f + (rand() % 7) / 100.0f;
                e->vx = ((rand() % 100) - 50) / 100.0f;
                e->vz = (0.0016f + dificultad * 0.0004f + cBajas * 0.00002f) * (e->tipo ? 0.7f : 1.0f);
                e->cd = 60 + rand() % 60;
                break;
            }
        }
        int t = 80 - dificultad * 15 - (cBajas * 2 > 35 ? 35 : cBajas * 2);
        if (t < 25) t = 25;
        cSpawn = t + rand() % 40;
    }

    // movimiento y disparos enemigos (solo disparan si estan en pantalla)
    for (int i = 0; i < MAX_ENEM; i++) {
        Enem *e = &enem[i];
        if (!e->vivo) continue;
        if (e->flash > 0) e->flash--;
        if (e->fx > 0) e->fx--;
        e->x += e->vx;
        if (e->x < 0) { e->x = 0; e->vx = -e->vx; }
        if (e->x > WORLD_W) { e->x = WORLD_W; e->vx = -e->vx; }
        if (e->z < e->zs) { e->z += e->vz; continue; }
        float cx, fy, w, h;
        enemGeom(e, &cx, &fy, &w, &h);
        bool vis = cx > -10 && cx < 650;
        if (!vis) { if (e->cd > 40) e->cd--; continue; }
        if (--e->cd <= 0) {
            e->cd = 90 - dificultad * 15 + rand() % 40;
            e->fx = 4;
            if (cCover < 0.6f) { cHp -= 5 + dificultad * 2 + (e->tipo ? 3 : 0); cDano = 14; }
        }
    }

    if (cHp <= 0) { cHp = 0; cFin = 1; }
    else if (cBajas >= cObj) cFin = 3;
    else {
        bool sin = true;
        for (int a = 0; a < META_ARMAS; a++) if (wMun[a] > 0 || wRes[a] > 0) sin = false;
        if (sin && cRecarga == 0) cFin = 2;
    }
    if (cFin) WPAD_Rumble(0, 0);
}

static void dibujarEnem(const Enem *e) {
    float cx, fy, w, h;
    enemGeom(e, &cx, &fy, &w, &h);
    float top = fy - h;
    int base = e->tipo ? 62 : 90;
    int c = e->flash > 0 ? 235 : base;

    sombraSuave(cx, fy, w * 0.75f, h * 0.06f + 2, 170);
    quad(cx - w * 0.35f, fy, cx + w * 0.35f, fy,
         cx + w * 0.35f + h * 0.55f, fy - h * 0.10f, cx - w * 0.35f + h * 0.55f, fy - h * 0.10f, GA(0, 85));

    rect(cx - w * 0.30f, fy - h * 0.38f, w * 0.24f, h * 0.38f, G((int)(c * 0.6f)));
    rect(cx + w * 0.06f, fy - h * 0.38f, w * 0.24f, h * 0.38f, G((int)(c * 0.6f)));
    rect(cx - w * 0.50f, fy - h * 0.76f, w, h * 0.40f, G(c));
    rect(cx - w * 0.50f, fy - h * 0.76f, w, h * 0.05f + 1, G(c > 200 ? 255 : 130));
    if (e->tipo) rect(cx - w * 0.40f, fy - h * 0.70f, w * 0.8f, h * 0.22f, G(c > 200 ? 255 : 40));   // chaleco
    rect(cx - w * 0.64f, fy - h * 0.74f, w * 0.14f, h * 0.32f, G((int)(c * 0.8f)));
    rect(cx + w * 0.50f, fy - h * 0.74f, w * 0.14f, h * 0.32f, G((int)(c * 0.8f)));
    rect(cx + w * 0.30f, fy - h * 0.60f, w * 0.55f, h * 0.06f + 1, G(20));
    rect(cx - w * 0.22f, top + h * 0.04f, w * 0.44f, h * 0.20f, G(c > 200 ? 255 : 150));
    rect(cx - w * 0.28f, top, w * 0.56f, h * 0.10f + (e->tipo ? h * 0.04f : 0), G(35));
    if (e->fx > 0) disco(cx + w * 0.9f, fy - h * 0.58f, w * 0.14f + 2, G(255));
}

static void dibujarMira(float x, float y, GXColor c) {
    rect(x - 14, y - 1, 9, 2, c);
    rect(x + 5,  y - 1, 9, 2, c);
    rect(x - 1, y - 14, 2, 9, c);
    rect(x - 1, y + 5,  2, 9, c);
    rect(x - 1, y - 1, 2, 2, c);
}

static void dibujarArmaCombate(void) {
    const Arma *A = &ARMAS[cArma];
    const float f = 1.5f;
    float gx = 520.0f - A->bx1 * f - cRetro * 2.0f;
    float bob = sinf(uiFrame * 0.2f) * 3.0f * fabsf(stX) * (1.0f - cCover);
    float gy = SH - 10.0f - A->by1 * f + cRetro * 1.5f + cCover * 230.0f + (cRecarga > 0 ? 30.0f : 0.0f) + cSwitch * 5.0f + bob;
    sombraSuave(gx + 130, gy + A->by1 * f + 4, 200, 12, 100);
    dibujarFusil(cArma, gx + 9, gy + 10, f, 1);
    dibujarFusil(cArma, gx, gy, f, 0);
    if (cDisparoFx > 0) {
        float mx = gx + (A->ox[P_CANON] + 84 * A->esc[P_CANON]) * f;
        float my = gy + (A->oy[P_CANON] + 8 * A->esc[P_CANON]) * f;
        lineQ(mx, my, curX, curY, 2, GA(240, 150));
        disco(mx + 8, my, 16, GA(255, 200));
        disco(mx + 8, my, 8, G(255));
    }
}

static void dibujarParapeto(void) {
    float pt = parapetoY();
    rectG(0, pt, SW, SH - pt, G(60), G(22));
    int filas = (int)((SH - pt) / 24.0f) + 1;
    for (int r = 0; r < filas; r++) {
        float y = pt + 4 + r * 24;
        float desp = (r & 1) ? 38.0f : 0.0f;
        float start = -fmodf(cX + desp, 76.0f);
        for (float x = start; x < SW; x += 76.0f) {
            u32 wi = (u32)((int)floorf((x + cX) / 76.0f) + 1000 + r * 53);
            int v = (int)(hrand(wi) * 16.0f);
            int tope = 118 - r * 3 + v;
            if (tope < 62) tope = 62;
            rectG(x + 2, y, 72, 22, G(tope), G(tope - 42));
            rect(x + 2, y, 72, 2, GA(255, 40));
            rect(x + 2, y + 20, 72, 2, GA(0, 90));
            rect(x + 30, y + 9, 10, 2, GA(0, 60));
        }
    }
    rect(0, pt - 6, SW, 8, G(46));                          // borde de tierra
    rectG(0, pt - 22, SW, 16, GA(0, 0), GA(0, 100));        // sombra del parapeto sobre el campo
    // postes de madera de la trinchera (cada 400 px del mundo)
    for (int k = 0; k <= WORLD_W / 400; k++) {
        float sx = 320.0f + (k * 400.0f - cX);
        if (sx < -20 || sx > SW + 20) continue;
        rect(sx - 6 + 3, pt - 32 + 3, 12, 36, GA(0, 100));
        rectGH(sx - 6, pt - 32, 12, 36, G(105), G(60));
    }
}

static void dibujarEscena(void) {
    rectG(0, 0, SW, HORIZ, G(55), G(150));                      // cielo
    for (int k = 0; k < 9; k++) {                               // colinas lejanas (parallax)
        float hx = k * 300.0f - cX * 0.2f;
        if (hx < -260 || hx > SW) continue;
        float hh = 28.0f + (float)((k * 37) % 40);
        quad(hx, HORIZ, hx + 40, HORIZ - hh, hx + 180, HORIZ - hh * 0.8f, hx + 240, HORIZ, G(92));
    }
    rectG(0, HORIZ - 30, SW, 30, GA(150, 0), GA(150, 90));      // neblina
    rectG(0, HORIZ, SW, SH - HORIZ, G(82), G(28));              // suelo
    rectG(0, HORIZ, SW, 14, GA(0, 90), GA(0, 0));
    float shift = fmodf(cX * 0.9f, 160.0f);
    for (int k = -4; k <= 9; k++) {
        float xb = k * 160.0f - shift;
        lineQ(320 + (xb - 320) * 0.15f, HORIZ, xb, SH, 2, G(52));
    }
    for (int i = 1; i <= 4; i++) rect(0, HORIZ + i * i * 12.0f, SW, 2, G(58));

    // alambrada lejana
    for (int k = 0; k <= WORLD_W / 100; k++) {
        float sx = 320.0f + (k * 100.0f - cX) * 0.475f;
        if (sx < -10 || sx > SW + 10) continue;
        rect(sx - 1, HORIZ + 14, 2, 22, G(30));
        rect(sx, HORIZ + 36, 2, 2, GA(0, 80));
        lineQ(sx, HORIZ + 20, sx + 47.5f, HORIZ + 24, 1, G(40));
    }

    // enemigos de lejos a cerca
    int idx[MAX_ENEM], n = 0;
    for (int i = 0; i < MAX_ENEM; i++) if (enem[i].vivo) idx[n++] = i;
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (enem[idx[b]].z < enem[idx[a]].z) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    for (int k = 0; k < n; k++) dibujarEnem(&enem[idx[k]]);

    dibujarParapeto();
    dibujarArmaCombate();

    if (cCover < 0.3f) {
        dibujarMira(curX + 1, curY + 1, G(10));
        dibujarMira(curX, curY, G(255));
    }
    if (cDano > 0) rect(0, 0, SW, SH, GA(230, cDano * 8));      // golpe recibido
}

static void dibujarHud(void) {
    char b[64];
    const Arma *A = &ARMAS[cArma];
    rect(0, 0, SW, 44, GA(0, 165));
    rectG(0, 44, SW, 8, GA(0, 90), GA(0, 0));
    snprintf(b, sizeof(b), "BAJAS: %d/%d", cBajas, cObj);
    textS(14, 6, 2, b, G(255));
    snprintf(b, sizeof(b), "PUNTOS: %d", cPuntos);
    textS(14, 25, 2, b, G(210));

    // minimapa de la trinchera
    float mx0 = 200, mw = 240;
    rect(mx0, 14, mw, 14, GA(0, 160));
    contorno(mx0, 14, mw, 14, 1, G(150));
    rect(mx0 + (cX - 320) / WORLD_W * mw, 26, 640.0f / WORLD_W * mw, 2, G(200));
    for (int i = 0; i < MAX_ENEM; i++) {
        if (!enem[i].vivo) continue;
        rect(mx0 + enem[i].x / WORLD_W * mw - 1, 16, 3, 10, G(enem[i].z > 0.6f ? 255 : 130));
    }
    rect(mx0 + cX / WORLD_W * mw - 2, 10, 4, 22, G(255));
    text(mx0, 32, 1, "TRINCHERA", G(140));

    // salud
    text(468, 6, 2, "SALUD", G(200));
    contorno(468, 24, 154, 14, 2, G(230));
    rect(470, 26, 150.0f * cHp / 100.0f, 10, G(cHp > 30 ? 220 : 130));

    // arma y municion
    rect(0, SH - 52, 330, 52, GA(0, 170));
    snprintf(b, sizeof(b), "%s", A->nombre);
    textS(12, SH - 46, 2, b, G(255));
    snprintf(b, sizeof(b), "MUN: %d/%d   RES: %d", wMun[cArma], A->mag, wRes[cArma]);
    textS(12, SH - 25, 2, b, G(230));
    if (cRecarga > 0) textCenterS(190, 3, "RECARGANDO...", G(255));
    else if (wMun[cArma] == 0 && wRes[cArma] == 0) textCenterS(190, 3, "SIN MUNICION: C CAMBIA ARMA", G(255));
    if (cCover > 0.6f) textCenterS(120, 3, "AGACHADO", G(190));
}

static void dibujarFin(void) {
    char b[48];
    rect(0, 0, SW, SH, GA(0, 175));
    const char *tit = cFin == 3 ? "MISION CUMPLIDA!" : (cFin == 1 ? "CAISTE EN COMBATE" : "SIN MUNICION");
    textCenterS(80, 6, tit, G(255));
    snprintf(b, sizeof(b), "BAJAS: %d/%d", cBajas, cObj);
    textCenterS(180, 4, b, G(240));
    snprintf(b, sizeof(b), "CABEZAS: %d", cCabezas);
    textCenterS(225, 4, b, G(200));
    snprintf(b, sizeof(b), "PUNTOS: %d", cPuntos);
    textCenterS(270, 4, b, G(240));
    if (cFinT > 45) textCenterS(370, 3, "A: REPETIR MISION   1: MENU", G(200));
}

static void combateFrame(void) {
    if (inHome) { combateSalir(); return; }

    float pt = parapetoY();
    if (curY > pt - 6) curY = pt - 6;
    if (curY < 46) curY = 46;

    bool pausado = !hayNunchuk;
    if (!pausado) {
        if (!cFin) {
            combateActualizar();
        } else {
            cFinT++;
            if (cFinT > 45) {
                if (inA) { combateIniciar(); return; }
                if (inOne) { combateSalir(); return; }
            }
        }
    }
    dibujarEscena();
    dibujarHud();
    if (cFin) dibujarFin();
    if (pausado) {
        rect(0, 0, SW, SH, GA(0, 190));
        panel(90, 150, 460, 160, G(50), G(24), G(220));
        textCenterS(172, 4, "CONECTA EL NUNCHUK", G(255));
        textCenter(222, 2, "ES OBLIGATORIO EN EL CAMPO DE BATALLA", G(200));
        textCenter(250, 2, "STICK: MOVERTE   Z: AGACHARTE", G(160));
        textCenter(274, 2, "HOME: MENU", G(160));
    }
}

// ------------------------------------------------------------------
//  BRIEFING (pasa solo al campo tras entregar la ultima arma)
// ------------------------------------------------------------------
static int briefT = 0;

static void iniciarBrief(void) {
    briefT = 0;
    for (int a = 0; a < META_ARMAS; a++) {
        float fac = (dificultad == 0) ? 1.5f : (dificultad == 1) ? 1.0f : 0.8f;
        bonusMag[a] = (tiempos[a] <= (u32)(ARMAS[a].par * 1000 * fac)) ? 1 : 0;
    }
    WPAD_Rumble(0, 0);
    estado = S_BRIEF;
}

static void briefFrame(void) {
    briefT++;
    if (inHome) { estado = S_MENU; return; }
    if (inA || briefT > 480) { combateIniciar(); return; }

    char b[64], t[24];
    rectG(0, 0, SW, SH, G(52), G(10));
    textCenterS(14, 4, "ORDEN DE MISION", G(255));
    textCenter(52, 2, "TU EQUIPO LISTO PARA EL FRENTE", G(160));
    for (int i = 0; i < META_ARMAS; i++) {
        float y = 76.0f + i * 46.0f;
        panel(20, y, 600, 40, G(46), G(24), G(100));
        dibujarArmaCentrada(i, 80, y + 22, 90, 1);
        dibujarArmaCentrada(i, 77, y + 19, 90, 0);
        textS(150, y + 5, 2, ARMAS[i].nombre, G(255));
        fmtTiempo(t, sizeof(t), tiempos[i]);
        snprintf(b, sizeof(b), "TIEMPO: %s", t);
        textS(150, y + 23, 2, b, G(180));
        snprintf(b, sizeof(b), "CARGADORES: %d", ARMAS[i].reserva + bonusMag[i]);
        textS(390, y + 5, 2, b, G(220));
        if (bonusMag[i]) textS(390, y + 23, 2, "+1 BONUS RAPIDEZ", G(255));
    }
    snprintf(b, sizeof(b), "MISION: ELIMINA %d ENEMIGOS", 20 + dificultad * 10);
    textCenterS(318, 2, b, G(255));
    textCenter(342, 2, "NUNCHUK OBLIGATORIO EN EL CAMPO", G(200));
    textCenter(364, 2, "STICK: MOVER   Z: AGACHAR   B: DISPARAR", G(170));
    textCenter(386, 2, "A: RECARGAR   C: CAMBIAR DE ARMA", G(170));
    snprintf(b, sizeof(b), "A: AL FRENTE   AUTO EN %d", (480 - briefT) / 60 + 1);
    textCenterS(424, 3, b, G(230));
}

// ------------------------------------------------------------------
//  MENU / AYUDA
// ------------------------------------------------------------------
static void menuFrame(void) {
    char opc[3][32];
    snprintf(opc[0], 32, "JUGAR");
    snprintf(opc[1], 32, "DIFICULTAD: %s", DIF_NOMBRES[dificultad]);
    snprintf(opc[2], 32, "AYUDA");

    if (irValida)
        for (int i = 0; i < 3; i++)
            if (dentro(curX, curY, 150, 275 + i * 46, 340, 36)) opcionMenu = i;
    if (inUp) opcionMenu = (opcionMenu + 2) % 3;
    if (inDn) opcionMenu = (opcionMenu + 1) % 3;
    if (opcionMenu == 1) {
        if (inLf && dificultad > 0) dificultad--;
        if (inRt && dificultad < 2) dificultad++;
    }
    if (inHome) { exit(0); }
    if (inTwo) {                                   // atajo de pruebas: directo al combate con todo el arsenal
        for (int a = 0; a < META_ARMAS; a++) { tiempos[a] = 999999; bonusMag[a] = 0; }
        combateIniciar();
        return;
    }
    if (inA) {
        switch (opcionMenu) {
            case 0: iniciarTaller(); return;
            case 1: dificultad = (dificultad + 1) % 3; break;
            case 2: estado = S_AYUDA; return;
        }
    }

    // dibujo
    rectG(0, 0, SW, SH, G(46), G(10));
    int a = (int)((uiFrame / 150) % META_ARMAS);
    sombraSuave(320, 218, 190, 14, 140);
    dibujarArmaCentrada(a, 326, 166, 330, 1);
    dibujarArmaCentrada(a, 320, 158, 330, 0);
    textCenterS(226, 2, ARMAS[a].nombre, G(190));
    textCenterS(14, 7, "TALLER B-N", G(255));
    textCenterS(72, 3, "ENSAMBLE Y TRINCHERA", G(170));

    for (int i = 0; i < 3; i++) {
        bool sel = (i == opcionMenu);
        panel(150, 275.0f + i * 46, 340, 36, sel ? G(150) : G(55), sel ? G(95) : G(28), sel ? G(255) : G(110));
        textCenterS(275.0f + i * 46 + 8, 3, opc[i], sel ? G(255) : G(190));
        if (sel) textS(162, 275.0f + i * 46 + 8, 3, ">", G(255));
    }
    textCenter(432, 2, "A: ELEGIR   HOME: SALIR", G(110));
    textCenter(452, 2, "PARA COMBATE USA WIIMOTE Y NUNCHUK", G(90));
    dibujarCursor(false);
}

static void ayudaFrame(void) {
    if (inHome || inA || inB) { estado = S_MENU; return; }
    rectG(0, 0, SW, SH, G(46), G(10));
    textCenterS(16, 5, "AYUDA", G(255));
    panel(24, 66, 592, 360, G(48), G(24), G(120));
    static const char *L[] = {
        "TALLER:",
        "A/Z: AGARRAR     B/C: GIRAR PIEZA",
        "ENCAJA LA PIEZA EN EL PLANO",
        "AGARRA SU HERRAMIENTA Y MANTEN A SOBRE ELLA",
        "1/Y: MOSTRAR U OCULTAR EL PLANO",
        "LLEVA EL ARMA LISTA A ENTREGA",
        "",
        "TRINCHERA: NUNCHUK OBLIGATORIO",
        "STICK: MOVERTE    PUNTERO: APUNTAR",
        "B: DISPARAR       A: RECARGAR",
        "Z: AGACHARTE      C: CAMBIAR DE ARMA",
        "CABEZA = MUCHO MAS DANO",
        "HOME: VOLVER",
    };
    for (int i = 0; i < 13; i++) {
        bool titulo = (L[i][0] != 0 && (L[i][strlen(L[i]) - 1] == ':' || L[i][0] == 'T'));
        if (i == 7) titulo = true;
        textS(44, 80 + i * 26, 2, L[i], titulo ? G(255) : G(190));
    }
    dibujarCursor(false);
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
    calcLayouts();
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
            case S_BRIEF:    briefFrame();    break;
            case S_COMBATE:  combateFrame();  break;
        }
        present();
    }
    return 0;
}
