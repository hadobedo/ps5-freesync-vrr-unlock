/* find.h - finds the pieces of code 1440p needs by their prints (prints.h), so no address of any firmware is needed.
 * A piece counts only when it is there exactly once and everything the pieces say about each other agrees; otherwise
 * nothing is changed at all. Plain C: tests/host1440.c runs it on a PC. */
#ifndef FIND1440_H
#define FIND1440_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { G_AT, G_TO, G_NUM }; /* a place in the piece; the address a call, jump or data access has there; a number there */
struct print {
    const char *name;
    unsigned short n, look; /* length, where the 8 bytes to look for are */
    uint64_t bytes, hash;   /* those; FNV-1a of the piece with 0 in the holes */
    unsigned short nholes, hole[16];
    unsigned short ngive;
    struct { unsigned char kind, sym; unsigned short at; } give[8];
};
struct reloc { unsigned short at; unsigned char sym, abs; int add; };

#include "data.h"
#include "prints.h"
#define COUNT(a) (int)(sizeof(a) / sizeof(a)[0])
typedef void (*log_f)(const char *fmt, ...);

static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static int is_print(const struct print *p, const uint8_t *b)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned i = 0, k = 0; i < p->n; i++) {
        while (k < p->nholes && i >= p->hole[k] + 4u) k++;
        h = (h ^ (k < p->nholes && i >= p->hole[k] ? 0 : b[i])) * 0x100000001b3ull;
    }
    return h == p->hash;
}
/* fills sym[] (0 = not known before) from the code b, whose first byte has the address base. The number of problems */
static int find_prints(const struct print *p, int n, const uint8_t *b, size_t size, uint32_t base, uint32_t *sym,
                       log_f log)
{
    enum { MAX = 32 };
    size_t at[MAX];
    int seen[MAX] = {0}, bad = 0;
    if (n > MAX) return 1;
    for (size_t i = 0; i + 8 <= size; i++) {
        const uint64_t v = get64(b + i);
        for (int k = 0; k < n; k++)
            if (v == p[k].bytes && i >= p[k].look && size - (i - p[k].look) >= p[k].n && is_print(&p[k], b + i - p[k].look)) {
                at[k] = i - p[k].look;
                seen[k]++;
            }
    }
    for (int k = 0; k < n; k++) {
        if (seen[k] != 1) { log("  %s: %s\n", p[k].name, seen[k] ? "there more than once" : "not found"); bad++; continue; }
        for (int g = 0; g < p[k].ngive; g++) {
            const uint32_t here = (uint32_t)at[k] + p[k].give[g].at, num = get32(b + here);
            const uint32_t v = p[k].give[g].kind == G_AT ? base + here : p[k].give[g].kind == G_TO ? base + here + 4 + num : num;
            uint32_t *s = &sym[p[k].give[g].sym];
            if (*s && *s != v) { log("  %s: doesn't fit the others (%#x, %#x)\n", p[k].name, v, *s); bad++; }
            *s = v;
        }
    }
    return bad;
}
/* the start of the unused end of the code, all of it the same filler, with room for n bytes. 0 = none */
static uint32_t find_room(const uint8_t *b, size_t size, size_t n, uint32_t align)
{
    if (!size || (b[size - 1] != 0x90 && b[size - 1] != 0xcc && b[size - 1])) return 0;
    size_t s = size;
    while (s && b[s - 1] == b[size - 1]) s--;
    s = (s + 16 + align - 1) & ~(size_t)(align - 1);
    return s < size && size - s >= n ? (uint32_t)s : 0;
}
/* our code, for the address `at` it goes to, with the addresses it needs filled in */
static void relocate(uint8_t *code, uint32_t at, const struct reloc *r, int n, const uint32_t *sym)
{
    for (int i = 0; i < n; i++) {
        const uint32_t v = sym[r[i].sym] + (uint32_t)r[i].add - (r[i].abs ? 0 : at + r[i].at);
        memcpy(code + r[i].at, &v, 4);
    }
}
/* the call at `at`, and a jump of n bytes there */
static void call_to(uint32_t at, uint32_t to, uint8_t b[5])
{
    const uint32_t d = to - (at + 5);
    b[0] = 0xe8;
    memcpy(b + 1, &d, 4);
}
static void jump_to(uint8_t *b, unsigned n, uint32_t at, uint32_t to)
{
    memset(b, 0x90, n);
    call_to(at, to, b);
    b[0] = 0xe9;
}

/* everything in the kernel's code (from its start), and where the hooks can go. The number of problems */
static int kernel_syms(const uint8_t *b, size_t size, uint32_t *sym, uint32_t *cave, log_f log)
{
    int bad = find_prints(KPRINTS, COUNT(KPRINTS), b, size, 0, sym, log);
    if (bad) return bad;
    sym[S_FMTTIM] = sym[S_BUF_TIM] - sym[S_BUF_FMT];
    if (sym[S_FMTTIM] < 8 || sym[S_FMTTIM] > 0x1000) { log("  link format: unexpected place\n"); bad++; }
    sym[S_ENT8] = sym[S_TIMING] + 8 * 0x98;    /* their contents are checked before they are used */
    sym[S_ENT46] = sym[S_TIMING] + 46 * 0x98;
    sym[S_START8] = sym[S_START] + 8 * 4;
    sym[S_START46] = sym[S_START] + 46 * 4;
    *cave = find_room(b, size, sizeof CAVE, 0x100);
    if (!*cave) { log("  no room after the kernel's code\n"); bad++; }
    for (int i = 0; i < S_KERNEL; i++)
        if (!sym[i]) { log("  number %d is missing\n", i); bad++; }
    return bad;
}
/* the same for the service; `end` = the last n bytes of its variables, which stop at data_end */
static int service_syms(const uint8_t *b, size_t size, uint32_t base, uint32_t data_end, const uint8_t *end, size_t n,
                        uint32_t *sym, uint32_t *room, log_f log)
{
    int bad = find_prints(SPRINTS, COUNT(SPRINTS), b, size, base, sym, log);
    if (bad) return bad;
    const uint32_t at = find_room(b, size, sizeof SERVICE, 0x10);
    if (!at) { log("  no room after the service's code\n"); bad++; }
    *room = base + at;
    /* one variable of ours at the end of its own, where nothing is and nothing points to */
    sym[S_LAST] = data_end - 16;
    for (size_t i = 0; i < n; i++)
        if (end[i]) { log("  no room after the service's variables\n"); return bad + 1; }
    for (size_t i = 0; i + 4 <= size; i++) {
        const uint32_t to = base + (uint32_t)i + 4 + get32(b + i);
        if (to >= sym[S_LAST] - 8 && to < data_end) { log("  the service uses the end of its variables\n"); return bad + 1; }
    }
    for (int i = S_KERNEL + 1; i < S_ALL; i++)
        if (!sym[i]) { log("  number %d is missing\n", i); bad++; }
    return bad;
}
/* 1 = our code is in the service and it is used */
static int service_is_on(const uint8_t *b, size_t size, uint32_t base)
{
    for (size_t i = size > 0x4000 ? size - 0x4000 : 0; i + sizeof SERVICE <= size; i++) {
        if (memcmp(b + i, SERVICE, SERVICE_RELOC[0].at)) continue;
        const uint32_t here = base + (uint32_t)i, back = here + SERVICE_BACK + 4 + get32(b + i + SERVICE_BACK) - EDITS[0].n;
        uint8_t jump[18];
        jump_to(jump, EDITS[0].n, back, here);
        return back >= base && back - base < size - EDITS[0].n && !memcmp(b + (back - base), jump, EDITS[0].n);
    }
    return 0;
}
#endif
