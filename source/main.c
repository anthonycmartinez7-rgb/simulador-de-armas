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
    int tex_w;     // Resolución interna de la textura I8 (mayor detalle)
    int tex_h;
    int draw_w;    // Tamaño en pantalla
    int draw_h;
    int x;
    int y;
    int rot;       // 0 = horizontal, 1 = vertical
    int acoplada;  // 0 = suelta, 1 = encajada en posición exacta
    u8 *buf_h;
    u8 *buf_v;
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

// Texturas en alta resolución relativa (2x) con filtrado GX_LINEAR para verse lisas
static void GenerarTexturasSuaves(void) {
    // 0: Receptor Inferior (tex 192x64 -> pantalla 96x32)
    piezas[PIEZA_REC_INF].tex_w = 192;
    piezas[PIEZA_REC_INF].tex_h = 64;
    piezas[PIEZA_REC_INF].draw_w = 96;
    piezas[PIEZA_REC_INF].draw_h = 32;
    piezas[PIEZA_REC_INF].buf_h = AllocAligned32(192 * 64);
    piezas[PIEZA_REC_INF].buf_v = AllocAligned32(64 * 192);
    {
        u8 *b = piezas[PIEZA_REC_INF].buf_h;
        int w = 192, h = 64;
        FillRectI8(b, w, h, 4, 4, w - 8, 32, 95);
        FillRectI8(b, w, h, 4, 4, w - 8, 6, 190);
        FillRectI8(b, w, h, 4, 30, w - 8, 6, 42);
        BorderI8(b, w, h, 4, 4, w - 8, 32, 2, 245);

        for (int i = 0; i < 24; i++) {
            int gx = 44 - (i / 3);
            int gy = 36 + i;
            FillRectI8(b, w, h, gx, gy, 24, 1, (i % 2 == 0) ? 145 : 70);
            SetPx(b, w, h, gx, gy, 235);
            SetPx(b, w, h, gx + 23, gy, 215);
        }
        FillRectI8(b, w, h, 38, 58, 24, 4, 225);

        FillRectI8(b, w, h, 72, 36, 36, 20, 30);
        BorderI8(b, w, h, 72, 36, 36, 20, 2, 220);
        FillRectI8(b, w, h, 86, 40, 5, 12, 245);

        FillRectI8(b, w, h, 22, 14, 8, 8, 240);
        FillRectI8(b, w, h, 162, 14, 8, 8, 240);
        RotarI8_90(b, piezas[PIEZA_REC_INF].buf_v, w, h);
    }

    // 1: Receptor Superior (tex 192x40 -> pantalla 96x20)
    piezas[PIEZA_REC_SUP].tex_w = 192;
    piezas[PIEZA_REC_SUP].tex_h = 40;
    piezas[PIEZA_REC_SUP].draw_w = 96;
    piezas[PIEZA_REC_SUP].draw_h = 20;
    piezas[PIEZA_REC_SUP].buf_h = AllocAligned32(192 * 40);
    piezas[PIEZA_REC_SUP].buf_v = AllocAligned32(40 * 192);
    {
        u8 *b = piezas[PIEZA_REC_SUP].buf_h;
        int w = 192, h = 40;
        FillRectI8(b, w, h, 4, 8, w - 8, h - 12, 115);
        FillRectI8(b, w, h, 4, 8, w - 8, 4, 215);
        FillRectI8(b, w, h, 4, h - 8, w - 8, 4, 48);
        BorderI8(b, w, h, 4, 8, w - 8, h - 12, 2, 245);

        for (int x = 24; x <= 160; x += 12) {
            FillRectI8(b, w, h, x, 2, 6, 6, 225);
        }
        FillRectI8(b, w, h, 76, 16, 44, 16, 28);
        BorderI8(b, w, h, 76, 16, 44, 16, 2, 195);
        FillRectI8(b, w, h, 84, 22, 28, 4, 160);
        RotarI8_90(b, piezas[PIEZA_REC_SUP].buf_v, w, h);
    }

    // 2: Cañón (tex 168x32 -> pantalla 84x16)
    piezas[PIEZA_CANON].tex_w = 168;
    piezas[PIEZA_CANON].tex_h = 32;
    piezas[PIEZA_CANON].draw_w = 84;
    piezas[PIEZA_CANON].draw_h = 16;
    piezas[PIEZA_CANON].buf_h = AllocAligned32(168 * 32);
    piezas[PIEZA_CANON].buf_v = AllocAligned32(32 * 168);
    {
        u8 *b = piezas[PIEZA_CANON].buf_h;
        int w = 168, h = 32;
        FillRectI8(b, w, h, 0, 8, w - 20, 16, 105);
        FillRectI8(b, w, h, 0, 8, w - 20, 4, 225);
        FillRectI8(b, w, h, 0, 20, w - 20, 4, 45);
        FillRectI8(b, w, h, 4, 14, w - 28, 4, 175);

        FillRectI8(b, w, h, 36, 4, 8, 24, 185);
        BorderI8(b, w, h, 36, 4, 8, 24, 2, 245);
        FillRectI8(b, w, h, 104, 4, 8, 24, 185);
        BorderI8(b, w, h, 104, 4, 8, 24, 2, 245);

        FillRectI8(b, w, h, w - 20, 4, 20, 24, 80);
        BorderI8(b, w, h, w - 20, 4, 20, 24, 2, 245);
        FillRectI8(b, w, h, w - 10, 8, 6, 6, 20);
        FillRectI8(b, w, h, w - 10, 18, 6, 6, 20);
        RotarI8_90(b, piezas[PIEZA_CANON].buf_v, w, h);
    }

    // 3: Culata (tex 128x72 -> pantalla 64x36)
    piezas[PIEZA_CULATA].tex_w = 128;
    piezas[PIEZA_CULATA].tex_h = 72;
    piezas[PIEZA_CULATA].draw_w = 64;
    piezas[PIEZA_CULATA].draw_h = 36;
    piezas[PIEZA_CULATA].buf_h = AllocAligned32(128 * 72);
    piezas[PIEZA_CULATA].buf_v = AllocAligned32(72 * 128);
    {
        u8 *b = piezas[PIEZA_CULATA].buf_h;
        int w = 128, h = 72;
        FillRectI8(b, w, h, w - 16, 4, 14, 64, 150);
        BorderI8(b, w, h, w - 16, 4, 14, 64, 2, 245);

        FillRectI8(b, w, h, 4, 12, w - 18, 10, 110);
        FillRectI8(b, w, h, 4, 12, w - 18, 2, 230);
        BorderI8(b, w, h, 4, 12, w - 18, 10, 2, 210);

        for (int x = 4; x < w - 16; x++) {
            int y = 40 + ((x - 4) * 20) / (w - 20);
            FillRectI8(b, w, h, x, y, 4, 8, 130);
            SetPx(b, w, h, x, y, 225);
        }
        FillRectI8(b, w, h, 56, 22, 8, 36, 165);
        BorderI8(b, w, h, 56, 22, 8, 36, 2, 240);
        RotarI8_90(b, piezas[PIEZA_CULATA].buf_v, w, h);
    }

    // 4: Mira (tex 72x44 -> pantalla 36x22)
    piezas[PIEZA_MIRA].tex_w = 72;
    piezas[PIEZA_MIRA].tex_h = 44;
    piezas[PIEZA_MIRA].draw_w = 36;
    piezas[PIEZA_MIRA].draw_h = 22;
    piezas[PIEZA_MIRA].buf_h = AllocAligned32(72 * 44);
    piezas[PIEZA_MIRA].buf_v = AllocAligned32(44 * 72);
    {
        u8 *b = piezas[PIEZA_MIRA].buf_h;
        int w = 72, h = 44;
        FillRectI8(b, w, h, 8, h - 8, w - 16, 6, 175);
        FillRectI8(b, w, h, 16, 24, 6, 14, 135);
        FillRectI8(b, w, h, w - 22, 24, 6, 14, 135);

        FillRectI8(b, w, h, 4, 6, w - 8, 20, 95);
        FillRectI8(b, w, h, 4, 6, w - 8, 4, 220);
        BorderI8(b, w, h, 4, 6, w - 8, 20, 2, 245);

        FillRectI8(b, w, h, 28, 10, 16, 12, 195);
        FillRectI8(b, w, h, 32, 14, 8, 4, 25);
        RotarI8_90(b, piezas[PIEZA_MIRA].buf_v, w, h);
    }

    for (int i = 0; i < NUM_PIEZAS; i++) {
        DCFlushRange(piezas[i].buf_h, piezas[i].tex_w * piezas[i].tex_h);
        DCFlushRange(piezas[i].buf_v, piezas[i].tex_h * piezas[i].tex_w);

        GX_InitTexObj(&piezas[i].tobj_h, piezas[i].buf_h, piezas[i].tex_w, piezas[i].tex_h,
                      GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GX_InitTexObjFilterMode(&piezas[i].tobj_h, GX_LINEAR, GX_LINEAR);

        GX_InitTexObj(&piezas[i].tobj_v, piezas[i].buf_v, piezas[i].tex_h, piezas[i].tex_w,
                      GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GX_InitTexObjFilterMode(&piezas[i].tobj_v, GX_LINEAR, GX_LINEAR);
    }
}

static void GetPiezaSize(const Pieza *p, int *out_w, int *out_h) {
    if (p->rot) {
        *out_w = p->draw_h;
        *out_h = p->draw_w;
    } else {
        *out_w = p->draw_w;
        *out_h = p->draw_h;
    }
}

static void GetPosicionExacta(int idx, int arma_x, int arma_y, int *ox, int *oy) {
    switch (idx) {
        case PIEZA_REC_INF:
            *ox = arma_x;
            *oy = arma_y;
            break;
        case PIEZA_REC_SUP:
            *ox = arma_x;
            *oy = arma_y - 16;
            break;
        case PIEZA_CANON:
            *ox = arma_x + 94;
            *oy = arma_y - 12;
            break;
        case PIEZA_CULATA:
            *ox = arma_x - 62;
            *oy = arma_y - 8;
            break;
        case PIEZA_MIRA:
            *ox = arma_x + 28;
            *oy = arma_y - 36;
            break;
    }
}

static void SortearPosicionesAleatorias(int screen_w, int screen_h) {
    int safe_left = 36;
    int safe_right = screen_w - 165;
    int safe_top = 72;
    int safe_bottom = screen_h - 46;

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

static void GX_DrawPiezaTex(Pieza *p) {
    int pw, ph;
    GetPiezaSize(p, &pw, &ph);

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

    GX_SetNumChans(0);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_LoadTexObj(p->rot ? &p->tobj_v : &p->tobj_h, GX_TEXMAP0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
    GX_SetTevOp(GX_TEVSTAGE0, GX_REPLACE);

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

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetNumChans(1);
    GX_SetNumTexGens(0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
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

    GXColor bg_color = {18, 18, 18, 255};
    GX_SetCopyClear(bg_color, GX_MAX_Z24);
    GX_SetDispCopyGamma(GX_GM_1_0);

    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, screen_w, screen_h);

    GenerarTexturasSuaves();

    int en_menu = 1;
    int opcion_menu = 0;
    int pieza_agarrada = -1;
    int offset_x = 0, offset_y = 0;
    int arma_completa = 0;
    int armas_entregadas = 0;

    int base_arma_x = (screen_w / 2) - 80;
    int base_arma_y = (screen_h / 2) + 12;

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
                base_arma_x = (screen_w / 2) - 80;
                base_arma_y = (screen_h / 2) + 12;
                SortearPosicionesAleatorias(screen_w, screen_h);
            } else if ((pressed & (WPAD_BUTTON_A | WPAD_BUTTON_PLUS | WPAD_BUTTON_HOME)) && opcion_menu == 1) {
                exit(0);
            }

            // Fondo gris muy oscuro y marcos en grises/blanco (sin cubrir el menú con bloque blanco)
            GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 18);
            GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 225);
            GX_DrawRectOutlineBN(24, 24, (float)(screen_w - 48), (float)(screen_h - 48), 1, 130);

            GX_DrawQuadBN(36, 42, (float)(screen_w - 72), 68, 36);
            GX_DrawRectOutlineBN(36, 42, (float)(screen_w - 72), 68, 2, 220);

            int px = screen_w - 224, py = 132, pw = 172, ph = 188;
            GX_DrawQuadBN((float)px, (float)py, (float)pw, (float)ph, 30);
            GX_DrawRectOutlineBN((float)px, (float)py, (float)pw, (float)ph, 2, 185);
            GX_DrawQuadBN((float)px + 26.0f, (float)py + 56.0f, 84.0f, 22.0f, 95);
            GX_DrawRectOutlineBN((float)px + 26.0f, (float)py + 56.0f, 84.0f, 22.0f, 2, 235);
            GX_DrawQuadBN((float)px + 110.0f, (float)py + 62.0f, 32.0f, 8.0f, 165);
            GX_DrawQuadBN((float)px + 38.0f, (float)py + 78.0f, 18.0f, 22.0f, 125);

            // Botones diferenciados con barra lateral y marco gris/blanco sin tapar en blanco sólido
            GX_DrawQuadBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, (opcion_menu == 0) ? 72 : 32);
            GX_DrawRectOutlineBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, (opcion_menu == 0) ? 3 : 1, (opcion_menu == 0) ? 245 : 140);
            if (opcion_menu == 0) {
                GX_DrawQuadBN((float)(b1_x - 10), (float)b1_y, 6.0f, (float)b1_h, 245);
            }

            GX_DrawQuadBN((float)b2_x, (float)b2_y, (float)b2_w, (float)b2_h, (opcion_menu == 1) ? 72 : 32);
            GX_DrawRectOutlineBN((float)b2_x, (float)b2_y, (float)b2_w, (float)b2_h, (opcion_menu == 1) ? 3 : 1, (opcion_menu == 1) ? 245 : 140);
            if (opcion_menu == 1) {
                GX_DrawQuadBN((float)(b2_x - 10), (float)b2_y, 6.0f, (float)b2_h, 245);
            }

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
                base_arma_x += dx;
                base_arma_y += dy;
                for (int i = 0; i < NUM_PIEZAS; i++) {
                    if (piezas[i].acoplada) {
                        int ox, oy;
                        GetPosicionExacta(i, base_arma_x, base_arma_y, &ox, &oy);
                        piezas[i].x = ox;
                        piezas[i].y = oy;
                    }
                }
            } else {
                piezas[pieza_agarrada].x += dx;
                piezas[pieza_agarrada].y += dy;

                if (piezas[pieza_agarrada].rot == 0) {
                    int ox, oy;
                    GetPosicionExacta(pieza_agarrada, base_arma_x, base_arma_y, &ox, &oy);
                    if (abs(piezas[pieza_agarrada].x - ox) <= 18 && abs(piezas[pieza_agarrada].y - oy) <= 18) {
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
                    base_arma_x = (screen_w / 2) - 80;
                    base_arma_y = (screen_h / 2) + 12;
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

        GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 22);
        GX_DrawQuadBN(22, 60, (float)(screen_w - 44), (float)(screen_h - 82), 34);
        GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 225);
        GX_DrawQuadBN(18, 56, (float)(screen_w - 36), 2, 145);

        for (int i = 0; i < NUM_PIEZAS; i++) {
            if (!piezas[i].acoplada) {
                int ox, oy;
                GetPosicionExacta(i, base_arma_x, base_arma_y, &ox, &oy);
                GX_DrawRectOutlineBN((float)ox, (float)oy, (float)piezas[i].draw_w, (float)piezas[i].draw_h, 1, 95);
            }
        }

        GX_DrawQuadBN(28, (float)(screen_h - 28), (float)(screen_w - 56), 2, 165);
        for (int rx = 28; rx <= screen_w - 28; rx += 24) {
            GX_DrawQuadBN((float)rx, (float)(screen_h - 34), 2, 6, 210);
        }

        GX_DrawQuadBN((float)entrega_x, (float)entrega_y, (float)entrega_w, (float)entrega_h,
                      arma_completa ? 65 : 28);
        GX_DrawRectOutlineBN((float)entrega_x, (float)entrega_y, (float)entrega_w, (float)entrega_h,
                             arma_completa ? 4 : 2, arma_completa ? 255 : 155);

        for (int i = 0; i < NUM_PIEZAS; i++) {
            GX_DrawPiezaTex(&piezas[i]);
        }

        if (ir.valid) {
            GX_DrawQuadBN(ir.x - 9, ir.y - 2, 18, 4, 255);
            GX_DrawQuadBN(ir.x - 2, ir.y - 9, 4, 18, 255);
        }

        GX_CopyDisp(xfb, GX_TRUE);
        GX_DrawDone();
        VIDEO_Flush();
        VIDEO_WaitVSync();
    }

    return 0;
}
