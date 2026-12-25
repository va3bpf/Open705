/* FreeDV on the ARM: fdv.h.
 *
 * Receiving. The SHARC sends the SSB receiver's audio at 8 kHz (Q15); the
 * samples gather until codec2 wants its next block (freedv_nin(), which
 * moves a little to follow the sender's clock), then freedv_rx()
 * demodulates and decodes it: a whole frame of speech at once (700D 160
 * ms, 700E 80 ms, 1600 40 ms), or none while out of sync (codec2's
 * squelch: no sync, no sound). The speech waits in a FIFO and leaves it as
 * the samples come in, a few at a time (dv_pcm(), app/voc_cmd.c, then
 * drivers/play_tx.c): a frame put at once would overrun play_tx.c's
 * ring, which keeps only about 20 ms ahead of the SHARC. It starts once a
 * frame and PLAY_SLACK more are in, and stops when it runs dry.
 *
 * Transmitting. The microphone (8 kHz, Q15) gathers into a frame of
 * speech; freedv_tx() makes the frame's modem audio, which goes out a
 * sample for each microphone sample (one frame behind), to the SHARC's
 * USB modulator. 700D and 700E with codec2's clipper and band-pass on,
 * as freedv-gui and the SM1000 send them. At the end (tx_stop()) the
 * frame being filled is finished with silence and sent, then nothing.
 *
 * The text channel: our call sign (SET > My Station) goes out in codec2's
 * reliable_text, as freedv-gui's; one received is shown (fdv_status) and
 * becomes the call's caller in RX HISTORY (dv_call.c, mode 0x27). A call
 * there is the time the modem is in sync. */
#include <string.h>
#include "freedv_api.h"
#include "reliable_text.h"
#include "fdv.h"
#include "dv_call.h"
#include "settings.h"
#include "radio.h"
#include "board.h"
#include "FreeRTOS.h"
#include "task.h"

#define RATE        8000
#define IN_MAX      1400                /* a block in: freedv_get_n_max_modem_samples(), 1320 for 700D */
#define SPEECH_MAX  1400                /* a frame out: n_max_speech_samples (1280 for 700D) */
#define FIFO        4096                /* the speech waiting: 0.5 s, a power of 2 */
#define PLAY_SLACK  480                 /* 60 ms more than a frame before it plays */
#define TX_FIFO     4096                /* the modem's audio waiting, a power of 2 */

static const int codes[FDV_MODES] = { FREEDV_MODE_700D, FREEDV_MODE_700E, FREEDV_MODE_1600 };

volatile struct fdv_status fdv_status = { -1, 0, 0, "", 0 };
struct fdv_stats fdv_stats;

static struct freedv *fdv;
static int open_mode = -1;
static reliable_text_t rt;
static int n_speech;                    /* speech samples a frame (= modem samples) */

/* receiving */
static int16_t in[IN_MAX];
static int in_n;
static int16_t fifo[FIFO];
static uint32_t f_wr, f_rd;
static int playing, was_sync;
static uint32_t now;                    /* samples received, for dv_call_tick() */

/* transmitting */
static int16_t tx_speech[SPEECH_MAX];
static int tx_in;
static int16_t tx_fifo[TX_FIFO];
static uint32_t t_wr, t_rd;
static int ending, padding;

void (*dv_pcm)(const int16_t *pcm, int n);

static uint32_t us_since(uint32_t t0)
{
    return (ticks() - t0) / (TICKS_PER_MS / 1000);
}

/* reliable_text: a call sign received */
static void on_text(reliable_text_t r, const char *txt, int len, void *state)
{
    int n = len < (int)sizeof fdv_status.text - 1 ? len : (int)sizeof fdv_status.text - 1;

    for (int i = 0; i < n; i++)
        fdv_status.text[i] = txt[i];
    fdv_status.text[n] = 0;
    fdv_status.text_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
    fdv_stats.texts++;
    dv_call_text(DV_T_SRC, txt, n);
    reliable_text_reset(r);             /* for the next time it comes round */
}

static void close_modem(void)
{
    if (rt) {
        reliable_text_unlink_from_freedv(rt);
        reliable_text_destroy(rt);
        rt = 0;
    }
    if (fdv)
        freedv_close(fdv);
    fdv = 0;
    open_mode = fdv_status.mode = -1;
}

/* our call sign into the text channel; none: the channel sends nothing */
static void set_text(void)
{
    struct settings s;

    settings_get(&s);
    s.my_call[sizeof s.my_call - 1] = 0;
    memcpy(fdv_stats.tx_text, s.my_call, sizeof fdv_stats.tx_text);
    if (rt && s.my_call[0])
        reliable_text_set_string(rt, s.my_call, (int)strlen(s.my_call));
}

/* the modem of the FreeDV mode FIL chose, opened again when that changed */
static int modem(void)
{
    int m = radio_fdv_mode();

    if (fdv && m == open_mode)
        return 1;
    close_modem();
    dv_call_end();
    fdv = freedv_open(codes[m]);
    if (!fdv || freedv_get_n_max_modem_samples(fdv) > IN_MAX ||
        freedv_get_n_max_speech_samples(fdv) > SPEECH_MAX) {
        fdv_stats.open_fail++;
        close_modem();
        return 0;
    }
    n_speech = freedv_get_n_speech_samples(fdv);
    freedv_set_squelch_en(fdv, 1);
    if (m != FDV_1600) {
        freedv_set_clip(fdv, 1);
        freedv_set_tx_bpf(fdv, 1);
    }
    rt = reliable_text_create();
    set_text();
    reliable_text_use_with_freedv(rt, fdv, on_text, 0);
    open_mode = fdv_status.mode = m;
    in_n = 0;
    f_wr = f_rd = 0;
    playing = was_sync = 0;
    fdv_status.sync = 0;
    return 1;
}

static void fdv_rx_start(void)
{
    if (!modem())
        return;
    in_n = 0;
    f_wr = f_rd = 0;
    playing = 0;
}

/* the speech of a frame into the FIFO; past the most, the oldest goes */
static void fifo_put(const int16_t *s, int n)
{
    for (int i = 0; i < n; i++)
        fifo[f_wr++ & (FIFO - 1)] = s[i];
    if (f_wr - f_rd > FIFO - 256)
        f_rd = f_wr - (FIFO - 256);
}

/* @n samples' time: as much speech to the speaker */
static void play(int n)
{
    static int16_t out[256];
    uint32_t have = f_wr - f_rd;

    if (!playing && have >= (uint32_t)(n_speech + PLAY_SLACK))
        playing = 1;
    if (!playing)
        return;
    if (have < (uint32_t)n) {           /* dry: wait for a frame again */
        fdv_stats.play_under++;
        playing = 0;
        f_rd = f_wr;
        return;
    }
    /* far behind (codec2's clock against ours): back to the slack */
    if (have > (uint32_t)(2 * n_speech + PLAY_SLACK))
        f_rd = f_wr - (uint32_t)(n_speech + PLAY_SLACK);
    while (n > 0) {
        int k = n > 256 ? 256 : n;

        for (int i = 0; i < k; i++)
            out[i] = fifo[f_rd++ & (FIFO - 1)];
        if (dv_pcm)
            dv_pcm(out, k);
        n -= k;
    }
}

static void demod(void)
{
    static int16_t speech[SPEECH_MAX];
    uint32_t t0 = ticks(), us;
    int nout, sync = 0;
    float snr = 0.0f;

    nout = freedv_rx(fdv, speech, in);
    us = us_since(t0);
    if (us > fdv_stats.rx_max_us)
        fdv_stats.rx_max_us = us;
    fdv_stats.rx_frames++;
    if (nout > 0) {
        fifo_put(speech, nout);
        fdv_stats.speech += (uint32_t)nout;
    }
    freedv_get_modem_stats(fdv, &sync, &snr);
    fdv_status.sync = sync;
    fdv_status.snr = (int)(snr + (snr < 0.0f ? -0.5f : 0.5f));
    if (sync && !was_sync) {
        fdv_stats.syncs++;
        dv_call_begin(DV_MODE_FDV);
    } else if (!sync && was_sync) {
        dv_call_end();
        reliable_text_reset(rt);
    }
    was_sync = sync;
}

static void fdv_rx_samples(const int16_t *x, int n)
{
    int i = 0;

    if (!modem())
        return;
    fdv_stats.rx_samples += (uint32_t)n;
    now += (uint32_t)n;
    while (i < n) {
        int want = freedv_nin(fdv) - in_n, k = n - i < want ? n - i : want;

        memcpy(in + in_n, x + i, (size_t)k * sizeof *x);
        in_n += k;
        i += k;
        if (in_n == freedv_nin(fdv)) {
            demod();
            in_n = 0;
        }
    }
    play(n);
    dv_call_tick(now / (RATE / 1000));
}

static void fdv_tx_start(void)
{
    if (!modem())
        return;
    set_text();                         /* SET > My Station may have changed */
    tx_in = 0;
    t_wr = t_rd = 0;
    ending = padding = 0;
}

static void fdv_tx_stop(void)
{
    ending = 1;
    padding = tx_in > 0;                /* a frame begun: finished with silence */
}

static void encode(void)
{
    static int16_t mod[SPEECH_MAX];
    uint32_t t0 = ticks(), us;

    freedv_tx(fdv, mod, tx_speech);
    us = us_since(t0);
    if (us > fdv_stats.tx_max_us)
        fdv_stats.tx_max_us = us;
    fdv_stats.tx_frames++;
    for (int i = 0; i < n_speech; i++) {
        int a = mod[i] < 0 ? -mod[i] : mod[i];

        if (a > fdv_stats.tx_peak)
            fdv_stats.tx_peak = a;
        tx_fifo[t_wr++ & (TX_FIFO - 1)] = mod[i];
    }
}

static int fdv_tx_sample(int16_t mic, int16_t out[1])
{
    if (!fdv) {
        out[0] = 0;
        return 0;
    }
    if (!ending || padding) {
        tx_speech[tx_in++] = ending ? 0 : mic;
        if (tx_in == n_speech) {
            encode();
            tx_in = 0;
            padding = 0;
        }
    }
    out[0] = t_rd != t_wr ? tx_fifo[t_rd++ & (TX_FIFO - 1)] : 0;
    return !(ending && !padding && t_rd == t_wr);
}

/* 8 kHz both ways, one modem sample a microphone sample (radio.c's 73
 * word for FreeDV, LINK_FDV_WORD) */
const struct dv_mode dv_fdv = {
    "FreeDV", fdv_rx_start, fdv_rx_samples, fdv_tx_start, fdv_tx_sample, fdv_tx_stop,
    1, 48000 / RATE
};
