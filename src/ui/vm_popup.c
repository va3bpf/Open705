/* The VFO/MEMORY popup: see vm_popup.h. Its keys are the popups' tiles;
 * the return key takes the last place of the second row, as stock's. */
#include "vm_popup.h"
#include "popup.h"
#include "theme.h"
#include <string.h>

#define X     8
#define W     464
#define KEY_W 84
#define KEY_H 42
#define GAP   6
#define TOP   30                        /* under the title */
#define H     (TOP + 2 * KEY_H + GAP + 10)

static const char *const names[UI_VM_KEYS] = {
    "VFO", "MEMO", "CALL", "GROUP", "A/B", "MW", "M-CLR", "SELECT", "M\xE2\x86\x92VFO",
};
/* each key's column and row (the gap after CALL as stock's) */
static const unsigned char col[UI_VM_KEYS] = { 0, 1, 2, 3, 4, 0, 1, 2, 3 };
static const unsigned char row[UI_VM_KEYS] = { 0, 0, 0, 0, 0, 1, 1, 1, 1 };
static const bool holds[UI_VM_KEYS] = { [UI_VM_AB] = true, [UI_VM_MW] = true, [UI_VM_MCLR] = true };

static struct {
    bool open;
    lv_obj_t *key[UI_VM_KEYS], *text[UI_VM_KEYS], *where;
    struct ui_vm_state shown;           /* what the keys and the title show */
    bool enabled[UI_VM_KEYS];
    bool held;                          /* this press was a hold */
    void (*cb)(enum ui_vm_key k, int held);
} p;

static void closed(void)
{
    p.open = false;
    p.cb = 0;
}

static int key_of(lv_event_t *e)
{
    return (int)(intptr_t)lv_event_get_user_data(e);
}

static void on_press(lv_event_t *e)
{
    (void)e;
    p.held = false;
}

static void on_long(lv_event_t *e)
{
    int k = key_of(e);

    if (holds[k] && p.enabled[k] && p.cb) {
        p.held = true;
        p.cb((enum ui_vm_key)k, 1);
    }
}

static void on_click(lv_event_t *e)
{
    int k = key_of(e);

    if (!p.held && p.enabled[k] && p.cb)
        p.cb((enum ui_vm_key)k, 0);
}

static int key_x(int k)
{
    return 10 + col[k] * (KEY_W + GAP);
}

static void restyle(const struct ui_vm_state *st)
{
    for (int k = 0; k < UI_VM_KEYS; k++) {
        bool lit = (k == UI_VM_VFO && !st->memo) || (k == UI_VM_MEMO && st->memo);

        p.enabled[k] = st->enabled[k];
        ui_tile_style(p.key[k], !st->enabled[k] ? UI_TILE_OFF : lit ? UI_TILE_CYAN : UI_TILE_NORMAL);
        lv_obj_set_style_text_color(p.text[k], ui_c(st->enabled[k] ? UI_FG : UI_FAINT), 0);
    }
}

void ui_vm_popup_set(const struct ui_vm_state *st)
{
    if (!p.open)
        return;
    if (strcmp(st->where, p.shown.where))
        lv_label_set_text(p.where, st->where);
    if (st->memo != p.shown.memo || memcmp(st->enabled, p.shown.enabled, sizeof st->enabled))
        restyle(st);
    p.shown = *st;
}

void ui_vm_popup_open(const struct ui_vm_state *st,
                      void (*tapped)(enum ui_vm_key k, int held))
{
    lv_obj_t *card = ui_popup_open(X, 268 - H, W, H, "VFO/MEMORY", closed);

    p.open = true;
    p.cb = tapped;
    p.where = ui_text(card, &ui_font_semi_14, UI_DIM, st->where);
    lv_obj_align(p.where, LV_ALIGN_TOP_RIGHT, -12, 8);
    for (int k = 0; k < UI_VM_KEYS; k++) {
        lv_obj_t *t = ui_box(card, key_x(k), TOP + row[k] * (KEY_H + GAP), KEY_W, KEY_H);

        lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(t, on_press, LV_EVENT_PRESSED, (void *)(intptr_t)k);
        lv_obj_add_event_cb(t, on_long, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)k);
        lv_obj_add_event_cb(t, on_click, LV_EVENT_CLICKED, (void *)(intptr_t)k);
        p.key[k] = t;
        p.text[k] = ui_text(t, &ui_font_bold_16, UI_FG, names[k]);
        lv_obj_center(p.text[k]);
    }
    /* the return key in the second row's last place */
    ui_popup_place_return(10 + 4 * (KEY_W + GAP), TOP + KEY_H + GAP, KEY_W, KEY_H);
    restyle(st);
    p.shown = *st;
}

bool ui_vm_popup_is_open(void)
{
    return p.open;
}
