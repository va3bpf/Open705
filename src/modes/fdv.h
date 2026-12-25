/* FreeDV on the ARM (fdv.c): the mode dv_fdv (modes.h), its state for the
 * screen.
 *
 * FreeDV is an audio modem on the upper sideband, not an FM mode: the
 * SHARC's SSB receiver sends its audio (8 kHz), and while transmitting
 * takes the modem's audio back for its USB modulator (src/dsp/armlink.h
 * rx_fdv). codec2 (third_party/codec2, LGPL-2.1, at tag 1.3.0, its last
 * with the voice modes) does the modem and the vocoder; fdv.c feeds it,
 * paces its speech to the speaker and sends the call sign in its text
 * channel (codec2's reliable_text, as freedv-gui). */
#ifndef FDV_H
#define FDV_H
#include <stdint.h>
#include "modes.h"
#include "radio.h"

/* the modes we have, in the order of the FIL popup (radio.h, settings.h fdv_mode) */
#define FDV_700D  RADIO_FDV_700D
#define FDV_700E  RADIO_FDV_700E
#define FDV_1600  RADIO_FDV_1600
#define FDV_MODES RADIO_FDV_MODES

/* what the screen shows (call_ui.c), written by the voc task */
struct fdv_status {
    int mode;                           /* FDV_* open now; -1 none */
    int sync;                           /* the modem in sync */
    int snr;                            /* dB, the modem's estimate (in sync) */
    char text[16];                      /* the last call sign received; "" none */
    uint32_t text_ms;                   /* when, ms (FreeRTOS's ticks) */
};
extern volatile struct fdv_status fdv_status;

struct fdv_stats {
    uint32_t rx_samples, rx_frames, speech, syncs, texts;
    uint32_t play_under;                /* the speech ran out while playing */
    uint32_t rx_max_us, tx_max_us;      /* the longest freedv_rx() / freedv_tx() */
    uint32_t tx_frames;
    int tx_peak;                        /* the modem's output peak (Q15) */
    int open_fail;
    char tx_text[10];                   /* what the text channel sends; "" nothing */
};
extern struct fdv_stats fdv_stats;

#endif
