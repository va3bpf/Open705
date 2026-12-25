/* The memory channels: see memory.h. */
#define LOG_TAG "mem"
#include "FreeRTOS.h"
#include "task.h"
#include "errors.h"
#include "fat.h"
#include "lib.h"
#include "log.h"
#include "memory.h"
#include "radio.h"
#include "remote.h"

#define DATE       0x5B87               /* as SETTINGS.BIN's: no clock for files yet */
#define SAVE_DELAY pdMS_TO_TICKS(3000)  /* a few changes in a row: one write */

/* the channels written, in order of group and channel (blank ones are
 * not kept: RAM is short) */
static struct slot {
    uint8_t group, ch;
    struct memory_ch c;
} slots[MEMORY_MAX];
static int n_slots;
static char group_names[MEMORY_GROUPS][MEMORY_NAME + 1];
static uint32_t mem_seq = 1;
static int mem_dirty;                   /* changed since the file was written */
static TickType_t mem_changed;
static int mem_loaded;                  /* the card was read: writing may begin */
static int mem_unread;                  /* the file is there but was not read: never written over */

/* The file, read or being written: a line is 60 bytes at most (a name all
 * quotes), a group's name 40; room for every channel there can be */
static char mem_text[MEMORY_MAX * 60 + MEMORY_GROUPS * 40 + 1024] __attribute__((aligned(4)));

static const char *const mode_names[RADIO_MODES] = RADIO_MODE_NAMES;

static int good(int group, int ch)
{
    return group >= 0 && group < MEMORY_GROUPS && ch >= 0 && ch < MEMORY_CHANNELS;
}

/* @name kept to what a name may hold: printable ASCII, MEMORY_NAME at most,
 * no spaces at its ends */
static void name_copy(char *to, const char *from)
{
    int n = 0;

    while (*from == ' ')
        from++;
    for (; *from && n < MEMORY_NAME; from++)
        if (*from >= ' ' && *from <= '~')
            to[n++] = *from;
    while (n > 0 && to[n - 1] == ' ')
        n--;
    to[n] = 0;
}

/* channel @ch of @group's place in slots[]: its index if it is written,
 * else -1 and *@at where it would go */
static int find(int group, int ch, int *at)
{
    int key = group * MEMORY_CHANNELS + ch, lo = 0, hi = n_slots;

    while (lo < hi) {
        int mid = (lo + hi) / 2, k = slots[mid].group * MEMORY_CHANNELS + slots[mid].ch;

        if (k == key)
            return *at = mid;
        if (k < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    *at = lo;
    return -1;
}

/* @v (hz 0: blank) into channel @ch of @group; -1 if there is no room */
static int store(int group, int ch, const struct memory_ch *v)
{
    int at, i = find(group, ch, &at);

    if (i >= 0 && !v->hz) {             /* cleared */
        memmove(&slots[i], &slots[i + 1], (n_slots - i - 1) * sizeof slots[0]);
        n_slots--;
    } else if (i >= 0) {
        slots[i].c = *v;
    } else if (v->hz) {
        if (n_slots >= MEMORY_MAX)
            return -1;
        memmove(&slots[at + 1], &slots[at], (n_slots - at) * sizeof slots[0]);
        slots[at].group = (uint8_t)group;
        slots[at].ch = (uint8_t)ch;
        slots[at].c = *v;
        n_slots++;
    }
    return 0;
}

/* ------------------------------------------------------------ the GUI task's */

int memory_get(int group, int ch, struct memory_ch *out)
{
    int at, i;

    memset(out, 0, sizeof *out);
    if (!good(group, ch))
        return 0;
    taskENTER_CRITICAL();
    if ((i = find(group, ch, &at)) >= 0)
        *out = slots[i].c;
    taskEXIT_CRITICAL();
    return i >= 0;
}

int memory_put(int group, int ch, const struct memory_ch *c)
{
    struct memory_ch v;
    int r;

    if (!good(group, ch))
        return -1;
    memset(&v, 0, sizeof v);
    if (c->hz && c->mode < RADIO_MODES) {
        v.hz = c->hz;
        v.mode = c->mode;
        name_copy(v.name, c->name);
    }
    taskENTER_CRITICAL();
    if ((r = store(group, ch, &v)) == 0) {
        mem_seq++;
        mem_dirty = 1;
        mem_changed = xTaskGetTickCount();
    }
    taskEXIT_CRITICAL();
    return r;
}

void memory_group_name(int group, char *out, int size)
{
    if (size <= 0)
        return;
    out[0] = 0;
    if (group < 0 || group >= MEMORY_GROUPS)
        return;
    taskENTER_CRITICAL();
    format(out, size, "%s", group_names[group]);
    taskEXIT_CRITICAL();
}

int memory_group_count(int group)
{
    int n = 0;

    for (int i = 0; i < n_slots; i++)
        n += slots[i].group == group;
    return n;
}

int memory_next(int group, int ch, int dir)
{
    int at;

    if (group < 0 || group >= MEMORY_GROUPS)
        return -1;
    if (ch < 0 || ch >= MEMORY_CHANNELS)
        ch = dir > 0 ? MEMORY_CHANNELS - 1 : 0;
    for (int i = 1; i <= MEMORY_CHANNELS; i++) {
        int c = ((ch + (dir > 0 ? i : -i)) % MEMORY_CHANNELS + MEMORY_CHANNELS) % MEMORY_CHANNELS;

        if (find(group, c, &at) >= 0)
            return c;
    }
    return -1;
}

uint32_t memory_seq(void)
{
    return mem_seq;
}

int memory_loaded(void)
{
    return mem_loaded;
}

/* ------------------------------------------------------------ the file */

/* a field for the file: in double quotes if it holds a comma or a quote
 * (each quote doubled) */
static int put_field(char *out, int size, const char *s)
{
    int n = 0, quote = strchr(s, ',') || strchr(s, '"');

    if (quote && n < size)
        out[n++] = '"';
    for (; *s && n < size; s++) {
        if (*s == '"' && n < size)
            out[n++] = '"';
        if (n < size)
            out[n++] = *s;
    }
    if (quote && n < size)
        out[n++] = '"';
    return n;
}

int memory_to_text(char *out, int size)
{
    int n;

    n = format(out, size,
               "# Open705 memory channels (MENU > MEMORY): a line a channel.\r\n"
               "# Group and CH 00..99; Frequency in MHz; Mode one of LSB USB CW CW-R RTTY AM\r\n"
               "# FM WFM DV DMR YSF P25 M17 NXDN-N NXDN FreeDV. A line with CH empty names\r\n"
               "# the group. The radio writes this file again when a channel changes on it.\r\n"
               "Group,CH,Name,Frequency,Mode\r\n");
    for (int g = 0; g < MEMORY_GROUPS; g++) {
        if (group_names[g][0] && n < size) {
            n += format(out + n, size - n, "%02d,,", g);
            if (n < size)
                n += put_field(out + n, size - n, group_names[g]);
            if (n < size)
                n += format(out + n, size - n, "\r\n");
        }
        for (int i = 0; i < n_slots; i++) {
            const struct memory_ch *m = &slots[i].c;

            if (slots[i].group != g || n >= size)
                continue;
            n += format(out + n, size - n, "%02d,%02d,", g, slots[i].ch);
            if (n < size)
                n += put_field(out + n, size - n, m->name);
            if (n < size)
                n += format(out + n, size - n, ",%lu.%06lu,%s\r\n", (unsigned long)(m->hz / 1000000),
                            (unsigned long)(m->hz % 1000000), mode_names[m->mode]);
        }
    }
    return n < size ? n : -1;
}

/* the next field of a line at *@p, ended there (quotes taken off); *@p
 * moves past its comma. 0 at the line's end. */
static char *next_field(char **p)
{
    char *s = *p, *f, *to;

    if (!s)
        return 0;
    if (*s == '"') {                    /* "a ""quoted"", one" */
        f = to = ++s;
        for (; *s; s++) {
            if (*s == '"' && s[1] == '"')
                *to++ = *s++;
            else if (*s == '"')
                break;
            else
                *to++ = *s;
        }
        if (*s == '"')
            s++;
        while (*s && *s != ',')
            s++;
        *p = *s == ',' ? s + 1 : 0;
        *to = 0;
        return f;
    }
    f = s;
    while (*s && *s != ',')
        s++;
    *p = *s == ',' ? s + 1 : 0;
    *s = 0;
    return f;
}

static char *trim(char *s)
{
    char *e;

    while (*s == ' ' || *s == '\t')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
        *--e = 0;
    return s;
}

/* "00".."99": the number, else -1 (empty: -2) */
static int number(const char *s)
{
    int v = 0, n = 0;

    if (!*s)
        return -2;
    for (; *s >= '0' && *s <= '9' && n < 3; s++, n++)
        v = v * 10 + (*s - '0');
    return *s || v > 99 ? -1 : v;
}

/* "7.074", "7.074000", "145": MHz to Hz; 0 if not a frequency */
static uint32_t mhz(const char *s)
{
    uint32_t whole = 0, frac = 0, scale = 1000000;
    int digits = 0;

    for (; *s >= '0' && *s <= '9'; s++, digits++)
        if (whole > 9999)
            return 0;
        else
            whole = whole * 10 + (uint32_t)(*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++)
            if (scale > 1)
                scale /= 10, frac += (uint32_t)(*s - '0') * scale;
    if (*s || !digits || whole > 4000)
        return 0;
    return whole * 1000000 + frac;
}

static int mode_of(const char *s)
{
    for (int m = 0; m < RADIO_MODES; m++) {
        const char *a = mode_names[m], *b = s;

        while (*a && (*a == *b || (*a >= 'A' && *a <= 'Z' && *a + 32 == *b) ||
                      (*a >= 'a' && *a <= 'z' && *a - 32 == *b)))
            a++, b++;
        if (!*a && !*b)
            return m;
    }
    return -1;
}

void memory_from_text(char *p)
{
    int line = 0, bad = 0, full = 0;

    n_slots = 0;
    memset(group_names, 0, sizeof group_names);
    while (*p) {
        char *l = p, *end, *f[5];
        int g, c, mode, n = 0;
        uint32_t hz;

        while (*p && *p != '\n')
            p++;
        end = p;
        if (*p)
            p++;
        if (end > l && end[-1] == '\r')
            end--;
        *end = 0;
        line++;
        l = trim(l);
        if (!*l || *l == '#' || !strncmp(l, "Group", 5))
            continue;
        for (char *q = l; n < 5 && (f[n] = next_field(&q)); n++)
            f[n] = trim(f[n]);
        g = n >= 2 ? number(f[0]) : -1;
        c = n >= 2 ? number(f[1]) : -1;
        if (g >= 0 && c == -2) {        /* the group's name */
            name_copy(group_names[g], n >= 3 ? f[2] : "");
            continue;
        }
        hz = n >= 5 ? mhz(f[3]) : 0;
        mode = n >= 5 ? mode_of(f[4]) : -1;
        if (g < 0 || c < 0 || !hz || mode < 0) {
            if (bad++ < 3)
                LOGW("%s line %d: not a channel", MEMORY_FILE, line);
            continue;
        }
        {
            struct memory_ch v;

            memset(&v, 0, sizeof v);
            v.hz = hz;
            v.mode = (uint8_t)mode;
            name_copy(v.name, f[2]);
            if (store(g, c, &v) < 0)
                full++;
        }
    }
    mem_seq++;
    LOGI("%s: %d channels%s", MEMORY_FILE, n_slots, bad ? ", lines skipped" : "");
    if (full)
        LOGW("%s: %d channels past the %d there is room for, left out", MEMORY_FILE, full, MEMORY_MAX);
}

/* ------------------------------------------------------------ the remote task's */

void memory_load(void)
{
    uint32_t cluster, size;

    if (!ic705_dir || fat_find_in(ic705_dir, MEMORY_FILE, 0, &cluster, &size)) {
        LOGI("no %s: no memory channels yet", MEMORY_FILE);
    } else if (size >= sizeof mem_text || fat_load(cluster, size, (uint8_t *)mem_text, sizeof mem_text)) {
        LOGW("%s: too big or not readable; not written over", MEMORY_FILE);
        mem_unread = 1;
    } else {
        mem_text[size] = 0;
        vTaskSuspendAll();              /* the GUI task does not see it half made */
        memory_from_text(mem_text);
        xTaskResumeAll();
    }
    mem_loaded = 1;
}

static void save(int now)
{
    int n, r;

    if (!mem_loaded || mem_unread || !mem_dirty || !ic705_dir ||
        (!now && xTaskGetTickCount() - mem_changed < SAVE_DELAY))
        return;
    vTaskSuspendAll();                  /* the channels as they are, none half changed */
    mem_dirty = 0;                      /* a change from here on writes again */
    n = memory_to_text(mem_text, sizeof mem_text);
    xTaskResumeAll();
    if (n < 0) {
        LOGW("%s not written: too long", MEMORY_FILE);
        return;
    }
    if ((r = fat_write(ic705_dir, MEMORY_FILE, (const uint8_t *)mem_text, (uint32_t)n, DATE, 0))) {
        LOGW("%s not written: %s", MEMORY_FILE, error_name(r));
        taskENTER_CRITICAL();
        mem_dirty = 1;                  /* again in a while */
        mem_changed = xTaskGetTickCount();
        taskEXIT_CRITICAL();
    }
}

void memory_poll(void)
{
    save(0);
}

void memory_flush(void)
{
    save(1);
}
