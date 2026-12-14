#include <stdio.h>
#include <stdlib.h>
#include <gccore.h>
#include <wiiuse/wpad.h>

static void *xfb = NULL;
static GXRModeObj *rmode = NULL;

int main(int argc, char **argv) {
    // Inicializar video y consola de texto
    VIDEO_Init();
    WPAD_Init();

    rmode = VIDEO_GetPreferredMode(NULL);
    xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    console_init(xfb, 20, 20, rmode->fbWidth, rmode->xfbHeight, rmode->fbWidth * VI_DISPLAY_PIX_PER_TEXEL);

    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

    // Configurar resolución del puntero infrarrojo del Wii Remote
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_0, 640, 480);

    ir_t ir;

    while (1) {
        WPAD_ScanPads();
        WPAD_IR(WPAD_CHAN_0, &ir);

        u32 pressed = WPAD_ButtonsDown(WPAD_CHAN_0);
        u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);

        // Salir al menú de Wii / Homebrew Channel con HOME
        if (pressed & WPAD_BUTTON_HOME) exit(0);

        // Limpiar pantalla (fila 2, columna 0)
        printf("\x1b[2;0H");
        printf("=== MESA DE ENSAMBLAJE 2D (B&N) ===\n\n");

        if (ir.valid) {
            printf("Puntero X: %d   Puntero Y: %d    \n", (int)ir.x, (int)ir.y);
        } else {
            printf("Apunta el Wii Remote a la pantalla... \n");
        }

        if (held & WPAD_BUTTON_A) {
            printf("Estado: [AGARRANDO PIEZA]            \n");
        } else {
            printf("Estado: [MANO LIBRE]                 \n");
        }

        printf("\nPresiona HOME para salir.");

        VIDEO_WaitVSync();
    }

    return 0;
}
