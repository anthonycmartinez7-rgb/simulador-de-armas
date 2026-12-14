#include <stdio.h>
#include <stdlib.h>
#include <gccore.h>
#include <wiiuse/wpad.h>

static void *xfb = NULL;
static GXRModeObj *rmode = NULL;

#define CUERPO_W 120
#define CUERPO_H 72

#define CANON_W 84
#define CANON_H 28

// Texturas en formato YUY2 (blanco, gris y negro)
static u16 tex_cuerpo[CUERPO_W * CUERPO_H];
static u16 tex_canon_h[CANON_W * CANON_H]; // Horizontal
static u16 tex_canon_v[CANON_H * CANON_W]; // Vertical (rotado 90°)

static u16 GrayToYUY2(u8 gray) {
    u8 y = gray;
    u8 uv = 128;
    return (u16)((y << 8) | uv);
}

// Genera la textura en blanco y negro del cuerpo central con ranura de acople a la derecha
static void GenerarTexturaCuerpo(void) {
    for (int y = 0; y < CUERPO_H; y++) {
        for (int x = 0; x < CUERPO_W; x++) {
            u8 tono = 55; // Gris oscuro base

            // Borde exterior en blanco/gris claro
            if (x < 2 || x >= CUERPO_W - 2 || y < 2 || y >= CUERPO_H - 2) {
                tono = 230;
            }

            // Zona de empuñadura / base inferior
            if (x >= 24 && x <= 46 && y >= CUERPO_H - 22) {
                tono = (x == 24 || x == 46 || y == CUERPO_H - 2) ? 210 : 90;
            }

            // Riel superior / mira básica
            if (x >= 18 && x <= 78 && y >= 6 && y <= 12) {
                tono = 175;
            }

            // Puerto / ranura de acople en el borde derecho (x cerca de CUERPO_W - 10, centro Y)
            int cy = CUERPO_H / 2;
            if (x >= CUERPO_W - 12 && x < CUERPO_W && y >= cy - 10 && y <= cy + 10) {
                tono = ((x + y) % 4 == 0) ? 250 : 140;
            }

            // Remaches decorativos en escala de grises
            if ((x == 12 || x == 84) && (y == 18 || y == CUERPO_H - 16)) {
                tono = 200;
            }

            tex_cuerpo[y * CUERPO_W + x] = GrayToYUY2(tono);
        }
    }
}

// Genera la textura del cañón / módulo acoplable en horizontal y su versión vertical
static void GenerarTexturasCanon(void) {
    for (int y = 0; y < CANON_H; y++) {
        for (int x = 0; x < CANON_W; x++) {
            u8 tono = 85;

            // Contorno metálico en blanco/gris claro
            if (x < 2 || x >= CANON_W - 2 || y < 2 || y >= CANON_H - 2) {
                tono = 235;
            }

            // Refuerzo / anillo central del cañón
            if ((x >= 26 && x <= 30) || (x >= CANON_W - 14 && x <= CANON_W - 10)) {
                tono = 195;
            }

            // Boca del cañón a la derecha
            if (x >= CANON_W - 6 && y >= 5 && y <= CANON_H - 6) {
                tono = 25;
            }

            // Pestaña de encaje a la izquierda
            if (x < 8 && y >= 4 && y <= CANON_H - 5) {
                tono = 220;
            }

            tex_canon_h[y * CANON_W + x] = GrayToYUY2(tono);
        }
    }

    // Rotar 90 grados en sentido horario para tener la versión vertical
    for (int y = 0; y < CANON_H; y++) {
        for (int x = 0; x < CANON_W; x++) {
            int nx = CANON_H - 1 - y;
            int ny = x;
            tex_canon_v[ny * CANON_H + nx] = tex_canon_h[y * CANON_W + x];
        }
    }
}

static void DibujarSprite(const u16 *tex, int w, int h, int posX, int posY) {
    int fb_w = rmode->fbWidth;
    int fb_h = rmode->xfbHeight;
    u16 *fb16 = (u16 *)xfb;

    for (int ty = 0; ty < h; ty++) {
        int dy = posY + ty;
        if (dy < 0 || dy >= fb_h) continue;

        for (int tx = 0; tx < w; tx++) {
            int dx = posX + tx;
            if (dx < 0 || dx >= fb_w) continue;

            fb16[dy * fb_w + dx] = tex[ty * w + tx];
        }
    }
}

// Dibuja un marco guía punteado para mostrar dónde debe encajar el módulo
static void DibujarGuiaEncaje(int x, int y, int w, int h, int ensamblado) {
    int fb_w = rmode->fbWidth;
    int fb_h = rmode->xfbHeight;
    u16 *fb16 = (u16 *)xfb;
    u16 tono = ensamblado ? GrayToYUY2(240) : GrayToYUY2(130);

    for (int px = 0; px < w; px += 4) {
        int gx = x + px;
        if (gx >= 0 && gx < fb_w) {
            if (y >= 0 && y < fb_h) fb16[y * fb_w + gx] = tono;
            if (y + h - 1 >= 0 && y + h - 1 < fb_h) fb16[(y + h - 1) * fb_w + gx] = tono;
        }
    }
    for (int py = 0; py < h; py += 4) {
        int gy = y + py;
        if (gy >= 0 && gy < fb_h) {
            if (x >= 0 && x < fb_w) fb16[gy * fb_w + x] = tono;
            if (x + w - 1 >= 0 && x + w - 1 < fb_w) fb16[gy * fb_w + (x + w - 1)] = tono;
        }
    }
}

static void DibujarCursor(int cx, int cy, int agarrando) {
    int fb_w = rmode->fbWidth;
    int fb_h = rmode->xfbHeight;
    u16 *fb16 = (u16 *)xfb;
    u16 blanco = GrayToYUY2(255);

    for (int i = -7; i <= 7; i++) {
        if (abs(i) < 2 && agarrando) continue; // Hueco central al agarrar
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

    GenerarTexturaCuerpo();
    GenerarTexturasCanon();

    // Posición fija del cuerpo principal en el centro de la mesa
    int cuerpo_x = (rmode->fbWidth / 2) - CUERPO_W - 10;
    int cuerpo_y = (rmode->xfbHeight / 2) - (CUERPO_H / 2);
    // Posición ideal de encaje justo a la derecha del cuerpo principal
    int objetivo_x = cuerpo_x + CUERPO_W - 2;
    int objetivo_y = cuerpo_y + (CUERPO_H / 2) - (CANON_H / 2);

    // Posición inicial del cañón suelto en la mesa
    int canon_x = cuerpo_x + CUERPO_W + 45;
    int canon_y = cuerpo_y + CUERPO_H + 30;

    int rotado_vertical = 0; // 0 = horizontal, 1 = vertical
    int agarrando = 0;
    int ensamblado = 0;

    ir_t ir;

    while (1) {
        WPAD_ScanPads();
        WPAD_IR(WPAD_CHAN_0, &ir);

        u32 pressed = WPAD_ButtonsDown(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);

        if (pressed & WPAD_BUTTON_HOME) exit(0);

        // Rotar la pieza con el botón B
        if (pressed & WPAD_BUTTON_B) {
            rotado_vertical = !rotado_vertical;
        }

        int cur_w = rotado_vertical ? CANON_H : CANON_W;
        int cur_h = rotado_vertical ? CANON_W : CANON_H;

        // Comprobar si el puntero está sobre el cañón al presionar A
        if (ir.valid && (pressed & WPAD_BUTTON_A)) {
            if ((int)ir.x >= canon_x - 10 && (int)ir.x <= canon_x + cur_w + 10 &&
                (int)ir.y >= canon_y - 10 && (int)ir.y <= canon_y + cur_h + 10) {
                agarrando = 1;
                ensamblado = 0; // Al volver a tomarla, se puede reacomodar
            }
        }

        if (agarrando && (held & WPAD_BUTTON_A) && ir.valid) {
            canon_x = (int)ir.x - (cur_w / 2);
            canon_y = (int)ir.y - (cur_h / 2);
        } else if (agarrando && !(held & WPAD_BUTTON_A)) {
            // Al soltar A, comprobar si está en posición horizontal y cerca del punto de encaje
            agarrando = 0;
            int dx = abs(canon_x - objetivo_x);
            int dy = abs(canon_y - objetivo_y);
            if (!rotado_vertical && dx <= 24 && dy <= 24) {
                canon_x = objetivo_x;
                canon_y = objetivo_y;
                ensamblado = 1;
            }
        }

        // Limpiar fondo de la mesa en negro puro
        u16 *fb16 = (u16 *)xfb;
        u16 negro = GrayToYUY2(0);
        for (int i = 0; i < rmode->fbWidth * rmode->xfbHeight; i++) {
            fb16[i] = negro;
        }

        // 1. Dibujar guía de encaje
        DibujarGuiaEncaje(objetivo_x, objetivo_y, CANON_W, CANON_H, ensamblado);

        // 2. Dibujar cuerpo principal
        DibujarSprite(tex_cuerpo, CUERPO_W, CUERPO_H, cuerpo_x, cuerpo_y);

        // 3. Dibujar cañón/módulo según orientación
        if (rotado_vertical) {
            DibujarSprite(tex_canon_v, CANON_H, CANON_W, canon_x, canon_y);
        } else {
            DibujarSprite(tex_canon_h, CANON_W, CANON_H, canon_x, canon_y);
        }

        // 4. Dibujar cursor del Wii Remote
        if (ir.valid) {
            DibujarCursor((int)ir.x, (int)ir.y, agarrando);
        }

        // 5. Texto de instrucciones de ensamblaje
        printf("\x1b[2;0H");
        printf("MESA DE ENSAMBLAJE 2D (B&N) | A: Agarrar | B: Rotar | HOME: Salir\n");
        if (ensamblado) {
            printf("ESTADO: [MODULO ENSAMBLADO CORRECTAMENTE]                      \n");
        } else if (agarrando) {
            printf("ESTADO: [SUJETA CON A Y SUELTA EN LA GUIA EN HORIZONTAL]       \n");
        } else {
            printf("ESTADO: [APUNTA AL MODULO Y MANTEN A PARA MOVERLO]             \n");
        }

        VIDEO_Flush();
        VIDEO_WaitVSync();
    }

    return 0;
}
