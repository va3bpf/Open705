/* The VFO/MEMORY popup (vm_popup.c), opened by a touch on the VFO / memory
 * channel at the main screen's right, as stock's:
 *
 *   VFO/MEMORY                                  20M  14.100.000
 *   [ VFO ][ MEMO ][ CALL ]      [ GROUP ][ A/B  ]
 *   [ MW  ][M-CLR ][SELECT][M>VFO][return]
 *
 * at the bottom of the screen, over the scope, so the frequency and the
 * channel stay in sight. VFO or MEMO is lit, whichever the radio is on.
 * A touch calls back with the key; MW, M-CLR and A/B also have a hold
 * (stock's: MW and M-CLR act only when held; A/B held is A=B), which calls
 * back with @held 1 instead, and then not the touch at the release. Keys
 * that do nothing now are dim. The popup stays open until the return key,
 * a touch outside it, or EXIT. */
#ifndef UI_VM_POPUP_H
#define UI_VM_POPUP_H

#include <stdbool.h>
#include "lvgl.h"

enum ui_vm_key {
    UI_VM_VFO, UI_VM_MEMO, UI_VM_CALL, UI_VM_GROUP, UI_VM_AB,
    UI_VM_MW, UI_VM_MCLR, UI_VM_SELECT, UI_VM_MVFO, UI_VM_KEYS,
};

struct ui_vm_state {
    bool memo;                          /* on a memory channel: MEMO lit, else VFO */
    bool enabled[UI_VM_KEYS];
    char where[32];                     /* at the title's right: band and frequency */
};

void ui_vm_popup_open(const struct ui_vm_state *st,
                      void (*tapped)(enum ui_vm_key k, int held));
/* if it is still open; restyles only what changed, so it may be called at
 * every update */
void ui_vm_popup_set(const struct ui_vm_state *st);
bool ui_vm_popup_is_open(void);

#endif
