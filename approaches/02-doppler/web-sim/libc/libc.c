/* Minimal C runtime for the WebAssembly build: allocator, mem*, qsort, sin/cos.
   atan2/exp/log/pow come from JavaScript's Math (imported, rarely called). */
#include <stddef.h>
#include <stdint.h>
#include "math.h"
#include "stdlib.h"
#include "string.h"

#define PI 3.14159265358979323846
/* sin on [-pi/4, pi/4] (Taylor to x^15, error < 1e-16) */
static double ksin(double x) { double z = x * x;
    return x * (1 + z * (-1.0/6 + z * (1.0/120 + z * (-1.0/5040 + z * (1.0/362880 + z * (-1.0/39916800 + z * (1.0/6227020800.0 + z * (-1.0/1307674368000.0)))))))); }
static double kcos(double x) { double z = x * x;
    return 1 + z * (-0.5 + z * (1.0/24 + z * (-1.0/720 + z * (1.0/40320 + z * (-1.0/3628800 + z * (1.0/479001600 + z * (-1.0/87178291200.0))))))); }
double sin(double x)
{
    double q = __builtin_floor(x / (PI / 2) + 0.5);       /* nearest quadrant */
    double r = (x - q * 1.57079632679489655800) - q * 6.123233995736766e-17;
    long k = (long)q & 3;
    return k == 0 ? ksin(r) : k == 1 ? kcos(r) : k == 2 ? -ksin(r) : -kcos(r);
}
double cos(double x) { return sin(x + PI / 2); }

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *p = d; const unsigned char *q = s;
    if (p < q) while (n--) *p++ = *q++; else { p += n; q += n; while (n--) *--p = *--q; }
    return d;
}

/* first-fit allocator with a free list; memory grows in 64 KiB pages */
extern unsigned char __heap_base;
typedef struct blk { size_t size; struct blk *next; } blk;
static uintptr_t brk_p;
static blk *free_list;
void *malloc(size_t n)
{
    n = (n + 15) & ~(size_t)15;
    for (blk **pp = &free_list; *pp; pp = &(*pp)->next)
        if ((*pp)->size >= n) { blk *b = *pp; *pp = b->next; return (unsigned char *)b + 16; }
    if (!brk_p) brk_p = ((uintptr_t)&__heap_base + 15) & ~(uintptr_t)15;
    uintptr_t need = brk_p + 16 + n, have = __builtin_wasm_memory_size(0) * 65536u;
    if (need > have && __builtin_wasm_memory_grow(0, (need - have + 65535) / 65536) == (size_t)-1) return 0;
    blk *b = (blk *)brk_p; b->size = n; brk_p = need;
    return (unsigned char *)b + 16;
}
void *calloc(size_t n, size_t m) { void *p = malloc(n * m); if (p) memset(p, 0, n * m); return p; }
void free(void *p) { if (!p) return; blk *b = (blk *)((unsigned char *)p - 16); b->next = free_list; free_list = b; }

void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *))
{
    unsigned char *a = base, tmp[64];
    if (sz > sizeof tmp) return;
    for (size_t i = 1; i < n; i++)                      /* insertion sort: arrays here are small */
        for (size_t j = i; j > 0 && cmp(a + (j - 1) * sz, a + j * sz) > 0; j--) {
            memcpy(tmp, a + j * sz, sz); memcpy(a + j * sz, a + (j - 1) * sz, sz); memcpy(a + (j - 1) * sz, tmp, sz);
        }
}
