/*
 * ui.h -- Pantalla del reproductor (VGA, 80 x 60 caracteres). Proyecto II CE-1113 (P2).
 *
 * Muestra lo que pide el enunciado (titulo, artista, album y tiempo) y el estado completo del
 * sistema: cancion n/N, estado, tiempo transcurrido en digitos grandes, duracion, barra de
 * avance, filtro activo, volumen del potenciometro, formato del audio y la fuente (HPS/SD o
 * la ROM de prueba). ui_actualizar() solo compone en RAM (pantalla.c); pant_flush() lo envia.
 */
#ifndef UI_H
#define UI_H

#include <stdint.h>

typedef enum {
    UI_FUENTE_ESPERA = 0, /* sin HPS y sin ROM de prueba */
    UI_FUENTE_HPS,        /* Linux en el HPS lee la SD y llena la RAM compartida */
    UI_FUENTE_DEMO        /* fragmento de la ROM on-chip (fase 3b) */
} ui_fuente_t;

typedef enum {
    UI_DETENIDO = 0,
    UI_REPRODUCIENDO,
    UI_PAUSA,
    UI_TERMINADA,
    UI_SIN_CANCIONES
} ui_estado_rep_t;

typedef struct {
    ui_fuente_t fuente;
    ui_estado_rep_t estado;
    uint32_t pista, total_pistas;            /* 1..N; 0 = sin seleccion */
    const char *titulo, *artista, *album, *archivo; /* UTF-8 o Latin-1; NULL = vacio */
    uint32_t fs_archivo, fs_codec, canales;
    uint32_t transcurrido_s, duracion_s;
    uint32_t filtro;                          /* 0 sin filtro, 1 FIR HW, 2 pasa-banda, 3 eco */
    uint32_t filtro_disponible;               /* 0 si el filtro de SW no aplica a esta fs */
    uint32_t volumen_pct;                     /* 0..100, del potenciometro */
    uint32_t nivel_codec_db;                  /* atenuacion del codec en dB (positiva) */
    uint32_t underruns;
    uint32_t cpu_pct;
    uint32_t fifo_vacia;                      /* veces/s que la FIFO del codec quedo vacia */
    uint32_t hueco_us;                        /* mayor hueco entre llenados de la FIFO (us) */
    uint32_t remuestreo_hw;                   /* 1 = interpolacion en remuestreo_mm, 0 = SW */
} ui_info_t;

/* Dibuja el marco fijo (titulos, etiquetas). Llamar una vez despues de pant_init. */
void ui_marco(void);

/* Compone toda la parte variable segun 'e'. Solo escribe en RAM, pero recorre ~1000 celdas y
 * hace varias divisiones por software (RV32I sin M): en el Nios V a 50 MHz son milisegundos,
 * mas que lo que dura la FIFO del codec a 32/48 kHz. Por eso llama a la funcion de
 * ui_set_ceder() entre secciones (el reproductor le pasa la que llena la FIFO). */
void ui_actualizar(const ui_info_t *e);

/* Funcion a llamar entre secciones de ui_actualizar (NULL = ninguna). */
void ui_set_ceder(void (*f)(void));

/* Formatea "MM:SS" (o "H:MM:SS" si pasa de una hora) en 'dst' (al menos 9 bytes). */
void ui_mmss(char *dst, uint32_t s);

#endif /* UI_H */
