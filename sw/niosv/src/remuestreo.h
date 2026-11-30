/*
 * remuestreo.h -- Conversion de frecuencia de muestreo por interpolacion lineal.
 * Proyecto II CE-1113 (P2).
 *
 * El codec (MCLK 12,288 MHz) solo genera 8, 32 y 48 kHz. Las canciones de 16 kHz se tocan a
 * 32 kHz y las de 44,1 kHz a 48 kHz: entre dos muestras de entrada x0 y x1 se calcula
 *     y = x0 + (x1 - x0) * frac,   frac en [0, 1)
 * donde frac es la posicion de la salida entre las dos entradas. Un acumulador de fase en
 * punto fijo Q24 (2^24 = una muestra de entrada) avanza fs_in / fs_out por cada muestra de
 * salida y pide una entrada nueva cada vez que pasa de 1. Con 24 bits fraccionarios el paso
 * 44100/48000 se redondea con un error relativo de ~1e-8: la velocidad es exacta en la
 * practica (con Q16 el error era de 3 ppm).
 *
 * Sin multiplicador por hardware (RV32I): frac se redondea a 8 bits y el producto se arma con
 * 8 sumas y desplazamientos (mul_q8). Error de esa cuantizacion: < 1/256 del salto entre
 * muestras, muy por debajo del de la propia interpolacion lineal.
 *
 * Modo hardware (opcion C1, hw/ip/remuestreo): con rem_usar_hw() la interpolacion la hace el
 * periferico remuestreo_mm, bit a bit igual que este codigo (sim/run_remuestreo.sh lo verifica).
 * El Nios solo lleva su copia de la fase (sumas) para saber cuantas entradas escribir en
 * ENTRADA antes de leer cada SALIDA. En software, a 48 kHz el Nios no alcanzaba el tiempo real
 * (94 % de CPU, ver docs/metricas/metricas.tex).
 */
#ifndef REMUESTREO_H
#define REMUESTREO_H

#include <stdint.h>

/* Devuelve la siguiente trama de entrada ([15:0] = L, [31:16] = R). */
typedef uint32_t (*rem_fuente_t)(void *ctx);

typedef struct {
    uint32_t paso;    /* fs_in / fs_out en Q24 (1 << 24 = 1,0) */
    uint32_t fase;    /* posicion entre x0 y x1, Q24 (menor que 2 << 24) */
    uint32_t x0, x1;  /* las dos tramas de entrada que rodean a la salida */
    int activo;       /* 0 si fs_in == fs_out: pasa directo */
    volatile uint32_t *hw; /* base de remuestreo_mm, o NULL = interpolar en software */
} remuestreo_t;

/* Registros de remuestreo_mm (indices de palabra; ver hw/ip/remuestreo/remuestreo_mm.v) */
enum { RSM_ID = 0, RSM_CTRL = 1, RSM_PASO = 2, RSM_ENTRADA = 3, RSM_SALIDA = 4, RSM_ESTADO = 5 };
#define RSM_ID_VALOR 0x52534D31u /* "RSM1" */

/* El remuestreo_t debe empezar en cero (static, o "= {0}"): hw = NULL es el modo software.
 * Elige hardware (base del periferico) o software (NULL). Llamar antes de rem_init(); si se
 * cambia con una cancion sonando, volver a llamar a rem_init() (reinicia la fase). */
void rem_usar_hw(remuestreo_t *r, volatile uint32_t *base);

void rem_init(remuestreo_t *r, uint32_t fs_in, uint32_t fs_out);

/* Calcula una trama de salida, pidiendo a 'fuente' las entradas que hagan falta (0, 1 o 2). */
uint32_t rem_siguiente(remuestreo_t *r, rem_fuente_t fuente, void *ctx);

/* Interpolacion de un canal: x0 + ((x1 - x0) * f8) / 256, f8 en 0..255 (sin '*'). */
int32_t rem_interp(int32_t x0, int32_t x1, uint32_t f8);

#endif /* REMUESTREO_H */
