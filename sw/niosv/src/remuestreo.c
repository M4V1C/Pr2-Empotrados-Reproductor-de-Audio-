/* remuestreo.c -- ver remuestreo.h */
#include "remuestreo.h"

#define UNO (1u << 24)   /* una muestra de entrada en la fase Q24 */

void rem_usar_hw(remuestreo_t *r, volatile uint32_t *base)
{
    r->hw = base;
}

void rem_init(remuestreo_t *r, uint32_t fs_in, uint32_t fs_out)
{
    r->activo = (fs_in != fs_out && fs_in && fs_out);
    /* Una division por cancion (libgcc __udivdi3 en RV32I): fuera del lazo de audio. */
    r->paso = r->activo ? (uint32_t)((((uint64_t)fs_in << 24) + fs_out / 2u) / fs_out) : UNO;
    r->fase = 2u * UNO;   /* fuerza a cargar x0 y x1 con las dos primeras entradas */
    r->x0 = r->x1 = 0;
    if (r->hw) {          /* el hardware arranca igual: x0 = x1 = 0, fase = 2.0 */
        r->hw[RSM_PASO] = r->paso;
        r->hw[RSM_CTRL] = 1u;
    }
}

int32_t rem_interp(int32_t x0, int32_t x1, uint32_t f8)
{
    uint32_t d = (uint32_t)(x1 - x0);   /* diferencia con signo, en complemento a 2 */
    uint32_t acc = 0;
    int k;

    for (k = 0; k < 8; k++)             /* d * f8 con sumas y desplazamientos */
        if (f8 & (1u << k))
            acc += d << k;
    return x0 + ((int32_t)acc >> 8);    /* desplazamiento aritmetico (GCC) */
}

uint32_t rem_siguiente(remuestreo_t *r, rem_fuente_t fuente, void *ctx)
{
    uint32_t f8;
    int32_t l, d;

    if (!r->activo)
        return fuente(ctx);
    if (r->hw) {                        /* C1: los productos los hace remuestreo_mm */
        while (r->fase >= UNO) {
            r->fase -= UNO;
            r->hw[RSM_ENTRADA] = fuente(ctx);
        }
        r->fase += r->paso;
        return r->hw[RSM_SALIDA];
    }
    while (r->fase >= UNO) {            /* la salida ya paso a x1: avanzar una entrada */
        r->fase -= UNO;
        r->x0 = r->x1;
        r->x1 = fuente(ctx);
    }
    f8 = r->fase >> 16;                 /* los 8 bits altos de la fraccion */
    l = rem_interp((int16_t)(r->x0 & 0xFFFFu), (int16_t)(r->x1 & 0xFFFFu), f8);
    d = rem_interp((int16_t)(r->x0 >> 16), (int16_t)(r->x1 >> 16), f8);
    r->fase += r->paso;
    return ((uint32_t)(uint16_t)d << 16) | (uint16_t)l;
}
