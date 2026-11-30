/*
 * reproductor -- programa final del Nios V/m (motor de audio). Proyecto II CE-1113.
 * Sin HAL (alt_*) ni IOWR/IORD: solo punteros volatile a las bases de system.h.
 *
 * Camino de cada trama (una trama = par L/R de 16 bits):
 *
 *   fuente ---> filtro SW (2 pasa-banda / 3 eco) ---> audio_dsp: FIR en HW (1) o bypass,
 *   (RAM compartida      opcional                      volumen (GAIN, multiplicador en HW)
 *    o ROM de prueba)                                  y tiempo MM:SS en los HEX
 *          ---> remuestreo lineal (16 -> 32 kHz, 44,1 -> 48 kHz) ---> FIFO del codec WM8731
 *
 * Fuentes:
 *   HPS  : Linux lee la SD y llena la RAM compartida (shm_nios.c, docs/interfaz-hps-nios.md).
 *          Los botones se publican como eventos; el HPS decide y manda los comandos.
 *          Los metadatos (titulo, artista, album...) llegan por el bloque 0x0100 de la RAM.
 *   DEMO : si no hay HPS y el sistema tiene audio_rom (fase 3b), se toca ese fragmento.
 *
 * Controles: KEY3 anterior | KEY2 play/pausa | KEY1 stop | KEY0 siguiente
 *            SW1-SW0 filtro | SW9-SW8 nivel del codec (-30/-20/-10/0 dB) | potenciometro = volumen
 * LEDR: [3:0] filtro activo, [4] fuente DEMO, [5] fuente HPS, [6] pausa, [7] reproduciendo;
 *       [9:8] los maneja el hardware (latido y reset).
 *
 * Compilacion: unity build (este archivo incluye los .c de src/), porque niosv-app compila
 * solo la carpeta de la aplicacion. Ver scripts/build-sw.ps1.
 */
#include <stdint.h>
#include "system.h"
#include "../../src/juart.h"
#include "../../src/riscv_csr.h"
#include "../../src/pio.h"
#include "../../src/audio.h"
#include "../../src/adc.h"
#include "../../src/coefs_fir.h"

#include "../../src/shm_nios.c"
#include "../../src/filters_sw.c"
#include "../../src/pantalla.c"
#include "../../src/ui.c"
#include "../../src/remuestreo.c"

/* ------------------------------------------------------------------ bases */
#ifdef VGA_CHAR_0_AVALON_CHAR_BUFFER_SLAVE_BASE
#define VGA_BUF_BASE  VGA_CHAR_0_AVALON_CHAR_BUFFER_SLAVE_BASE
#define VGA_CTRL_BASE VGA_CHAR_0_AVALON_CHAR_CONTROL_SLAVE_BASE
#else
/* Si el BSP nombra distinto las dos interfaces del Character Buffer, se usan las direcciones
 * fijas de tools/build_soc.tcl. Revisar build/niosv/reproductor/bsp/system.h. */
#warning "system.h sin VGA_CHAR_0_AVALON_CHAR_*_BASE: se usan 0x50000 y 0x30300"
#define VGA_BUF_BASE  0x00050000
#define VGA_CTRL_BASE 0x00030300
#endif

#define DSP ((volatile uint32_t *)AUDIO_DSP_0_BASE)
enum { DSP_ID = 0, DSP_CTRL = 1, DSP_STATUS = 2, DSP_SAMPLE_IN = 3, DSP_SAMPLE_OUT = 4,
       DSP_GAIN = 5, DSP_FS = 6, DSP_TIME = 7, DSP_TRACK = 8, DSP_FRAME_CNT = 9, DSP_COEF0 = 32 };
enum { CTRL_FIR_EN = 1u << 0, CTRL_HIST_CLR = 1u << 1, CTRL_TIME_EN = 1u << 2,
       CTRL_TIME_CLR = 1u << 3, CTRL_HEX_EN = 1u << 4 };
#define DSP_ID_VALOR 0x41554431u /* "AUD1" */

/* Potenciometro: lecturas medidas en los topes (29-11; con el ADC recorriendo 8 canales el
 * capacitor de muestreo arrastra ~100 cuentas del canal anterior). Por debajo de POT_MIN es
 * silencio y por encima de POT_MAX es 0 dB. */
#define POT_MIN 160u
#define POT_MAX 3950u

/* ------------------------------------------------------------------ estado */
typedef enum { FUENTE_ESPERA = 0, FUENTE_HPS, FUENTE_DEMO } fuente_t;
typedef enum { DEMO_DETENIDO = 0, DEMO_SONANDO, DEMO_PAUSA } demo_estado_t;

static shm_nios_t shm;
static shm_nios_meta_t meta;
static int meta_valida;

static fuente_t fuente = FUENTE_ESPERA;
static uint32_t fs_archivo = 8000u, fs_codec = 8000u;

/* Servicio de la FIFO del codec. La IP de audio del UP tiene 128 tramas de FIFO de salida:
 * 16 ms a 8 kHz, pero solo 4 ms a 32 kHz y 2,7 ms a 48 kHz. Si el lazo principal tarda mas
 * que eso entre dos llenados (p. ej. recomponiendo la pantalla), la FIFO se vacia, el codec
 * repite/corta muestras y se oye un chasquido periodico. Se mide para poder verlo:
 *   fifo_vacia : veces que se encontro la FIFO totalmente vacia al ir a llenarla (= hubo hueco)
 *   hueco_max  : mayor tiempo (ciclos) entre dos llenados, en el ultimo segundo
 * ceder_ui     : 1 = ui_actualizar() llama a servir_audio() entre secciones. Se agrego al
 *                sospechar de la pantalla; la medicion (hueco < 0,9 ms) mostro que el problema
 *                era la capacidad del Nios, no la pantalla, pero se deja: no cuesta y acota el
 *                hueco. */
static uint32_t tramas, ocupado;
static uint32_t fifo_vacia, hueco_max, t_ult_servicio;
static uint32_t fifo_vacia_seg, hueco_us_seg;
static int fifo_recien_vaciada = 1, ceder_ui = 1;

/* Remuestreador en hardware (hw/ip/remuestreo, opcion C1). SW7 arriba = interpolar en software
 * como antes, para comparar CPU y sonido (A/B) con el mismo programa. */
#ifdef REMUESTREO_0_BASE
#define RSM ((volatile uint32_t *)REMUESTREO_0_BASE)
#else
#define RSM ((volatile uint32_t *)0)
#endif
static int hay_rsm, rsm_en_uso = -1;

/* ------------------------------------------------------------------ medicion de latencias */
/* Requisitos del enunciado: respuesta a botones < 200 ms, cambio de cancion < 2 s, cambio de
 * filtro < 100 ms. Todo pasa por el Nios, asi que se mide aqui con mtime (50 MHz = 20 ns) y se
 * imprime una linea "MED ..." por la JTAG UART por cada boton o cambio de filtro.
 *
 * Boton (t0 = marca tomada DENTRO de la ISR, es decir, el flanco ya filtrado por el PIO):
 *   evento : t0 -> el evento queda publicado en la RAM compartida (antirrebote + lazo)
 *   HPS    : t0 -> el Nios ve la respuesta del HPS (comando LOAD/STOP, cambio de estado o de
 *            pista en los metadatos). Incluye el sondeo del HPS cada 10 ms y abrir el WAV.
 *   audio  : t0 -> la primera trama de la cancion (o de la reanudacion) entra a la FIFO del
 *            codec; "+N tramas" es lo que ya habia delante en la FIFO, o sea, lo que falta
 *            para que esa trama salga del DAC (N / fs_codec).
 *   VGA    : t0 -> el texto nuevo termino de escribirse en el Character Buffer (el monitor lo
 *            muestra en el siguiente cuadro, <= 16,7 ms despues a 60 Hz).
 * Filtro (t0 = el Nios detecta el cambio de SW1-SW0; se leen cada 10 ms, asi que el giro fisico
 * ocurrio hasta 10 ms antes):
 *   audio  : t0 -> primera trama procesada con el filtro nuevo, + lo que habia en la FIFO.
 *   VGA    : t0 -> indicador del filtro actualizado en pantalla.
 * Cuesta una comparacion por trama y unas pocas lecturas por vuelta mientras hay una medicion
 * abierta; sin mediciones abiertas, casi nada. */
#define MED_US(c) ((c) / (CICLOS_POR_SEG / 1000000u))
static uint32_t fifo_nivel;            /* tramas delante de la que se esta escribiendo */
static struct {
    int activa, espera_audio, refresco;
    uint32_t tecla, evento, estado0, pista0;
    uint32_t t0, t_pub, t_hps, t_audio, t_vga, en_fifo;
} med;
static struct {
    int activa, refresco;
    uint32_t filtro, t0, t_audio, t_vga, en_fifo;
} medf;
static uint32_t filtro = 0, filtro_sw_ok = 0;
static remuestreo_t rem;
static uint32_t nivel_vol = 0, vol_pct = 0, nivel_codec = 0xFFu;
static uint32_t pot_filtrado;

#ifdef AUDIO_ROM_BASE
#define ROM      ((volatile const uint32_t *)AUDIO_ROM_BASE)
#define ROM_MUESTRAS ((volatile const int16_t *)(AUDIO_ROM_BASE + 8u))
#endif
static uint32_t demo_n, demo_fs;
static uint32_t demo_pos;
static demo_estado_t demo_estado = DEMO_DETENIDO;
static int hay_demo;

/* ------------------------------------------------------------------ botones (ISR) */
#define COLA_N 16u
static volatile uint32_t cola_mask[COLA_N];
static volatile uint32_t cola_t[COLA_N];     /* mtime del flanco (medicion de latencias) */
static volatile uint32_t cola_head;
static uint32_t cola_tail;

__attribute__((interrupt("machine"), aligned(4)))
static void trap_rutina(void)
{
    uint32_t causa = csr_read(mcause);

    if (!(causa & MCAUSE_INTERRUPT)) {
        ledr_escribir(0xFF);            /* excepcion: no deberia pasar; todo encendido */
        for (;;)
            ;
    }
    if (MCAUSE_CODE(causa) == 16u + PIO_KEY_IRQ) {
        uint32_t flancos = PIO_KEY[PIO_EDGE] & KEY_MASK;
        PIO_KEY[PIO_EDGE] = flancos;    /* W1C */
        (void)PIO_KEY[PIO_EDGE];        /* asegura que la escritura llego antes de mret */
        if (flancos && cola_head - cola_tail < COLA_N) {
            cola_mask[cola_head & (COLA_N - 1u)] = flancos;
            cola_t[cola_head & (COLA_N - 1u)] = ciclos();
            cola_head = cola_head + 1u;
        }
    } else {
        csr_clear(mie, 1u << (MCAUSE_CODE(causa) & 31u)); /* IRQ inesperada: se apaga */
    }
}

/* ------------------------------------------------------------------ audio_dsp */
static void dsp_ctrl(uint32_t extra)
{
    /* TIME_EN siempre: el tiempo avanza con cada trama REAL escrita en SAMPLE_IN (el silencio
     * no pasa por audio_dsp), asi MM:SS = tramas reproducidas / fs sin importar pausas. */
    DSP[DSP_CTRL] = (filtro == 1u ? CTRL_FIR_EN : 0u) | CTRL_TIME_EN | CTRL_HEX_EN | extra;
}

static void cargar_coeficientes(uint32_t fs)
{
    const int16_t *c = fs == 8000u ? FIR_COEF_8000 : fs == 16000u ? FIR_COEF_16000 : FIR_COEF_44100;
    uint32_t k;

    for (k = 0; k < FIR_N_TAPS; k++)
        DSP[DSP_COEF0 + k] = (uint16_t)c[k];
}

/* Una trama real por la cadena de filtros y volumen. */
static uint32_t procesar(uint32_t lr)
{
    if (filtro_sw_ok) {
        if (filtro == 2u)
            lr = pb_frame(lr);
        else if (filtro == 3u)
            lr = eco_frame(lr);
    }
    DSP[DSP_SAMPLE_IN] = lr;            /* FIR (67 ciclos) o bypass, y GAIN */
    return DSP[DSP_SAMPLE_OUT];         /* waitrequest mientras el FIR calcula */
}

/* ------------------------------------------------------------------ fuentes */
static uint32_t trama_fuente(void *ctx)
{
    uint32_t f;

    (void)ctx;
    if (fuente == FUENTE_HPS) {
        if (shm_nios_pop_frame(&shm, &f) == 1) {
            if (med.espera_audio && !med.t_audio) {
                med.t_audio = ciclos();
                med.en_fifo = fifo_nivel;
            }
            if (medf.activa && !medf.t_audio) {
                medf.t_audio = ciclos();
                medf.en_fifo = fifo_nivel;
            }
            return procesar(f);
        }
        return 0;                       /* sin reproducir o buffer vacio: silencio */
    }
#ifdef AUDIO_ROM_BASE
    if (fuente == FUENTE_DEMO && demo_estado == DEMO_SONANDO) {
        uint32_t m = (uint16_t)ROM_MUESTRAS[demo_pos];
        if (++demo_pos >= demo_n) {
            demo_pos = 0;               /* reproduccion continua del fragmento */
            dsp_ctrl(CTRL_TIME_CLR);
        }
        return procesar((m << 16) | m);
    }
#endif
    return 0;
}

static uint32_t fs_codec_para(uint32_t fs)
{
    if (fs == 16000u) return 32000u;    /* el WM8731 no tiene 16 kHz */
    if (fs == 44100u) return 48000u;    /* 44,1 kHz pediria MCLK = 11,2896 MHz */
    return fs;                           /* 8000, 32000, 48000 */
}

/* Cancion nueva (gancho on_load del protocolo, o la ROM de prueba). */
static void configurar_cancion(uint32_t fs, uint32_t total, uint32_t pista)
{
    (void)total;
    fs_archivo = fs;
    fs_codec = fs_codec_para(fs);
    codec_fs(fs_codec);
    rem_init(&rem, fs_archivo, fs_codec);
    filtro_sw_ok = (filters_sw_init(fs) == 0);   /* 8, 16 y 44,1 kHz */
    cargar_coeficientes(fs);
    DSP[DSP_FS] = fs;
    DSP[DSP_TRACK] = pista % 100u;
    dsp_ctrl(CTRL_TIME_CLR | CTRL_HIST_CLR);
    audio_vaciar_fifo();
    fifo_recien_vaciada = 1;            /* no contar este vaciado como un hueco */
}

static void gancho_load(void *ctx, uint32_t fs, uint32_t total, uint32_t pista)
{
    (void)ctx;
    configurar_cancion(fs, total, pista);
    if (med.activa) {                   /* respuesta del HPS a siguiente/anterior/play */
        if (!med.t_hps)
            med.t_hps = ciclos();
        med.espera_audio = 1;
        med.t_audio = 0;                /* lo que salio antes era de la cancion anterior */
    }
}

static void gancho_stop(void *ctx)
{
    (void)ctx;
    dsp_ctrl(CTRL_TIME_CLR);
    if (med.activa && !med.t_hps)
        med.t_hps = ciclos();
}

static int demo_disponible(void)
{
#ifdef AUDIO_ROM_BASE
    return ROM[0] != 0u && ROM[0] <= (AUDIO_ROM_SPAN - 8u) / 2u && fs_codec_para(ROM[1]) != 0u &&
           (ROM[1] == 8000u || ROM[1] == 16000u || ROM[1] == 32000u || ROM[1] == 44100u ||
            ROM[1] == 48000u);
#else
    return 0;
#endif
}

static void cambiar_fuente(fuente_t nueva)
{
    if (nueva == fuente)
        return;
    fuente = nueva;
    demo_estado = DEMO_DETENIDO;
    demo_pos = 0;
    audio_vaciar_fifo();
    fifo_recien_vaciada = 1;
    if (nueva == FUENTE_DEMO) {
#ifdef AUDIO_ROM_BASE
        demo_n = ROM[0];
        demo_fs = ROM[1];
        configurar_cancion(demo_fs, demo_n, 1);
#endif
    } else {
        dsp_ctrl(CTRL_TIME_CLR);
        if (nueva == FUENTE_HPS) {      /* el HPS borro el bloque de control al iniciar */
            /* mtime arranca en 0 cuando U-Boot termina de configurar la FPGA */
            juart_puts("MED arranque: HPS listo a "); juart_putu(ciclos() / (CICLOS_POR_SEG / 1000u));
            juart_puts(" ms de configurada la FPGA\n");
            shm_nios_set_filter(&shm, filtro);
            shm_nios_set_volume(&shm, vol_pct);
        }
    }
    juart_puts(nueva == FUENTE_HPS ? "Fuente: HPS\n" : nueva == FUENTE_DEMO ? "Fuente: ROM de prueba\n"
                                                                           : "Fuente: esperando al HPS\n");
}

/* ------------------------------------------------------------------ medicion (funciones) */
static void med_iniciar(uint32_t tecla, uint32_t t_flanco)
{
    med.activa = 1;
    med.espera_audio = med.refresco = 0;
    med.tecla = tecla;
    med.evento = KEY_EVENTO[tecla];
    med.estado0 = shm_nios_state(&shm);
    med.pista0 = meta_valida ? meta.track : 0u;
    med.t0 = t_flanco;
    med.t_pub = ciclos();
    med.t_hps = med.t_audio = med.t_vga = med.en_fifo = 0;
}

static void med_campo(const char *nombre, uint32_t t, uint32_t t0)
{
    juart_puts(nombre);
    if (t) { juart_putu(MED_US(t - t0)); juart_puts(" us"); }
    else   juart_puts("-");
}

static void med_fifo(uint32_t n)
{
    juart_puts(" (+"); juart_putu(n); juart_puts(" tramas en FIFO = ");
    juart_putu(fs_codec ? (n * 1000000u) / fs_codec : 0u); juart_puts(" us)");
}

static void med_imprimir(int vencida)
{
    static const char *const NOMBRE[4] = { "KEY0 siguiente", "KEY1 stop", "KEY2 play/pausa",
                                           "KEY3 anterior" };
    juart_puts("MED "); juart_puts(NOMBRE[med.tecla & 3u]);
    med_campo(": evento ", med.t_pub, med.t0);
    med_campo(" | HPS ", med.t_hps, med.t0);
    if (med.espera_audio) {
        med_campo(" | audio ", med.t_audio, med.t0);
        if (med.t_audio) med_fifo(med.en_fifo);
    }
    med_campo(" | VGA ", med.t_vga, med.t0);
    juart_puts(vencida ? " | SIN COMPLETAR en 3 s\n" : "\n");
    med.activa = 0;
    med.espera_audio = 0;
}

/* Se llama en cada vuelta del lazo, despues de pant_flush() (pendiente = quedan celdas). */
static void med_seguir(int pendiente)
{
    uint32_t ahora = ciclos();

    if (med.activa) {
        if (!med.t_hps) {
            uint32_t st = shm_nios_state(&shm);
            if (st != med.estado0) {        /* play/pausa/stop: el HPS cambio el estado */
                med.t_hps = ahora;
                if (st == SHM_ST_PLAYING)
                    med.espera_audio = 1;
            } else if (meta_valida && meta.track != med.pista0) {
                med.t_hps = ahora;          /* detenido: solo cambio la pista seleccionada */
            }
        }
        if (med.t_hps && med.refresco && !pendiente && !med.t_vga &&
            ((med.evento != SHM_EVT_BTN_NEXT && med.evento != SHM_EVT_BTN_PREV) ||
             (meta_valida && meta.track != med.pista0)))
            med.t_vga = ahora;
        if (med.t_hps && med.t_vga && (!med.espera_audio || med.t_audio))
            med_imprimir(0);
        else if (ahora - med.t0 > 3u * CICLOS_POR_SEG)
            med_imprimir(1);
    }
    if (medf.activa) {
        if (medf.refresco && !pendiente && !medf.t_vga)
            medf.t_vga = ahora;
        if ((medf.t_vga && medf.t_audio) || ahora - medf.t0 > 3u * CICLOS_POR_SEG) {
            juart_puts("MED filtro "); juart_putu(medf.filtro);
            med_campo(": audio ", medf.t_audio, medf.t0);
            if (medf.t_audio) med_fifo(medf.en_fifo);
            med_campo(" | VGA ", medf.t_vga, medf.t0);
            juart_puts(medf.t_audio ? " | +<=10000 us de lectura de los SW\n"
                                    : " | sin audio (pausa o detenido)\n");
            medf.activa = 0;
        }
    }
}

/* ------------------------------------------------------------------ controles */
static void accion_demo(uint32_t evento)
{
    switch (evento) {
    case SHM_EVT_BTN_PLAYPAUSE:
        demo_estado = demo_estado == DEMO_SONANDO ? DEMO_PAUSA : DEMO_SONANDO;
        break;
    case SHM_EVT_BTN_STOP:
        demo_estado = DEMO_DETENIDO;
        demo_pos = 0;
        dsp_ctrl(CTRL_TIME_CLR);
        break;
    default:                            /* siguiente/anterior: un solo fragmento, vuelve al inicio */
        demo_pos = 0;
        dsp_ctrl(CTRL_TIME_CLR | CTRL_HIST_CLR);
        break;
    }
}

static void atender_botones(void)
{
    static uint32_t ultimo[4];
    const uint32_t antirrebote = CICLOS_POR_SEG / 20u; /* 50 ms */

    while (cola_tail != cola_head) {
        uint32_t m = cola_mask[cola_tail & (COLA_N - 1u)], k;
        uint32_t t_flanco = cola_t[cola_tail & (COLA_N - 1u)];
        cola_tail++;
        for (k = 0; k < 4u; k++) {
            uint32_t ahora = ciclos();
            if (!(m & (1u << k)) || ahora - ultimo[k] < antirrebote)
                continue;
            ultimo[k] = ahora;
            if (fuente == FUENTE_HPS) {
                shm_nios_push_event(&shm, KEY_EVENTO[k], 0);
                med_iniciar(k, t_flanco);
            }
            else if (fuente == FUENTE_DEMO)
                accion_demo(KEY_EVENTO[k]);
        }
    }
}

static uint32_t pot_a_nivel(uint32_t filtrado_q4)
{
    uint32_t v = filtrado_q4 >> 4;
    if (v <= POT_MIN) return 0;
    if (v >= POT_MAX) return 63u;
    return 1u + ((v - POT_MIN) * 62u) / (POT_MAX - POT_MIN);
}

/* Interruptores y potenciometro (cada 10 ms). */
/* Llena todo el espacio libre de la FIFO del codec. Se llama en cada vuelta del lazo y, para
 * que ninguna tarea larga deje la FIFO sin atender, tambien desde ui_actualizar(). */
static void servir_audio(void)
{
    uint32_t t0 = ciclos(), esp = audio_espacio();

    if (t0 - t_ult_servicio > hueco_max)
        hueco_max = t0 - t_ult_servicio;
    if (esp >= 128u && !fifo_recien_vaciada)
        fifo_vacia++;
    fifo_recien_vaciada = 0;
    tramas += esp;
    fifo_nivel = 128u - esp;            /* la FIFO del codec tiene 128 tramas */
    while (esp--) {
        audio_escribir(rem_siguiente(&rem, trama_fuente, 0));
        fifo_nivel++;
    }
    t_ult_servicio = ciclos();
    ocupado += t_ult_servicio - t0;
}

static void ui_ceder(void)
{
    if (ceder_ui)
        servir_audio();
}

static void leer_controles(void)
{
    static const uint8_t DB_CODEC[4] = { 30, 20, 10, 0 };
    uint32_t sw = sw_leer();
    uint32_t f = sw & 3u, nc = (sw >> 8) & 3u, n;

    {
        int hw = hay_rsm && !(sw & (1u << 7));   /* SW7 arriba: remuestreo en software */
        if (hw != rsm_en_uso) {
            rsm_en_uso = hw;
            rem_usar_hw(&rem, hw ? RSM : 0);
            rem_init(&rem, fs_archivo, fs_codec);   /* reinicia la fase en el modo nuevo */
        }
    }

    if (f != filtro) {
        medf.activa = 1;
        medf.refresco = 0;
        medf.filtro = f;
        medf.t0 = ciclos();
        medf.t_audio = medf.t_vga = 0;
        filtro = f;
        filters_sw_reset();
        dsp_ctrl(CTRL_HIST_CLR);
        shm_nios_set_filter(&shm, filtro);
    }
    if (nc != nivel_codec) {
        nivel_codec = nc;
        codec_volumen(WM_HP_0DB - DB_CODEC[nc]);
    }
    pot_filtrado += (int32_t)((adc_leer(ADC_CANAL_VOLUMEN) << 4) - pot_filtrado) >> 3;
    n = pot_a_nivel(pot_filtrado);
    if (n != nivel_vol) {
        nivel_vol = n;
        DSP[DSP_GAIN] = GANANCIA_Q15[n] >> 3;   /* Q15 -> Q1.12 del multiplicador de audio_dsp */
        vol_pct = (n * 100u + 31u) / 63u;
        shm_nios_set_volume(&shm, vol_pct);
    }
}

/* ------------------------------------------------------------------ pantalla */
static ui_estado_rep_t estado_hps(void)
{
    uint32_t st = shm_nios_state(&shm);

    if (meta_valida && meta.pstate == SHM_PST_EMPTY)
        return UI_SIN_CANCIONES;
    if (st == SHM_ST_PLAYING) return UI_REPRODUCIENDO;
    if (st == SHM_ST_PAUSED)  return UI_PAUSA;
    if (st == SHM_ST_ENDED)   return UI_TERMINADA;
    return UI_DETENIDO;
}

static void refrescar_pantalla(uint32_t cpu_pct)
{
    ui_info_t e;
    static const uint8_t DB_CODEC[4] = { 30, 20, 10, 0 };

    e.fuente = fuente == FUENTE_HPS ? UI_FUENTE_HPS : fuente == FUENTE_DEMO ? UI_FUENTE_DEMO
                                                                           : UI_FUENTE_ESPERA;
    e.filtro = filtro;
    e.filtro_disponible = (filtro < 2u) || filtro_sw_ok;
    e.volumen_pct = vol_pct;
    e.nivel_codec_db = DB_CODEC[nivel_codec & 3u];
    e.cpu_pct = cpu_pct;
    e.fs_codec = fs_codec;
    e.underruns = shm_rd(shm.base, SHM_OFF_UNDERRUN);
    e.fifo_vacia = fifo_vacia_seg;
    e.hueco_us = hueco_us_seg;
    e.remuestreo_hw = (uint32_t)(rsm_en_uso == 1);

    if (fuente == FUENTE_HPS) {
        uint32_t st = shm_nios_state(&shm);
        e.estado = estado_hps();
        e.pista = meta_valida ? meta.track : 0u;
        e.total_pistas = meta_valida ? meta.count : 0u;
        e.titulo = meta_valida ? meta.title : 0;
        e.artista = meta_valida ? meta.artist : 0;
        e.album = meta_valida ? meta.album : 0;
        e.archivo = meta_valida ? meta.file : 0;
        e.fs_archivo = meta_valida ? meta.fs : fs_archivo;
        e.canales = meta_valida ? meta.channels : 2u;
        e.duracion_s = meta_valida ? (meta.dur_ms + 500u) / 1000u : 0u;
        e.transcurrido_s = (st == SHM_ST_PLAYING || st == SHM_ST_PAUSED || st == SHM_ST_ENDED)
                               ? shm_rd(shm.base, SHM_OFF_PLAYED) / fs_archivo : 0u;
        if (e.fs_codec && e.fs_archivo != fs_archivo)
            e.fs_codec = fs_codec_para(e.fs_archivo); /* seleccion detenida: aun no se cargo */
    } else if (fuente == FUENTE_DEMO) {
        e.estado = demo_estado == DEMO_SONANDO ? UI_REPRODUCIENDO
                 : demo_estado == DEMO_PAUSA ? UI_PAUSA : UI_DETENIDO;
        e.pista = 1; e.total_pistas = 1;
        e.titulo = "Fragmento de prueba (ROM on-chip, fase 3b)";
        e.artista = "-"; e.album = "-"; e.archivo = "audio_rom.hex";
        e.fs_archivo = demo_fs; e.canales = 1;
        e.duracion_s = demo_fs ? demo_n / demo_fs : 0u;
        e.transcurrido_s = demo_fs ? demo_pos / demo_fs : 0u;
        e.underruns = 0;
    } else {
        e.estado = UI_DETENIDO;
        e.pista = e.total_pistas = 0;
        e.titulo = e.artista = e.album = e.archivo = 0;
        e.fs_archivo = 0; e.canales = 0; e.duracion_s = e.transcurrido_s = 0;
    }
    ui_actualizar(&e);
    if (med.activa && med.t_hps)
        med.refresco = 1;               /* esta composicion ya refleja la respuesta del HPS */
    if (medf.activa)
        medf.refresco = 1;
}

static void leds(void)
{
    uint32_t v = 1u << filtro;
    int sonando = 0, pausa = 0;

    if (fuente == FUENTE_HPS) {
        uint32_t st = shm_nios_state(&shm);
        sonando = st == SHM_ST_PLAYING;
        pausa = st == SHM_ST_PAUSED;
        v |= 1u << 5;
    } else if (fuente == FUENTE_DEMO) {
        sonando = demo_estado == DEMO_SONANDO;
        pausa = demo_estado == DEMO_PAUSA;
        v |= 1u << 4;
    }
    v |= (sonando ? 0x80u : 0u) | (pausa ? 0x40u : 0u);
    ledr_escribir(v);
}

/* ------------------------------------------------------------------ main */
int main(void)
{
    shm_nios_hooks_t ganchos = { gancho_load, 0, 0, gancho_stop, 0 };
    uint32_t t_ctrl, t_ui, t_seg, t_log, cpu_pct = 0;

    ledr_escribir(0);
    trap_instalar(trap_rutina);

    juart_puts("\n=== Reproductor de audio (Nios V) ===\n");
    juart_puts("audio_dsp ID = "); juart_puthex(DSP[DSP_ID]);
    juart_puts(DSP[DSP_ID] == DSP_ID_VALOR ? " (ok)\n" : " (ERROR: no responde audio_dsp)\n");

    /* Pantalla: borrar y dibujar el marco */
    pant_init((volatile uint8_t *)VGA_BUF_BASE, (volatile uint32_t *)VGA_CTRL_BASE);
    ui_marco();
    ui_set_ceder(ui_ceder);

    /* Remuestreador en hardware: presente si el .sof lo trae y responde con su ID */
    hay_rsm = RSM != 0 && RSM[RSM_ID] == RSM_ID_VALOR;
    juart_puts(hay_rsm ? "Remuestreo: hardware (remuestreo_0)\n"
                       : "Remuestreo: software (no hay remuestreo_0 en el .sof)\n");

    /* Protocolo con el HPS (antes que nada que use 'shm': shm_nios_set_* escriben en la RAM) */
    shm_nios_init(&shm, (volatile uint32_t *)SHM_RAM_BASE, &ganchos);

    /* Codec: sin de-enfasis (la auto-inicializacion del UP deja R5 = 0x006) */
    codec_escribir(5u, 0u);
    adc_auto();
    pot_filtrado = adc_leer(ADC_CANAL_VOLUMEN) << 4;
    leer_controles();                   /* filtro, nivel del codec y volumen iniciales */

    /* audio_dsp: displays encendidos, coeficientes y FS de una cancion de 8 kHz */
    configurar_cancion(8000u, 0u, 0u);

    hay_demo = demo_disponible();
    juart_puts(hay_demo ? "ROM de prueba: si\n" : "ROM de prueba: no\n");

    /* Botones por interrupcion */
    key_irq_habilitar();
    csr_set(mie, MIE_PLATFORM(PIO_KEY_IRQ));
    irq_global_habilitar();

    t_ctrl = t_ui = t_seg = t_log = ciclos();
    for (;;) {
        uint32_t ahora;

        juart_poll();
        shm_nios_service(&shm);

        /* Fuente: el HPS manda si esta presente (MAGIC en la RAM compartida) */
        if (shm_rd(shm.base, SHM_OFF_MAGIC) == SHM_MAGIC)
            cambiar_fuente(FUENTE_HPS);
        else
            cambiar_fuente(hay_demo ? FUENTE_DEMO : FUENTE_ESPERA);

        atender_botones();

        /* Audio: llenar todo el espacio libre de la FIFO del codec */
        servir_audio();

        ahora = ciclos();
        if (ahora - t_ctrl >= CICLOS_POR_SEG / 100u) {           /* 10 ms */
            t_ctrl = ahora;
            leer_controles();
            leds();
        }
        if (ahora - t_ui >= CICLOS_POR_SEG / 10u) {              /* 100 ms */
            t_ui = ahora;
            if (shm_nios_meta(&shm, &meta))
                meta_valida = 1;
            if (fuente != FUENTE_HPS)
                meta_valida = 0;
            refrescar_pantalla(cpu_pct);
        }
        if (ahora - t_seg >= CICLOS_POR_SEG) {                   /* 1 s */
            t_seg += CICLOS_POR_SEG;
            cpu_pct = ocupado / (CICLOS_POR_SEG / 100u);
            ocupado = 0;
            fifo_vacia_seg = fifo_vacia;
            hueco_us_seg = hueco_max / (CICLOS_POR_SEG / 1000000u);
            fifo_vacia = 0;
            hueco_max = 0;
            if (ahora - t_log >= 5u * CICLOS_POR_SEG) {          /* registro cada 5 s */
                t_log = ahora;
                juart_puts("fs codec "); juart_putu(tramas);
                juart_puts(" tramas/s | CPU audio "); juart_putu(cpu_pct);
                juart_puts(" % | underruns "); juart_putu(shm_rd(shm.base, SHM_OFF_UNDERRUN));
                juart_puts(" | estado Nios "); juart_putu(shm_nios_state(&shm));
                juart_puts(" | FIFO codec vacia "); juart_putu(fifo_vacia_seg);
                juart_puts("/s | hueco max "); juart_putu(hueco_us_seg);
                juart_puts(rsm_en_uso ? " us | remuestreo HW" : " us | remuestreo SW");
                juart_puts("\n");
            }
            tramas = 0;
        }

        med_seguir(pant_flush(96));     /* unas pocas celdas por vuelta */
    }
    return 0;
}
