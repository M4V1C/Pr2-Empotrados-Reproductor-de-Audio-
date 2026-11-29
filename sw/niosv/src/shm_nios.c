#include "shm_nios.h"

/* Las del enunciado (8, 16 y 44,1 kHz) y las nativas del codec con MCLK de 12,288 MHz. */
static int fs_valida(uint32_t fs)
{
    return fs == 8000u || fs == 16000u || fs == 44100u || fs == 32000u || fs == 48000u;
}

/* Descarta lo que haya en el buffer: el Nios solo mueve SU puntero (RD) hasta el de escritura.
 * El HPS ya dejo de escribir antes de mandar LOAD o STOP. */
static void vaciar_buffer(shm_nios_t *n)
{
    shm_wr(n->base, SHM_OFF_RING_RD, shm_rd(n->base, SHM_OFF_RING_WR));
}

static void arrancar_limpio(shm_nios_t *n)
{
    volatile uint32_t *b = n->base;
    /* NIOS_MAGIC ya puesto = el Nios se reinicio solo (el HPS no reinicio el protocolo): el
     * ultimo comando es viejo y se ignora. Si no, el HPS acaba de iniciar (y puso ACK y SEQ en
     * cero): un comando que ya haya enviado es valido y debe ejecutarse. */
    int reinicio_solo = shm_rd(b, SHM_OFF_NIOS_MAGIC) == SHM_MAGIC;

    n->total_frames = 0;
    n->meta_seq = 0; /* el HPS se reinicio: su META_SEQ vuelve a empezar desde 0 */
    shm_wr(b, SHM_OFF_STATE, SHM_ST_IDLE);
    shm_wr(b, SHM_OFF_PLAYED, 0);
    shm_wr(b, SHM_OFF_UNDERRUN, 0);
    vaciar_buffer(n);
    shm_wr(b, SHM_OFF_EVT_WR, shm_rd(b, SHM_OFF_EVT_RD));
    shm_wr(b, SHM_OFF_ACK, reinicio_solo ? shm_rd(b, SHM_OFF_CMD_SEQ) : 0u);
    SHM_BARRIER();
    shm_wr(b, SHM_OFF_NIOS_MAGIC, SHM_MAGIC); /* al final: ya se puede mandar comandos */
    n->ready = 1;
}

void shm_nios_init(shm_nios_t *n, volatile uint32_t *base, const shm_nios_hooks_t *hooks)
{
    n->base = base;
    n->total_frames = 0;
    n->ready = 0;
    n->meta_seq = 0;
    n->hooks.on_load = 0;
    n->hooks.on_play = 0;
    n->hooks.on_pause = 0;
    n->hooks.on_stop = 0;
    n->hooks.ctx = 0;
    if (hooks)
        n->hooks = *hooks;
}

/* Ejecuta un comando y devuelve SHM_RES_*. */
static uint32_t ejecutar(shm_nios_t *n, uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2)
{
    volatile uint32_t *b = n->base;
    uint32_t st = shm_rd(b, SHM_OFF_STATE);

    switch (code) {
    case SHM_CMD_LOAD:
        if (!fs_valida(a0))
            return SHM_RES_BAD_FS;
        vaciar_buffer(n);
        n->total_frames = a1;
        shm_wr(b, SHM_OFF_PLAYED, 0);
        shm_wr(b, SHM_OFF_STATE, SHM_ST_READY);
        if (n->hooks.on_load)
            n->hooks.on_load(n->hooks.ctx, a0, a1, a2);
        return SHM_RES_OK;

    case SHM_CMD_PLAY:
        if (st != SHM_ST_READY && st != SHM_ST_PAUSED)
            return SHM_RES_BAD_STATE;
        /* una cancion sin tramas termina de inmediato */
        shm_wr(b, SHM_OFF_STATE,
               (n->total_frames == 0u) ? SHM_ST_ENDED : SHM_ST_PLAYING);
        if (n->hooks.on_play)
            n->hooks.on_play(n->hooks.ctx);
        return SHM_RES_OK;

    case SHM_CMD_PAUSE:
        if (st != SHM_ST_PLAYING)
            return SHM_RES_BAD_STATE;
        shm_wr(b, SHM_OFF_STATE, SHM_ST_PAUSED);
        if (n->hooks.on_pause)
            n->hooks.on_pause(n->hooks.ctx);
        return SHM_RES_OK;

    case SHM_CMD_STOP:
        vaciar_buffer(n);
        n->total_frames = 0;
        shm_wr(b, SHM_OFF_PLAYED, 0);
        shm_wr(b, SHM_OFF_STATE, SHM_ST_IDLE);
        if (n->hooks.on_stop)
            n->hooks.on_stop(n->hooks.ctx);
        return SHM_RES_OK;

    default:
        return SHM_RES_BAD_CMD;
    }
}

void shm_nios_service(shm_nios_t *n)
{
    volatile uint32_t *b = n->base;
    uint32_t seq, res;

    if (shm_rd(b, SHM_OFF_MAGIC) != SHM_MAGIC) {
        n->ready = 0; /* el HPS no inicio (o se esta reiniciando) */
        return;
    }
    if (!n->ready)
        arrancar_limpio(n);

    seq = shm_rd(b, SHM_OFF_CMD_SEQ);
    if (seq == shm_rd(b, SHM_OFF_ACK))
        return;
    SHM_BARRIER(); /* CMD_SEQ se escribe al final: los argumentos ya son validos */

    res = ejecutar(n, shm_rd(b, SHM_OFF_CMD_CODE), shm_rd(b, SHM_OFF_ARG0),
                   shm_rd(b, SHM_OFF_ARG1), shm_rd(b, SHM_OFF_ARG2));
    shm_wr(b, SHM_OFF_RESULT, res);
    SHM_BARRIER();
    shm_wr(b, SHM_OFF_ACK, seq); /* al final: el HPS espera esto */
}

int shm_nios_pop_frame(shm_nios_t *n, uint32_t *frame)
{
    volatile uint32_t *b = n->base;
    uint32_t rd, wr, played;

    if (!n->ready || shm_rd(b, SHM_OFF_STATE) != SHM_ST_PLAYING)
        return -1;

    rd = shm_rd(b, SHM_OFF_RING_RD);
    wr = shm_rd(b, SHM_OFF_RING_WR);
    if (wr == rd) {
        shm_wr(b, SHM_OFF_UNDERRUN, shm_rd(b, SHM_OFF_UNDERRUN) + 1u);
        return 0;
    }
    SHM_BARRIER(); /* leer WR antes que los datos */
    *frame = shm_rd(b, SHM_RING_OFFSET + ((rd & SHM_RING_MASK) << 2));
    SHM_BARRIER(); /* leer el dato antes de liberar el hueco */
    shm_wr(b, SHM_OFF_RING_RD, rd + 1u);

    played = shm_rd(b, SHM_OFF_PLAYED) + 1u;
    shm_wr(b, SHM_OFF_PLAYED, played);
    if (played >= n->total_frames)
        shm_wr(b, SHM_OFF_STATE, SHM_ST_ENDED);
    return 1;
}

uint32_t shm_nios_state(const shm_nios_t *n)
{
    return shm_rd(n->base, SHM_OFF_STATE);
}

void shm_nios_set_filter(shm_nios_t *n, uint32_t filter)
{
    shm_wr(n->base, SHM_OFF_FILTER, filter);
}

void shm_nios_set_volume(shm_nios_t *n, uint32_t volume)
{
    shm_wr(n->base, SHM_OFF_VOLUME, volume);
}

int shm_nios_push_event(shm_nios_t *n, uint32_t code, uint32_t arg)
{
    volatile uint32_t *b = n->base;
    uint32_t wr = shm_rd(b, SHM_OFF_EVT_WR);

    if (wr - shm_rd(b, SHM_OFF_EVT_RD) >= SHM_EVT_SLOTS)
        return 0;
    shm_wr(b, SHM_OFF_EVT_BASE + ((wr & SHM_EVT_MASK) << 2), SHM_EVT(code, arg));
    SHM_BARRIER();
    shm_wr(b, SHM_OFF_EVT_WR, wr + 1u);
    return 1;
}

/* Copia una cadena de la RAM compartida palabra por palabra (los puentes y la RAM se acceden
 * siempre con palabras de 32 bits). Garantiza el NUL final aunque el HPS no lo haya puesto. */
static void copiar_cadena(volatile uint32_t *b, uint32_t off, char *dst)
{
    uint32_t i, k;

    for (i = 0; i < SHM_META_STR; i += 4u) {
        uint32_t w = shm_rd(b, off + i);
        for (k = 0; k < 4u; k++) {
            dst[i + k] = (char)(w & 0xFFu);
            w >>= 8;
        }
    }
    dst[SHM_META_STR - 1u] = '\0';
}

int shm_nios_meta(shm_nios_t *n, shm_nios_meta_t *m)
{
    volatile uint32_t *b = n->base;
    uint32_t s1, s2;

    if (!n->ready || shm_rd(b, SHM_OFF_MAGIC) != SHM_MAGIC)
        return 0; /* protocolo sin iniciar: shm_nios_service todavia no vio al HPS */
    s1 = shm_rd(b, SHM_OFF_META_SEQ);
    if (s1 == 0u || (s1 & 1u) || s1 == n->meta_seq)
        return 0; /* sin metadatos, escritura en curso, o nada nuevo */
    SHM_BARRIER(); /* leer SEQ antes que los campos */
    m->track = shm_rd(b, SHM_OFF_META_TRACK);
    m->count = shm_rd(b, SHM_OFF_META_COUNT);
    m->fs = shm_rd(b, SHM_OFF_META_FS);
    m->dur_ms = shm_rd(b, SHM_OFF_META_DUR_MS);
    m->channels = shm_rd(b, SHM_OFF_META_CHANNELS);
    m->pstate = shm_rd(b, SHM_OFF_META_PSTATE);
    copiar_cadena(b, SHM_OFF_META_TITLE, m->title);
    copiar_cadena(b, SHM_OFF_META_ARTIST, m->artist);
    copiar_cadena(b, SHM_OFF_META_ALBUM, m->album);
    copiar_cadena(b, SHM_OFF_META_FILE, m->file);
    SHM_BARRIER(); /* leer los campos antes de volver a leer SEQ */
    s2 = shm_rd(b, SHM_OFF_META_SEQ);
    if (s2 != s1)
        return 0; /* el HPS escribio en medio de la copia: se reintenta despues */
    n->meta_seq = s1;
    return 1;
}
