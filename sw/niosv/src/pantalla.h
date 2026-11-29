/*
 * pantalla.h -- Texto en el monitor VGA a traves del Character Buffer del University Program
 * (vga_char_0 en Platform Designer). Proyecto II CE-1113 (P2). Sin HAL: punteros directos.
 *
 * El Character Buffer guarda una matriz de 80 x 60 caracteres (1 byte = 1 caracter ASCII de
 * 7 bits) y el hardware la convierte en pixeles con una fuente de 8 x 8: el software solo
 * escribe bytes. Direccion del caracter (fila f, columna c) = base + f * 128 + c.
 *
 * Doble copia en RAM ("deseado" y "escrito"): la interfaz compone el texto en 'deseado' con
 * pant_texto() sin tocar el bus, y pant_flush() lleva al hardware solo lo que cambio, unos
 * pocos caracteres por llamada. Asi redibujar la pantalla nunca frena el lazo de audio (la FIFO
 * del codec dura 128 tramas: 2,7 ms a 48 kHz).
 *
 * La fuente de 8 x 8 solo tiene ASCII de 7 bits: pant_texto() convierte UTF-8 y Latin-1
 * (por ejemplo los metadatos de los WAV) a la letra sin tilde mas cercana.
 */
#ifndef PANTALLA_H
#define PANTALLA_H

#include <stddef.h>
#include <stdint.h>

#define PANT_COLS  80
#define PANT_FILAS 60
#define PANT_PASO_FILA 128u   /* bytes entre filas en el Character Buffer */

/* buf: base de avalon_char_buffer_slave (VGA_CHAR_0_AVALON_CHAR_BUFFER_SLAVE_BASE);
 * ctrl: base de avalon_char_control_slave, o NULL (pruebas en el PC).
 * Borra la pantalla con el hardware y espera a que termine (como maximo ~10 ms). */
void pant_init(volatile uint8_t *buf, volatile uint32_t *ctrl);

/* Composicion (solo RAM). Fila 0..59, columna 0..79; lo que se sale se recorta. */
void pant_limpiar(void);                                   /* todo espacios */
void pant_texto(int fila, int col, int ancho, const char *s); /* ancho > 0: rellena con espacios */
void pant_caracter(int fila, int col, char c);
void pant_repetir(int fila, int col, int n, char c);

/* Lleva al hardware las diferencias, revisando como maximo 'max_celdas' celdas. Devuelve 1 si
 * todavia quedan filas pendientes. Llamarla en cada vuelta del lazo principal. */
int pant_flush(uint32_t max_celdas);

/* Convierte 'src' (UTF-8 o Latin-1) a ASCII imprimible en 'dst' (capacidad 'cap', con NUL).
 * Devuelve la longitud escrita. */
size_t pant_a_ascii(char *dst, size_t cap, const char *src);

/* Para pruebas: caracter compuesto en (fila, col). */
char pant_leer(int fila, int col);

#endif /* PANTALLA_H */
