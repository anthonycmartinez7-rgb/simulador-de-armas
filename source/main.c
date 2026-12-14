#include <stdio.h>
#include <stdlib.h>
#include <gccore.h>
#include <wiiuse/wpad.h>

static void *xfb = NULL;
static GXRModeObj *rmode = NULL;

#define TEX_W 128
#define TEX_H 128

// Buffer de textura en formato YUY2 (2 bytes por píxel)
static u16 tex_taller[TEX_W * TEX_H];

// Convierte un nivel de gris (0 = negro, 255 = blanco) a un píxel YUY2 de Wii
static u16 GrayToYUY2(u8 gray) {
    // En YUY2: Y = luminancia (0..255), U = 128, V = 128 para escala de grises neutra
    u8 y = gray;
    u8 uv = 128;
    return (u16)((y << 8) | uv);
}

// Genera una textura de rejilla/placa de taller en blanco y negro
static void GenerarTexturaTaller(void) {
    for (int y = 0; y < TEX_H; y++) {
        for (int x = 0; x < TEX_W; x++) {
            u8 tono = 35; // Fondo gris oscuro

            // Líneas de cuadrícula cada 16 píxeles
            if ((x % 16 == 0) || (y % 16 == 0)) {
                tono = 120; // Gris medio
            }

            // Borde exterior de la pieza/placa en blanco brillante
            if (x == 0 || y == 0 || x == TEX_W - 1 || y == TEX_H - 1) {
                tono = 235;
            }

            // Pequeña cruz central de referencia
            if ((x == TEX_W / 2 && y >= TEX_H / 2 - 4 && y <= TEX_H / 2 + 4) ||
                (y == TEX_H / 2 && x >= TEX_W / 2 - 4 && x <= TEX_W / 2 + 4)) {
                tono = 250;
            }

            tex_taller[y * TEX_W + x] = GrayToYUY2(tono);
        }
    }
}

// Dibuja la textura en el framebuffer (xfb) en la posición (posX, posY)
static void DibujarTextura(int posX, int posY) {
    int fb_w = rmode->fbWidth;
    int fb_h = rmode->xfbHeight;
    u16 *fb16 = (u16 *)xfb;

    for (int ty = 0; ty < TEX_H; ty++) {
        int dy = posY + ty;
        if (dy < 0 || dy >= fb_h) continue;

        for (int tx = 0; tx < TEX_W; tx++) {
            int dx = posX + tx;
            if (dx < 0 || dx >= fb_w) continue;

            fb16[dy * fb_w + dx] = tex_taller[ty * TEX_W + tx];
        }
    }
}

// Dibuja un pequeño cursor en blanco/gris claro en (cx, cy)
static void DibujarCursor(int cx, int cy) {
    int fb_w = rmode->fbWidth;
    int fb_h = rmode->xfbHeight;
    u16 *fb16 = (u16 *)xfb;
    u16 blanco = GrayToYUY2(255);

    for (int i = -6; i <= 6; i++) {
        int x1 = cx + i;
        if (x1 >= 0 && x1 < fb_w && cy >= 0 && cy < fb_h) {
            fb16[cy * fb_w + x1] = blanco;
        }
        int y1 = cy + i;
        if (y1 >= 0 && y1 < fb_h && cx >= 0 && cx < fb_w) {
            fb16[y1 * fb_w + cx] = blanco;
        }
    }
}

int main(int argc, char **argv) {
    VIDEO_Init();
    WPAD_Init();

    rmode = VIDEO_GetPreferredMode(NULL);
    xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    console_init(xfb, 16, 16, rmode->fbWidth, rmode->xfbHeight, rmode->fbWidth * 2);

    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, rmode->fbWidth, rmode->xfbHeight);

    GenerarTexturaTaller();

    int placa_x = (rmode->fbWidth - TEX_W) / 2;
    int placa_y = (rmode->xfbHeight - TEX_H) / 2;

    ir_t ir;

    while (1) {
        WPAD_ScanPads();
        WPAD_IR(WPAD_CHAN_0, &ir);

        u32 pressed = WPAD_ButtonsDown(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);

        if (pressed & WPAD_BUTTON_HOME) exit(0);

        // Limpiar pantalla completa a negro
        u16 *fb16 = (u16 *)xfb;
        u16 negro = GrayToYUY2(0);
        for (int i = 0; i < rmode->fbWidth * rmode->xfbHeight; i++) {
            fb16[i] = negro;
        }

        // Si mantienes A y el puntero es válido, mover la textura por la pantalla
        if (ir.valid && (held & WPAD_BUTTON_A)) {
            placa_x = (int)ir.x - (TEX_W / 2);
            placa_y = (int)ir.y - (TEX_H / 2);
        }

        // 1. Dibujar textura en blanco y negro
        DibujarTextura(placa_x, placa_y);

        // 2. Dibujar cursor del puntero si está apuntando
        if (ir.valid) {
            DibujarCursor((int)ir.x, (int)ir.y);
        }

        // 3. Texto de estado encima
        printf("\x1b[2;0H");
        printf("TEXTURA B&N ACTIVA (128x128) | A: Mover | HOME: Salir   \n");
        if (ir.valid) {
            printf("Cursor: (%d, %d) | Placa: (%d, %d)                  \n",
                   (int)ir.x, (int)ir.y, placa_x, placa_y);
        } else {
            printf("Apunta con el Wii Remote...                             \n");
        }

        VIDEO_Flush();
        VIDEO_WaitVSync();
    }

    return 0;
}
