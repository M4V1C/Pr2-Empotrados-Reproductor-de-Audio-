/*
 * juart.h -- Salida de texto por la JTAG UART con punteros directos.
 * Proyecto II CE-1113 (P2). Sin printf, alt_* ni IOWR/IORD (especificacion).
 *
 * Registros (Embedded Peripherals IP User Guide, JTAG UART):
 *   +0 DATA    : [7:0] dato, [15] RVALID, [31:16] RAVAIL
 *   +4 CONTROL : [0] RE, [1] WE, [8] RI, [9] WI, [10] AC, [31:16] WSPACE
 *
 * juart_putc espera hasta JUART_TIMEOUT ciclos a que haya espacio en la
 * FIFO; si no hay terminal abierta, descarta el caracter en vez de
 * bloquear al programa (el audio y el tiempo no se deben detener por un
 * mensaje de depuracion).
 *
 * Tiempo: mtime del timer_sw_agent (el Nios V/m NO implementa mcycle).
 */
#ifndef JUART_H
#define JUART_H

#include <stdint.h>
#include "system.h"

#define JUART_DATA    (*(volatile uint32_t *)(JTAG_UART_BASE + 0))
#define JUART_CONTROL (*(volatile uint32_t *)(JTAG_UART_BASE + 4))
#define MTIME_LO      (*(volatile uint32_t *)(CPU_TIMER_SW_AGENT_BASE + 0))

#define CICLOS_POR_SEG 50000000u
#ifndef JUART_TIMEOUT
#define JUART_TIMEOUT  (CICLOS_POR_SEG / 500u)   /* 2 ms */
#endif

static inline uint32_t ciclos(void) { return MTIME_LO; }

static inline void juart_putc(char c)
{
    uint32_t t0 = ciclos();
    while ((JUART_CONTROL >> 16) == 0)
        if ((uint32_t)(ciclos() - t0) > JUART_TIMEOUT)
            return;                          /* sin host: se descarta */
    JUART_DATA = (uint8_t)c;
}

static inline void juart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            juart_putc('\r');
        juart_putc(*s++);
    }
}

static inline void juart_putu(uint32_t v)
{
    char buf[11];
    int i = 10;
    buf[i] = '\0';
    do { buf[--i] = (char)('0' + v % 10u); v /= 10u; } while (v);
    juart_puts(&buf[i]);
}

static inline void juart_puthex(uint32_t v)
{
    static const char dig[] = "0123456789abcdef";
    juart_puts("0x");
    for (int s = 28; s >= 0; s -= 4)
        juart_putc(dig[(v >> s) & 0xFu]);
}

#endif /* JUART_H */
