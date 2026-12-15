// combate.h - Modo COMBATE (soldado en el campo) para el taller B-N
// Se incluye desde main.c DESPUES de: piezas[], GetPosicionExacta(), drawPieza(),
// rect(), rectG(), lineQ(), disco(), contorno(), text*/textS*, G(), GA(),
// y las variables estado, dificultad, armasEntregadas.
//
// El armamento sale del taller: cada arma entregada = +2 cargadores de reserva.
// El arma que ves abajo es la que ensamblaste (se dibuja con tus mismas piezas).
//
// Controles:
//   Wiimote : apuntar con el puntero, B = disparar (mantener = automatico), A = recargar
//   Nunchuk : stick mueve la mira, Z = disparar, C = recargar
//   Classic : stick/cruceta mueve la mira, A o ZR = disparar, X = recargar
//   HOME = salir al menu

#ifndef COMBATE_H
#define COMBATE_H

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
static float cAx = 320, cAy = 200;

static void combateIniciar(void) {
    memset(enem, 0, sizeof(enem));
    cHp = 100;
    cMun = CMAG;
    cCarg = 1 + armasEntregadas * 2;
    cRecarga = 0; cBajas = 0; cPuntos = 0; cCabezas = 0;
    cSpawn = 60; cFin = 0; cFinT = 0; cDano = 0;
    cCadencia = 0; cRetro = 0; cDisparoFx = 0; cRumble = 0;
    cAx = 320; cAy = 200;
    WPAD_SetVRes(0, SW, SH);          // el puntero IR queda en coordenadas 640x480
    estado = S_COMBATE;
}

// Posicion y tamano en pantalla de un enemigo segun su profundidad z (0 lejos, 1 cerca)
static void enemGeom(const Enem *e, float *cx, float *fy, float *w, float *h) {
    float sc = 0.35f + e->z * 1.1f;
    *w  = 34.0f * sc;
    *h  = 80.0f * sc;
    *cx = 320.0f + e->x * (120.0f + e->z * 320.0f);
    *fy = HORIZ + 5.0f + e->z * 150.0f;
}

static bool dentro(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

static void combateDisparar(void) {
    int best = -1, cabeza = 0;
    float bestZ = -1.0f;
    for (int i = 0; i < MAX_ENEM; i++) {
        if (!enem[i].vivo) continue;
        float cx, fy, w, h;
        enemGeom(&enem[i], &cx, &fy, &w, &h);
        float top = fy - h;
        bool hCab = dentro(cAx, cAy, cx - w * 0.22f, top, w * 0.44f, h * 0.24f);
        bool hCue = dentro(cAx, cAy, cx - w * 0.5f, top + h * 0.24f, w, h * 0.76f);
        if ((hCab || hCue) && enem[i].z > bestZ) {   // el mas cercano tapa a los demas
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

static void combateActualizar(bool fuego, bool recargar) {
    if (cDano > 0) cDano--;
    if (cRetro > 0) cRetro--;
    if (cDisparoFx > 0) cDisparoFx--;
    if (cCadencia > 0) cCadencia--;
    if (cRumble > 0 && --cRumble == 0) WPAD_Rumble(0, 0);

    // recarga
    if (cRecarga > 0) {
        if (--cRecarga == 0) cMun = CMAG;
    } else if ((recargar && cMun < CMAG && cCarg > 0) || (cMun == 0 && cCarg > 0)) {
        cCarg--;
        cRecarga = 100;
    }

    // disparo
    if (fuego && cRecarga == 0 && cMun > 0 && cCadencia == 0) {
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
        } else {
            if (--e->cd <= 0) {
                e->cd = 80 - dificultad * 15 + rand() % 30;
                e->fx = 4;
                cHp -= 5 + dificultad * 2;
                cDano = 14;
            }
        }
    }

    if (cHp <= 0) { cHp = 0; cFin = 1; }
    else if (cMun == 0 && cCarg == 0 && cRecarga == 0) cFin = 2;
    if (cFin) WPAD_Rumble(0, 0);
}

// ------------------------------------------------------------------
//  Dibujo
// ------------------------------------------------------------------
static void dibujarEnem(const Enem *e) {
    float cx, fy, w, h;
    enemGeom(e, &cx, &fy, &w, &h);
    float top = fy - h;
    int c = e->flash > 0 ? 235 : 90;

    rect(cx - w * 0.55f, fy - h * 0.03f, w * 1.1f, h * 0.05f + 1, GA(5, 110));          // sombra
    rect(cx - w * 0.30f, fy - h * 0.38f, w * 0.24f, h * 0.38f, G((int)(c * 0.6f)));      // piernas
    rect(cx + w * 0.06f, fy - h * 0.38f, w * 0.24f, h * 0.38f, G((int)(c * 0.6f)));
    rect(cx - w * 0.50f, fy - h * 0.76f, w, h * 0.40f, G(c));                            // torso
    rect(cx - w * 0.64f, fy - h * 0.74f, w * 0.14f, h * 0.32f, G((int)(c * 0.8f)));      // brazos
    rect(cx + w * 0.50f, fy - h * 0.74f, w * 0.14f, h * 0.32f, G((int)(c * 0.8f)));
    rect(cx + w * 0.30f, fy - h * 0.60f, w * 0.55f, h * 0.06f + 1, G(20));               // arma
    rect(cx - w * 0.22f, top + h * 0.04f, w * 0.44f, h * 0.20f, G(c > 200 ? 255 : 150)); // cabeza
    rect(cx - w * 0.28f, top, w * 0.56f, h * 0.10f, G(35));                              // casco
    if (e->fx > 0) disco(cx + w * 0.9f, fy - h * 0.58f, w * 0.14f + 2, G(255));          // fogonazo
}

static void dibujarArma(void) {
    static const int orden[NUM_PIEZAS] = { P_CULATA, P_REC_INF, P_CARGADOR, P_CERROJO, P_REC_SUP, P_CANON, P_MIRA };
    const float f = 1.7f;
    float gx = 190.0f - cRetro * 2.0f;
    float gy = 410.0f + cRetro * 1.5f + (cRecarga > 0 ? 30.0f : 0.0f);
    for (int k = 0; k < NUM_PIEZAS; k++) {
        int ox, oy;
        GetPosicionExacta(orden[k], 0, 0, &ox, &oy);
        drawPieza(&piezas[orden[k]], 0, gx + ox * f, gy + oy * f, f, 0);
    }
    if (cDisparoFx > 0) {
        float mx = gx + 178.0f * f, my = gy - 4.0f * f;
        lineQ(mx, my, cAx, cAy, 2, GA(240, 150));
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

    dibujarArma();

    // mira
    rect(cAx - 14, cAy - 1, 9, 2, G(255));
    rect(cAx + 5,  cAy - 1, 9, 2, G(255));
    rect(cAx - 1, cAy - 14, 2, 9, G(255));
    rect(cAx - 1, cAy + 5,  2, 9, G(255));
    rect(cAx - 1, cAy - 1, 2, 2, G(255));

    if (cDano > 0) rect(0, 0, SW, SH, GA(230, cDano * 8));    // golpe recibido
}

static void dibujarHud(void) {
    char b[48];
    rect(0, 0, SW, 44, GA(0, 160));
    snprintf(b, sizeof(b), "BAJAS: %d", cBajas);
    textS(20, 14, 3, b, G(255));
    snprintf(b, sizeof(b), "PUNTOS: %d", cPuntos);
    textS(220, 14, 3, b, G(220));
    text(400, 6, 2, "SALUD", G(200));
    contorno(400, 22, 200, 16, 2, G(230));
    rect(402, 24, 196.0f * cHp / 100.0f, 12, G(cHp > 30 ? 220 : 130));

    rect(0, SH - 34, 300, 34, GA(0, 160));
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

// ------------------------------------------------------------------
//  Un frame completo: entrada + logica + dibujo (NO llama a present())
// ------------------------------------------------------------------
static void combateFrame(void) {
    u32 h = WPAD_ButtonsHeld(0), d = WPAD_ButtonsDown(0);
    WPADData *wd = WPAD_Data(0);
    bool fuego = false, recargar = false;
    float mx = 0, my = 0;

    // --- puntero Wiimote ---
    if (wd->ir.valid) { cAx = wd->ir.x; cAy = wd->ir.y; }

    // --- stick Nunchuk / Classic ---
    if (wd->exp.type == WPAD_EXP_NUNCHUK) {
        const joystick_t *js = &wd->exp.nunchuk.js;
        if (js->mag > 0.15f) {
            mx = sinf(js->ang * (float)M_PI / 180.0f) * js->mag;
            my = -cosf(js->ang * (float)M_PI / 180.0f) * js->mag;
        }
    } else if (wd->exp.type == WPAD_EXP_CLASSIC) {
        const joystick_t *js = &wd->exp.classic.ljs;
        if (js->mag > 0.15f) {
            mx = sinf(js->ang * (float)M_PI / 180.0f) * js->mag;
            my = -cosf(js->ang * (float)M_PI / 180.0f) * js->mag;
        }
        if (h & WPAD_CLASSIC_BUTTON_LEFT)  mx -= 1;
        if (h & WPAD_CLASSIC_BUTTON_RIGHT) mx += 1;
        if (h & WPAD_CLASSIC_BUTTON_UP)    my -= 1;
        if (h & WPAD_CLASSIC_BUTTON_DOWN)  my += 1;
    }
    cAx += mx * 9.0f;
    cAy += my * 9.0f;
    if (cAx < 0) cAx = 0;
    if (cAx > SW - 1) cAx = SW - 1;
    if (cAy < 44) cAy = 44;
    if (cAy > SH - 1) cAy = SH - 1;

    // --- botones ---
    fuego    = (h & (WPAD_BUTTON_B | WPAD_NUNCHUK_BUTTON_Z | WPAD_CLASSIC_BUTTON_A | WPAD_CLASSIC_BUTTON_ZR)) != 0;
    recargar = (d & (WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_C | WPAD_CLASSIC_BUTTON_X)) != 0;

    if (d & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) {
        WPAD_Rumble(0, 0);
        estado = S_MENU;
        return;
    }

    if (!cFin) {
        combateActualizar(fuego, recargar);
    } else {
        cFinT++;
        if (cFinT > 45) {
            if (d & (WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_Z | WPAD_CLASSIC_BUTTON_A)) { combateIniciar(); return; }
            if (d & (WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_B)) { estado = S_MENU; return; }
        }
    }

    dibujarEscena();
    dibujarHud();
    if (cFin) dibujarFin();
}

#endif
