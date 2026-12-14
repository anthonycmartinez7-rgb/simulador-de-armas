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
    int acoplada;  // 0 = libre, 1 = encajada en posición exacta
    u8 *tex_h;     // I8 alineado a 32 bytes (0..255 escala de grises)
    u8 *tex_v;     // I8 rotado 90° alineado a 32 bytes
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

// Texturas detalladas en escala de grises (blanco, gris claro, gris medio, gris oscuro, negro)
static void GenerarTexturasGrises(void) {
    // 0: Receptor Inferior (96x32)
    piezas[PIEZA_REC_INF].w = 96;
    piezas[PIEZA_REC_INF].h = 32;
    piezas[PIEZA_REC_INF].tex_h = AllocAligned32(96 * 32);
    piezas[PIEZA_REC_INF].tex_v = AllocAligned32(32 * 96);
    {
        u8 *b = piezas[PIEZA_REC_INF].tex_h;
        int w = 96, h = 32;
        FillRectI8(b, w, h, 2, 2, w - 4, 16, 95);       // Cuerpo gris medio
        FillRectI8(b, w, h, 2, 2, w - 4, 3, 185);       // Luz superior
        FillRectI8(b, w, h, 2, 15, w - 4, 3, 45);       // Sombra inferior
        BorderI8(b, w, h, 2, 2, w - 4, 16, 1, 245);     // Contorno blanco

        // Empuñadura con textura estriada en grises
        for (int i = 0; i < 12; i++) {
            int gx = 22 - (i / 3);
            int gy = 18 + i;
            FillRectI8(b, w, h, gx, gy, 12, 1, (i % 2 == 0) ? 140 : 75);
            SetPx(b, w, h, gx, gy, 235);
            SetPx(b, w, h, gx + 11, gy, 210);
        }
        FillRectI8(b, w, h, 19, 29, 12, 2, 220);

        // Guardamonte y gatillo
        FillRectI8(b, w, h, 36, 18, 18, 10, 35);
        BorderI8(b, w, h, 36, 18, 18, 10, 1, 215);
        FillRectI8(b, w, h, 43, 20, 3, 6, 245);

        // Pernos metálicos
        FillRectI8(b, w, h, 11, 7, 4, 4, 240);
        FillRectI8(b, w, h, 81, 7, 4, 4, 240);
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
        FillRectI8(b, w, h, 2, 4, w - 4, h - 6, 115);
        FillRectI8(b, w, h, 2, 4, w - 4, 2, 210);
        FillRectI8(b, w, h, 2, h - 4, w - 4, 2, 50);
        BorderI8(b, w, h, 2, 4, w - 4, h - 6, 1, 245);

        for (int x = 12; x <= 80; x += 6) {
            FillRectI8(b, w, h, x, 1, 3, 3, 225);
        }
        FillRectI8(b, w, h, 38, 8, 22, 8, 30);
        BorderI8(b, w, h, 38, 8, 22, 8, 1, 195);
        FillRectI8(b, w, h, 42, 11, 14, 2, 155);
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
        FillRectI8(b, w, h, 0, 4, w - 10, 8, 105);
        FillRectI8(b, w, h, 0, 4, w - 10, 2, 220);
        FillRectI8(b, w, h, 0, 10, w - 10, 2, 45);
        FillRectI8(b, w, h, 2, 7, w - 14, 2, 175); // Acanalado central

        FillRectI8(b, w, h, 18, 2, 4, 12, 185);
        BorderI8(b, w, h, 18, 2, 4, 12, 1, 245);
        FillRectI8(b, w, h, 52, 2, 4, 12, 185);
        BorderI8(b, w, h, 52, 2, 4, 12, 1, 245);

        FillRectI8(b, w, h, w - 10, 2, 10, 12, 80);
        BorderI8(b, w, h, w - 10, 2, 10, 12, 1, 245);
        FillRectI8(b, w, h, w - 5, 4, 3, 3, 20);
        FillRectI8(b, w, h, w - 5, 9, 3, 3, 20);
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
        FillRectI8(b, w, h, w - 8, 2, 7, 32, 150);
        BorderI8(b, w, h, w - 8, 2, 7, 32, 1, 245);

        FillRectI8(b, w, h, 2, 6, w - 9, 5, 110);
        FillRectI8(b, w, h, 2, 6, w - 9, 1, 225);
        BorderI8(b, w, h, 2, 6, w - 9, 5, 1, 210);

        for (int x = 2; x < w - 8; x++) {
            int y = 20 + ((x - 2) * 10) / (w - 10);
            FillRectI8(b, w, h, x, y, 2, 4, 130);
            SetPx(b, w, h, x, y, 225);
        }
        FillRectI8(b, w, h, 28, 11, 4, 18, 165);
        BorderI8(b, w, h, 28, 11, 4, 18, 1, 240);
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
        FillRectI8(b, w, h, 4, h - 4, w - 8, 3, 175);
        FillRectI8(b, w, h, 8, 12, 3, 7, 135);
        FillRectI8(b, w, h, w - 11, 12, 3, 7, 135);

        FillRectI8(b, w, h, 2, 3, w - 4, 10, 95);
        FillRectI8(b, w, h, 2, 3, w - 4, 2, 215);
        BorderI8(b, w, h, 2, 3, w - 4, 10, 1, 245);

        FillRectI8(b, w, h, 14, 5, 8, 6, 195);
        FillRectI8(b, w, h, 16, 7, 4, 2, 25);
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

// Posición exacta de cada pieza respecto al punto de montaje central del arma
static void GetPosicionExacta(int idx, int arma_x, int arma_y, int *ox, int *oy) {
    // arma_x, arma_y = posición exacta del Receptor Inferior (96x32)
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

    // Restaurar modo color sólido VTXFMT0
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

    GenerarTexturasGrises();

    int en_menu = 1;
    int opcion_menu = 0;
    int pieza_agarrada = -1;
    int offset_x = 0, offset_y = 0;
    int arma_completa = 0;
    int armas_entregadas = 0;

    // Bastidor central fijo para un montaje limpio y preciso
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

            GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 18);
            GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 235);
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

            GX_DrawQuadBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, (opcion_menu == 0) ? 245 : 32);
            GX_DrawRectOutlineBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, 3, 245);
            if (opcion_menu == 0) {
                GX_DrawQuadBN((float)(b1_x - 10), (float)b1_y, 6.0f, (float)b1_h, 245);
            }

            GX_DrawQuadBN((float)b2_x, (float)b2_y, (float)b2_w, (float)b2_h, (opcion_menu == 1) ? 245 : 32);
            GX_DrawRectOutlineBN((float)b2_x, (float)b2_y, (float)b2_w, (float)b2_h, 2, 200);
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

        // Rotar pieza libre con B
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

        // Agarrar pieza con A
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

        // Mover pieza y encajar en posición exacta respecto al bastidor
        if (pieza_agarrada != -1 && (held & WPAD_BUTTON_A) && ir.valid) {
            int dx = (cx - offset_x) - piezas[pieza_agarrada].x;
            int dy = (cy - offset_y) - piezas[pieza_agarrada].y;

            if (piezas[pieza_agarrada].acoplada) {
                // Mover todas las piezas acopladas juntas manteniendo su posición exacta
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

        // --- MESA DE TRABAJO CON TONOS GRISES Y TEXTURAS I8 ---
        GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 22);
        GX_DrawQuadBN(22, 60, (float)(screen_w - 44), (float)(screen_h - 82), 34);
        GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 225);
        GX_DrawQuadBN(18, 56, (float)(screen_w - 36), 2, 145);

        // Guías sutiles del bastidor de ensamblaje en gris medio
        for (int i = 0; i < NUM_PIEZAS; i++) {
            if (!piezas[i].acoplada) {
                int ox, oy;
                GetPosicionExacta(i, base_arma_x, base_arma_y, &ox, &oy);
                GX_DrawRectOutlineBN((float)ox, (float)oy, (float)piezas[i].w, (float)piezas[i].h, 1, 95);
            }
        }

        // Regla inferior
        GX_DrawQuadBN(28, (float)(screen_h - 28), (float)(screen_w - 56), 2, 165);
        for (int rx = 28; rx <= screen_w - 28; rx += 24) {
            GX_DrawQuadBN((float)rx, (float)(screen_h - 34), 2, 6, 210);
        }

        // Zona de Entrega
        GX_DrawQuadBN((float)entrega_x, (float)entrega_y, (float)entrega_w, (float)entrega_h,
                      arma_completa ? 65 : 28);
        GX_DrawRectOutlineBN((float)entrega_x, (float)entrega_y, (float)entrega_w, (float)entrega_h,
                             arma_completa ? 4 : 2, arma_completa ? 255 : 155);

        // Dibujar las 5 piezas con texturas I8 en escala de grises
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
