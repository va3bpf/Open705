/* The MEMORY page (memory_ui.c): a group's 100 channels, from MENU >
 * MEMORY's group list (menu_ui.c), laid out as stock's:
 *
 *   00:                         MEMORY                         25/25
 *   96   ---.---.---  ------                          [=]   [ up ]
 *   97   ---.---.---  ------                          [=]
 *   98   ---.---.---  ------                          [=]   [down]
 *   99      7.050.000  LSB                            [=]
 *        HOME                                               [ret ]
 *
 * Four channels a page, the one chosen lit; the MAIN dial and the arrows
 * move through them. A touch on a row chooses that channel (radio_ui.h
 * radio_ui_mem_choose) and closes the menu. The [=] key opens the MEMORY
 * MENU for its channel: Edit Name and Memory Clear when it is written,
 * Memory Write (the radio's frequency and mode, shown) always; writing
 * and clearing ask first (YES / NO). */
#ifndef MEMORY_UI_H
#define MEMORY_UI_H

#include "lvgl.h"

/* the page's contents in @root (under its title bar, @top high), the
 * channels of @group, the page with @ch first shown; @exit: the return
 * key (back to the groups), @done: a channel chosen (the menu closes) */
void memory_ui_build(lv_obj_t *root, int top, int group, int ch, void (*exit)(void),
                     void (*done)(void));
void memory_ui_update(void);            /* often, while it is open */
void memory_ui_closed(void);            /* @root deleted */
void memory_ui_dial(int steps);         /* the MAIN dial: the channel lit */
void memory_ui_push(void);              /* MULTI pushed: the lit one chosen, as a touch */
const char *memory_ui_page(char *t, int size);  /* "25/25", for the title bar */

#endif
