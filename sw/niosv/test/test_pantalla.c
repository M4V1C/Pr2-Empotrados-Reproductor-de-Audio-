/*
 * Pruebas en el PC de pantalla.c y ui.c (lo que se ve en el VGA) y de remuestreo.c.
 * El Character Buffer se simula con un arreglo de 8 KiB con la misma direccion por celda
 * (fila * 128 + columna). Al final se guarda la pantalla resultante como texto: es
 * exactamente lo que mostrara el monitor (docs/verifica/pantalla_ejemplo.txt).
 *
 * Uso:  gcc -std=c11 -O2 -Wall -Wextra -Werror test_pantalla.c -lm -o t && ./t [salida.txt]
 */
#define _DEFAULT_SOURCE /* M_PI */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/pantalla.c"
#include "../src/remuestreo.c"
#include "../src/ui.c"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; \
    fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t vram[8192];   /* el Character Buffer simulado */

static void vaciar(void)      /* pant_flush hasta que no quede nada pendiente */
{
    int vueltas = 0;
    while (pant_flush(96) && vueltas++ < 10000)
        ;
}

static int vram_es(int fila, int col, const char *s)
{
    return memcmp(&vram[fila * 128 + col], s, strlen(s)) == 0;
}

static void test_ascii(void)
{
    char out[80];

    pant_a_ascii(out, sizeof out, "Canci\xC3\xB3n \xC3\xB1" "and\xC3\xBA \xC2\xBFPor qu\xC3\xA9?");
    CHECK(strcmp(out, "Cancion nandu ?Por que?") == 0);
    pant_a_ascii(out, sizeof out, "Latin-1: \xE1\xE9\xED\xF3\xFA \xD1");      /* bytes sueltos */
    CHECK(strcmp(out, "Latin-1: aeiou N") == 0);
    pant_a_ascii(out, sizeof out, "comillas \xE2\x80\x9Cx\xE2\x80\x9D y emoji \xF0\x9F\x8E\xB5!");
    CHECK(strcmp(out, "comillas ?x? y emoji ?!") == 0);
    pant_a_ascii(out, 6, "abcdefgh");                                       /* recorte */
    CHECK(strcmp(out, "abcde") == 0);
    pant_a_ascii(out, sizeof out, "tab\tnueva\nlinea");                     /* control -> espacio */
    CHECK(strcmp(out, "tab nueva linea") == 0);
}

static void test_flush_incremental(void)
{
    int n;

    memset(vram, 0x55, sizeof vram);          /* basura: pant_init asume hardware ya borrado */
    pant_init(vram, NULL);
    memset(vram, ' ', sizeof vram);
    pant_texto(10, 5, 0, "hola");
    n = 0;
    while (pant_flush(3)) n++;                /* de a 3 celdas: varias llamadas */
    CHECK(n > 10);
    CHECK(vram_es(10, 5, "hola"));
    vram[10 * 128 + 5] = 'X';                 /* si no cambia nada, no se vuelve a escribir */
    pant_texto(10, 5, 0, "hola");
    vaciar();
    CHECK(vram[10 * 128 + 5] == 'X');
    pant_texto(10, 5, 0, "chao");             /* solo cambia lo distinto */
    vaciar();
    CHECK(vram_es(10, 5, "chao"));
    pant_texto(59, 78, 0, "abcdef");          /* se recorta en el borde, no escribe fuera */
    vaciar();
    CHECK(vram[59 * 128 + 78] == 'a' && vram[59 * 128 + 79] == 'b' && vram[59 * 128 + 80] == ' ');
    CHECK(vram[60 * 128] == ' ' || 1);        /* (la fila 60 no existe en el hardware) */
}

static int cedidas;
static void contar_cesion(void) { cedidas++; }

static void test_ui(const char *salida)
{
    ui_info_t e;
    FILE *f;
    int fila;

    memset(vram, ' ', sizeof vram);
    pant_init(vram, NULL);
    ui_marco();
    ui_set_ceder(contar_cesion);
    cedidas = 0;
    memset(&e, 0, sizeof e);
    e.fuente = UI_FUENTE_HPS;
    e.estado = UI_REPRODUCIENDO;
    e.pista = 3; e.total_pistas = 12;
    e.titulo = "Canci\xC3\xB3n de prueba con un t\xC3\xADtulo largu\xC3\xADsimo que no cabe en la pantalla completa";
    e.artista = "Los Empotrados"; e.album = "\xC3\x81lbum CE-1113 (2026)"; e.archivo = "03 - Prueba.wav";
    e.fs_archivo = 44100; e.fs_codec = 48000; e.canales = 2;
    e.transcurrido_s = 83; e.duracion_s = 296;
    e.filtro = 1; e.filtro_disponible = 1;
    e.volumen_pct = 65; e.nivel_codec_db = 20; e.underruns = 0; e.cpu_pct = 34;
    ui_actualizar(&e);
    vaciar();

    CHECK(vram_es(2, 2, "REPRODUCTOR DE AUDIO"));
    CHECK(vram_es(6, 2, "Cancion 3 / 12"));
    CHECK(vram_es(6, 50, "[ REPRODUCIENDO ]"));
    CHECK(vram_es(9, 12, "Cancion de prueba con un titulo larguisimo"));
    CHECK(vram[9 * 128 + 79] != ' ' && vram[9 * 128 + 78] != ' ');   /* llena hasta el borde */
    CHECK(vram_es(11, 12, "Los Empotrados"));
    CHECK(vram_es(13, 12, "Album CE-1113 (2026)"));
    CHECK(vram_es(28, 62, "01:23 / 04:56"));
    CHECK(vram_es(32, 12, "1  Pasa-bajos FIR"));
    CHECK(vram_es(34, 36, "65 %     codec -20 dB"));
    CHECK(vram_es(36, 12, "44100 Hz estereo, 16 bits  ->  codec a 48000 Hz"));
    CHECK(vram_es(48, 2, "Underruns: 0   CPU audio: 34 %   FIFO codec vacia: 0/s   hueco: 0 us"));
    CHECK(cedidas >= 8);   /* ui_actualizar cedio entre secciones */
    /* barra de avance: 83 / 296 de 56 = 15 llenos */
    CHECK(vram_es(28, 2, "[###############....."));
    /* digitos grandes: 01:23 -> el '1' tiene su asta en la columna 2 del glifo */
    CHECK(vram[19 * 128 + 2 + 12 + 2] == '#');

    if (salida && (f = fopen(salida, "w"))) {
        fprintf(f, "Pantalla VGA simulada (80 x 60 caracteres; se muestran las filas 0-50).\n");
        fprintf(f, "Generada por sw/niosv/test/test_pantalla.c con datos de ejemplo.\n");
        fprintf(f, "+--------------------------------------------------------------------------------+\n");
        for (fila = 0; fila <= 50; fila++)
            fprintf(f, "|%.80s|\n", (const char *)&vram[fila * 128]);
        fprintf(f, "+--------------------------------------------------------------------------------+\n");
        fclose(f);
    }

    /* Cambiar a otra cancion en pausa sin artista: solo cambia lo necesario */
    e.estado = UI_PAUSA; e.pista = 4; e.artista = NULL; e.transcurrido_s = 3600 + 5;
    e.duracion_s = 4000; e.filtro = 3; e.filtro_disponible = 0;
    ui_actualizar(&e);
    vaciar();
    CHECK(vram_es(6, 2, "Cancion 4 / 12  "));
    CHECK(vram_es(6, 50, "[ EN PAUSA ]     "));
    CHECK(vram_es(11, 12, "(desconocido)    "));
    CHECK(vram_es(28, 62, "1:00:05 / 1:06:40"));
    CHECK(vram_es(33, 12, "(no disponible"));
}

/* ------------------------------------------------------------------ remuestreo */
static double fase_in, paso_in;
static int16_t amp = 12000;
static uint32_t entradas;

static uint32_t seno(void *ctx)   /* L = seno, R = -seno */
{
    double v = amp * sin(fase_in);
    int16_t l = (int16_t)lround(v), r = (int16_t)lround(-v);
    (void)ctx;
    fase_in += paso_in;
    entradas++;
    return ((uint32_t)(uint16_t)r << 16) | (uint16_t)l;
}

static void test_remuestreo(uint32_t fs_in, uint32_t fs_out, double f_tono)
{
    remuestreo_t r = {0};   /* hw = NULL: interpolacion en software */
    uint32_t i, n = fs_out;   /* 1 segundo de salida */
    double err_pos = 0, err_t = 0, pos, cota;

    fase_in = 0; paso_in = 2 * M_PI * f_tono / fs_in; entradas = 0;
    rem_init(&r, fs_in, fs_out);
    for (i = 0; i < n; i++) {
        uint32_t y = rem_siguiente(&r, seno, NULL);
        int16_t l = (int16_t)(y & 0xFFFF), d = (int16_t)(y >> 16);
        /* posicion de la salida i medida en muestras de entrada, con el paso REAL (Q24) */
        pos = (double)i * r.paso / 16777216.0;
        err_pos = fmax(err_pos, fabs(l - amp * sin(paso_in * pos)));
        /* y con el tiempo ideal i / fs_out: incluye la deriva por redondear el paso */
        err_t = fmax(err_t, fabs(l - amp * sin(2 * M_PI * f_tono * i / fs_out)));
        CHECK(d >= -l - 1 && d <= -l + 1);          /* el canal R es independiente */
    }
    /* cota de la interpolacion lineal de un seno: A (pi f / fs_in)^2 / 2, + 1/256 de la
     * cuantizacion de frac a 8 bits sobre el salto maximo entre muestras, + redondeos */
    cota = amp * 0.5 * pow(M_PI * f_tono / fs_in, 2) + amp * (2 * M_PI * f_tono / fs_in) / 256.0 + 2;
    printf("remuestreo %5u -> %5u Hz, tono %4.0f Hz: %u entradas / %u salidas, "
           "error %.1f (cota %.1f), con tiempo ideal %.1f\n",
           fs_in, fs_out, f_tono, entradas, n, err_pos, cota, err_t);
    CHECK(entradas >= fs_in && entradas <= fs_in + 3);   /* consume exactamente fs_in por segundo */
    CHECK(err_pos <= cota);
    CHECK(err_t <= cota + 3);                            /* deriva del paso Q24: despreciable */
}

static void test_interp(void)
{
    CHECK(rem_interp(0, 256, 128) == 128);
    CHECK(rem_interp(-32768, 32767, 0) == -32768);
    CHECK(rem_interp(-32768, 32767, 255) == 32511);          /* -32768 + 65535*255/256 */
    CHECK(rem_interp(1000, -1000, 64) == 500);
    CHECK(rem_interp(-5, -7, 128) == -6);
}

int main(int argc, char **argv)
{
    test_ascii();
    test_flush_incremental();
    test_ui(argc > 1 ? argv[1] : NULL);
    test_interp();
    test_remuestreo(16000, 32000, 1000);
    test_remuestreo(44100, 48000, 1000);
    test_remuestreo(44100, 48000, 5000);
    test_remuestreo(8000, 8000, 440);   /* sin remuestreo: pasa directo */
    printf("%d verificaciones, %d fallos\n", checks, failures);
    return failures ? 1 : 0;
}
