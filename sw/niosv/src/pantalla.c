/*
 * pantalla.c -- ver pantalla.h. Sin libc (solo tipos), sin multiplicaciones por filas: la
 * direccion de la fila es f << 7 (PANT_PASO_FILA = 128).
 */
#include "pantalla.h"

static volatile uint8_t *p_buf;
static uint8_t deseado[PANT_FILAS][PANT_COLS];
static uint8_t escrito[PANT_FILAS][PANT_COLS];
static uint8_t sucia[PANT_FILAS];           /* 1 = la fila puede tener diferencias */
static uint32_t cur_fila, cur_col;          /* por donde va pant_flush */

/* Latin-1 0xC0..0xFF -> letra sin tilde (A con tilde -> A, n con tilde -> n, ...) */
static const char LATIN1_C0[64] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";

static char latin1_a_ascii(uint32_t c)
{
    if (c >= 0xC0u)
        return LATIN1_C0[c - 0xC0u];
    if (c == 0xA0u) return ' ';   /* espacio duro */
    if (c == 0xA1u) return '!';   /* signo de exclamacion invertido */
    if (c == 0xBFu) return '?';   /* signo de pregunta invertido */
    if (c == 0xAAu) return 'a';
    if (c == 0xBAu || c == 0xB0u) return 'o';
    return '?';
}

size_t pant_a_ascii(char *dst, size_t cap, const char *src)
{
    const unsigned char *s = (const unsigned char *)src;
    size_t n = 0;

    if (cap == 0)
        return 0;
    while (s && *s && n + 1 < cap) {
        uint32_t c = *s++;
        char a;

        if (c < 0x80u) {
            a = (c >= 0x20u && c < 0x7Fu) ? (char)c : ' ';
        } else if ((c & 0xE0u) == 0xC0u && (*s & 0xC0u) == 0x80u) {
            /* UTF-8 de 2 bytes: U+0080..U+07FF; los de Latin-1 se traducen */
            uint32_t u = ((c & 0x1Fu) << 6) | (*s++ & 0x3Fu);
            a = (u >= 0xA0u && u <= 0xFFu) ? latin1_a_ascii(u) : '?';
        } else if (((c & 0xF0u) == 0xE0u && (s[0] & 0xC0u) == 0x80u && (s[1] & 0xC0u) == 0x80u) ||
                   ((c & 0xF8u) == 0xF0u && (s[0] & 0xC0u) == 0x80u && (s[1] & 0xC0u) == 0x80u &&
                    (s[2] & 0xC0u) == 0x80u)) {
            /* UTF-8 de 3 o 4 bytes (comillas tipograficas, emojis...): un '?' por caracter.
             * Se exigen los bytes de continuacion: si no estan, es un byte Latin-1 suelto. */
            while ((*s & 0xC0u) == 0x80u)
                s++;
            a = '?';
        } else {
            a = latin1_a_ascii(c); /* byte Latin-1 suelto (WAV antiguos) */
        }
        dst[n++] = a;
    }
    dst[n] = '\0';
    return n;
}

void pant_limpiar(void)
{
    uint32_t f, c;

    for (f = 0; f < PANT_FILAS; f++) {
        for (c = 0; c < PANT_COLS; c++)
            deseado[f][c] = ' ';
        sucia[f] = 1;
    }
}

void pant_init(volatile uint8_t *buf, volatile uint32_t *ctrl)
{
    uint32_t f, c;

    p_buf = buf;
    if (ctrl) {
        /* Bit 16 del registro de control: el hardware recorre las 8192 celdas escribiendo
         * espacios y lo pone en 0 al terminar (~0,2 ms mientras emite pixeles). */
        uint32_t intentos = 1000000u;
        ctrl[0] = ctrl[0] | (1u << 16);
        while ((ctrl[0] & (1u << 16)) && --intentos)
            ;
    }
    for (f = 0; f < PANT_FILAS; f++)
        for (c = 0; c < PANT_COLS; c++)
            escrito[f][c] = ' ';     /* el hardware ya quedo en espacios */
    pant_limpiar();
    cur_fila = cur_col = 0;
}

void pant_caracter(int fila, int col, char c)
{
    if (fila < 0 || fila >= PANT_FILAS || col < 0 || col >= PANT_COLS)
        return;
    if (deseado[fila][col] != (uint8_t)c) {
        deseado[fila][col] = (uint8_t)c;
        sucia[fila] = 1;
    }
}

void pant_repetir(int fila, int col, int n, char c)
{
    while (n-- > 0)
        pant_caracter(fila, col++, c);
}

void pant_texto(int fila, int col, int ancho, const char *s)
{
    char tmp[PANT_COLS + 1];
    int i, n = (int)pant_a_ascii(tmp, sizeof tmp, s);

    for (i = 0; i < n; i++)
        pant_caracter(fila, col + i, tmp[i]);
    for (; i < ancho; i++)
        pant_caracter(fila, col + i, ' ');
}

char pant_leer(int fila, int col)
{
    if (fila < 0 || fila >= PANT_FILAS || col < 0 || col >= PANT_COLS)
        return '\0';
    return (char)deseado[fila][col];
}

int pant_flush(uint32_t max_celdas)
{
    uint32_t revisadas = 0, filas_vistas = 0;

    while (revisadas < max_celdas && filas_vistas <= PANT_FILAS) {
        if (!sucia[cur_fila]) {
            cur_fila = (cur_fila + 1u == PANT_FILAS) ? 0u : cur_fila + 1u;
            cur_col = 0;
            filas_vistas++;
            continue;
        }
        while (cur_col < PANT_COLS && revisadas < max_celdas) {
            uint8_t d = deseado[cur_fila][cur_col];
            if (escrito[cur_fila][cur_col] != d) {
                if (p_buf)
                    p_buf[(cur_fila << 7) + cur_col] = d;   /* PANT_PASO_FILA = 128 */
                escrito[cur_fila][cur_col] = d;
            }
            cur_col++;
            revisadas++;
        }
        if (cur_col == PANT_COLS) {
            sucia[cur_fila] = 0;
            cur_fila = (cur_fila + 1u == PANT_FILAS) ? 0u : cur_fila + 1u;
            cur_col = 0;
            filas_vistas = 0;
        }
    }
    for (filas_vistas = 0; filas_vistas < PANT_FILAS; filas_vistas++)
        if (sucia[filas_vistas])
            return 1;
    return 0;
}
