/*
 * Fase 3 -- prueba en tarjeta: tono de 440 Hz por el codec WM8731.
 * Proyecto II CE-1113 (P2). Sin HAL.
 *
 * Arranca en SILENCIO y con volumen bajo (seguridad para audifonos).
 *   KEY2 tono si/no         KEY0 siguiente frecuencia de muestreo
 *   KEY1 volumen -3 dB      KEY3 volumen +3 dB      (tope: 0 dB)
 * Cada segundo imprime cuantas tramas pidio el codec: es la frecuencia
 * de muestreo REAL medida (con 44,1 kHz en modo USB debe dar ~44118).
 * Si el tono suena a 440 Hz en las cuatro fs, el codec y el calculo del
 * incremento de fase estan bien.
 */
#include <stdint.h>
#include "system.h"
#include "../../src/juart.h"
#include "../../src/pio.h"
#include "../../src/audio.h"
#include "../../src/seno256.h"

static const uint32_t FS_LISTA[] = { 8000, 32000, 48000 };   /* 44,1 kHz: ver audio.h */
#define N_FS (sizeof FS_LISTA / sizeof FS_LISTA[0])

int main(void)
{
    juart_esperar_host(1);
    juart_puts("\n=== Fase 3: tono de 440 Hz por el WM8731 ===\n");
    juart_puts("av_config STATUS = "); juart_puthex(AVCFG[AVCFG_STATUS]);
    juart_puts(AVCFG[AVCFG_STATUS] & AVCFG_INIT_OK ? "  (auto-init OK)\n"
                                                    : "  (auto-init SIN terminar)\n");
    juart_puts("KEY2 tono si/no | KEY0 cambiar fs | KEY1 vol- | KEY3 vol+\n");
    juart_esperar_host(0);

    uint32_t vol = 0x50u;             /* -41 dB: empezar bajo */
    codec_volumen(vol);
    uint32_t i_fs = 2;                /* 48 kHz */
    uint32_t fs = codec_fs(FS_LISTA[i_fs]);
    audio_vaciar_fifo();

    /* Acumulador de fase: inc = f * 2^32 / fs. Una vuelta completa de 32
     * bits es un periodo; los 8 bits altos indexan la tabla. */
    uint32_t inc = (uint32_t)((440ull << 32) / fs);
    uint32_t fase = 0;
    int sonando = 0;

    PIO_KEY[PIO_EDGE] = KEY_MASK;     /* sin IRQ: se sondea edgecapture */

    uint32_t t_seg = ciclos(), tramas = 0, max_esp = 0;

    for (;;) {
        juart_poll();

        /* 1. Alimentar la FIFO del codec: lo que haya de espacio */
        uint32_t esp = audio_espacio();
        if (esp > max_esp) max_esp = esp;   /* 128 = FIFO vacia: corte */
        while (esp--) {
            int16_t m = 0;
            if (sonando)
                m = SENO256[fase >> 24] >> 3;   /* 1/8 de escala: -18 dBFS */
            fase += inc;
            audio_escribir(((uint32_t)(uint16_t)m << 16) | (uint16_t)m);
            tramas++;
        }

        /* 2. Botones por sondeo */
        uint32_t f = PIO_KEY[PIO_EDGE] & KEY_MASK;
        if (f) {
            PIO_KEY[PIO_EDGE] = f;
            if (f & 0x4u) {                       /* KEY2 */
                sonando = !sonando;
                juart_puts(sonando ? "Tono ENCENDIDO\n" : "Tono apagado\n");
            }
            if (f & 0x1u) {                       /* KEY0 */
                i_fs = (i_fs + 1u) % N_FS;
                fs = codec_fs(FS_LISTA[i_fs]);
                inc = (uint32_t)((440ull << 32) / fs);
                audio_vaciar_fifo();
                juart_puts("fs = "); juart_putu(fs); juart_puts(" Hz\n");
            }
            if (f & 0x2u && vol > WM_HP_MIN + 3u) { vol -= 3u; codec_volumen(vol); }
            if (f & 0x8u && vol + 3u <= WM_HP_0DB) { vol += 3u; codec_volumen(vol); }
            if (f & 0xAu) {
                juart_puts("volumen = ");
                if (vol >= WM_HP_0DB) juart_puts("0");
                else { juart_puts("-"); juart_putu(WM_HP_0DB - vol); }
                juart_puts(" dB\n");
            }
            ledr_escribir((sonando ? 0x80u : 0u) | (1u << i_fs));
        }

        /* 3. Cada segundo: frecuencia de muestreo medida */
        if ((uint32_t)(ciclos() - t_seg) >= CICLOS_POR_SEG) {
            t_seg += CICLOS_POR_SEG;
            juart_puts("fs medida = "); juart_putu(tramas);
            juart_puts(" tramas/s (programada "); juart_putu(fs);
            juart_puts("), FIFO libre maximo "); juart_putu(max_esp);
            juart_puts("/128\n");
            tramas = 0;
            max_esp = 0;
        }
    }
    return 0;
}
