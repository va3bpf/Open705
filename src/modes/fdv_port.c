/* What codec2 (third_party/codec2, FreeDV's modems and vocoders; fdv.c)
 * needs from a C library that the program does not otherwise have.
 *
 * The program is built without one (-nostdlib, lib/lib.c has the string
 * functions). codec2 also takes:
 *   - the maths (sinf, expf, cabsf, ...): newlib's libm, linked as it is
 *     (src/Makefile);
 *   - malloc, calloc, free, and codec2_malloc, codec2_calloc, codec2_free,
 *     which it calls built with __EMBEDDED__: FreeRTOS's heap (heap_4). freedv_open()
 *     takes up to about 220 KB (700D), and 700D's and 700E's LDPC decoder
 *     and the 700C encoder take and give back a few blocks every frame,
 *     so it has to be a real allocator, not a bump;
 *   - assert(), and fprintf() / fwrite() to stderr for its messages: an
 *     assert is logged and the task stops there (codec2 asserts only on
 *     a bug or a failed allocation); the messages are dropped;
 *   - newlib's errno and _impure_ptr (stderr is _impure_ptr->_stderr):
 *     a zeroed reent structure, never written through;
 *   - newlib's ctype table, _ctype_ (reliable_text's toupper(), isalnum()):
 *     ASCII, newlib's flags, indexed from -1 (EOF). */
#include <stddef.h>
#include <stdint.h>
#include <reent.h>
#include "FreeRTOS.h"
#include "task.h"
#include "log.h"
#include "lib.h"

void *malloc(size_t n)
{
    return pvPortMalloc(n);
}

void *calloc(size_t n, size_t size)
{
    size_t total = n * size;
    void *p;

    if (size && total / size != n)
        return 0;
    p = pvPortMalloc(total);
    if (p)
        memset(p, 0, total);
    return p;
}

void free(void *p)
{
    vPortFree(p);
}

void *codec2_malloc(size_t n)
{
    return malloc(n);
}

void *codec2_calloc(size_t n, size_t size)
{
    return calloc(n, size);
}

void codec2_free(void *p)
{
    free(p);
}

void __assert_func(const char *file, int line, const char *func, const char *what)
{
    LOGE("codec2: assert %s at %s:%d", what, file, line);
    for (;;)
        vTaskDelay(portMAX_DELAY);
}

int fprintf(void *f, const char *fmt, ...)
{
    return 0;
}

size_t fwrite(const void *p, size_t size, size_t n, void *f)
{
    return n;
}

static struct _reent reent;
struct _reent *_impure_ptr = &reent;

int *__errno(void)
{
    static int e;

    return &e;
}

/* newlib's ctype.h: _U 01, _L 02, _N 04, _S 010, _P 020, _C 040, _X 0100,
 * _B 0200; entry c + 1 is character c's */
#define C_(c) [(c) + 1]
#define R_(a, b) [(a) + 1 ... (b) + 1]
const char _ctype_[1 + 256] = {
    R_(0, '\t' - 1) = 040,             /* control */
    R_('\t', '\r') = 040 | 010,       /* tab .. carriage return: space too */
    R_('\r' + 1, 0x1F) = 040,
    C_(' ') = 010 | 0200,
    R_('!', '/') = 020,
    R_('0', '9') = 04,
    R_(':', '@') = 020,
    R_('A', 'F') = 01 | 0100,
    R_('G', 'Z') = 01,
    R_('[', '`') = 020,
    R_('a', 'f') = 02 | 0100,
    R_('g', 'z') = 02,
    R_('{', '~') = 020,
    C_(0x7F) = 040,
};

int abs(int x)
{
    return x < 0 ? -x : x;
}
