/*
 * audio.h -- IP de Audio y codec WM8731 por punteros directos (sin HAL).
 * Proyecto II CE-1113 (P2).
 *
 * audio_0 (altera_up_avalon_audio), registros de 32 bits:
 *   [0] CONTROL   [0] RE, [1] WE (IRQ), [2] CR, [3] CW (limpian las FIFO
 *                 de lectura / escritura mientras esten en 1), [8] RI, [9] WI
 *   [1] FIFOSPACE [31:24] WSLC espacio libre FIFO izquierda (de 128)
 *                 [23:16] WSRC espacio libre FIFO derecha
 *                 [15:8]  RALC, [7:0] RARC (entrada; no se usa)
 *   [2] LEFTDATA  escribir = una muestra al canal izquierdo ([15:0])
 *   [3] RIGHTDATA escribir = una muestra al canal derecho
 *
 * av_config_0 (altera_up_avalon_audio_and_video_config):
 *   [0] CONTROL  [17:16] dispositivo I2C (0 = codec de audio)
 *   [1] STATUS   [0] ACK, [1] READY (sin transferencia en curso y con la
 *                auto-inicializacion terminada), [8] auto-init OK
 *   [2] ADDRESS  registro del WM8731 (0..15)
 *   [3] DATA     escribir el valor (9 bits) inicia la transferencia I2C;
 *                el bus espera (waitrequest) mientras dura
 *
 * Frecuencia de muestreo: MCLK = 12,288 MHz (audio_pll_0) y WM8731 en
 * modo NORMAL, 256 fs (BOSR = 0): R8 = SR << 2. BCLK = MCLK/4 = 3,072 MHz.
 * No se usa el modo USB (MCLK 12 MHz): ahi BCLK = 12 MHz y la IP de audio
 * no alcanza a seguirlo (ver tools/build_soc.tcl). 16 kHz no existe en el
 * WM8731: se reproduce a 32 kHz repitiendo cada muestra (x2). 44,1 kHz
 * necesitaria MCLK = 11,2896 MHz: el HPS remuestrea esas canciones a 48 kHz.
 */
#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>
#include "system.h"

#define AUD   ((volatile uint32_t *)AUDIO_0_BASE)
#define AVCFG ((volatile uint32_t *)AV_CONFIG_0_BASE)

enum { AUD_CONTROL = 0, AUD_FIFOSPACE = 1, AUD_LEFT = 2, AUD_RIGHT = 3 };
enum { AVCFG_CONTROL = 0, AVCFG_STATUS = 1, AVCFG_ADDRESS = 2, AVCFG_DATA = 3 };

#define AUD_CONTROL_CW (1u << 3)
#define AVCFG_READY    (1u << 1)
#define AVCFG_INIT_OK  (1u << 8)

/* Registros del WM8731 */
#define WM_LHPOUT 2u    /* volumen de audifonos izquierdo: 0x79 = 0 dB, 1 dB/paso */
#define WM_RHPOUT 3u
#define WM_SAMPLE 8u    /* control de frecuencia de muestreo */
#define WM_ACTIVE 9u    /* [0] ACTIVE: interfaz digital de audio encendida */
#define WM_HP_BOTH (1u << 8)   /* LRHPBOTH/RLHPBOTH: escribir ambos canales */
#define WM_HP_0DB  0x79u
#define WM_HP_MIN  0x30u       /* <= 0x2F es silencio */

/* Espacio libre en la FIFO de salida (el menor de los dos canales) */
static inline uint32_t audio_espacio(void)
{
    uint32_t f = AUD[AUD_FIFOSPACE];
    uint32_t l = (f >> 24) & 0xFFu, r = (f >> 16) & 0xFFu;
    return l < r ? l : r;
}

/* Una trama estereo: L en [15:0], R en [31:16] (formato de shm_protocol.h) */
static inline void audio_escribir(uint32_t trama)
{
    AUD[AUD_LEFT]  = trama & 0xFFFFu;
    AUD[AUD_RIGHT] = trama >> 16;
}

static inline void audio_vaciar_fifo(void)
{
    AUD[AUD_CONTROL] = AUD_CONTROL_CW;
    AUD[AUD_CONTROL] = 0;
}

/* Escribe un registro del WM8731 por I2C (espera a que el bus este libre) */
static inline void codec_escribir(uint32_t reg, uint32_t valor)
{
    while (!(AVCFG[AVCFG_STATUS] & AVCFG_READY))
        ;
    AVCFG[AVCFG_CONTROL] = 0;              /* dispositivo 0: codec de audio */
    AVCFG[AVCFG_ADDRESS] = reg;
    AVCFG[AVCFG_DATA]    = valor & 0x1FFu;
    while (!(AVCFG[AVCFG_STATUS] & AVCFG_READY))
        ;
}

/* Programa el codec para fs y devuelve la fs a la que realmente se
 * enviaran las muestras (16000 -> 32000, se duplica cada muestra), o 0
 * si fs no es soportada. */
static inline uint32_t codec_fs(uint32_t fs)
{
    uint32_t sr;
    switch (fs) {
    case 8000:  sr = 0x3u; break;                    /* 8 kHz            */
    case 16000:                                      /* -> 32 kHz, x2    */
    case 32000: sr = 0x6u; fs = 32000; break;
    case 48000: sr = 0x0u; break;
    default:    return 0;                            /* 44,1: remuestrear */
    }
    uint32_t r8 = sr << 2;                           /* BOSR = 0, USB = 0 */
    /* La hoja de datos pide desactivar la interfaz digital (R9) antes de
     * cambiar el reloj/frecuencia y reactivarla despues. */
    codec_escribir(WM_ACTIVE, 0);
    codec_escribir(WM_SAMPLE, r8);
    codec_escribir(WM_ACTIVE, 1);
    return fs;
}

/* Volumen de los audifonos/linea: 0x30 (-73 dB) .. 0x7F (+6 dB) */
static inline void codec_volumen(uint32_t v)
{
    if (v < WM_HP_MIN) v = 0;               /* silencio */
    if (v > 0x7Fu)     v = 0x7Fu;
    codec_escribir(WM_LHPOUT, WM_HP_BOTH | v);
}

#endif /* AUDIO_H */
