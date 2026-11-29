/*
 * Fase 3b/4 -- prueba en tarjeta: musica real desde audio_rom, volumen con
 * el potenciometro (ADC) y diagnostico de la distorsion.
 * Proyecto II CE-1113 (P2). Sin HAL: solo punteros a las bases de system.h.
 *
 * La ROM (audio_rom, 128 KiB) la llena Quartus con audio_rom.hex, que
 * genera tools/wav2hex.py: palabra 0 = N muestras, 1 = fs, despues int16.
 *
 *   KEY2 play/pausa     KEY0 volver al inicio
 *   KEY1 volumen analogico del codec -3 dB    KEY3 +3 dB (tope 0 dB)
 *   SW6  1 = volumen digital con el potenciometro (canal 0 del ADC)
 *   SW9..8  atenuacion digital de prueba: 0, 6, 12 o 18 dB
 *   LEDR[7:0] barra de avance de la reproduccion
 * Cada segundo imprime fs medida, FIFO, los 8 canales del ADC y el volumen.
 * Arranca en PAUSA y con volumen bajo (seguridad para audifonos).
 */
#include <stdint.h>
#include "system.h"
#include "../../src/juart.h"
#include "../../src/pio.h"
#include "../../src/audio.h"
#include "../../src/adc.h"

#define ROM      ((volatile const uint32_t *)AUDIO_ROM_BASE)
#define MUESTRAS ((volatile const int16_t  *)(AUDIO_ROM_BASE + 8u))

#define WM_DACPATH 5u    /* R5: [2:1] DEEMPH, [3] DACMU */

static void imprimir_volumen(uint32_t vol)
{
    juart_puts("volumen codec = ");
    if (vol >= WM_HP_0DB) juart_puts("0");
    else { juart_puts("-"); juart_putu(WM_HP_0DB - vol); }
    juart_puts(" dB\n");
}

int main(void)
{
    juart_esperar_host(1);
    juart_puts("\n=== Fase 3b/4: musica, potenciometro y diagnostico ===\n");

    uint32_t n  = ROM[0];
    uint32_t fs = ROM[1];
    uint32_t cabida = (AUDIO_ROM_SPAN - 8u) / 2u;
    juart_puts("Cabecera: N = "); juart_putu(n);
    juart_puts(" muestras, fs = "); juart_putu(fs); juart_puts(" Hz\n");
    if (n == 0 || n > cabida) {
        juart_puts("ERROR: cabecera invalida. Se genero audio_rom.hex antes de compilar?\n");
        for (;;) juart_poll();
    }

    /* De-enfasis apagado. La auto-inicializacion del University Program
     * deja R5 = 0x006 (DEEMPH = 48 kHz): es un filtro de agudos pensado
     * para grabaciones con pre-enfasis, que estas no tienen. */
    codec_escribir(WM_DACPATH, 0);

    uint32_t fs_real = codec_fs(fs);
    if (fs_real == 0) {
        juart_puts("ERROR: fs no soportada (8000, 16000, 32000 o 48000)\n");
        for (;;) juart_poll();
    }
    uint32_t rep = fs_real / fs;                  /* 16 kHz -> x2 */
    juart_puts("Codec en modo normal (MCLK 12,288 MHz), fs = ");
    juart_putu(fs_real); juart_puts(" Hz\n");
    juart_puts("KEY2 play/pausa | KEY0 inicio | KEY1/KEY3 vol codec | SW6 pot | SW9-8 atenuacion\n");
    juart_esperar_host(0);

    uint32_t vol = 0x4Au;                 /* -47 dB: empezar bajo */
    codec_volumen(vol);
    audio_vaciar_fifo();
    adc_auto();
    PIO_KEY[PIO_EDGE] = KEY_MASK;

    uint32_t pos = 0, r = 0, sonando = 0, leds_prev = ~0u;
    uint32_t t_seg = ciclos(), tramas = 0, max_esp = 0;
    uint32_t pot_filtrado = adc_leer(ADC_CANAL_VOLUMEN) << 4;   /* Q4 */

    for (;;) {
        juart_poll();

        /* 0. Interruptores y potenciometro */
        uint32_t sw = PIO_SW[PIO_DATA];
        uint32_t aten = (sw >> 8) & 3u;            /* corrimiento: 0..3 = 0..18 dB */
        uint32_t usar_pot = (sw >> 6) & 1u;
        /* Filtro pasa-bajos IIR de primer orden: y += (x - y) / 8.
         * Quita el ruido de +-1..2 LSB del ADC para que el nivel no
         * "tiemble" entre dos valores (se oiria como un zumbido). */
        pot_filtrado += (int32_t)((adc_leer(ADC_CANAL_VOLUMEN) << 4) - pot_filtrado) >> 3;
        /* Reescalado: 0..POT_TOPE -> nivel 0..63 (pot_filtrado esta en Q4) */
        uint32_t nivel = (pot_filtrado * 64u) / ((POT_TOPE + 1u) << 4);
        if (nivel > 63u) nivel = 63u;
        int32_t g = usar_pot ? GANANCIA_Q15[nivel] : 32767;

        /* 1. Alimentar la FIFO del codec con todo el espacio libre */
        uint32_t esp = audio_espacio();
        if (esp > max_esp) max_esp = esp;
        while (esp--) {
            int32_t m = 0;
            if (sonando) {
                m = MUESTRAS[pos];
                if (++r == rep) {
                    r = 0;
                    if (++pos == n) pos = 0;
                }
                m = (m * g) >> 15;                 /* volumen digital (Q15) */
                m >>= aten;                        /* atenuacion de prueba */
            }
            audio_escribir(((uint32_t)(uint16_t)m << 16) | (uint16_t)m);
            tramas++;
        }

        /* 2. Barra de avance */
        uint32_t k = (pos * 8u) / n;
        uint32_t leds = (2u << k) - 1u;
        if (leds != leds_prev) { ledr_escribir(leds); leds_prev = leds; }

        /* 3. Botones por sondeo */
        uint32_t f = PIO_KEY[PIO_EDGE] & KEY_MASK;
        if (f) {
            PIO_KEY[PIO_EDGE] = f;
            if (f & 0x4u) { sonando = !sonando; juart_puts(sonando ? "Play\n" : "Pausa\n"); }
            if (f & 0x1u) { pos = 0; r = 0; juart_puts("Inicio\n"); }
            if (f & 0x2u && vol > WM_HP_MIN + 3u) { vol -= 3u; codec_volumen(vol); }
            if (f & 0x8u && vol + 3u <= WM_HP_0DB) { vol += 3u; codec_volumen(vol); }
            if (f & 0xAu) imprimir_volumen(vol);
        }

        /* 4. Cada segundo: diagnostico */
        if ((uint32_t)(ciclos() - t_seg) >= CICLOS_POR_SEG) {
            t_seg += CICLOS_POR_SEG;
            juart_puts("fs "); juart_putu(tramas);
            juart_puts(" | FIFO libre max "); juart_putu(max_esp);
            juart_puts(" | aten -"); juart_putu(6u * aten);
            juart_puts(" dB | ADC");
            for (uint32_t c = 0; c < 8u; c++) { juart_puts(" "); juart_putu(adc_leer(c)); }
            juart_puts(" | pot nivel "); juart_putu(nivel);
            juart_puts(usar_pot ? " (activo)\n" : " (SW6 apagado)\n");
            tramas = 0;
            max_esp = 0;
        }
    }
    return 0;
}
