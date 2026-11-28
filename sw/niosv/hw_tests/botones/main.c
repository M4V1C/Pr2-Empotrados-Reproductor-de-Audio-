/*
 * Fase 2b -- prueba en tarjeta: KEY por interrupcion, SW y LEDR.
 * Proyecto II CE-1113 (P2). Sin HAL: rutina de trap propia (riscv_csr.h).
 *
 * Mini reproductor sobre audio_dsp (sin audio todavia):
 *   KEY3 anterior | KEY2 play/pausa | KEY1 stop | KEY0 siguiente
 *   SW[1:0] filtro: 0 bypass, 1 pasa-bajos (FIR en HW), 2 pasa-banda, 3 eco
 *   LEDR[3:0] filtro activo (uno encendido), LEDR[7] reproduciendo, LEDR[6] pausa
 *   HEX: cancion MM:SS; el tiempo solo avanza en "reproduciendo"
 *
 * La ISR solo captura (KEY y tiempo) en una cola; el lazo principal
 * decide. Asi se mide la latencia ISR -> atencion y los rebotes.
 */
#include <stdint.h>
#include "system.h"
#include "../../src/juart.h"
#include "../../src/riscv_csr.h"
#include "../../src/pio.h"

/* ---------------- audio_dsp ---------------- */
#define DSP ((volatile uint32_t *)AUDIO_DSP_0_BASE)
enum { CTRL = 1, SAMPLE_IN = 3, FS = 6, TIME = 7, TRACK = 8 };
enum { CTRL_FIR_EN = 1u << 0, CTRL_TIME_EN = 1u << 2,
       CTRL_TIME_CLR = 1u << 3, CTRL_HEX_EN = 1u << 4 };

/* ---------------- cola ISR -> main ---------------- */
#define COLA_N 16u                         /* potencia de 2 */
static volatile uint32_t cola_mask[COLA_N];
static volatile uint32_t cola_t[COLA_N];
static volatile uint32_t cola_head;        /* lo escribe solo la ISR */
static uint32_t cola_tail;                 /* lo escribe solo main */
static volatile uint32_t n_irq, n_vacias, n_otras;

/* Rutina de trap. interrupt("machine"): GCC guarda los registros que use
 * y termina con mret (vuelve a mepc con las interrupciones como estaban). */
__attribute__((interrupt("machine"), aligned(4)))
static void trap_rutina(void)
{
    uint32_t causa = csr_read(mcause);

    if (!(causa & MCAUSE_INTERRUPT)) {
        /* Excepcion (instruccion ilegal, acceso mal alineado...): no debe
         * ocurrir. Se marca en los LED y se detiene aqui. */
        ledr_escribir(0xFF);
        for (;;)
            ;
    }

    if (MCAUSE_CODE(causa) == 16u + PIO_KEY_IRQ) {
        uint32_t flancos = PIO_KEY[PIO_EDGE] & KEY_MASK;
        PIO_KEY[PIO_EDGE] = flancos;       /* W1C: borra solo esos bits */
        (void)PIO_KEY[PIO_EDGE];           /* lectura: la escritura ya llego */
        n_irq++;
        if (flancos) {
            uint32_t h = cola_head;
            if (h - cola_tail < COLA_N) {  /* si la cola esta llena, se descarta */
                cola_mask[h & (COLA_N - 1u)] = flancos;
                cola_t[h & (COLA_N - 1u)]    = ciclos();
                cola_head = h + 1u;
            }
        } else {
            n_vacias++;                    /* IRQ que llego ya borrada */
        }
    } else {
        /* IRQ no esperada: se deshabilita para no quedar en un bucle */
        n_otras++;
        csr_clear(mie, 1u << (MCAUSE_CODE(causa) & 31u));
    }
}

/* ---------------- estado del reproductor ---------------- */
typedef enum { DETENIDO, REPRODUCIENDO, PAUSA } estado_t;
static const char *const NOMBRE_ESTADO[] = { "detenido", "reproduciendo", "pausa" };
static const char *const NOMBRE_FILTRO[] = { "bypass", "pasa-bajos (HW)", "pasa-banda", "eco" };
static const char *const NOMBRE_KEY[]    = { "siguiente", "stop", "play/pausa", "anterior" };

static estado_t estado = DETENIDO;
static uint32_t cancion = 1, filtro;

static void dsp_ctrl(uint32_t extra)
{
    DSP[CTRL] = (filtro == 1u ? CTRL_FIR_EN : 0u)
              | (estado == REPRODUCIENDO ? CTRL_TIME_EN : 0u)
              | CTRL_HEX_EN | extra;
}

static void leds(void)
{
    ledr_escribir((1u << filtro)
                  | (estado == REPRODUCIENDO ? 0x80u : 0u)
                  | (estado == PAUSA ? 0x40u : 0u));
}

static void evento(uint32_t ev)
{
    switch (ev) {
    case SHM_EVT_BTN_PLAYPAUSE:
        estado = (estado == REPRODUCIENDO) ? PAUSA : REPRODUCIENDO;
        dsp_ctrl(0);
        break;
    case SHM_EVT_BTN_STOP:
        estado = DETENIDO;
        dsp_ctrl(CTRL_TIME_CLR);
        break;
    case SHM_EVT_BTN_NEXT:
        cancion = (cancion >= 10u) ? 1u : cancion + 1u;
        DSP[TRACK] = cancion;
        dsp_ctrl(CTRL_TIME_CLR);
        break;
    case SHM_EVT_BTN_PREV:
        cancion = (cancion <= 1u) ? 10u : cancion - 1u;
        DSP[TRACK] = cancion;
        dsp_ctrl(CTRL_TIME_CLR);
        break;
    }
    leds();
}

int main(void)
{
    /* El encabezado espera a la terminal: se programa la FPGA, se abre
     * juart-terminal despues y el texto sale completo. */
    juart_esperar_host(1);
    juart_puts("\n=== Fase 2b: KEY (IRQ), SW y LEDR ===\n");

    /* audio_dsp: cancion 1, 8000 pares/s, tiempo en 00:00 */
    filtro = sw_filtro();
    DSP[FS] = 8000u;
    DSP[TRACK] = cancion;
    dsp_ctrl(CTRL_TIME_CLR);
    leds();

    /* Interrupciones: rutina propia, solo la IRQ de pio_key */
    trap_instalar(trap_rutina);
    key_irq_habilitar();
    csr_set(mie, MIE_PLATFORM(PIO_KEY_IRQ));
    irq_global_habilitar();

    juart_puts("mtvec = ");   juart_puthex(csr_read(mtvec));
    juart_puts("  mie = ");   juart_puthex(csr_read(mie));
    juart_puts("  mstatus = "); juart_puthex(csr_read(mstatus));
    juart_puts("\nIRQMASK de pio_key = "); juart_puthex(PIO_KEY[PIO_IRQMASK]);
    juart_puts("  SW = ");    juart_puthex(sw_leer());
    juart_puts("\nKEY3 anterior | KEY2 play/pausa | KEY1 stop | KEY0 siguiente\n");
    juart_esperar_host(0);   /* desde aqui, los mensajes nunca frenan el lazo */

    const uint32_t periodo = CICLOS_POR_SEG / 8000u;
    const uint32_t antirrebote = CICLOS_POR_SEG / 50u;     /* 20 ms */
    uint32_t siguiente = ciclos();
    uint32_t ultimo[4] = { 0, 0, 0, 0 };
    uint32_t aceptados = 0, rebotes = 0;

    for (;;) {
        juart_poll();   /* vaciar el buffer de texto hacia la JTAG UART */

        /* 1. Audio simulado: solo se escriben pares al reproducir */
        if ((int32_t)(ciclos() - siguiente) >= 0) {
            if (estado == REPRODUCIENDO)
                DSP[SAMPLE_IN] = 0;
            siguiente += periodo;
        }

        /* 2. Eventos de botones que dejo la ISR */
        while (cola_tail != cola_head) {
            uint32_t i = cola_tail & (COLA_N - 1u);
            uint32_t mask = cola_mask[i], t = cola_t[i];
            uint32_t lat_us = (ciclos() - t) / 50u;
            cola_tail++;
            for (uint32_t k = 0; k < 4u; k++) {
                if (!(mask & (1u << k)))
                    continue;
                if ((uint32_t)(t - ultimo[k]) < antirrebote) {
                    rebotes++;                     /* flanco extra < 20 ms */
                    continue;
                }
                ultimo[k] = t;
                aceptados++;
                evento(KEY_EVENTO[k]);
                juart_puts("KEY"); juart_putu(k);
                juart_puts(" "); juart_puts(NOMBRE_KEY[k]);
                juart_puts(" -> "); juart_puts(NOMBRE_ESTADO[estado]);
                juart_puts(", cancion "); juart_putu(cancion);
                juart_puts(" | ISR->main "); juart_putu(lat_us);
                juart_puts(" us | irq "); juart_putu(n_irq);
                juart_puts(", aceptados "); juart_putu(aceptados);
                juart_puts(", rebotes "); juart_putu(rebotes);
                juart_puts(", vacias "); juart_putu(n_vacias);
                juart_puts(", texto perdido "); juart_putu(juart_perdidos);
                juart_puts("\n");
            }
        }

        /* 3. Switches por sondeo: el lazo da vueltas en microsegundos */
        uint32_t f = sw_filtro();
        if (f != filtro) {
            filtro = f;
            dsp_ctrl(0);
            leds();
            juart_puts("SW: filtro "); juart_putu(f);
            juart_puts(" = "); juart_puts(NOMBRE_FILTRO[f]); juart_puts("\n");
        }
    }
    return 0;
}
