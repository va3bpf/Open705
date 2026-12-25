/* The MEMORY page: see memory_ui.h. */
#include "FreeRTOS.h"
#include "task.h"
#include "entry.h"
#include "lib.h"
#include "memory.h"
#include "memory_ui.h"
#include "menu_ui.h"
#include "popup.h"
#include "radio.h"
#include "radio_ui.h"
#include "theme.h"

#define ROWS   4
#define SIDE_W 66                       /* the up / down / return column */
#define LIT    0x0E6A80                 /* the chosen row, as the menu lists' */

static const char *const mode_names[RADIO_MODES] = RADIO_MODE_NAMES;

static struct {
    lv_obj_t *root;
    int top_y, row_h, w;
    int group, sel, top;                /* the channel lit, the first shown */
    void (*exit)(void), (*done)(void);
    lv_obj_t *row[ROWS], *ch[ROWS], *freq[ROWS], *mode[ROWS], *name[ROWS], *menu[ROWS], *thumb;
    uint32_t seq;                       /* memory_seq() as drawn */
    int drawn_top, drawn_sel;
    int acting;                         /* the channel the MEMORY MENU is for */
    enum { ASK_NONE, ASK_WRITE, ASK_CLEAR } ask;
} m;

static void redraw(void)
{
    m.seq = 0;                          /* memory_seq() is never 0: all again */
}

/* ---- the MEMORY MENU and its question */

static void name_done(const char *text)
{
    struct memory_ch c;

    if (memory_get(m.group, m.acting, &c)) {
        lv_snprintf(c.name, sizeof c.name, "%s", text);
        memory_put(m.group, m.acting, &c);
    }
}

static void on_yes(lv_event_t *e)
{
    struct memory_ch c;

    (void)e;
    if (m.ask == ASK_WRITE) {
        if (radio_ui_mem_write(m.group, m.acting) < 0)
            menu_ui_note("Memory full");
    } else if (m.ask == ASK_CLEAR) {
        lv_memzero(&c, sizeof c);
        memory_put(m.group, m.acting, &c);
    }
    m.ask = ASK_NONE;
    ui_popup_close();
}

static void on_no(lv_event_t *e)
{
    (void)e;
    m.ask = ASK_NONE;
    ui_popup_close();
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, const char *text,
                        lv_event_cb_t cb)
{
    lv_obj_t *k = ui_box(parent, x, y, w, h), *l;

    ui_tile_style(k, UI_TILE_NORMAL);
    lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(k, cb, LV_EVENT_CLICKED, 0);
    l = ui_text(k, &ui_font_bold_18, UI_FG, text);
    lv_obj_center(l);
    return k;
}

static void ask_closed(void)
{
    m.ask = ASK_NONE;
}

/* "Write Memory?" YES NO, as stock's */
static void ask(int what)
{
    lv_obj_t *card = ui_popup_open(52, 70, 376, 150, what == ASK_WRITE ? "Write Memory?" : "Clear Memory?",
                                   ask_closed);

    m.ask = what;
    button(card, 120, 98, 116, 42, "YES", on_yes);
    /* NO where the card's return key is, as stock's: the key moved there
     * and a NO key of our own over it */
    ui_popup_place_return(246, 98, 116, 42);
    button(card, 246, 98, 116, 42, "NO", on_no);
}

enum { MM_NAME, MM_WRITE, MM_CLEAR, MM_N };

static void on_mm(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    struct memory_ch c;

    ui_popup_close();
    if (i == MM_NAME) {
        memory_get(m.group, m.acting, &c);
        ui_entry_open("MEMORY NAME", UI_ENTRY_CALL, c.name, MEMORY_NAME, name_done);
    } else {
        ask(i == MM_WRITE ? ASK_WRITE : ASK_CLEAR);
    }
}

/* the MEMORY MENU of channel @ch */
static void open_menu(int ch)
{
    struct memory_ch c;
    int written = memory_get(m.group, ch, &c), y = 30;
    lv_obj_t *card = ui_popup_open(40, 26, 400, 238, "MEMORY MENU", 0);
    char t[40];

    m.acting = ch;
    for (int i = 0; i < MM_N; i++) {
        lv_obj_t *k, *l;

        if (i != MM_WRITE && !written)
            continue;                   /* a blank channel: only written */
        k = ui_box(card, 10, y, 284, 58);
        ui_tile_style(k, UI_TILE_NORMAL);
        lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(k, on_mm, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        l = ui_text(k, &ui_font_bold_18, UI_FG,
                    i == MM_NAME ? "Edit Name" : i == MM_WRITE ? "Memory Write" : "Memory Clear");
        lv_obj_align(l, LV_ALIGN_TOP_LEFT, 12, i == MM_WRITE ? 4 : 17);
        if (i == MM_WRITE) {            /* what would be written: where the radio is */
            uint32_t hz = radio_want_hz ? radio_want_hz : radio.hz;
            int mode = radio_want_mode >= 0 ? radio_want_mode : radio.mode;

            lv_snprintf(t, sizeof t, "%lu.%03lu.%03lu  %s", (unsigned long)(hz / 1000000),
                        (unsigned long)(hz / 1000 % 1000), (unsigned long)(hz % 1000),
                        mode >= 0 && mode < RADIO_MODES ? mode_names[mode] : "");
            l = ui_text(k, &ui_font_semi_14, UI_DIM, t);
            lv_obj_align(l, LV_ALIGN_BOTTOM_RIGHT, -12, -5);
        }
        y += 64;
    }
}

/* ---- the page */

static void on_menu(lv_event_t *e)
{
    int r = (int)(intptr_t)lv_event_get_user_data(e);

    open_menu(m.top + r);
}

static void choose(int ch)
{
    if (radio_ui_mem_choose(m.group, ch)) {
        if (m.done)
            m.done();
    } else {
        menu_ui_note("BLANK");
    }
}

static void on_row(lv_event_t *e)
{
    int r = (int)(intptr_t)lv_event_get_user_data(e);

    m.sel = m.top + r;
    choose(m.sel);
}

static void move(int by)
{
    m.sel += by;
    if (m.sel < 0)
        m.sel = 0;
    if (m.sel >= MEMORY_CHANNELS)
        m.sel = MEMORY_CHANNELS - 1;
    m.top = m.sel / ROWS * ROWS;        /* a page of four at a time, as stock */
}

static void on_up(lv_event_t *e)
{
    (void)e;
    move(-ROWS);
}

static void on_down(lv_event_t *e)
{
    (void)e;
    move(ROWS);
}

static void on_return(lv_event_t *e)
{
    (void)e;
    if (m.exit)
        m.exit();
}

static lv_obj_t *side_key(int y, int h, lv_event_cb_t cb)
{
    lv_obj_t *k = ui_box(m.root, m.w + 6, y, SIDE_W - 10, h);

    ui_tile_style(k, UI_TILE_NORMAL);
    lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(k, cb, LV_EVENT_CLICKED, 0);
    return k;
}

/* the [=] key's three lines */
static void on_menu_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_draw_line_dsc_t d;

    lv_obj_get_coords(o, &a);
    lv_draw_line_dsc_init(&d);
    d.color = ui_c(UI_FG);
    d.width = 2;
    for (int i = 0; i < 3; i++) {
        d.p1.x = a.x1 + 8;
        d.p2.x = a.x2 - 8;
        d.p1.y = d.p2.y = a.y1 + 9 + i * 6;
        lv_draw_line(layer, &d);
    }
}

void memory_ui_build(lv_obj_t *root, int top, int group, int ch, void (*exit)(void),
                     void (*done)(void))
{
    char t[8];
    lv_obj_t *k, *l;

    lv_memzero(&m, sizeof m);
    m.root = root;
    m.top_y = top;
    m.group = group;
    m.exit = exit;
    m.done = done;
    m.w = LV_HOR_RES - SIDE_W;
    m.row_h = (LV_VER_RES - 23 - top) / ROWS;
    m.sel = ch >= 0 && ch < MEMORY_CHANNELS ? ch : 0;
    m.top = m.sel / ROWS * ROWS;
    lv_snprintf(t, sizeof t, "%02d:", group);  /* the group, at the title bar's left */
    l = ui_text(root, &ui_font_semi_14, UI_FG, t);
    lv_obj_set_pos(l, 10, (top - 16) / 2);
    for (int r = 0; r < ROWS; r++) {
        lv_obj_t *b = ui_box(root, 0, top + r * m.row_h, m.w, m.row_h);

        lv_obj_set_style_border_side(b, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_border_color(b, ui_c(UI_EDGE), 0);
        lv_obj_set_style_bg_color(b, ui_c(LIT), 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(b, on_row, LV_EVENT_CLICKED, (void *)(intptr_t)r);
        m.row[r] = b;
        m.ch[r] = ui_text(b, &ui_font_bold_18, UI_FG, "");
        lv_obj_set_pos(m.ch[r], 12, 6);
        m.freq[r] = ui_text(b, &ui_font_bold_18, UI_FG, "");
        lv_obj_align(m.freq[r], LV_ALIGN_TOP_RIGHT, -228, 6);
        m.mode[r] = ui_text(b, &ui_font_bold_18, UI_FG, "");
        lv_obj_set_pos(m.mode[r], 196, 6);
        m.name[r] = ui_text(b, &ui_font_semi_14, UI_FG, "");
        lv_obj_set_pos(m.name[r], 44, 32);
        k = m.menu[r] = ui_box(b, m.w - 46, (m.row_h - 30) / 2, 34, 30);
        ui_tile_style(k, UI_TILE_NORMAL);
        lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(k, on_menu, LV_EVENT_CLICKED, (void *)(intptr_t)r);
        lv_obj_add_event_cb(k, on_menu_draw, LV_EVENT_DRAW_MAIN_END, 0);
    }
    m.thumb = ui_box(root, m.w - 4, top, 3, 10);        /* where the page is in the group */
    lv_obj_set_style_bg_opa(m.thumb, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(m.thumb, ui_c(UI_DIM), 0);
    k = side_key(top + 4, 84, on_up);
    lv_obj_center(ui_text(k, &ui_font_bold_28, UI_FG, "\xE2\x96\xB2"));
    k = side_key(top + 94, 84, on_down);
    lv_obj_center(ui_text(k, &ui_font_bold_28, UI_FG, "\xE2\x96\xBC"));
    ui_return_icon(side_key(LV_VER_RES - 23 - 42, 38, on_return));
    m.drawn_top = m.drawn_sel = -1;
}

void memory_ui_update(void)
{
    char t[24];
    int pages = MEMORY_CHANNELS / ROWS, h = LV_VER_RES - 23 - m.top_y;

    if (!m.root || (m.seq == memory_seq() && m.drawn_top == m.top && m.drawn_sel == m.sel))
        return;
    m.seq = memory_seq();
    m.drawn_top = m.top;
    m.drawn_sel = m.sel;
    for (int r = 0; r < ROWS; r++) {
        struct memory_ch c;
        int ch = m.top + r, written = memory_get(m.group, ch, &c);
        uint32_t colour = written ? UI_FG : UI_DIM;

        lv_snprintf(t, sizeof t, "%02d", ch);
        lv_label_set_text(m.ch[r], t);
        if (written)
            lv_snprintf(t, sizeof t, "%lu.%03lu.%03lu", (unsigned long)(c.hz / 1000000),
                        (unsigned long)(c.hz / 1000 % 1000), (unsigned long)(c.hz % 1000));
        else
            lv_snprintf(t, sizeof t, "---.---.---");
        lv_label_set_text(m.freq[r], t);
        lv_obj_set_style_text_color(m.freq[r], ui_c(colour), 0);
        lv_label_set_text(m.mode[r], written ? mode_names[c.mode] : "------");
        lv_obj_set_style_text_color(m.mode[r], ui_c(colour), 0);
        lv_label_set_text(m.name[r], written ? c.name : "");
        lv_obj_set_style_bg_opa(m.row[r], ch == m.sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    lv_obj_set_height(m.thumb, h / pages);
    lv_obj_set_y(m.thumb, m.top_y + (m.top / ROWS) * h / pages);
}

void memory_ui_closed(void)
{
    m.root = 0;
    redraw();
}

void memory_ui_dial(int steps)
{
    move(steps);
}

void memory_ui_push(void)
{
    choose(m.sel);
}

const char *memory_ui_page(char *t, int size)
{
    lv_snprintf(t, size, "%d/%d", m.top / ROWS + 1, MEMORY_CHANNELS / ROWS);
    return t;
}
