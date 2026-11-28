/*
 * Fase 2a -- prueba en tarjeta de audio_dsp (modulo propio) y los 7 segmentos.
 * Proyecto II CE-1113 (P2).
 *
 * 1. Registros: ID, valores de reset (GAIN, FS), escritura/lectura de TRACK
 *    y de un coeficiente del FIR.
 * 2. Camino de muestra en bypass (GAIN = x1: SAMPLE_OUT = SAMPLE_IN) y con
 *    el FIR (lectura de SAMPLE_OUT con waitrequest: no debe colgar el bus).
 * 3. Reproduccion simulada: escribe pares a SAMPLE_IN a FS = 8000 por
 *    segundo, medido con mtime. Los displays deben mostrar "07 MM:SS"
 *    avanzando en tiempo real; por la JTAG UART se imprime TIME y FRAME_CNT.
 *
 * Mapa de registros: hw/ip/audio_dsp/README.md, seccion 4.
 */
#include <stdint.h>
#include "system.h"
#include "../../src/juart.h"

#define DSP ((volatile uint32_t *)AUDIO_DSP_0_BASE)
enum { ID = 0, CTRL = 1, STATUS = 2, SAMPLE_IN = 3, SAMPLE_OUT = 4,
       GAIN = 5, FS = 6, TIME = 7, TRACK = 8, FRAME_CNT = 9, COEF0 = 32 };

enum { CTRL_FIR_EN = 1u << 0, CTRL_HIST_CLR = 1u << 1, CTRL_TIME_EN = 1u << 2,
       CTRL_TIME_CLR = 1u << 3, CTRL_HEX_EN = 1u << 4 };

static unsigned fallas = 0;

static void check(const char *nombre, uint32_t leido, uint32_t esperado)
{
    juart_puts(leido == esperado ? "[OK]    " : "[FALLA] ");
    juart_puts(nombre);
    juart_puts(" = ");
    juart_puthex(leido);
    if (leido != esperado) {
        juart_puts(" (esperado ");
        juart_puthex(esperado);
        juart_puts(")");
        fallas++;
    }
    juart_puts("\n");
}

int main(void)
{
    juart_esperar_host(1);   /* el informe de pruebas espera a la terminal */
    juart_puts("\n=== Fase 2a: audio_dsp en AUDIO_DSP_0_BASE = ");
    juart_puthex(AUDIO_DSP_0_BASE);
    juart_puts(" ===\n");

    /* 1. Registros */
    check("ID        ", DSP[ID],   0x41554431u);   /* "AUD1" */
    check("GAIN reset", DSP[GAIN], 4096u);         /* x1.0 en Q1.12 */
    check("FS reset  ", DSP[FS],   44100u);
    DSP[TRACK] = 7;
    check("TRACK     ", DSP[TRACK], 7u);
    uint32_t c0 = DSP[COEF0];                       /* se restaura despues */
    DSP[COEF0] = 0x1234;
    check("COEF[0]   ", DSP[COEF0], 0x1234u);
    DSP[COEF0] = (uint16_t)c0;

    /* 2. Camino de muestra */
    DSP[CTRL] = 0;                                  /* bypass, tiempo detenido */
    DSP[SAMPLE_IN] = 0x8001ABCDu;                   /* R = 0x8001, L = 0xABCD */
    check("bypass    ", DSP[SAMPLE_OUT], 0x8001ABCDu);
    DSP[CTRL] = CTRL_FIR_EN | CTRL_HIST_CLR;
    uint32_t t0 = ciclos();
    DSP[SAMPLE_IN] = 0x10001000u;
    uint32_t y = DSP[SAMPLE_OUT];                   /* espera por waitrequest */
    uint32_t dt = ciclos() - t0;
    juart_puts("FIR: SAMPLE_OUT = "); juart_puthex(y);
    juart_puts(", escribir+leer tomo "); juart_putu(dt);
    juart_puts(" ciclos (FIR ~67)\n");
    DSP[CTRL] = 0;

    juart_puts(fallas ? "Pruebas de registros con FALLAS\n"
                      : "Pruebas de registros OK\n");

    /* 3. Reproduccion simulada a 8000 pares/s */
    const uint32_t fs = 8000u;
    const uint32_t periodo = CICLOS_POR_SEG / fs;   /* 6250 ciclos */
    DSP[FS] = fs;
    DSP[TRACK] = 7;
    DSP[CTRL] = CTRL_TIME_EN | CTRL_TIME_CLR | CTRL_HEX_EN;   /* bypass */
    juart_puts("Displays: deben mostrar 07 00:00 y avanzar 1 s por segundo\n");
    juart_esperar_host(0);

    uint32_t siguiente = ciclos();
    uint32_t ultimo_seg = 0xFFFFFFFFu;
    for (;;) {
        juart_poll();   /* vaciar el buffer de texto hacia la JTAG UART */

        /* Planificacion absoluta: si algo nos atrasa (p. ej. un mensaje),
         * se escriben los pares pendientes y el tiempo no se desvia. */
        if ((int32_t)(ciclos() - siguiente) >= 0) {
            DSP[SAMPLE_IN] = 0;                     /* silencio */
            siguiente += periodo;
        }
        uint32_t t = DSP[TIME];
        uint32_t ss = t & 0x3Fu, mm = (t >> 8) & 0x7Fu;
        if (ss != ultimo_seg) {
            ultimo_seg = ss;
            juart_puts("TIME = ");
            juart_putu(mm); juart_puts(":");
            if (ss < 10) juart_puts("0");
            juart_putu(ss);
            juart_puts("  FRAME_CNT = "); juart_putu(DSP[FRAME_CNT]);
            juart_puts("\n");
        }
    }
    return 0;
}
