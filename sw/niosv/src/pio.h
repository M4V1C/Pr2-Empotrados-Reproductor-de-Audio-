/*
 * pio.h -- PIO de la tarjeta (KEY, SW, LEDR) por punteros directos.
 * Proyecto II CE-1113 (P2). Bases de system.h; sin alt_* ni IOWR/IORD.
 *
 * Registros de altera_avalon_pio (palabras de 32 bits):
 *   [0] data          lectura: valor de las entradas; escritura: salidas
 *   [1] direction     (solo PIO bidireccionales; no se usa)
 *   [2] interruptmask 1 = ese bit puede generar IRQ
 *   [3] edgecapture   bit en 1 = hubo flanco en esa entrada; escribir 1
 *                     en un bit lo borra (bitClearingEdgeCapReg)
 *
 * Botones (KEY activos en bajo; pio_key captura el flanco de BAJADA =
 * momento de presionar). Distribucion fisica, de izquierda a derecha:
 *   KEY3 anterior | KEY2 play/pausa | KEY1 stop | KEY0 siguiente
 */
#ifndef PIO_H
#define PIO_H

#include <stdint.h>
#include "system.h"
#include "../../common/shm_protocol.h"   /* codigos SHM_EVT_BTN_* */

enum { PIO_DATA = 0, PIO_DIRECTION = 1, PIO_IRQMASK = 2, PIO_EDGE = 3 };

#define PIO_KEY  ((volatile uint32_t *)PIO_KEY_BASE)
#define PIO_SW   ((volatile uint32_t *)PIO_SW_BASE)
#define PIO_LEDR ((volatile uint32_t *)PIO_LEDR_BASE)

#define KEY_MASK 0xFu
#define SW_MASK  0x3FFu

/* Evento del protocolo HPS<->Nios que genera cada KEY (indice = numero de KEY) */
static const uint8_t KEY_EVENTO[4] = {
    SHM_EVT_BTN_NEXT,        /* KEY0 */
    SHM_EVT_BTN_STOP,        /* KEY1 */
    SHM_EVT_BTN_PLAYPAUSE,   /* KEY2 */
    SHM_EVT_BTN_PREV         /* KEY3 */
};

/* Filtro seleccionado con SW[1:0] (mismos codigos que SHM_OFF_FILTER) */
static inline uint32_t sw_leer(void)    { return PIO_SW[PIO_DATA] & SW_MASK; }
static inline uint32_t sw_filtro(void)  { return sw_leer() & 0x3u; }
static inline void ledr_escribir(uint32_t v) { PIO_LEDR[PIO_DATA] = v & 0xFFu; }

/* Habilita la IRQ de los 4 KEY descartando flancos viejos */
static inline void key_irq_habilitar(void)
{
    PIO_KEY[PIO_EDGE]    = KEY_MASK;   /* borra flancos capturados antes */
    PIO_KEY[PIO_IRQMASK] = KEY_MASK;
}

#endif /* PIO_H */
