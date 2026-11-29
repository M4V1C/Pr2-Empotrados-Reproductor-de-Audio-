/*
 * Prueba en tarjeta de la pantalla VGA (Character Buffer + VGA Controller), sin nada mas.
 * Proyecto II CE-1113 (P2). Sin HAL.
 *
 * 1. Sin monitor: por la JTAG UART comprueba que el Character Buffer responde. Su registro
 *    de control +4 devuelve la resolucion en caracteres: (60 << 16) | 80 = 0x003c0050.
 *    Escribe y relee celdas del buffer de caracteres.
 * 2. Con monitor (640x480): marco en el borde, numeros de fila y columna, las 95 letras
 *    imprimibles y un contador que cambia cada segundo. Si el marco se ve completo, la
 *    sincronia (HS/VS) y el mapeo fila*128+columna estan bien.
 */
#include <stdint.h>
#include "system.h"
#include "../../src/juart.h"
#include "../../src/pantalla.c"

#ifdef VGA_CHAR_0_AVALON_CHAR_BUFFER_SLAVE_BASE
#define VGA_BUF_BASE  VGA_CHAR_0_AVALON_CHAR_BUFFER_SLAVE_BASE
#define VGA_CTRL_BASE VGA_CHAR_0_AVALON_CHAR_CONTROL_SLAVE_BASE
#else
#warning "system.h sin VGA_CHAR_0_AVALON_CHAR_*_BASE: se usan 0x50000 y 0x30300"
#define VGA_BUF_BASE  0x00050000
#define VGA_CTRL_BASE 0x00030300
#endif

#define CTRL ((volatile uint32_t *)VGA_CTRL_BASE)
#define BUF  ((volatile uint8_t *)VGA_BUF_BASE)

static void check(const char *que, uint32_t leido, uint32_t esperado)
{
    juart_puts(que); juart_puts(" = "); juart_puthex(leido);
    juart_puts(leido == esperado ? "  OK\n" : "  ERROR (esperado ");
    if (leido != esperado) { juart_puthex(esperado); juart_puts(")\n"); }
}

int main(void)
{
    uint32_t f, c, n = 0, t;
    char num[4];

    juart_esperar_host(1);
    juart_puts("\n=== Prueba VGA (Character Buffer 80x60) ===\n");
    juart_puts("buffer en "); juart_puthex(VGA_BUF_BASE);
    juart_puts(", control en "); juart_puthex(VGA_CTRL_BASE); juart_puts("\n");
    check("resolucion (control +4)", CTRL[1], (60u << 16) | 80u);

    pant_init(BUF, CTRL);
    check("borrado terminado (bit 16)", CTRL[0] & (1u << 16), 0);
    check("celda (0,0) tras borrar", BUF[0], ' ');
    BUF[(5u << 7) + 7u] = 'Q';
    check("celda (5,7) escrita y releida", BUF[(5u << 7) + 7u], 'Q');
    BUF[(5u << 7) + 7u] = ' ';

    /* Marco, reglas de filas y columnas y juego de caracteres */
    pant_repetir(0, 0, 80, '#');
    pant_repetir(59, 0, 80, '#');
    for (f = 1; f < 59; f++) { pant_caracter((int)f, 0, '#'); pant_caracter((int)f, 79, '#'); }
    for (c = 10; c < 80; c += 10) {
        num[0] = (char)('0' + c / 10u); num[1] = '0'; num[2] = '\0';
        pant_texto(1, (int)c, 0, num);
    }
    for (f = 5; f < 59; f += 5) {
        num[0] = (char)('0' + f / 10u); num[1] = (char)('0' + f % 10u); num[2] = '\0';
        pant_texto((int)f, 1, 0, num);
    }
    pant_texto(10, 10, 0, "PRUEBA VGA - Proyecto II CE-1113 - 80 x 60 caracteres");
    pant_texto(12, 10, 0, "Si ve el marco de '#' completo, la sincronia y el mapeo estan bien.");
    for (c = 0x20; c < 0x7F; c++)
        pant_caracter(16 + (int)((c - 0x20) / 48u), 10 + (int)((c - 0x20) % 48u), (char)c);
    pant_texto(20, 10, 0, "Acentos (se ven sin tilde): Canci\xC3\xB3n, \xC3\xB1" "and\xC3\xBA, \xC3\x81lbum");
    while (pant_flush(4000))
        ;
    juart_puts("Pantalla dibujada. Contador en la fila 30.\n");
    juart_esperar_host(0);

    t = ciclos();
    for (;;) {
        juart_poll();
        if (ciclos() - t >= CICLOS_POR_SEG) {
            char s[24], *p = s + 23;
            uint32_t v = ++n;
            t += CICLOS_POR_SEG;
            *p = '\0';
            do { *--p = (char)('0' + v % 10u); v /= 10u; } while (v);
            pant_texto(30, 10, 30, "Segundos: ");
            pant_texto(30, 20, 10, p);
        }
        pant_flush(96);
    }
    return 0;
}
