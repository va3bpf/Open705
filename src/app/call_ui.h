/* Who is calling, on the main screen, and the RX HISTORY pages
 * (call_ui.c), in the digital voice modes.
 *
 * The CALL setting (the FUNC popup, kept in SETTINGS.BIN) says how a call
 * being received shows:
 *
 *   OFF   not at all (the default): the screen as it was
 *   LINE  one row, as stock's D-STAR "RX:" line, right of the S-meter
 *         (the scope enlarged: where the small frequency was, moved up
 *         as stock's; call_ui.c):
 *           RX: BD4ABC  Wang Wei  TG 46001  0:12
 *   CARD  a card over the top of the scope: the callsign large, the
 *         name and place from the ID database (ids.c), where the call
 *         goes, how long it has lasted, the slot, colour code or NAC
 *
 * either while the call lasts and a few seconds after. A touch on either
 * opens the RX HISTORY: the last calls (call_log.c), recorded whatever the
 * setting, a page of seven; a call's details on a page of its own. */
#ifndef CALL_UI_H
#define CALL_UI_H

#include <stdint.h>
#include "input.h"
#include "lvgl.h"

enum { CALL_SHOW_OFF, CALL_SHOW_LINE, CALL_SHOW_CARD, CALL_SHOW_N };

/* after the layout built @screen: the line in "call_row" or, the scope
 * enlarged, "call_row_x" (what makes room for it there: "tags" hidden,
 * "freq_line" up), the card over the top of "scope" */
void call_ui_attach(lv_obj_t *screen);

/* often (radio_ui_update): the radio on @hz, in a digital voice mode
 * (@dv), the S-meter at @sig_db dB over S9 (-128: none) */
void call_ui_update(uint32_t hz, int dv, int sig_db);

int call_ui_show(void);                 /* CALL_SHOW_* */
void call_ui_set_show(int show);
const char *call_ui_show_name(int show);        /* "OFF", "LINE", "CARD" */

/* after call_ui_update(): in FreeDV (@on) the line shows the modem's
 * state whatever CALL says (but a card on show), in place of the caller:
 *   RX: VA3BPF  SYNC  SNR 6 dB   (the call sign its text channel brought)
 * while in sync and a few seconds after; SYNC green in sync, dim after;
 * the call sign: the last, for a minute */
void call_ui_fdv(int on);

void call_ui_history_open(void);
/* the keys and dials while a history page is open: 1 if taken */
int call_ui_input(const struct input_event *e);

#endif
