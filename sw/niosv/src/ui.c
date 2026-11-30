/*
 * ui.c -- ver ui.h. Las divisiones (segundos -> MM:SS, porcentajes) usan las rutinas de
 * libgcc del RV32I (el Nios V/m no tiene divisor), pero solo ocurren ~10 veces por segundo,
 * fuera del lazo de audio.
 */
#include "ui.h"
#include "pantalla.h"

/* ---------------- ubicacion de cada elemento (fila, columna) ---------------- */
#define X0          2          /* margen izquierdo */
#define F_TITULO    2
#define F_CANCION   6
#define F_NOMBRE    9
#define F_ARTISTA   11
#define F_ALBUM     13
#define F_ARCHIVO   15
#define F_GRANDE    19         /* digitos grandes: 7 filas */
#define F_BARRA     28
#define F_FILTRO    32
#define F_VOLUMEN   34
#define F_AUDIO     36
#define F_FUENTE    38
#define F_CONTROLES 42
#define F_SWITCHES  44
#define F_DIAG      48
#define ANCHO_VALOR 66         /* columnas para los valores (desde la columna 12) */
#define C_VALOR     12

/* ---------------- digitos grandes de 5 x 7 ('#') ---------------- */
/* Cada digito: 7 filas de 5 bits (bit 4 = columna izquierda). Indice 10 = ':' */
static const uint8_t GRANDE[11][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, /* 0 */
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, /* 1 */
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, /* 2 */
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, /* 3 */
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, /* 4 */
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, /* 5 */
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, /* 6 */
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, /* 7 */
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, /* 8 */
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, /* 9 */
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}  /* : */
};

static void grande(int fila, int col, int glifo)
{
    int f, c;

    for (f = 0; f < 7; f++)
        for (c = 0; c < 5; c++)
            pant_caracter(fila + f, col + c, (GRANDE[glifo][f] & (0x10 >> c)) ? '#' : ' ');
}

/* ---------------- utilidades de texto (sin libc) ---------------- */
static char *poner(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = '\0';
    return p;
}

static char *poner_u(char *p, uint32_t v)
{
    char tmp[11];
    int n = 0;

    do {
        tmp[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        *p++ = tmp[--n];
    *p = '\0';
    return p;
}

static char *poner_2(char *p, uint32_t v) /* dos digitos con cero a la izquierda */
{
    *p++ = (char)('0' + (v / 10u) % 10u);
    *p++ = (char)('0' + v % 10u);
    *p = '\0';
    return p;
}

void ui_mmss(char *dst, uint32_t s)
{
    uint32_t h = s / 3600u, m = (s / 60u) % 60u;
    char *p = dst;

    if (h) {
        p = poner_u(p, h);
        *p++ = ':';
        p = poner_2(p, m);
    } else {
        p = poner_2(p, s / 60u);
    }
    *p++ = ':';
    poner_2(p, s % 60u);
}

static const char *o_vacio(const char *s, const char *alterno)
{
    return (s && *s) ? s : alterno;
}

/* ---------------- marco fijo ---------------- */
void ui_marco(void)
{
    pant_limpiar();
    pant_texto(F_TITULO, X0, 0, "REPRODUCTOR DE AUDIO   -   CE-1113 Sistemas Empotrados   -   DE1-SoC");
    pant_repetir(F_TITULO + 1, X0, 76, '=');
    pant_texto(F_NOMBRE, X0, 0, "Titulo  :");
    pant_texto(F_ARTISTA, X0, 0, "Artista :");
    pant_texto(F_ALBUM, X0, 0, "Album   :");
    pant_texto(F_ARCHIVO, X0, 0, "Archivo :");
    pant_texto(F_FILTRO, X0, 0, "Filtro  :");
    pant_texto(F_VOLUMEN, X0, 0, "Volumen :");
    pant_texto(F_AUDIO, X0, 0, "Audio   :");
    pant_texto(F_FUENTE, X0, 0, "Fuente  :");
    pant_repetir(F_CONTROLES - 1, X0, 76, '-');
    pant_texto(F_CONTROLES, X0, 0,
               "KEY3 anterior   KEY2 play/pausa   KEY1 stop   KEY0 siguiente");
    pant_texto(F_SWITCHES, X0, 0,
               "SW1-SW0 filtro   SW9-SW8 nivel del codec   potenciometro = volumen");
}

/* ---------------- parte variable ---------------- */
static const char *const NOMBRE_ESTADO[] = {
    "[ DETENIDO ]", "[ REPRODUCIENDO ]", "[ EN PAUSA ]", "[ TERMINADA ]", "[ SIN CANCIONES ]"
};
static const char *const NOMBRE_FILTRO[] = {
    "0  Sin filtro (bypass)",
    "1  Pasa-bajos FIR de 32 coeficientes  (hardware: audio_dsp)",
    "2  Pasa-banda IIR  (software en el Nios V)",
    "3  Eco / reverberacion  (software en el Nios V)"
};

static void barra(int fila, int col, int ancho, uint32_t parte, uint32_t total)
{
    uint32_t llenos = 0;
    int i;

    if (total)
        llenos = (parte >= total) ? (uint32_t)ancho : (parte * (uint32_t)ancho) / total;
    pant_caracter(fila, col, '[');
    for (i = 0; i < ancho; i++)
        pant_caracter(fila, col + 1 + i, (uint32_t)i < llenos ? '#' : '.');
    pant_caracter(fila, col + 1 + ancho, ']');
}

static void (*ui_ceder_fn)(void);

void ui_set_ceder(void (*f)(void))
{
    ui_ceder_fn = f;
}

#define CEDER() do { if (ui_ceder_fn) ui_ceder_fn(); } while (0)

void ui_actualizar(const ui_info_t *e)
{
    char linea[96], t1[12], t2[12];
    char *p;
    uint32_t est = e->estado <= UI_SIN_CANCIONES ? (uint32_t)e->estado : 0u;
    uint32_t s;

    /* Cancion n / N y estado */
    p = poner(linea, "Cancion ");
    if (e->pista) {
        p = poner_u(p, e->pista);
        p = poner(p, " / ");
        p = poner_u(p, e->total_pistas);
    } else {
        p = poner(p, "- / -");
    }
    pant_texto(F_CANCION, X0, 30, linea);
    pant_texto(F_CANCION, 50, 28, NOMBRE_ESTADO[est]);

    CEDER();
    /* Metadatos */
    pant_texto(F_NOMBRE, C_VALOR, ANCHO_VALOR, o_vacio(e->titulo, "(sin titulo)"));
    pant_texto(F_ARTISTA, C_VALOR, ANCHO_VALOR, o_vacio(e->artista, "(desconocido)"));
    pant_texto(F_ALBUM, C_VALOR, ANCHO_VALOR, o_vacio(e->album, "(sin album)"));
    pant_texto(F_ARCHIVO, C_VALOR, ANCHO_VALOR, o_vacio(e->archivo, "-"));

    CEDER();
    /* Tiempo transcurrido en grande: MM:SS (hasta 99:59) */
    s = e->transcurrido_s > 5999u ? 5999u : e->transcurrido_s;
    grande(F_GRANDE, X0 + 6, (int)(s / 600u));
    grande(F_GRANDE, X0 + 12, (int)((s / 60u) % 10u));
    CEDER();
    grande(F_GRANDE, X0 + 18, 10);
    grande(F_GRANDE, X0 + 24, (int)((s % 60u) / 10u));
    grande(F_GRANDE, X0 + 30, (int)(s % 10u));
    ui_mmss(t2, e->duracion_s);
    p = poner(linea, "de ");
    p = poner(p, e->duracion_s ? t2 : "--:--");
    pant_texto(F_GRANDE + 6, X0 + 40, 20, linea);

    CEDER();
    /* Barra de avance + tiempo en texto */
    barra(F_BARRA, X0, 56, e->transcurrido_s, e->duracion_s);
    ui_mmss(t1, e->transcurrido_s);
    p = poner(linea, t1);
    p = poner(p, " / ");
    p = poner(p, e->duracion_s ? t2 : "--:--");
    pant_texto(F_BARRA, X0 + 60, 16, linea);

    CEDER();
    /* Filtro */
    pant_texto(F_FILTRO, C_VALOR, ANCHO_VALOR, NOMBRE_FILTRO[e->filtro & 3u]);
    if (!e->filtro_disponible)
        pant_texto(F_FILTRO + 1, C_VALOR, ANCHO_VALOR, "(no disponible a esta frecuencia: suena sin filtro)");
    else
        pant_texto(F_FILTRO + 1, C_VALOR, ANCHO_VALOR, "");

    CEDER();
    /* Volumen: barra de 20 + porcentaje + nivel del codec */
    barra(F_VOLUMEN, C_VALOR, 20, e->volumen_pct, 100u);
    p = poner_u(linea, e->volumen_pct);
    p = poner(p, " %     codec -");
    p = poner_u(p, e->nivel_codec_db);
    poner(p, " dB");
    pant_texto(F_VOLUMEN, C_VALOR + 24, 40, linea);

    CEDER();
    /* Formato del audio */
    if (e->fs_archivo) {
        p = poner_u(linea, e->fs_archivo);
        p = poner(p, e->canales == 1u ? " Hz mono, 16 bits" : " Hz estereo, 16 bits");
        if (e->fs_codec && e->fs_codec != e->fs_archivo) {
            p = poner(p, "  ->  codec a ");
            p = poner_u(p, e->fs_codec);
            poner(p, e->remuestreo_hw ? " Hz (remuestreo en HW)" : " Hz (remuestreo en SW)");
        }
    } else {
        poner(linea, "-");
    }
    pant_texto(F_AUDIO, C_VALOR, ANCHO_VALOR, linea);

    CEDER();
    /* Fuente */
    pant_texto(F_FUENTE, C_VALOR, ANCHO_VALOR,
               e->fuente == UI_FUENTE_HPS  ? "HPS (Linux) -> tarjeta SD -> RAM compartida -> Nios V" :
               e->fuente == UI_FUENTE_DEMO ? "Fragmento de prueba en ROM on-chip (sin HPS)" :
                                             "Esperando al HPS (Linux con la tarjeta SD)...");

    CEDER();
    /* Diagnostico */
    p = poner(linea, "Underruns: ");
    p = poner_u(p, e->underruns);
    p = poner(p, "   CPU audio: ");
    p = poner_u(p, e->cpu_pct);
    p = poner(p, " %   FIFO codec vacia: ");
    p = poner_u(p, e->fifo_vacia);
    p = poner(p, "/s   hueco: ");
    p = poner_u(p, e->hueco_us);
    poner(p, " us");
    pant_texto(F_DIAG, X0, 76, linea);
}
