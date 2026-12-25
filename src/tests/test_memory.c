/* memory.c: MEMORY.CSV's text both ways, and through fat.c on a FAT16 card
 * image in RAM */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "host.h"
#include "../fs/fat.c"
#include "../app/memory.c"

static uint8_t image[16 << 20];
static uint8_t zeros[64 * 512] __attribute__((aligned(4)));
static char buf[4096];

/* @needle somewhere in @s: where, else 0 */
static const char *has(const char *s, const char *needle)
{
    unsigned n = strlen(needle);

    for (; *s; s++)
        if (!strncmp(s, needle, n))
            return s;
    return 0;
}

static void make_card(void)
{
    uint32_t cluster, size;
    FILE *fp;

    if (system("rm -f mem.img; mkfs.vfat -C -F 16 mem.img 16384 >/dev/null") ||
        !(fp = fopen("mem.img", "rb"))) {
        CHECK(!"mkfs.vfat made an image");
        exit(1);
    }
    CHECK_EQ(fread(image, 1, sizeof image, fp), sizeof image);
    fclose(fp);
    host_card(image, sizeof image);
    CHECK_EQ(fat_mount(), 0);
    CHECK(v.spc * 512 <= sizeof zeros);
    CHECK_EQ(fat_write(0, "IC-705", zeros, 512 * v.spc, 0x5B87, 0), 0);
    for (uint32_t i = 0; i < v.root_sectors * 512; i += 32) {
        uint8_t *e = image + v.root_lba * 512 + i;

        if (!memcmp(e, "IC-705     ", 11)) {
            e[11] = 0x10;
            e[28] = e[29] = e[30] = e[31] = 0;
        }
    }
    cache_valid = 0;
    CHECK_EQ(fat_find_in(0, "IC-705", 1, &cluster, &size), 0);
    ic705_dir = cluster;
}

static void put(int g, int c, uint32_t hz, int mode, const char *name)
{
    struct memory_ch m;

    memset(&m, 0, sizeof m);
    m.hz = hz;
    m.mode = (uint8_t)mode;
    format(m.name, sizeof m.name, "%s", name);
    memory_put(g, c, &m);
}

static void test_parse(void)
{
    struct memory_ch m;
    char t[] =
        "# a comment\r\n"
        "Group,CH,Name,Frequency,Mode\r\n"
        "00,,HF\r\n"
        "00,00,40M FT8,7.074000,USB\r\n"
        "0,5, Calling ,145.5,fm\n"            /* one digit, spaces, lower case */
        "01,99,\"Repeater, north\",438.725,DV\n"
        "02,03,\"say \"\"hi\"\"\",14.2,CW-R\n"
        "03,04,too long a name for a channel,7.1,LSB\n"
        "99,99,,0.5,AM\n"
        "04,100,bad channel,7.1,USB\n"        /* skipped: */
        "04,01,bad mode,7.1,SSB\n"
        "04,02,bad frequency,7.1.2,USB\n"
        "04,03,short\n"
        "\n";

    memory_from_text(t);
    CHECK_EQ(memory_get(0, 0, &m), 1);
    CHECK_EQ(m.hz, 7074000);
    CHECK_EQ(m.mode, RADIO_USB);
    CHECK_STR(m.name, "40M FT8");
    CHECK_EQ(memory_get(0, 5, &m), 1);
    CHECK_EQ(m.hz, 145500000);
    CHECK_EQ(m.mode, RADIO_FM);
    CHECK_STR(m.name, "Calling");
    CHECK_EQ(memory_get(1, 99, &m), 1);
    CHECK_EQ(m.hz, 438725000);
    CHECK_EQ(m.mode, RADIO_DV);
    CHECK_STR(m.name, "Repeater, north");
    CHECK_EQ(memory_get(2, 3, &m), 1);
    CHECK_STR(m.name, "say \"hi\"");
    CHECK_EQ(m.mode, RADIO_CWR);
    CHECK_EQ(memory_get(3, 4, &m), 1);
    CHECK_STR(m.name, "too long a name");       /* 16 characters, the space at the end off */
    CHECK_EQ(memory_get(99, 99, &m), 1);
    CHECK_EQ(m.hz, 500000);
    CHECK_EQ(memory_group_count(4), 0);
    CHECK_EQ(memory_get(0, 1, &m), 0);
    CHECK_EQ(m.hz, 0);
    memory_group_name(0, buf, sizeof buf);
    CHECK_STR(buf, "HF");
    memory_group_name(1, buf, sizeof buf);
    CHECK_STR(buf, "");
    CHECK_EQ(memory_group_count(0), 2);
}

static void test_next(void)
{
    char t[] = "05,10,a,7.1,LSB\n05,40,b,7.2,LSB\n06,07,c,7.3,LSB\n";

    memory_from_text(t);
    CHECK_EQ(memory_next(5, 10, 1), 40);
    CHECK_EQ(memory_next(5, 40, 1), 10);        /* round the group */
    CHECK_EQ(memory_next(5, 10, -1), 40);
    CHECK_EQ(memory_next(5, 20, -1), 10);
    CHECK_EQ(memory_next(6, 7, 1), 7);          /* the only one */
    CHECK_EQ(memory_next(7, 0, 1), -1);         /* none */
    CHECK_EQ(memory_next(5, -1, 1), 10);        /* from none: the first */
}

/* written, read back: the same channels */
static void test_round_trip(void)
{
    struct memory_ch m;
    char t[] = "07,,\"Group, one\"\n";
    int n;

    memory_from_text(t);
    put(7, 1, 1840000, RADIO_LSB, "160M");
    put(7, 2, 50313000, RADIO_USB, "6M, \"FT8\"");
    put(7, 3, 118100000, RADIO_AM, "");
    put(7, 4, 7000000, RADIO_CW, "gone");
    put(7, 4, 0, 0, "");                        /* cleared */
    n = memory_to_text(buf, sizeof buf);
    CHECK(n > 0);
    CHECK(has(buf, "07,,\"Group, one\"\r\n") != 0);
    CHECK(has(buf, "07,01,160M,1.840000,LSB\r\n") != 0);
    CHECK(has(buf, "07,02,\"6M, \"\"FT8\"\"\",50.313000,USB\r\n") != 0);
    CHECK(has(buf, "07,03,,118.100000,AM\r\n") != 0);
    CHECK(has(buf, "07,04") == 0);
    CHECK_EQ(memory_to_text(buf, 100), -1);     /* no room */

    n = memory_to_text(buf, sizeof buf);
    memory_from_text(buf);
    CHECK_EQ(memory_group_count(7), 3);
    CHECK_EQ(memory_get(7, 2, &m), 1);
    CHECK_STR(m.name, "6M, \"FT8\"");
    CHECK_EQ(m.hz, 50313000);
    memory_group_name(7, buf, sizeof buf);
    CHECK_STR(buf, "Group, one");
}

/* MEMORY_MAX channels at most; clearing one makes room again */
static void test_full(void)
{
    struct memory_ch m;
    char t[] = "";

    memory_from_text(t);
    memset(&m, 0, sizeof m);
    m.mode = RADIO_FM;
    for (int i = 0; i < MEMORY_MAX; i++) {
        m.hz = 144000000 + (uint32_t)i * 12500;
        CHECK_EQ(memory_put(i / MEMORY_CHANNELS, i % MEMORY_CHANNELS, &m), 0);
    }
    m.hz = 7000000;
    CHECK_EQ(memory_put(99, 99, &m), -1);
    CHECK_EQ(memory_put(0, 5, &m), 0);          /* written over: no new room needed */
    CHECK_EQ(memory_get(0, 5, &m), 1);
    CHECK_EQ(m.hz, 7000000);
    m.hz = 0;
    CHECK_EQ(memory_put(3, 3, &m), 0);          /* cleared */
    m.hz = 7000000;
    CHECK_EQ(memory_put(99, 99, &m), 0);
    CHECK_EQ(memory_get(9, 99, &m), 1);         /* the order kept */
    CHECK_EQ(m.hz, 144000000 + 999u * 12500);
    CHECK_EQ(memory_next(3, 2, 1), 4);
}

/* through the card: written a while after a change, read at the next start */
static void test_card(void)
{
    struct memory_ch m;
    uint32_t cluster, size;
    char t[] = "";

    memory_from_text(t);
    mem_loaded = mem_dirty = 0;
    memory_load();                              /* no file: none */
    CHECK_EQ(memory_group_count(0), 0);
    host_rtos_ticks = 1000;
    put(0, 0, 7074000, RADIO_USB, "FT8");
    memory_poll();
    CHECK(fat_find_in(ic705_dir, MEMORY_FILE, 0, &cluster, &size) != 0);  /* not yet */
    host_rtos_ticks += SAVE_DELAY;
    memory_poll();
    CHECK_EQ(fat_find_in(ic705_dir, MEMORY_FILE, 0, &cluster, &size), 0);
    CHECK_EQ(mem_dirty, 0);

    memory_from_text(t);                        /* as after a restart */
    memory_load();
    CHECK_EQ(memory_get(0, 0, &m), 1);
    CHECK_EQ(m.hz, 7074000);
    CHECK_STR(m.name, "FT8");
}

int main(void)
{
    test_parse();
    test_next();
    test_round_trip();
    test_full();
    make_card();
    test_card();
    return check_done("test_memory");
}
