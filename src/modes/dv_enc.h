/* A transmitter's vocoder encoding, off the transmitter's own path.
 *
 * Encoding a 20 ms frame takes the ARM 10 to 50 ms at times (AMBE's pitch
 * search, IMBE's, Codec 2's). Done inside the mode's tx_sample(), it held
 * up the transmitter's samples that long, and the samples reached the
 * SHARC in bursts [HW, 2026-12-31: the play ring's writer 2 to 62 ms ahead
 * of its DMA]. So the mode hands each frame of audio over here
 * (dv_enc_put) and goes on with its samples; another task encodes it
 * (dv_enc_work, voc_cmd.c's "venc" task) and the mode takes the frame back
 * later in tx_sample() (dv_enc_get), into its own queue as before. The
 * modes start with headers (D-STAR's 150 ms, M17's preamble and LSF, the
 * others' voice headers), so a frame encoded a few ms later is still in
 * time.
 *
 * One mode writes and one task encodes: the counters alone keep them
 * apart (the transmitter moves in_wr and out_rd, the encoder enc_n), no
 * lock. Without the task (dv_encode_soon 0: the PC's builds) dv_enc_put()
 * encodes at once. */
#ifndef DV_ENC_H
#define DV_ENC_H

#include <stdint.h>

#define DV_ENC_N 160            /* samples a frame: 20 ms at 8 kHz */
#define DV_ENC_SLOTS 4          /* frames handed over and not yet taken back */
#define DV_ENC_OUT 18           /* bytes of an encoded frame at most (P25's IMBE) */

struct dv_enc {
    /* the mode's encoder: a frame of audio in; 1 with a frame in out, 0
     * none yet (an encoder's look-ahead) */
    int (*frame)(const int16_t *pcm, uint8_t *out);
    int16_t pcm[DV_ENC_SLOTS][DV_ENC_N];
    uint8_t out[DV_ENC_SLOTS][DV_ENC_OUT];
    uint8_t got[DV_ENC_SLOTS];
    int nin;                    /* samples in the frame being filled */
    volatile uint32_t in_wr;    /* frames handed over (the transmitter's) */
    volatile uint32_t enc_n;    /* frames encoded (the encoder's) */
    uint32_t out_rd;            /* frames taken back (the transmitter's) */
    uint32_t dropped;           /* handed over with every slot still busy */
};

/* the encoder task's wake-up (voc_cmd.c); 0: encode in dv_enc_put() */
extern void (*dv_encode_soon)(void);
/* the one being encoded for: the encoder task works on it */
extern struct dv_enc *volatile dv_enc_now;
/* the encoder task is inside a frame() */
extern volatile int dv_enc_busy;

/* tx_start(), after the encoder's own init: nothing waiting. The encoder
 * task must not be in a frame() then (voc_cmd.c waits for it) */
void dv_enc_reset(struct dv_enc *e, int (*frame)(const int16_t *, uint8_t *));
/* a sample of the transmit audio; a whole frame goes to the encoder */
void dv_enc_put(struct dv_enc *e, int16_t s);
/* an encoded frame back into out (n bytes); 0 none ready */
int dv_enc_get(struct dv_enc *e, uint8_t *out, int n);
/* frames handed over and not taken back yet: the end must wait for them */
int dv_enc_waiting(const struct dv_enc *e);
/* the encoder task's part: every frame handed over, encoded */
void dv_enc_work(struct dv_enc *e);

#endif
