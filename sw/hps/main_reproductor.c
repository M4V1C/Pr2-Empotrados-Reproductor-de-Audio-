/*
 * reproductor (HPS) -- programa principal del lado Linux. Proyecto II CE-1113.
 *
 * Arranca solo (tools/buildroot/de1soc/overlay/etc/init.d/S90reproductor) y no necesita
 * consola: el enunciado pide un sistema operativo minimo sin interaccion directa. Por la UART
 * solo escribe un registro de lo que hace (util para depurar).
 *
 *   1. Lee la lista de canciones de la SD (playlist_scan: WAV PCM 16 bits + LIST/INFO).
 *   2. Espera a que la FPGA este configurada (registro de estado del FPGA Manager). Antes de
 *      eso NO se toca el puente: un acceso a una FPGA sin configurar puede colgar el bus.
 *   3. Saca del reset el puente ligero HPS->FPGA y comprueba que este visible en el mapa del
 *      ARM. Hacerlo visible (registro remap del L3) le toca a U-Boot ("bridge enable" en el
 *      bootcmd): escrito desde Linux, ese registro congela el sistema (medido en la placa).
 *   4. Inicia el protocolo en la RAM compartida y espera al Nios (NIOS_MAGIC).
 *   5. Lazo cada 10 ms: player_tick (comandos, buffer, botones, avance automatico).
 *      Si la FPGA se reprograma (por JTAG) o el Nios se reinicia, vuelve al paso 2.
 *
 * Uso: reproductor [carpeta]      (por defecto /mnt/sd/musica, y si esta vacia /mnt/sd)
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE /* usleep */
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../storage/playlist.h"
#include "player.h"
#include "shm_hps.h"
#include "shm_sink.h"

/* ---- direcciones fisicas del HPS (Cyclone V Hard Processor System Technical Reference Manual) */
#define LW_PUENTE_BASE 0xFF200000u /* ventana del puente ligero HPS->FPGA (2 MiB) */
#define SHM_EN_PUENTE  0x00000000u /* shm_ram.s2 dentro del puente (tools/build_soc.tcl) */
#define FPGAMGR_BASE   0xFF706000u /* FPGA Manager: stat [2:0] = modo (4 = usuario) */
#define RSTMGR_BASE    0xFFD05000u /* Reset Manager: brgmodrst en +0x1C */
#define RSTMGR_BRGMODRST (0x1Cu / 4u)
#define PAGINA         4096u

static volatile sig_atomic_t salir;
static void al_senal(int s) { (void)s; salir = 1; }

static volatile uint32_t *fpgamgr, *rstmgr, *shm;

/* La FPGA esta en modo usuario (configurada y corriendo). */
static int fpga_lista(void)
{
    return fpgamgr && (fpgamgr[0] & 7u) == 4u;
}

/* Saca del reset los puentes HPS->FPGA (bits 0 = hps2fpga, 1 = lwhps2fpga, 2 = fpga2hps de
 * brgmodrst). Si U-Boot ya lo hizo, no cambia nada.
 *
 * El remap del L3 (NIC-301, 0xFF800000: bit 3 = hps2fpga y bit 4 = lwhps2fpga visibles) NO se
 * escribe aqui. Lo deja en 0x19 el "bridge enable" de U-Boot antes de arrancar Linux, aunque la
 * FPGA todavia no este configurada. Medido en la DE1-SoC: escribir ese registro desde Linux
 * (devmem o este programa, con 0x19 o 0x18) congela el HPS por completo; el mismo 0x19 desde
 * U-Boot funciona. */
static void habilitar_puentes(void)
{
    rstmgr[RSTMGR_BRGMODRST] = rstmgr[RSTMGR_BRGMODRST] & ~0x7u;
    usleep(1000);
}

/* Si el remap no tiene el puente LW visible, una lectura de 0xFF200000 termina en un error de
 * decodificacion del interconector: el kernel lo entrega como SIGBUS (no se cuelga, porque el
 * bus si responde). Se prueba una lectura atrapando SIGBUS para dar un mensaje claro en vez de
 * morir con "Bus error". OJO: esto solo distingue "no visible"; un diseno en la FPGA que no
 * responde en el puente (p. ej. la imagen de fabrica de la EPCS si SW10 esta en modo AS) cuelga
 * el bus y no hay forma de atraparlo: por eso SW10 debe estar en FPP (MSEL = 01010). */
static sigjmp_buf salto_sigbus;
static void al_sigbus(int s)
{
    (void)s;
    siglongjmp(salto_sigbus, 1);
}

static int puente_visible(void)
{
    struct sigaction sa, viejo;
    int ok = 0;

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = al_sigbus;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGBUS, &sa, &viejo);
    if (sigsetjmp(salto_sigbus, 1) == 0) {
        (void)shm[0];
        ok = 1;
    }
    sigaction(SIGBUS, &viejo, NULL);
    return ok;
}

static const char *NOMBRE_ESTADO[] = {"detenido", "reproduciendo", "en pausa"};

static int cargar_lista(playlist_t *pl, const char *dir, int dir_fijo)
{
    int n = playlist_scan(pl, dir);

    if (n <= 0 && !dir_fijo) {
        printf("reproductor: sin canciones en %s; se prueba /mnt/sd\n", dir);
        n = playlist_scan(pl, "/mnt/sd");
    }
    return n < 0 ? 0 : n;
}

int main(int argc, char **argv)
{
    static playlist_t pl;  /* ~15 KB: fuera de la pila */
    static player_t player;
    const char *dir = argc > 1 ? argv[1] : "/mnt/sd/musica";
    shm_hps_t hps;
    player_sink_t sink;
    size_t i;
    int avisado = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGINT, al_senal);
    signal(SIGTERM, al_senal);

    fpgamgr = shm_hps_map("/dev/mem", FPGAMGR_BASE, PAGINA);
    rstmgr = shm_hps_map("/dev/mem", RSTMGR_BASE, PAGINA);
    shm = shm_hps_map("/dev/mem", LW_PUENTE_BASE + SHM_EN_PUENTE, SHM_SIZE_BYTES);
    if (!fpgamgr || !rstmgr || !shm) {
        perror("reproductor: mmap de /dev/mem (hace falta root)");
        return 1;
    }

    cargar_lista(&pl, dir, argc > 1);
    printf("reproductor: %u canciones\n", (unsigned)pl.count);
    for (i = 0; i < pl.count; i++)
        printf("  %2u. %s - %s (%u Hz, %u ch, %u s)\n", (unsigned)i + 1, pl.tracks[i].info.artist,
               pl.tracks[i].info.title, pl.tracks[i].info.sample_rate,
               pl.tracks[i].info.channels, pl.tracks[i].info.duration_ms / 1000u);

    while (!salir) {
        /* 2. FPGA configurada */
        if (!fpga_lista()) {
            if (!avisado)
                printf("reproductor: esperando la FPGA (programar el .sof por JTAG)...\n");
            avisado = 1;
            usleep(500000);
            continue;
        }
        avisado = 0;

        /* 3-4. Puente y protocolo */
        habilitar_puentes();
        if (!puente_visible()) {
            printf("reproductor: el puente LW no esta visible (falta 'bridge enable' en U-Boot "
                   "antes de arrancar Linux); se reintenta\n");
            sleep(2);
            continue;
        }
        shm_hps_init(&hps, shm);
        if (shm_hps_wait_nios(&hps, 3000) != 0) {
            printf("reproductor: el Nios no responde (NIOS_MAGIC); se reintenta\n");
            continue;
        }
        printf("reproductor: Nios listo (protocolo v%u)\n", SHM_VERSION);
        shm_sink_init(&sink, &hps);

        if (pl.count == 0) {
            shm_hps_meta_t m = {0, 0, 0, 0, 0, SHM_PST_EMPTY, "No hay canciones en la SD",
                                "Copie archivos .wav a la carpeta musica", NULL, NULL};
            shm_hps_set_meta(&hps, &m);
            printf("reproductor: no hay canciones (WAV PCM de 16 bits en %s)\n", dir);
            while (!salir && fpga_lista() && shm_rd(shm, SHM_OFF_NIOS_MAGIC) == SHM_MAGIC &&
                   cargar_lista(&pl, dir, argc > 1) == 0)
                sleep(2);
            continue;
        }

        player_init(&player, &pl, &sink);
        {
            size_t idx = (size_t)-1;
            int est = -1;

            /* 5. Lazo principal */
            while (!salir) {
                if (!fpga_lista() || shm_rd(shm, SHM_OFF_MAGIC) != SHM_MAGIC ||
                    shm_rd(shm, SHM_OFF_NIOS_MAGIC) != SHM_MAGIC) {
                    printf("reproductor: se perdio la FPGA o el Nios; se reinicia el protocolo\n");
                    break;
                }
                player_tick(&player);
                if (player_index(&player) != idx || (int)player_state(&player) != est) {
                    const track_t *t = player_track(&player);
                    idx = player_index(&player);
                    est = (int)player_state(&player);
                    printf("reproductor: [%u/%u] %s - %s : %s | underruns %u\n", (unsigned)idx + 1,
                           (unsigned)pl.count, t->info.artist, t->info.title, NOMBRE_ESTADO[est],
                           shm_hps_underruns(&hps));
                }
                usleep(10000);
            }
        }
        player_close(&player);
    }

    if (fpga_lista() && shm_rd(shm, SHM_OFF_MAGIC) == SHM_MAGIC)
        shm_hps_command(&hps, SHM_CMD_STOP, 0, 0, 0);
    printf("reproductor: fin\n");
    return 0;
}
