/*
 * adc.h -- ADC Controller del University Program (LTC2308 en la DE1-SoC
 * rev. F) por punteros directos (sin HAL). Proyecto II CE-1113 (P2).
 *
 * adc_0 (altera_up_avalon_adc), 8 palabras de 32 bits:
 *   leer  [k]  canal k: [11:0] = resultado (0..4095 <-> 0..4,096 V)
 *              [15] = 1 si es una conversion nueva (solo en modo automatico;
 *              leer el canal la baja)
 *   escribir [0]  cualquier valor: convertir los 8 canales una vez (las
 *              lecturas esperan con waitrequest hasta que termine)
 *   escribir [1]  bit 0 = 1: modo automatico (convierte sin parar; leer
 *              nunca espera y devuelve la ultima conversion)
 */
#ifndef ADC_H
#define ADC_H
#include <stdint.h>
#include "system.h"

#define ADC ((volatile uint32_t *)ADC_0_BASE)
#define ADC_CANAL_VOLUMEN 0u            /* el cursor del potenciometro: ADC_IN0 */

/* Lectura del ADC con la perilla en el tope de volumen maximo. Con R1 y el
 * potenciometro bien elegidos (5 V * Rpot / (R1 + Rpot) ~ 4,1 V) es 4095.
 * Si el tope queda mas bajo (p. ej. pot de 5k con R1 = 2,2k: 3,47 V ->
 * ~3470), se pone aqui la lectura real y el software reescala para que el
 * tope siga siendo 0 dB. */
#ifndef POT_TOPE
#define POT_TOPE 4095u
#endif


static inline void adc_auto(void)       { ADC[1] = 1u; }
static inline uint32_t adc_leer(uint32_t canal) { return ADC[canal] & 0xFFFu; }

/* Ganancia de volumen en Q15 (32767 = 1,0) por nivel 0..63 del
 * potenciometro: nivel 0 = silencio; 1..63 = -45 dB .. 0 dB en pasos
 * iguales de dB (~0,73 dB). El oido percibe el volumen de forma
 * logaritmica: pasos iguales en dB se sienten como pasos iguales de
 * volumen, aunque el potenciometro (B10K) sea lineal.
 * Generada con: round(32767 * 10**((-45 + 45*(k-1)/62) / 20)). */
static const uint16_t GANANCIA_Q15[64] = {
        0,   184,   200,   218,   237,   257,   280,   304,
      331,   360,   391,   425,   462,   502,   546,   594,
      645,   702,   763,   829,   901,   980,  1065,  1158,
     1259,  1369,  1488,  1618,  1759,  1912,  2079,  2260,
     2457,  2671,  2904,  3157,  3432,  3732,  4057,  4410,
     4795,  5213,  5667,  6161,  6698,  7281,  7916,  8606,
     9356, 10171, 11058, 12021, 13069, 14208, 15446, 16792,
    18256, 19847, 21577, 23457, 25501, 27724, 30140, 32767
};
#endif
