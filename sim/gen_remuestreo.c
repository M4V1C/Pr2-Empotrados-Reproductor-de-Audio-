/*
 * gen_remuestreo.c -- Vectores de prueba para el remuestreador en hardware.
 *
 * Usa EL MISMO codigo que corre en el Nios (sw/niosv/src/remuestreo.c) como modelo de
 * referencia: genera tramas de entrada, las pasa por rem_siguiente() y guarda las salidas.
 * Los testbench (tb_remuestreo_core.v y tb_remuestreo_mm.v) exigen que el hardware
 * produzca exactamente las mismas tramas, bit a bit.
 *
 * Uso: gen_remuestreo <fs_in> <fs_out> <n_entradas> <semilla> <prefijo>
 *   -> <prefijo>_in.hex  (una trama de 32 bits por linea, hexadecimal)
 *      <prefijo>_out.hex (salidas esperadas)
 *      <prefijo>.txt     ("paso n_entradas n_salidas", para el testbench)
 *
 * Solo se guardan salidas que usaron entradas reales (no las que pedirian mas alla de la
 * ultima): asi el testbench entrega exactamente n_entradas y compara todas las salidas.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../sw/niosv/src/remuestreo.h"

static uint32_t *entradas;
static unsigned n_entradas, usadas;
static uint32_t semilla;

static uint32_t aleatorio(void)
{
    semilla = semilla * 1664525u + 1013904223u;
    return semilla;
}

static uint32_t fuente(void *ctx)
{
    (void)ctx;
    return usadas < n_entradas ? entradas[usadas++] : (usadas++, 0u);
}

static int16_t muestra(unsigned i, int canal)
{
    unsigned bloque = (i / 64u) % 4u;

    if (bloque == 0)                               /* aleatorio en todo el rango */
        return (int16_t)(aleatorio() >> 16);
    if (bloque == 1)                               /* escalones de escala completa */
        return ((i + (unsigned)canal) & 1u) ? 32767 : -32768;
    if (bloque == 2)                               /* rampa (diferencias pequenas) */
        return (int16_t)(i * 97u + (unsigned)canal * 1000u);
    return (int16_t)((aleatorio() >> 16) & 0x00FFu) - 128; /* senal pequena */
}

int main(int argc, char **argv)
{
    remuestreo_t r = {0};   /* hw = NULL: interpolacion en software */
    uint32_t fs_in, fs_out, *salidas;
    unsigned i, n_sal = 0, cap;
    char nombre[256];
    FILE *f;

    if (argc != 6) {
        fprintf(stderr, "uso: %s fs_in fs_out n_entradas semilla prefijo\n", argv[0]);
        return 2;
    }
    fs_in = (uint32_t)strtoul(argv[1], 0, 10);
    fs_out = (uint32_t)strtoul(argv[2], 0, 10);
    n_entradas = (unsigned)strtoul(argv[3], 0, 10);
    semilla = (uint32_t)strtoul(argv[4], 0, 10);

    entradas = malloc(n_entradas * sizeof *entradas);
    cap = n_entradas * 4u + 8u;
    salidas = malloc(cap * sizeof *salidas);
    for (i = 0; i < n_entradas; i++)
        entradas[i] = ((uint32_t)(uint16_t)muestra(i, 1) << 16) | (uint16_t)muestra(i, 0);

    rem_init(&r, fs_in, fs_out);
    if (!r.activo) {
        fprintf(stderr, "fs_in == fs_out: el remuestreador no se usa\n");
        return 2;
    }
    for (;;) {
        uint32_t y = rem_siguiente(&r, fuente, 0);
        if (usadas > n_entradas || n_sal == cap)
            break;
        salidas[n_sal++] = y;
    }

    snprintf(nombre, sizeof nombre, "%s_in.hex", argv[5]);
    f = fopen(nombre, "w");
    for (i = 0; i < n_entradas; i++)
        fprintf(f, "%08x\n", entradas[i]);
    fclose(f);
    snprintf(nombre, sizeof nombre, "%s_out.hex", argv[5]);
    f = fopen(nombre, "w");
    for (i = 0; i < n_sal; i++)
        fprintf(f, "%08x\n", salidas[i]);
    fclose(f);
    snprintf(nombre, sizeof nombre, "%s.txt", argv[5]);
    f = fopen(nombre, "w");
    fprintf(f, "%u %u %u\n", r.paso, n_entradas, n_sal);
    fclose(f);
    printf("%s: %u -> %u Hz, paso Q24 = %u, %u entradas, %u salidas\n", argv[5], fs_in, fs_out,
           r.paso, n_entradas, n_sal);
    free(entradas);
    free(salidas);
    return 0;
}
