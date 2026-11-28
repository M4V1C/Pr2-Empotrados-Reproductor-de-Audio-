/*
 * juart.h -- Salida de texto por la JTAG UART con punteros directos.
 * Proyecto II CE-1113 (P2). Sin printf, alt_* ni IOWR/IORD (especificacion).
 *
 * Registros (Embedded Peripherals IP User Guide, JTAG UART):
 *   +0 DATA    : [7:0] dato, [15] RVALID, [31:16] RAVAIL
 *   +4 CONTROL : [0] RE, [1] WE, [8] RI, [9] WI, [10] AC, [31:16] WSPACE
 *
 * La terminal de la PC (juart-terminal) vacia la FIFO de 64 bytes del
 * hardware por sondeo, en rafagas separadas por decenas o cientos de ms.
 * Para no perder texto NI frenar el programa, la salida pasa por un buffer
 * circular en RAM (JUART_BUF bytes):
 *   juart_putc  -> mete el byte al buffer (si esta lleno, lo descarta y
 *                  cuenta en juart_perdidos) e intenta vaciar
 *   juart_poll  -> pasa del buffer a la FIFO todo lo que quepa, sin esperar.
 *                  Llamarla en cada vuelta del lazo principal.
 * juart_esperar_host(1): modo bloqueante, escribe directo a la FIFO y espera
 * a la terminal sin limite (para el encabezado al arrancar).
 * quartus_pgm no puede usar el cable mientras juart-terminal esta
 * abierta: primero se programa, despues se abre la terminal.
 * Nota: el buffer es static en este encabezado; si varios .c lo incluyen,
 * cada uno tiene el suyo (para el main final conviene pasarlo a juart.c).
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
#ifndef JUART_BUF
#define JUART_BUF 2048u                      /* potencia de 2 */
#endif

static inline uint32_t ciclos(void) { return MTIME_LO; }

static char     juart_buf[JUART_BUF];
static uint32_t juart_in, juart_out;         /* in: lo escribe putc; out: poll */
static uint32_t juart_perdidos;              /* bytes descartados (buffer lleno) */
static int      juart_bloqueante;

/* Pasa del buffer a la FIFO del hardware lo que quepa (WSPACE), sin esperar */
static inline void juart_poll(void)
{
    while (juart_out != juart_in) {
        uint32_t libre = JUART_CONTROL >> 16;    /* WSPACE */
        if (libre == 0)
            return;
        while (libre-- && juart_out != juart_in)
            JUART_DATA = (uint8_t)juart_buf[juart_out++ & (JUART_BUF - 1u)];
    }
}

/* 1: modo bloqueante (espera a la terminal sin limite); 0: con buffer */
static inline void juart_esperar_host(int si)
{
    juart_bloqueante = si;
}

static inline void juart_putc(char c)
{
    if (juart_bloqueante) {
        juart_poll();
        while (juart_out != juart_in || (JUART_CONTROL >> 16) == 0)
            juart_poll();                       /* espera a la terminal */
        JUART_DATA = (uint8_t)c;
        return;
    }
    if (juart_in - juart_out >= JUART_BUF) {
        juart_perdidos++;                       /* buffer lleno: descartar */
        return;
    }
    juart_buf[juart_in++ & (JUART_BUF - 1u)] = c;
    juart_poll();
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
