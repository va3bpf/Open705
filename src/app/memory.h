/* The memory channels (memory.c), as stock's: 100 groups (00..99) of 100
 * channels (00..99) each. A channel holds a frequency, a mode and a name;
 * a group may have a name too.
 *
 * They live in RAM and in \IC-705\MEMORY.CSV on the card, a text file
 * that can be edited on a computer:
 *
 *   Group,CH,Name,Frequency,Mode
 *   00,,HF                          a group's name: CH empty
 *   00,00,40M FT8,7.074000,USB      a channel: the frequency in MHz
 *
 * Lines starting with '#' are comments. A field may be in double quotes
 * (a name with a comma in it). The radio writes the whole file again a
 * while after a channel changes on it (memory_poll); comments and lines
 * it did not understand are not kept.
 *
 * The GUI task reads and changes the channels; the remote task, the
 * card's owner, loads the file at start-up and writes it. */
#ifndef MEMORY_H
#define MEMORY_H

#include <stdint.h>

#define MEMORY_FILE     "MEMORY.CSV"
#define MEMORY_GROUPS   100
#define MEMORY_CHANNELS 100
#define MEMORY_NAME     16              /* the most characters of a name, as stock's */
#define MEMORY_MAX      1000            /* the most channels written (stock: 500) */

struct memory_ch {
    uint32_t hz;                        /* 0: the channel is blank */
    uint8_t mode;                       /* RADIO_* */
    char name[MEMORY_NAME + 1];
};

/* the GUI task */
int memory_get(int group, int ch, struct memory_ch *out);      /* 1 if written, else 0 (out blank) */
/* c->hz 0 clears it; -1 if it cannot be written (MEMORY_MAX written already) */
int memory_put(int group, int ch, const struct memory_ch *c);
void memory_group_name(int group, char *out, int size);         /* "" if none */
int memory_group_count(int group);      /* the channels written in it */
/* the next channel written in @group after @ch going up (@dir 1) or down
 * (-1), round the group; @ch itself if it is the only one; -1 if none */
int memory_next(int group, int ch, int dir);
uint32_t memory_seq(void);              /* changes with every change: redraw */
int memory_loaded(void);                /* 1 once the card was read (memory_load) */

/* the remote task */
void memory_load(void);                 /* once the card is open */
void memory_poll(void);                 /* a while after a change: the file written */
void memory_flush(void);                /* switching off: a change not written yet, now */

/* for the tests: the file's text from the channels, and the channels from a
 * text (replacing them all); the length, or -1 if @size is too small */
int memory_to_text(char *out, int size);
void memory_from_text(char *text);

#endif
