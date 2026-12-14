#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>
#include <gccore.h>
#include <wiiuse/wpad.h>

#define DEFAULT_FIFO_SIZE (256 * 1024)

static void *xfb = NULL;
static void *gp_fifo = NULL;
static GXRModeObj *rmode = NULL;

enum {
    PIEZA_REC_INF = 0,
    PIEZA_REC_SUP,
    PIEZA_CANON,
    PIEZA_CULATA,
    PIEZA_MIRA,
    NUM_PIEZAS
};

typedef struct {
    int w;
    int h;
    int x;
    int y;
    int rot;       // 0 = horizontal, 1 = vertical
    int acoplada;  // 0 = suelta, 1 = unida automáticamente al conjunto
    u8 *tex_h;     // Buffer I8 (0 = negro, 255 = blanco)
    u8 *tex_v;     // Buffer I8 rotado 90°
    GXTexObj tobj_h;
    GXTexObj tobj_v;
} Pieza;

static Pieza piezas[NUM_PIEZAS];

static u8 *AllocAligned32(int size) {
    int aligned = (size + 31) & ~31;
    u8 *ptr = (u8 *)memalign(32, aligned);
    if (ptr) memset(ptr, 0, aligned);
    return ptr;
}

static void RotarI8_90(const u8 *src, u8 *dst, int w, int h) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int nx = h - 1 - y;
            int ny = x;
            dst[ny * h + nx] = src[y * w + x];
        }
    }
}

static void SetPx(u8 *buf, int w, int h, int x, int y, u8 val) {
    if (x < 0 || x >= w || y < 0 || y >= h) return;
    buf[y * w + x] = val;
}

static void FillRectI8(u8 *buf, int w, int h, int x, int y, int rw, int rh, u8 val) {
    for (int py = 0; py < rh; py++) {
        for (int px = 0; px < rw; px++) {
            SetPx(buf, w, h, x + px, y + py, val);
        }
    }
}

static void BorderI8(u8 *buf, int w, int h, int x, int y, int rw, int rh, int t, u8 val) {
    FillRectI8(buf, w, h, x, y, rw, t, val);
    FillRectI8(buf, w, h, x, y + rh - t, rw, t, val);
    FillRectI8(buf, w, h, x, y, t, rh, val);
    FillRectI8(buf, w, h, x + rw - t, y, t, rh, val);
}

static void GenerarTexturasPiezas(void) {
    // 0: Receptor Inferior (96x32)
    piezas[PIEZA_REC_INF].w = 96;
    piezas[PIEZA_REC_INF].h = 32;
    piezas[PIEZA_REC_INF].tex_h = AllocAligned32(96 * 32);
    piezas[PIEZA_REC_INF].tex_v = AllocAligned32(32 * 96);
    {
        u8 *b = piezas[PIEZA_REC_INF].tex_h;
        int w = 96, h = 32;
        BorderI8(b, w, h, 2, 2, w - 4, 16, 2, 255);
        for (int i = 0; i < 12; i++) {
            FillRectI8(b, w, h, 22 - (i / 3), 18 + i, 12, 1, 255);
            BorderI8(b, w, h, 22 - (i / 3), 18 + i, 12, 1, 1, 255);
        }
        FillRectI8(b, w, h, 19, 29, 12, 2, 255);
        BorderI8(b, w, h, 36, 18, 18, 10, 2, 255);
        FillRectI8(b, w, h, 43, 20, 2, 6, 255);
        FillRectI8(b, w, h, 12, 8, 4, 4, 255);
        FillRectI8(b, w, h, 80, 8, 4, 4, 255);
        RotarI8_90(b, piezas[PIEZA_REC_INF].tex_v, w, h);
    }

    // 1: Receptor Superior (96x20)
    piezas[PIEZA_REC_SUP].w = 96;
    piezas[PIEZA_REC_SUP].h = 20;
    piezas[PIEZA_REC_SUP].tex_h = AllocAligned32(96 * 20);
    piezas[PIEZA_REC_SUP].tex_v = AllocAligned32(20 * 96);
    {
        u8 *b = piezas[PIEZA_REC_SUP].tex_h;
        int w = 96, h = 20;
        BorderI8(b, w, h, 2, 4, w - 4, h - 6, 2, 255);
        for (int x = 14; x <= 78; x += 6) {
            FillRectI8(b, w, h, x, 1, 3, 3, 255);
        }
        BorderI8(b, w, h, 38, 8, 22, 8, 2, 255);
        FillRectI8(b, w, h, 42, 11, 14, 2, 255);
        RotarI8_90(b, piezas[PIEZA_REC_SUP].tex_v, w, h);
    }

    // 2: Cañón (84x16)
    piezas[PIEZA_CANON].w = 84;
    piezas[PIEZA_CANON].h = 16;
    piezas[PIEZA_CANON].tex_h = AllocAligned32(84 * 16);
    piezas[PIEZA_CANON].tex_v = AllocAligned32(16 * 84);
    {
        u8 *b = piezas[PIEZA_CANON].tex_h;
        int w = 84, h = 16;
        FillRectI8(b, w, h, 0, 4, w - 10, 8, 255);
        FillRectI8(b, w, h, 2, 6, w - 14, 4, 0);
        FillRectI8(b, w, h, 18, 2, 4, 12, 255);
        FillRectI8(b, w, h, 52, 2, 4, 12, 255);
        BorderI8(b, w, h, w - 10, 2, 10, 12, 2, 255);
        FillRectI8(b, w, h, w - 5, 4, 3, 3, 255);
        FillRectI8(b, w, h, w - 5, 9, 3, 3, 255);
        RotarI8_90(b, piezas[PIEZA_CANON].tex_v, w, h);
    }

    // 3: Culata (64x36)
    piezas[PIEZA_CULATA].w = 64;
    piezas[PIEZA_CULATA].h = 36;
    piezas[PIEZA_CULATA].tex_h = AllocAligned32(64 * 36);
    piezas[PIEZA_CULATA].tex_v = AllocAligned32(36 * 64);
    {
        u8 *b = piezas[PIEZA_CULATA].tex_h;
        int w = 64, h = 36;
        FillRectI8(b, w, h, w - 8, 2, 7, 32, 255);
        FillRectI8(b, w, h, 2, 6, w - 9, 5, 255);
        for (int x = 2; x < w - 8; x++) {
            int y = 20 + ((x - 2) * 10) / (w - 10);
            FillRectI8(b, w, h, x, y, 2, 4, 255);
        }
        FillRectI8(b, w, h, 28, 11, 4, 18, 255);
        RotarI8_90(b, piezas[PIEZA_CULATA].tex_v, w, h);
    }

    // 4: Mira (36x22)
    piezas[PIEZA_MIRA].w = 36;
    piezas[PIEZA_MIRA].h = 22;
    piezas[PIEZA_MIRA].tex_h = AllocAligned32(36 * 22);
    piezas[PIEZA_MIRA].tex_v = AllocAligned32(22 * 36);
    {
        u8 *b = piezas[PIEZA_MIRA].tex_h;
        int w = 36, h = 22;
        FillRectI8(b, w, h, 4, h - 4, w - 8, 3, 255);
        FillRectI8(b, w, h, 8, 12, 3, 7, 255);
        FillRectI8(b, w, h, w - 11, 12, 3, 7, 255);
        BorderI8(b, w, h, 2, 3, w - 4, 10, 2, 255);
        FillRectI8(b, w, h, 14, 5, 8, 6, 255);
        FillRectI8(b, w, h, 16, 7, 4, 2, 0);
        RotarI8_90(b, piezas[PIEZA_MIRA].tex_v, w, h);
    }

    for (int i = 0; i < NUM_PIEZAS; i++) {
        DCFlushRange(piezas[i].tex_h, piezas[i].w * piezas[i].h);
        DCFlushRange(piezas[i].tex_v, piezas[i].h * piezas[i].w);
        GX_InitTexObj(&piezas[i].tobj_h, piezas[i].tex_h, piezas[i].w, piezas[i].h,
                      GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GX_InitTexObj(&piezas[i].tobj_v, piezas[i].tex_v, piezas[i].h, piezas[i].w,
                      GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    }
}

static void GetPiezaSize(const Pieza *p, int *out_w, int *out_h) {
    if (p->rot) {
        *out_w = p->h;
        *out_h = p->w;
    } else {
        *out_w = p->w;
        *out_h = p->h;
    }
}

static void GetObjetivoPieza(int idx, int base_x, int base_y, int *ox, int *oy) {
    switch (idx) {
        case PIEZA_REC_INF:
            *ox = base_x;
            *oy = base_y;
            break;
        case PIEZA_REC_SUP:
            *ox = base_x;
            *oy = base_y - 16;
            break;
        case PIEZA_CANON:
            *ox = base_x + 94;
            *oy = base_y - 12;
            break;
        case PIEZA_CULATA:
            *ox = base_x - 62;
            *oy = base_y - 8;
            break;
        case PIEZA_MIRA:
            *ox = base_x + 28;
            *oy = base_y - 36;
            break;
    }
}

static void SortearPosicionesAleatorias(int screen_w, int screen_h) {
    int safe_left = 36;
    int safe_right = screen_w - 155;
    int safe_top = 68;
    int safe_bottom = screen_h - 42;

    for (int i = 0; i < NUM_PIEZAS; i++) {
        int pw, ph;
        piezas[i].rot = 0;
        piezas[i].acoplada = 0;
        GetPiezaSize(&piezas[i], &pw, &ph);

        int max_x = safe_right - pw;
        int max_y = safe_bottom - ph;
        if (max_x < safe_left + 10) max_x = safe_left + 10;
        if (max_y < safe_top + 10) max_y = safe_top + 10;

        piezas[i].x = safe_left + (rand() % (max_x - safe_left + 1));
        piezas[i].y = safe_top + (rand() % (max_y - safe_top + 1));
    }
}

static void GX_DrawQuadBN(float x, float y, float w, float h, u8 shade) {
    u32 rgba = (shade << 24) | (shade << 16) | (shade << 8) | 0xFF;
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
        GX_Position2f32(x, y);
        GX_Color1u32(rgba);

        GX_Position2f32(x + w, y);
        GX_Color1u32(rgba);

        GX_Position2f32(x + w, y + h);
        GX_Color1u32(rgba);

        GX_Position2f32(x, y + h);
        GX_Color1u32(rgba);
    GX_End();
}

static void GX_DrawRectOutlineBN(float x, float y, float w, float h, float t, u8 shade) {
    GX_DrawQuadBN(x, y, w, t, shade);
    GX_DrawQuadBN(x, y + h - t, w, t, shade);
    GX_DrawQuadBN(x, y, t, h, shade);
    GX_DrawQuadBN(x + w - t, y, t, h, shade);
}

static const u8 FONT5X7[128][7] = {
    ['0'] = {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},
    ['1'] = {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    ['2'] = {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F},
    ['3'] = {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E},
    ['4'] = {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
    ['5'] = {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    ['6'] = {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
    ['7'] = {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    ['8'] = {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    ['9'] = {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    [':'] = {0x00,0x04,0x04,0x00,0x04,0x04,0x00},
    ['/'] = {0x01,0x02,0x02,0x04,0x08,0x08,0x10},
    ['-'] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    ['!'] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    ['['] = {0x1E,0x10,0x10,0x10,0x10,0x10,0x1E},
    [']'] = {0x0F,0x01,0x01,0x01,0x01,0x01,0x0F},
    ['>'] = {0x10,0x08,0x04,0x02,0x04,0x08,0x10},
    ['<'] = {0x02,0x04,0x08,0x10,0x08,0x04,0x02},
    ['+'] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    [' '] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    ['A'] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
    ['B'] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    ['C'] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    ['D'] = {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},
    ['E'] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    ['F'] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    ['G'] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    ['H'] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    ['I'] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    ['J'] = {0x07,0x02,0x02,0x02,0x12,0x12,0x0C},
    ['K'] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    ['L'] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    ['M'] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    ['N'] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    ['O'] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['P'] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    ['Q'] = {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    ['R'] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    ['S'] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    ['T'] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    ['U'] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['V'] = {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    ['W'] = {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
    ['X'] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    ['Y'] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    ['Z'] = {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
};

static void GX_DrawTextBN(float x, float y, float scale, const char *txt, u8 shade) {
    float step = 6.0f * scale;
    for (int i = 0; txt[i] != '\0'; i++) {
        unsigned char c = (unsigned char)txt[i];
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
        const u8 *glyph = (c < 128) ? FONT5X7[c] : FONT5X7[' '];
        for (int r = 0; r < 7; r++) {
            u8 row = glyph[r];
            for (int col = 0; col < 5; col++) {
                if (row & (1 << (4 - col))) {
                    GX_DrawQuadBN(x + i * step + col * scale, y + r * scale, scale, scale, shade);
                }
            }
        }
    }
}

static void GX_DrawPiezaSprite(Pieza *p) {
    int pw, ph;
    GetPiezaSize(p, &pw, &ph);

    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_LoadTexObj(p->rot ? &p->tobj_v : &p->tobj_h, GX_TEXMAP0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

    GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
        GX_Position2f32((float)p->x, (float)p->y);
        GX_TexCoord2f32(0.0f, 0.0f);

        GX_Position2f32((float)(p->x + pw), (float)p->y);
        GX_TexCoord2f32(1.0f, 0.0f);

        GX_Position2f32((float)(p->x + pw), (float)(p->y + ph));
        GX_TexCoord2f32(1.0f, 1.0f);

        GX_Position2f32((float)p->x, (float)(p->y + ph));
        GX_TexCoord2f32(0.0f, 1.0f);
    GX_End();

    GX_SetNumTexGens(0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
}

static void GX_Setup2D(int w, int h) {
    Mtx44 ortho;
    guOrtho(ortho, 0.0f, (float)h, 0.0f, (float)w, 0.0f, 100.0f);
    GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);

    Mtx modelview;
    guMtxIdentity(modelview);
    GX_LoadPosMtxImm(modelview, GX_PNMTX0);

    GX_SetViewport(0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
    GX_SetScissor(0, 0, w, h);

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);

    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);

    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
}

int main(int argc, char **argv) {
    VIDEO_Init();
    WPAD_Init();
    srand(SYS_Time());

    rmode = VIDEO_GetPreferredMode(NULL);
    int screen_w = rmode->fbWidth;
    int screen_h = rmode->efbHeight;

    xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));

    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    gp_fifo = memalign(32, DEFAULT_FIFO_SIZE);
    GX_Init(gp_fifo, DEFAULT_FIFO_SIZE);

    GXColor bg_color = {0, 0, 0, 255};
    GX_SetCopyClear(bg_color, GX_MAX_Z24);
    GX_SetDispCopyGamma(GX_GM_1_0);

    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, screen_w, screen_h);

    GenerarTexturasPiezas();

    int en_menu = 1;
    int opcion_menu = 0;
    int pieza_agarrada = -1;
    int offset_x = 0, offset_y = 0;
    int arma_completa = 0;
    int armas_entregadas = 0;

    int entrega_w = 112;
    int entrega_h = 112;
    int entrega_x = screen_w - entrega_w - 24;
    int entrega_y = (screen_h - entrega_h) / 2 + 12;

    ir_t ir;

    while (1) {
        WPAD_ScanPads();
        WPAD_IR(WPAD_CHAN_0, &ir);

        u32 pressed = WPAD_ButtonsDown(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);

        if (!en_menu && (pressed & WPAD_BUTTON_HOME)) exit(0);

        GX_Setup2D(screen_w, screen_h);

        if (en_menu) {
            int b1_x = 46, b1_y = 178, b1_w = 310, b1_h = 52;
            int b2_x = 46, b2_y = 248, b2_w = 310, b2_h = 52;

            if (pressed & (WPAD_BUTTON_UP | WPAD_BUTTON_DOWN)) {
                opcion_menu = !opcion_menu;
            }
            if (ir.valid) {
                int cx = (int)ir.x, cy = (int)ir.y;
                if (cx >= b1_x && cx <= b1_x + b1_w && cy >= b1_y && cy <= b1_y + b1_h) opcion_menu = 0;
                else if (cx >= b2_x && cx <= b2_x + b2_w && cy >= b2_y && cy <= b2_y + b2_h) opcion_menu = 1;
            }

            if ((pressed & WPAD_BUTTON_1) ||
                ((pressed & (WPAD_BUTTON_A | WPAD_BUTTON_PLUS)) && opcion_menu == 0)) {
                en_menu = 0;
                arma_completa = 0;
                pieza_agarrada = -1;
                SortearPosicionesAleatorias(screen_w, screen_h);
            } else if ((pressed & (WPAD_BUTTON_A | WPAD_BUTTON_PLUS | WPAD_BUTTON_HOME)) && opcion_menu == 1) {
                exit(0);
            }

            // Fondo negro puro y marco principal de taller
            GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 0);
            GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 255);
            GX_DrawRectOutlineBN(24, 24, (float)(screen_w - 48), (float)(screen_h - 48), 1, 255);

            // Cabecera con nombre del menú y línea separadora
            GX_DrawQuadBN(36, 42, (float)(screen_w - 72), 68, 0);
            GX_DrawRectOutlineBN(36, 42, (float)(screen_w - 72), 68, 2, 255);
            GX_DrawTextBN(52.0f, 54.0f, 3.0f, "BANCO DE ARMERIA", 255);
            GX_DrawTextBN(52.0f, 84.0f, 2.0f, "MENU PRINCIPAL // ENSAMBLAJE B-N", 255);

            // Panel decorativo lateral derecho con esquema geométrico de piezas
            int px = screen_w - 224, py = 132, pw = 172, ph = 188;
            GX_DrawRectOutlineBN((float)px, (float)py, (float)pw, (float)ph, 2, 255);
            GX_DrawTextBN((float)px + 14.0f, (float)py + 12.0f, 2.0f, "MODULOS: 05", 255);
            GX_DrawQuadBN((float)px + 14.0f, (float)py + 32.0f, (float)(pw - 28), 2, 255);
            // Silueta técnica decorativa
            GX_DrawRectOutlineBN((float)px + 26.0f, (float)py + 56.0f, 84.0f, 22.0f, 2, 255);
            GX_DrawQuadBN((float)px + 110.0f, (float)py + 62.0f, 32.0f, 8.0f, 255);
            GX_DrawQuadBN((float)px + 38.0f, (float)py + 78.0f, 18.0f, 22.0f, 255);
            GX_DrawRectOutlineBN((float)px + 14.0f, (float)py + 124.0f, (float)(pw - 28), 44.0f, 1, 255);
            GX_DrawTextBN((float)px + 22.0f, (float)py + 134.0f, 1.5f, "ESTADO: LISTO", 255);
            GX_DrawTextBN((float)px + 22.0f, (float)py + 148.0f, 1.5f, "MODO: B&N PURO", 255);

            // Opcion 1: INICIAR ENSAMBLAJE (marco doble y barra lateral cuando está activa)
            u8 b1_fill = (opcion_menu == 0) ? 255 : 0;
            u8 b1_txt  = (opcion_menu == 0) ? 0 : 255;
            GX_DrawQuadBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, b1_fill);
            GX_DrawRectOutlineBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, 3, 255);
            if (opcion_menu == 0) {
                GX_DrawQuadBN((float)(b1_x - 10), (float)b1_y, 6.0f, (float)b1_h, 255);
            }
            GX_DrawTextBN((float)b1_x + 14.0f, (float)b1_y + 15.0f, 2.5f,
                          opcion_menu == 0 ? ">> 01. ENSAMBLAR <<" : "   01. ENSAMBLAR", b1_txt);

            // Opcion 2: SALIR (diferenciada con borde punteado/escalonado y etiqueta distinta)
            u8 b2_fill = (opcion_menu == 1) ? 255 : 0;
            u8 b2_txt  = (opcion_menu == 1) ? 0 : 255;
            GX_DrawQuadBN((float)b2_x, (float)b2_y, (float)b2_w, (float)b2_h, b2_fill);
            GX_DrawRectOutlineBN((float)b2_x, (float)b2_y, (float)b2_w, (float)b2_h, 2, 255);
            if (opcion_menu == 1) {
                GX_DrawQuadBN((float)(b2_x - 10), (float)b2_y, 6.0f, (float)b2_h, 255);
            }
            GX_DrawTextBN((float)b2_x + 14.0f, (float)b2_y + 15.0f, 2.5f,
                          opcion_menu == 1 ? ">> 02. SALIR <<" : "   02. SALIR", b2_txt);

            GX_DrawTextBN(36.0f, (float)(screen_h - 46), 2.0f, "A / + / 1 : CONFIRMAR   CRUCETA / PUNTERO : ELEGIR", 255);

            if (ir.valid) {
                GX_DrawQuadBN(ir.x - 8, ir.y - 2, 16, 4, 255);
                GX_DrawQuadBN(ir.x - 2, ir.y - 8, 4, 16, 255);
            }

            GX_CopyDisp(xfb, GX_TRUE);
            GX_DrawDone();
            VIDEO_Flush();
            VIDEO_WaitVSync();
            continue;
        }

        int cx = ir.valid ? (int)ir.x : -100;
        int cy = ir.valid ? (int)ir.y : -100;

        if (pressed & WPAD_BUTTON_B) {
            if (pieza_agarrada != -1 && !piezas[pieza_agarrada].acoplada) {
                piezas[pieza_agarrada].rot = !piezas[pieza_agarrada].rot;
            } else if (ir.valid) {
                for (int i = NUM_PIEZAS - 1; i >= 0; i--) {
                    int pw, ph;
                    GetPiezaSize(&piezas[i], &pw, &ph);
                    if (!piezas[i].acoplada && cx >= piezas[i].x - 6 && cx <= piezas[i].x + pw + 6 &&
                        cy >= piezas[i].y - 6 && cy <= piezas[i].y + ph + 6) {
                        piezas[i].rot = !piezas[i].rot;
                        break;
                    }
                }
            }
        }

        if (ir.valid && (pressed & WPAD_BUTTON_A) && pieza_agarrada == -1) {
            for (int i = NUM_PIEZAS - 1; i >= 0; i--) {
                int pw, ph;
                GetPiezaSize(&piezas[i], &pw, &ph);
                if (cx >= piezas[i].x - 6 && cx <= piezas[i].x + pw + 6 &&
                    cy >= piezas[i].y - 6 && cy <= piezas[i].y + ph + 6) {
                    pieza_agarrada = i;
                    offset_x = cx - piezas[i].x;
                    offset_y = cy - piezas[i].y;
                    break;
                }
            }
        }

        if (pieza_agarrada != -1 && (held & WPAD_BUTTON_A) && ir.valid) {
            int dx = (cx - offset_x) - piezas[pieza_agarrada].x;
            int dy = (cy - offset_y) - piezas[pieza_agarrada].y;

            if (piezas[pieza_agarrada].acoplada) {
                for (int i = 0; i < NUM_PIEZAS; i++) {
                    if (piezas[i].acoplada) {
                        piezas[i].x += dx;
                        piezas[i].y += dy;
                    }
                }
            } else {
                piezas[pieza_agarrada].x += dx;
                piezas[pieza_agarrada].y += dy;

                if (piezas[pieza_agarrada].rot == 0) {
                    int ox, oy;
                    if (piezas[PIEZA_REC_INF].acoplada) {
                        GetObjetivoPieza(pieza_agarrada, piezas[PIEZA_REC_INF].x, piezas[PIEZA_REC_INF].y, &ox, &oy);
                    } else {
                        ox = (screen_w / 2) - 85;
                        oy = (screen_h / 2) + 12;
                    }
                    if (abs(piezas[pieza_agarrada].x - ox) <= 24 && abs(piezas[pieza_agarrada].y - oy) <= 24) {
                        piezas[pieza_agarrada].x = ox;
                        piezas[pieza_agarrada].y = oy;
                        piezas[pieza_agarrada].acoplada = 1;
                        pieza_agarrada = -1;
                    }
                }
            }
        } else if (!(held & WPAD_BUTTON_A) && pieza_agarrada != -1) {
            if (arma_completa) {
                int pw, ph;
                GetPiezaSize(&piezas[pieza_agarrada], &pw, &ph);
                int centro_x = piezas[pieza_agarrada].x + pw / 2;
                int centro_y = piezas[pieza_agarrada].y + ph / 2;
                if (centro_x >= entrega_x && centro_x <= entrega_x + entrega_w &&
                    centro_y >= entrega_y && centro_y <= entrega_y + entrega_h) {
                    armas_entregadas++;
                    arma_completa = 0;
                    SortearPosicionesAleatorias(screen_w, screen_h);
                }
            }
            pieza_agarrada = -1;
        }

        int unidas = 0;
        for (int i = 0; i < NUM_PIEZAS; i++) {
            if (piezas[i].acoplada) unidas++;
        }
        if (unidas == NUM_PIEZAS) {
            arma_completa = 1;
        }

        GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 0);
        GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 255);
        GX_DrawQuadBN(18, 56, (float)(screen_w - 36), 2, 255);

        GX_DrawQuadBN(28, (float)(screen_h - 28), (float)(screen_w - 56), 2, 255);
        for (int rx = 28; rx <= screen_w - 28; rx += 24) {
            GX_DrawQuadBN((float)rx, (float)(screen_h - 34), 2, 6, 255);
        }

        GX_DrawRectOutlineBN((float)entrega_x, (float)entrega_y, (float)entrega_w, (float)entrega_h,
                             arma_completa ? 4 : 2, 255);
        GX_DrawTextBN((float)entrega_x + 14.0f, (float)entrega_y + 10.0f, 2.0f, "ENTREGA", 255);
        if (arma_completa) {
            GX_DrawTextBN((float)entrega_x + 14.0f, (float)entrega_y + 34.0f, 2.0f, "LISTA!", 255);
        }

        for (int i = 0; i < NUM_PIEZAS; i++) {
            GX_DrawPiezaSprite(&piezas[i]);
            if (piezas[i].acoplada) {
                GX_DrawQuadBN((float)(piezas[i].x + 2), (float)(piezas[i].y + 2), 4, 4, 255);
            }
        }

        if (ir.valid) {
            GX_DrawQuadBN(ir.x - 9, ir.y - 2, 18, 4, 255);
            GX_DrawQuadBN(ir.x - 2, ir.y - 9, 4, 18, 255);
        }

        char hud[96];
        snprintf(hud, sizeof(hud), "UNIDAS: %d/%d   ENTREGAS: %d   A:MOVER  B:ROTAR",
                 unidas, NUM_PIEZAS, armas_entregadas);
        GX_DrawTextBN(28.0f, 28.0f, 2.0f, hud, 255);

        if (arma_completa) {
            GX_DrawTextBN(28.0f, 42.0f, 1.5f, "ARMA COMPLETA! LLEVALA A ENTREGA Y SUELTA A", 255);
        } else {
            GX_DrawTextBN(28.0f, 42.0f, 1.5f, "ACERCA LAS PIEZAS EN HORIZONTAL PARA ACOPLARLAS", 255);
        }

        GX_CopyDisp(xfb, GX_TRUE);
        GX_DrawDone();
        VIDEO_Flush();
        VIDEO_WaitVSync();
    }

    return 0;
}
