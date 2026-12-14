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
} Pieza;

static Pieza piezas[NUM_PIEZAS];

static void GetPiezaSize(const Pieza *p, int *out_w, int *out_h) {
    if (p->rot) {
        *out_w = p->h;
        *out_h = p->w;
    } else {
        *out_w = p->w;
        *out_h = p->h;
    }
}

static void InicializarTamanosPiezas(void) {
    piezas[PIEZA_REC_INF].w = 96;
    piezas[PIEZA_REC_INF].h = 32;

    piezas[PIEZA_REC_SUP].w = 96;
    piezas[PIEZA_REC_SUP].h = 20;

    piezas[PIEZA_CANON].w = 84;
    piezas[PIEZA_CANON].h = 16;

    piezas[PIEZA_CULATA].w = 64;
    piezas[PIEZA_CULATA].h = 36;

    piezas[PIEZA_MIRA].w = 36;
    piezas[PIEZA_MIRA].h = 22;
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
    int safe_right = screen_w - 160;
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

// Dibuja cada pieza con geometría limpia en blanco y negro (sin texturas I8)
static void GX_DrawPiezaGeo(int idx, const Pieza *p) {
    int pw, ph;
    GetPiezaSize(p, &pw, &ph);
    float x = (float)p->x;
    float y = (float)p->y;
    float w = (float)pw;
    float h = (float)ph;

    GX_DrawQuadBN(x, y, w, h, 0);
    GX_DrawRectOutlineBN(x, y, w, h, 2, 255);

    if (!p->rot) {
        switch (idx) {
            case PIEZA_REC_INF:
                GX_DrawQuadBN(x + 18.0f, y + 16.0f, 12.0f, 14.0f, 255); // Empuñadura
                GX_DrawRectOutlineBN(x + 36.0f, y + 16.0f, 18.0f, 10.0f, 2, 255); // Guardamonte
                GX_DrawQuadBN(x + 44.0f, y + 18.0f, 2.0f, 6.0f, 255); // Gatillo
                break;
            case PIEZA_REC_SUP:
                for (float rx = x + 12.0f; rx <= x + w - 16.0f; rx += 8.0f) {
                    GX_DrawQuadBN(rx, y - 3.0f, 4.0f, 3.0f, 255); // Riel
                }
                GX_DrawRectOutlineBN(x + 36.0f, y + 6.0f, 22.0f, 8.0f, 2, 255); // Ventana
                break;
            case PIEZA_CANON:
                GX_DrawQuadBN(x + 16.0f, y, 4.0f, h, 255); // Anillo 1
                GX_DrawQuadBN(x + 50.0f, y, 4.0f, h, 255); // Anillo 2
                GX_DrawRectOutlineBN(x + w - 10.0f, y, 10.0f, h, 2, 255); // Bocacha
                break;
            case PIEZA_CULATA:
                GX_DrawQuadBN(x + w - 8.0f, y, 8.0f, h, 255); // Cantonera
                GX_DrawQuadBN(x + 26.0f, y + 2.0f, 4.0f, h - 4.0f, 255); // Travesaño
                break;
            case PIEZA_MIRA:
                GX_DrawQuadBN(x + 8.0f, y + h - 6.0f, 3.0f, 6.0f, 255); // Pata izq
                GX_DrawQuadBN(x + w - 11.0f, y + h - 6.0f, 3.0f, 6.0f, 255); // Pata der
                GX_DrawQuadBN(x + 14.0f, y + 5.0f, 8.0f, 5.0f, 255); // Lente
                break;
        }
    } else {
        GX_DrawQuadBN(x + w * 0.5f - 1.0f, y + 4.0f, 2.0f, h - 8.0f, 255);
    }

    if (p->acoplada) {
        GX_DrawQuadBN(x + 3.0f, y + 3.0f, 4.0f, 4.0f, 255);
    }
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

    InicializarTamanosPiezas();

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

            GX_DrawQuadBN(0, 0, (float)screen_w, (float)screen_h, 0);
            GX_DrawRectOutlineBN(18, 18, (float)(screen_w - 36), (float)(screen_h - 36), 3, 255);
            GX_DrawRectOutlineBN(24, 24, (float)(screen_w - 48), (float)(screen_h - 48), 1, 255);

            GX_DrawRectOutlineBN(36, 42, (float)(screen_w - 72), 68, 2, 255);
            GX_DrawTextBN(52.0f, 54.0f, 3.0f, "BANCO DE ARMERIA", 255);
            GX_DrawTextBN(52.0f, 84.0f, 2.0f, "MENU PRINCIPAL // ENSAMBLAJE B-N", 255);

            int px = screen_w - 224, py = 132, pw = 172, ph = 188;
            GX_DrawRectOutlineBN((float)px, (float)py, (float)pw, (float)ph, 2, 255);
            GX_DrawTextBN((float)px + 14.0f, (float)py + 12.0f, 2.0f, "MODULOS: 05", 255);
            GX_DrawQuadBN((float)px + 14.0f, (float)py + 32.0f, (float)(pw - 28), 2, 255);
            GX_DrawRectOutlineBN((float)px + 26.0f, (float)py + 56.0f, 84.0f, 22.0f, 2, 255);
            GX_DrawQuadBN((float)px + 110.0f, (float)py + 62.0f, 32.0f, 8.0f, 255);
            GX_DrawQuadBN((float)px + 38.0f, (float)py + 78.0f, 18.0f, 22.0f, 255);
            GX_DrawRectOutlineBN((float)px + 14.0f, (float)py + 124.0f, (float)(pw - 28), 44.0f, 1, 255);
            GX_DrawTextBN((float)px + 22.0f, (float)py + 134.0f, 1.5f, "ESTADO: LISTO", 255);
            GX_DrawTextBN((float)px + 22.0f, (float)py + 148.0f, 1.5f, "MODO: B-N PURO", 255);

            u8 b1_fill = (opcion_menu == 0) ? 255 : 0;
            u8 b1_txt  = (opcion_menu == 0) ? 0 : 255;
            GX_DrawQuadBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, b1_fill);
            GX_DrawRectOutlineBN((float)b1_x, (float)b1_y, (float)b1_w, (float)b1_h, 3, 255);
            if (opcion_menu == 0) {
                GX_DrawQuadBN((float)(b1_x - 10), (float)b1_y, 6.0f, (float)b1_h, 255);
            }
            GX_DrawTextBN((float)b1_x + 14.0f, (float)b1_y + 15.0f, 2.5f,
                          opcion_menu == 0 ? ">> 01. ENSAMBLAR <<" : "   01. ENSAMBLAR", b1_txt);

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
            GX_DrawPiezaGeo(i, &piezas[i]);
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
