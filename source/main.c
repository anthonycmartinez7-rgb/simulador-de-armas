#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gccore.h>
#include <wiiuse/wpad.h>

static void *xfb = NULL;
static GXRModeObj *rmode = NULL;

#define CUERPO_W 96
#define CUERPO_H 56

#define CANON_W 76
#define CANON_H 24

// Sprites en formato YUY2 (escala de grises: 0 = negro, 255 = blanco)
static u16 spr_cuerpo_h[CUERPO_W * CUERPO_H];
static u16 spr_cuerpo_v[CUERPO_H * CUERPO_W];

static u16 spr_canon_h[CANON_W * CANON_H];
static u16 spr_canon_v[CANON_H * CANON_W];

static u16 GrayToYUY2(u8 gray) {
    u8 y = gray;
    u8 uv = 128;
    return (u16)((y << 8) | uv);
}

static void PonerPixel(int x, int y, u8 gray) {
    int fb_w = rmode->fbWidth;
    int fb_h = rmode->xfbHeight;
    if (x < 0 || x >= fb_w || y < 0 || y >= fb_h) return;
    u16 *fb16 = (u16 *)xfb;
    fb16[y * fb_w + x] = GrayToYUY2(gray);
}

static void DibujarRectangulo(int x, int y, int w, int h, u8 gray) {
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            PonerPixel(x + px, y + py, gray);
        }
    }
}

static void DibujarBorde(int x, int y, int w, int h, int grosor, u8 gray) {
    DibujarRectangulo(x, y, w, grosor, gray);
    DibujarRectangulo(x, y + h - grosor, w, grosor, gray);
    DibujarRectangulo(x, y, grosor, h, gray);
    DibujarRectangulo(x + w - grosor, y, grosor, h, gray);
}

static void DibujarLineaH(int x1, int x2, int y, u8 gray) {
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    for (int x = x1; x <= x2; x++) {
        PonerPixel(x, y, gray);
    }
}

static void DibujarLineaV(int x, int y1, int y2, u8 gray) {
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; }
    for (int y = y1; y <= y2; y++) {
        PonerPixel(x, y, gray);
    }
}

// Rotar un sprite 90 grados en sentido horario
static void Rotar90(const u16 *src, u16 *dst, int w, int h) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int nx = h - 1 - y;
            int ny = x;
            dst[ny * h + nx] = src[y * w + x];
        }
    }
}

// Genera el sprite del cuerpo/receptor con detalles de taller en blanco y negro
static void GenerarSpritesCuerpo(void) {
    for (int y = 0; y < CUERPO_H; y++) {
        for (int x = 0; x < CUERPO_W; x++) {
            u8 tono = 42;

            // Contorno metálico principal
            if (x < 2 || x >= CUERPO_W - 2 || y < 2 || y >= CUERPO_H - 2) {
                tono = 225;
            }

            // Riel superior con ranuras
            if (y >= 5 && y <= 10 && x >= 10 && x <= CUERPO_W - 10) {
                tono = ((x % 6) < 2) ? 30 : 175;
            }

            // Ventana lateral / puerto de mecanismo
            if (x >= 26 && x <= 54 && y >= 18 && y <= 32) {
                tono = (x == 26 || x == 54 || y == 18 || y == 32) ? 195 : 22;
                if (y == 25 && x >= 30 && x <= 50) tono = 140;
            }

            // Empuñadura inferior inclinada/escalonada
            if (x >= 16 && x <= 34 && y >= CUERPO_H - 18) {
                tono = (x == 16 || x == 34 || y == CUERPO_H - 2) ? 210 : 78;
            }

            // Conector frontal derecho (donde se acoplará el cañón)
            if (x >= CUERPO_W - 8 && y >= 16 && y <= 36) {
                tono = (x == CUERPO_W - 2 || y == 16 || y == 36) ? 235 : 125;
            }

            // Tornillos / pasadores
            if ((x == 8 || x == CUERPO_W - 14) && (y == 14 || y == CUERPO_H - 10)) {
                tono = 240;
            }

            spr_cuerpo_h[y * CUERPO_W + x] = GrayToYUY2(tono);
        }
    }

    Rotar90(spr_cuerpo_h, spr_cuerpo_v, CUERPO_W, CUERPO_H);
}

// Genera el sprite del cañón separado con detalles de estriado, anillo y boca
static void GenerarSpritesCanon(void) {
    for (int y = 0; y < CANON_H; y++) {
        for (int x = 0; x < CANON_W; x++) {
            u8 tono = 72;

            // Bordes superior e inferior
            if (y < 2 || y >= CANON_H - 2) {
                tono = 225;
            }

            // Base de encaje a la izquierda
            if (x < 8 && y >= 3 && y <= CANON_H - 4) {
                tono = (x == 0 || y == 3 || y == CANON_H - 4) ? 240 : 135;
            }

            // Anillos de refuerzo a lo largo del cañón
            if ((x >= 24 && x <= 27) || (x >= 52 && x <= 55)) {
                tono = 205;
            }

            // Línea central de guía / estría
            if (y == CANON_H / 2 && x >= 10 && x <= CANON_W - 8) {
                tono = 155;
            }

            // Boca del cañón a la derecha
            if (x >= CANON_W - 6) {
                tono = (x == CANON_W - 1) ? 235 : 25;
            }

            spr_canon_h[y * CANON_W + x] = GrayToYUY2(tono);
        }
    }

    Rotar90(spr_canon_h, spr_canon_v, CANON_W, CANON_H);
}

// Dibuja el fondo detallado de la mesa de trabajo en blanco y negro
static void DibujarMesaDeTrabajo(int slot_cuerpo_x, int slot_cuerpo_y,
                                int slot_canon_x, int slot_canon_y,
                                int cuerpo_fijado, int canon_fijado) {
    int w = rmode->fbWidth;
    int h = rmode->xfbHeight;

    // 1. Base de la mesa (gris muy oscuro) y superficie útil con marco
    DibujarRectangulo(0, 0, w, h, 18);
    DibujarRectangulo(14, 58, w - 28, h - 72, 32);
    DibujarBorde(14, 58, w - 28, h - 72, 2, 165);

    // Esquinas metálicas de refuerzo de la mesa
    DibujarRectangulo(14, 58, 14, 14, 220);
    DibujarRectangulo(w - 28, 58, 14, 14, 220);
    DibujarRectangulo(14, h - 28, 14, 14, 220);
    DibujarRectangulo(w - 28, h - 28, 14, 14, 220);

    // 2. Cuadrícula técnica sutil en la mesa (cada 32 px)
    for (int x = 46; x < w - 14; x += 32) {
        DibujarLineaV(x, 60, h - 16, 44);
    }
    for (int y = 90; y < h - 14; y += 32) {
        DibujarLineaH(16, w - 16, y, 44);
    }

    // 3. Regla superior y lateral con marcas de graduación
    DibujarLineaH(28, w - 28, 72, 115);
    for (int x = 28; x <= w - 28; x += 16) {
        int marca = ((x - 28) % 64 == 0) ? 8 : 4;
        DibujarLineaV(x, 72 - marca, 72, 170);
    }

    // 4. Bandeja inferior de herramientas/piezas
    int bandeja_y = h - 76;
    DibujarRectangulo(24, bandeja_y, w - 48, 54, 24);
    DibujarBorde(24, bandeja_y, w - 48, 54, 1, 120);

    // 5. Zonas de plantilla vacías para ensamblar desde cero (no pegan solas)
    u8 tono_cuerpo = cuerpo_fijado ? 235 : 95;
    u8 tono_canon  = canon_fijado  ? 235 : 95;

    // Plantilla del cuerpo
    DibujarBorde(slot_cuerpo_x - 2, slot_cuerpo_y - 2, CUERPO_W + 4, CUERPO_H + 4, 1, tono_cuerpo);
    // Plantilla del cañón
    DibujarBorde(slot_canon_x - 2, slot_canon_y - 2, CANON_W + 4, CANON_H + 4, 1, tono_canon);

    // Marcas de esquina en la plantilla del cuerpo
    DibujarLineaH(slot_cuerpo_x - 6, slot_cuerpo_x + 4, slot_cuerpo_y - 6, tono_cuerpo);
    DibujarLineaV(slot_cuerpo_x - 6, slot_cuerpo_y - 6, slot_cuerpo_y + 4, tono_cuerpo);

    // Marcas de esquina en la plantilla del cañón
    DibujarLineaH(slot_canon_x + CANON_W - 4, slot_canon_x + CANON_W + 6, slot_canon_y + CANON_H + 6, tono_canon);
    DibujarLineaV(slot_canon_x + CANON_W + 6, slot_canon_y + CANON_H - 4, slot_canon_y + CANON_H + 6, tono_canon);
}

static void DibujarSprite(const u16 *tex, int w, int h, int posX, int posY, int fijado) {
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

    // Pequeño indicador de perno/bloqueo en la esquina superior izquierda si está fijado
    if (fijado) {
        DibujarRectangulo(posX + 2, posY + 2, 5, 5, 250);
    }
}

static void DibujarCursor(int cx, int cy, int agarrando) {
    u8 tono = agarrando ? 255 : 215;
    DibujarLineaH(cx - 8, cx + 8, cy, tono);
    DibujarLineaV(cx, cy - 8, cy + 8, tono);
    if (!agarrando) {
        DibujarBorde(cx - 4, cy - 4, 9, 9, 1, 160);
    }
}

// Pantalla de menú inicial simple en blanco y negro
static void DibujarMenu(int opcion_sel, int cursor_x, int cursor_y, int ir_valido) {
    int w = rmode->fbWidth;
    int h = rmode->xfbHeight;

    DibujarRectangulo(0, 0, w, h, 15);
    DibujarBorde(24, 24, w - 48, h - 48, 2, 180);
    DibujarLineaH(44, w - 44, 110, 120);

    // Botón 1: ENTRAR AL TALLER
    int b1_x = (w / 2) - 110;
    int b1_y = 165;
    int b1_w = 220;
    int b1_h = 44;
    DibujarRectangulo(b1_x, b1_y, b1_w, b1_h, (opcion_sel == 0) ? 75 : 30);
    DibujarBorde(b1_x, b1_y, b1_w, b1_h, (opcion_sel == 0) ? 3 : 1, (opcion_sel == 0) ? 250 : 140);

    // Botón 2: SALIR
    int b2_x = (w / 2) - 110;
    int b2_y = 230;
    int b2_w = 220;
    int b2_h = 44;
    DibujarRectangulo(b2_x, b2_y, b2_w, b2_h, (opcion_sel == 1) ? 75 : 30);
    DibujarBorde(b2_x, b2_y, b2_w, b2_h, (opcion_sel == 1) ? 3 : 1, (opcion_sel == 1) ? 250 : 140);

    if (ir_valido) {
        DibujarCursor(cursor_x, cursor_y, 0);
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

    GenerarSpritesCuerpo();
    GenerarSpritesCanon();

    int en_menu = 1; // 1 = menú de entrada, 0 = mesa de trabajo 2D
    int opcion_menu = 0; // 0 = Entrar al taller, 1 = Salir

    // Zonas de montaje en el centro de la mesa (empiezan vacías para armar desde cero)
    int slot_cuerpo_x = (rmode->fbWidth / 2) - CUERPO_W - 8;
    int slot_cuerpo_y = (rmode->xfbHeight / 2) - (CUERPO_H / 2) - 12;

    int slot_canon_x = slot_cuerpo_x + CUERPO_W + 4;
    int slot_canon_y = slot_cuerpo_y + (CUERPO_H / 2) - (CANON_H / 2);

    // Piezas separadas: empiezan sueltas en la bandeja inferior
    int cuerpo_x = 52;
    int cuerpo_y = rmode->xfbHeight - 70;
    int cuerpo_rot = 0;     // 0 = horizontal, 1 = vertical
    int cuerpo_fijado = 0;  // 0 = libre, 1 = fijado con botón +

    int canon_x = 220;
    int canon_y = rmode->xfbHeight - 54;
    int canon_rot = 0;      // 0 = horizontal, 1 = vertical
    int canon_fijado = 0;   // 0 = libre, 1 = fijado con botón +

    // 0 = nada, 1 = agarrando cuerpo, 2 = agarrando cañón
    int pieza_activa = 0;

    ir_t ir;

    while (1) {
        WPAD_ScanPads();
        WPAD_IR(WPAD_CHAN_0, &ir);

        u32 pressed = WPAD_ButtonsDown(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);

        if (pressed & WPAD_BUTTON_HOME) exit(0);

        if (en_menu) {
            int w = rmode->fbWidth;
            int b1_x = (w / 2) - 110, b1_y = 165, b1_w = 220, b1_h = 44;
            int b2_x = (w / 2) - 110, b2_y = 230, b2_w = 220, b2_h = 44;

            if (pressed & (WPAD_BUTTON_UP | WPAD_BUTTON_DOWN)) {
                opcion_menu = !opcion_menu;
            }

            if (ir.valid) {
                int cx = (int)ir.x;
                int cy = (int)ir.y;
                if (cx >= b1_x && cx <= b1_x + b1_w && cy >= b1_y && cy <= b1_y + b1_h) {
                    opcion_menu = 0;
                } else if (cx >= b2_x && cx <= b2_x + b2_w && cy >= b2_y && cy <= b2_y + b2_h) {
                    opcion_menu = 1;
                }
            }

            if (pressed & WPAD_BUTTON_A) {
                if (opcion_menu == 0) {
                    en_menu = 0;
                } else {
                    exit(0);
                }
            }

            DibujarMenu(opcion_menu, (int)ir.x, (int)ir.y, ir.valid);

            printf("\x1b[4;10H");
            printf("========================================\n");
            printf("\x1b[5;10H");
            printf("    TALLER DE ENSAMBLAJE 2D (B&N)       \n");
            printf("\x1b[6;10H");
            printf("========================================\n");

            printf("\x1b[11;18H");
            printf("%s ENTRAR AL TALLER %s\n", (opcion_menu == 0) ? ">" : " ", (opcion_menu == 0) ? "<" : " ");

            printf("\x1b[15;21H");
            printf("%s SALIR %s\n", (opcion_menu == 1) ? ">" : " ", (opcion_menu == 1) ? "<" : " ");

            printf("\x1b[21;10H");
            printf("Apunta o usa Arriba/Abajo y pulsa A\n");

            VIDEO_Flush();
            VIDEO_WaitVSync();
            continue;
        }

        // --- MODO MESA DE TRABAJO 2D ---
        int cw = cuerpo_rot ? CUERPO_H : CUERPO_W;
        int ch = cuerpo_rot ? CUERPO_W : CUERPO_H;
        int nw = canon_rot  ? CANON_H  : CANON_W;
        int nh = canon_rot  ? CANON_W  : CANON_H;

        // Botón B: rota la pieza que estás agarrando o sobre la que apuntas
        if (pressed & WPAD_BUTTON_B) {
            if (pieza_activa == 1 && !cuerpo_fijado) {
                cuerpo_rot = !cuerpo_rot;
            } else if (pieza_activa == 2 && !canon_fijado) {
                canon_rot = !canon_rot;
            } else if (ir.valid) {
                int cx = (int)ir.x, cy = (int)ir.y;
                if (!canon_fijado && cx >= canon_x - 8 && cx <= canon_x + nw + 8 &&
                    cy >= canon_y - 8 && cy <= canon_y + nh + 8) {
                    canon_rot = !canon_rot;
                } else if (!cuerpo_fijado && cx >= cuerpo_x - 8 && cx <= cuerpo_x + cw + 8 &&
                           cy >= cuerpo_y - 8 && cy <= cuerpo_y + ch + 8) {
                    cuerpo_rot = !cuerpo_rot;
                }
            }
        }

        // Botón +: fija o libera manualmente la pieza bajo el cursor / en mano (NO se pega sola)
        if (pressed & WPAD_BUTTON_PLUS) {
            int cx = ir.valid ? (int)ir.x : (cuerpo_x + cw / 2);
            int cy = ir.valid ? (int)ir.y : (cuerpo_y + ch / 2);

            if (pieza_activa == 1 || (cx >= cuerpo_x - 8 && cx <= cuerpo_x + cw + 8 &&
                                      cy >= cuerpo_y - 8 && cy <= cuerpo_y + ch + 8)) {
                cuerpo_fijado = !cuerpo_fijado;
                if (cuerpo_fijado && pieza_activa == 1) pieza_activa = 0;
            } else if (pieza_activa == 2 || (cx >= canon_x - 8 && cx <= canon_x + nw + 8 &&
                                             cy >= canon_y - 8 && cy <= canon_y + nh + 8)) {
                canon_fijado = !canon_fijado;
                if (canon_fijado && pieza_activa == 2) pieza_activa = 0;
            }
        }

        // Botón A: agarrar pieza libre (prioriza cañón si ambos están cerca, o el que esté bajo el puntero)
        if (ir.valid && (pressed & WPAD_BUTTON_A) && pieza_activa == 0) {
            int cx = (int)ir.x, cy = (int)ir.y;
            if (!canon_fijado && cx >= canon_x - 8 && cx <= canon_x + nw + 8 &&
                cy >= canon_y - 8 && cy <= canon_y + nh + 8) {
                pieza_activa = 2;
            } else if (!cuerpo_fijado && cx >= cuerpo_x - 8 && cx <= cuerpo_x + cw + 8 &&
                       cy >= cuerpo_y - 8 && cy <= cuerpo_y + ch + 8) {
                pieza_activa = 1;
            }
        }

        // Mover pieza mientras mantienes A (sin imán ni acoplamiento automático)
        if (pieza_activa != 0 && (held & WPAD_BUTTON_A) && ir.valid) {
            if (pieza_activa == 1 && !cuerpo_fijado) {
                cuerpo_x = (int)ir.x - (cw / 2);
                cuerpo_y = (int)ir.y - (ch / 2);
            } else if (pieza_activa == 2 && !canon_fijado) {
                canon_x = (int)ir.x - (nw / 2);
                canon_y = (int)ir.y - (nh / 2);
            }
        } else if (!(held & WPAD_BUTTON_A)) {
            pieza_activa = 0;
        }

        // Dibujar mesa detallada en blanco y negro
        DibujarMesaDeTrabajo(slot_cuerpo_x, slot_cuerpo_y,
                             slot_canon_x, slot_canon_y,
                             cuerpo_fijado, canon_fijado);

        // Dibujar piezas separadas (se pueden mover libremente encima o separadas)
        DibujarSprite(cuerpo_rot ? spr_cuerpo_v : spr_cuerpo_h,
                      cw, ch, cuerpo_x, cuerpo_y, cuerpo_fijado);

        DibujarSprite(canon_rot ? spr_canon_v : spr_canon_h,
                      nw, nh, canon_x, canon_y, canon_fijado);

        if (ir.valid) {
            DibujarCursor((int)ir.x, (int)ir.y, pieza_activa != 0);
        }

        int piezas_fijadas = (cuerpo_fijado ? 1 : 0) + (canon_fijado ? 1 : 0);

        printf("\x1b[1;2H");
        printf("MESA B&N | A: Mover | B: Rotar | +: Fijar/Soltar | Fijadas: %d/2\n", piezas_fijadas);
        printf("\x1b[2;2H");
        printf("Cuerpo: %s | Canon: %s (Sin acople automatico)\n",
               cuerpo_fijado ? "FIJADO" : "LIBRE ",
               canon_fijado  ? "FIJADO" : "LIBRE ");

        VIDEO_Flush();
        VIDEO_WaitVSync();
    }

    return 0;
}
