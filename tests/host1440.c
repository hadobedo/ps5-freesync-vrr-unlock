/* The 1440p hooks (src/1440p/kernel.s, service.s, as built into data.h) run on this PC with stand-ins for the console's
 * own functions: what each hook changes, that it changes nothing while 1440p isn't picked, and that the menu entry goes
 * only into the function it was made for. x86-64 only. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../src/1440p/data.h"
static unsigned char *k; /* the "kernel" */
static int bad;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); bad = 1; } }

static int f_send(void *m, void *r) { (void)m; (void)r; return 7; }
static int f_clock(uint32_t c) { return c != 123; }
static int f_valid(const void *t) { (void)t; return 1; }
static int f_copy(void *d, const void *s) { (void)d; (void)s; return 5; }
static int f_fmt(void *p) { (void)p; return 0; }
static int dec_rc, copies, stores;
static unsigned char *ub;
static uint32_t us;
static int f_decrypt(void *b, uint32_t n) { check(b == ub && n == us, "decrypt arguments"); return dec_rc; }
static int inside(const void *p, size_t n) { return (const unsigned char *)p >= ub && (const unsigned char *)p + n <= ub + us; }
static int f_copyin(const void *u, void *d, size_t n) { check(inside(u, n) && n <= 64, "read inside the script"); copies++; memcpy(d, u, n); return 0; }
static int f_copyout(const void *s, void *u, size_t n) { check(inside(u, n), "write inside the script"); stores++; memcpy(u, s, n); return 0; }
static void stub(unsigned long at, uintptr_t f)
{
    unsigned char c[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    memcpy(c + 2, &f, 8);
    memcpy(k + at, c, sizeof c);
}
static unsigned long site(const char *name, int orig)
{
    for (size_t i = 0; i < sizeof SITES / sizeof SITES[0]; i++)
        if (!strcmp(SITES[i].name, name)) return orig ? SITES[i].orig : SITES[i].hook;
    abort();
}
/* a hook called like the kernel does: rbx and r14 set, and the registers a function must keep are checked */
struct regs { uint64_t a, di, si, bx, r14, where, skip; };
extern void call_hook(struct regs *r);
__asm__(".text\n.globl call_hook\ncall_hook:\n"
        " push %rbx\n push %rbp\n push %r12\n push %r13\n push %r14\n push %r15\n push %rdi\n"
        " mov %rdi,%rax\n mov 8(%rax),%rdi\n mov 16(%rax),%rsi\n mov 24(%rax),%rbx\n mov 32(%rax),%r14\n"
        " mov $0x51,%ebp\n mov $0x52,%r12d\n mov $0x53,%r13d\n mov $0x55,%r15d\n mov 40(%rax),%rax\n"
        " call *%rax\n 1: jmp 2f\n .skip 0x57-(.-1b)\n" /* the switch comes back 0x57 further on */
        " mov (%rsp),%rcx\n movq $1,48(%rcx)\n"
        "2: mov (%rsp),%rcx\n mov %rax,(%rcx)\n mov %r14,32(%rcx)\n"
        " cmp $0x51,%rbp\n jne 3f\n cmp $0x52,%r12\n jne 3f\n cmp $0x53,%r13\n jne 3f\n cmp $0x55,%r15\n je 4f\n"
        "3: ud2\n4: pop %rdi\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbp\n pop %rbx\n ret\n");
static struct regs go(unsigned long at, const void *di, const void *si, uint64_t bx, uint64_t r14)
{
    struct regs r = {0, (uint64_t)(uintptr_t)di, (uint64_t)(uintptr_t)si, bx, r14, (uint64_t)(uintptr_t)(k + at), 0};
    call_hook(&r);
    return r;
}
static int tables(unsigned pos)
{
    int ok = 1;
    for (int i = 0; i < 4; i++) ok &= !memcmp(k + TABS[i].at, CAVE + pos + TABS[i].pos, TABS[i].n);
    return ok;
}
static int pick(int on) /* what the service sends */
{
    const uint64_t v = 0xb1440aul + (unsigned)on;
    return go(site("pixel clock", 0), (void *)v, NULL, 0, v).skip == 1 && tables(on ? CAVE_ON : CAVE_OFF);
}

static void hooks(int on)
{
    static const uint32_t clk[2][3] = {{1483516, 2414577, 241699}, {2967033, 4972627, 497760}}; /* 60, 120 Hz */
    char what[80];
    for (int hz = 0; hz < 2; hz++) {
        const int c1440 = on;
        snprintf(what, sizeof what, "%s, %d Hz", on ? "1440p" : "1080p", hz ? 120 : 60);
        /* pixel clock */
        struct regs r = go(site("pixel clock", 0), (void *)(uintptr_t)clk[hz][0], NULL, 0, clk[hz][0]);
        check((r.a & 0xff) == 1 && !r.skip && (uint32_t)r.r14 == clk[hz][c1440 ? 1 : 0], what);
        /* timing: 1080p's entry becomes the kernel's 1440p one, another one stays */
        uint32_t t[40], was[40];
        for (int other = 0; other < 2; other++) {
            memset(t, 0x5a, sizeof t);
            memcpy(t, CAVE + CAVE_OFF + 152 * hz, 152);
            if (other) t[1] = 4399;
            memcpy(was, t, sizeof t);
            if (on && !other) memcpy(was, CAVE + CAVE_ON + 152 * hz, 152);
            check(go(site("display timing", 0), t, NULL, 0, 0).a == 1 && !memcmp(t, was, sizeof t), what);
        }
        /* link clock */
        uint32_t l[0x40] = {0};
        l[0x98 / 4] = clk[hz][0]; l[0xb0 / 4] = 77; l[0xb4 / 4] = 1920;
        r = go(site("link clock", 0), (void *)(uintptr_t)clk[hz][0], NULL, (uint64_t)(uintptr_t)l, 0);
        check((r.a & 0xff) == 1 && l[0x98 / 4] == clk[hz][on] && l[0xb0 / 4] == (on ? clk[hz][2] : 77) && l[0xb4 / 4] == (on ? 2560u : 1920u), what);
        /* mode request; 4K with the same mode number stays */
        for (int w = 1920; w <= 3840; w += 1920) {
            uint32_t q[21] = {0};
            q[3] = hz ? 46 : 8; q[7] = (uint32_t)w; q[8] = (uint32_t)w * 9 / 16; q[17] = 0x50029;
            const int y = on && w == 1920;
            check(go(site("mode request", 0), NULL, q, 0, 0).a == 5 && q[7] == (y ? 2560u : (uint32_t)w) && q[8] == (y ? 1440u : (uint32_t)w * 9 / 16) && (q[17] >> 16) == 5, what);
        }
        /* link format: only RGB with more than 8 bits at 1440p120 is above HDMI 2.0 */
        for (uint32_t enc = 0; enc < 3; enc++)
            for (uint32_t d = 0; d < 4; d++) {
                uint32_t f[0x100] = {enc, d};
                f[(0x208 + 0x58) / 4] = clk[hz][1];
                (void)go(site("link format", 0), f, NULL, 0, 0);
                check(f[0] == enc && f[1] == (on && hz && enc != 1 && d > 1 ? 1 : d), what);
            }
        /* chip setup: a message with 1080p's video code; at 120 Hz the picture geometry goes in as well */
        static const unsigned char rec[][4] = {{1, 0x70, 0x09, 0x82}, {1, 0x72, 0x03, 1}, {1, 0x72, 0x27, 0}, {1, 0x70, 0x70, 0}, {1, 0x70, 0x71, 0}};
        unsigned char m[0x800], o[0x800];
        memset(m, 0, sizeof m);
        const int n = 12;
        for (int i = 0; i < n; i++) { static const unsigned char pad[4] = {1, 0x70, 1, 0}; memcpy(m + 0x25 + i * 4, i < 5 ? rec[i] : pad, 4); }
        const unsigned char vic = hz ? 0x3f : 0x10;
        m[0x25 + 2 * 4 + 3] = m[0x25 + 3 * 4 + 3] = m[0x25 + 4 * 4 + 3] = vic;
        m[8] = (unsigned char)(0x25 + n * 4 + 8); m[0x22] = (unsigned char)(n * 4 + 4); m[0x24] = (unsigned char)n;
        memcpy(o, m, sizeof m);
        const uint32_t two = 2, zero = 0; /* 12 bit, RGB */
        memcpy(k + 0x33c5dec, &two, 4); memcpy(k + 0x33c5de8, &zero, 4); memcpy(k + 0x33c5e3c, &zero, 4);
        check(go(site("chip setup", 0), m, NULL, 0, 0).a == 7, what);
        if (!on) check(!memcmp(m, o, sizeof m), what);
        else {
            const int more = hz ? 88 : 0;
            const unsigned char *p = m + 0x25 + 4 + more;
            check(m[8] == o[8] + more && m[0x22] == o[0x22] + more && m[0x24] == o[0x24] + more / 4, what);
            check(!hz || !memcmp(m + 0x25 + 4, CAVE + CAVE_GEOM, 88), what);
            check(!memcmp(p, rec[1], 4) && p[7] == (hz ? 5 : 4) && !p[11] && !p[15] && k[0x33c5e3c] == 1, what);
        }
    }
    check(!(go(site("pixel clock", 0), (void *)123ul, NULL, 0, 123).a & 0xff), "a clock the kernel refuses");
}

static void menu(void)
{
    enum { N = 709 };
    const uint32_t *at = (const void *)(CAVE + CAVE_HASH + 8);
    unsigned char fn[N], *b = malloc(5 << 20);
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < N; i++) { fn[i] = (unsigned char)(i * 7 + 3); h = (h ^ fn[i]) * 0x100000001b3ull; }
    memcpy(k + CAVE_AT + CAVE_HASH, &h, 8); /* a function of our own instead of Sony's */
    ub = b;
    for (int v = 0; v < 2; v++) {
        for (int i = -1; i < N; i++) { /* -1 = as it is, else one byte is different */
            us = at[v] + N;
            memset(b, 0, us);
            memcpy(b + at[v], fn, N);
            if (i >= 0) b[at[v] + (unsigned)i] ^= 1;
            stores = 0;
            check(!go(site("menu script", 0), b, (void *)(uintptr_t)us, 0, 0).a && stores == (i < 0) &&
                  (i >= 0 || !memcmp(b + at[v], CAVE + CAVE_MENU, N)), "menu entry only in its own function");
            if (i >= 0) i += 22;
        }
        memcpy(b + at[v], fn, N);
        us--; stores = 0;
        check(!go(site("menu script", 0), b, (void *)(uintptr_t)us, 0, 0).a && !stores, "script that is too short");
    }
    dec_rc = 22; copies = stores = 0; us = at[0] + N;
    check(go(site("menu script", 0), b, (void *)(uintptr_t)us, 0, 0).a == 22 && !copies && !stores, "failed decryption passed on");
    free(b);
}

int main(void)
{
    k = mmap(NULL, 0x4000000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (k == MAP_FAILED) { perror("mmap"); return 1; }
    memcpy(k + CAVE_AT, CAVE, sizeof CAVE);
    for (int i = 0; i < 4; i++) {
        const uint64_t a = (uint64_t)(uintptr_t)(k + TABS[i].at);
        memcpy(k + TABS[i].at, CAVE + CAVE_OFF + TABS[i].pos, TABS[i].n);
        memcpy(k + CAVE_AT + CAVE_VAR + 8 + i * 8, &a, 8);
    }
    stub(site("chip setup", 1), (uintptr_t)f_send);
    stub(site("pixel clock", 1), (uintptr_t)f_clock);
    stub(site("display timing", 1), (uintptr_t)f_valid);
    stub(site("mode request", 1), (uintptr_t)f_copy);
    stub(site("link format", 1), (uintptr_t)f_fmt);
    stub(site("menu script", 1), (uintptr_t)f_decrypt);
    stub(0x26f720, (uintptr_t)f_copyin);
    stub(0x26f670, (uintptr_t)f_copyout);
    hooks(0);
    check(pick(1), "1440p on"); check(pick(1), "on again");
    hooks(1);
    check(pick(0), "1440p off"); check(pick(0), "off again");
    hooks(0);
    menu();
    /* the service: each edit is a jump into our code, and only what it replaces is changed */
    for (size_t i = 0; i < sizeof EDITS / sizeof EDITS[0]; i++) {
        int32_t d;
        memcpy(&d, EDITS[i].want + 1, 4);
        const long to = (long)EDITS[i].at + 5 + d;
        check(EDITS[i].want[0] == 0xe9 && to >= SERVICE_AT && to < SERVICE_AT + (long)sizeof SERVICE, EDITS[i].name);
        for (unsigned j = 5; j < EDITS[i].n; j++) check(EDITS[i].want[j] == 0x90, EDITS[i].name);
    }
    puts(bad ? "1440p hooks: FAILED" : "1440p hooks: ok");
    return bad;
}
