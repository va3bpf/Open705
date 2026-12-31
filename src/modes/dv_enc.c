/* A transmitter's vocoder encoding, off the transmitter's own path (dv_enc.h). */
#include <string.h>
#include "dv_enc.h"

void (*dv_encode_soon)(void);
struct dv_enc *volatile dv_enc_now;
volatile int dv_enc_busy;

#define BARRIER() __asm__ volatile("" ::: "memory")

void dv_enc_reset(struct dv_enc *e, int (*frame)(const int16_t *, uint8_t *))
{
    e->frame = frame;
    e->nin = 0;
    e->in_wr = e->enc_n = e->out_rd = 0;
    e->dropped = 0;
    dv_enc_now = e;
}

void dv_enc_put(struct dv_enc *e, int16_t s)
{
    uint32_t slot = e->in_wr % DV_ENC_SLOTS;

    if (e->in_wr - e->out_rd >= DV_ENC_SLOTS) {     /* every slot busy: this frame lost */
        if (++e->nin == DV_ENC_N) {
            e->nin = 0;
            e->dropped++;
        }
        return;
    }
    e->pcm[slot][e->nin++] = s;
    if (e->nin < DV_ENC_N)
        return;
    e->nin = 0;
    BARRIER();                  /* the samples before the count */
    e->in_wr++;
    dv_enc_now = e;
    if (dv_encode_soon)
        dv_encode_soon();
    else
        dv_enc_work(e);
}

int dv_enc_get(struct dv_enc *e, uint8_t *out, int n)
{
    while (e->out_rd != e->enc_n) {
        uint32_t slot = e->out_rd % DV_ENC_SLOTS;
        int got = e->got[slot];

        BARRIER();              /* read before the slot is given back */
        if (got)
            memcpy(out, e->out[slot], (size_t)n);
        e->out_rd++;
        if (got)
            return 1;
    }
    return 0;
}

int dv_enc_waiting(const struct dv_enc *e)
{
    return e->in_wr != e->out_rd;
}

void dv_enc_work(struct dv_enc *e)
{
    while (e->enc_n != e->in_wr) {
        uint32_t slot = e->enc_n % DV_ENC_SLOTS;

        BARRIER();
        e->got[slot] = (uint8_t)(e->frame(e->pcm[slot], e->out[slot]) != 0);
        BARRIER();              /* the frame before the count */
        e->enc_n++;
    }
}
