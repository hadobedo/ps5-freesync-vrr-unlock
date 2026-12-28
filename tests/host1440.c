/* The 1440p hooks (src/1440p/kernel.s, service.s, as built into data.h) run on this PC with stand-ins for the console's
 * own functions: what each hook changes, that it changes nothing while 1440p isn't picked, and that the menu entry goes
 * only into the function it was made for. Then the finder (src/1440p/find.h) on made-up code. x86-64 only.
 *   host1440 [<kernel code dump> [<SceSysAvControl code dump, from 0x400000>]]   what the finder says about those */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ctype.h>
#include <stdarg.h>
#include "../src/1440p/find.h"
#define CAVE_AT 0xbfe000u /* a page of its own: the hooks can only run, as on the console after Rest Mode */
#define DATA_AT 0x3000000u
#define TIMING_AT 0x1290000u
#define START_AT 0x1430000u
static uint32_t sym[S_ALL];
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
static int f_copyin(const void *u, void *d, size_t n) { check(inside(u, n), "read inside the script"); copies++; memcpy(d, u, n); return 0; }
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
        if (!strcmp(SITES[i].name, name)) return orig ? sym[SITES[i].orig] : CAVE_AT + SITES[i].hook;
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
    static uint8_t want[D_STARTS + D_MODES * 4]; /* every other mode stays as the kernel has it */
    memcpy(want + D_TIMINGS, k + TIMING_AT, D_MODES * 152);
    memcpy(want + D_STARTS, k + START_AT, D_MODES * 4);
    memcpy(want + D_TIMINGS + 8 * 152, DATA + pos, 152);
    memcpy(want + D_TIMINGS + 46 * 152, DATA + pos + 152, 152);
    memcpy(want + D_STARTS + 8 * 4, DATA + pos + 304, 4);
    memcpy(want + D_STARTS + 46 * 4, DATA + pos + 308, 4);
    return tables_are(k + DATA_AT, pos) && !memcmp(k + DATA_AT + D_TIMINGS, want + D_TIMINGS, D_MODES * 156);
}
static int pick(int on) /* what the service sends */
{
    const uint64_t v = 0xb1440aul + (unsigned)on;
    return go(site("pixel clock", 0), (void *)v, NULL, 0, v).skip == 1 && tables(on ? D_TON : D_TOFF);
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
            memcpy(t, DATA + D_TOFF + 152 * hz, 152);
            if (other) t[1] = 4399;
            memcpy(was, t, sizeof t);
            if (on && !other) memcpy(was, DATA + D_TON + 152 * hz, 152);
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
                f[(sym[S_FMTTIM] + 0x58) / 4] = clk[hz][1];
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
        memcpy(k + sym[S_DEPTH], &two, 4); memcpy(k + sym[S_COLOUR], &zero, 4); memcpy(k + sym[S_HIGHRATE], &zero, 4);
        check(go(site("chip setup", 0), m, NULL, 0, 0).a == 7, what);
        if (!on) check(!memcmp(m, o, sizeof m), what);
        else {
            const int more = hz ? 88 : 0;
            const unsigned char *p = m + 0x25 + 4 + more;
            check(m[8] == o[8] + more && m[0x22] == o[0x22] + more && m[0x24] == o[0x24] + more / 4, what);
            check(!hz || !memcmp(m + 0x25 + 4, DATA + D_GEOM, 88), what);
            check(!memcmp(p, rec[1], 4) && p[7] == (hz ? 5 : 4) && !p[11] && !p[15] && k[sym[S_HIGHRATE]] == 1, what);
        }
    }
    check(!(go(site("pixel clock", 0), (void *)123ul, NULL, 0, 123).a & 0xff), "a clock the kernel refuses");
}

/* a function of our own instead of Sony's, with its names where Sony's are */
enum { N = 709 };
static void own_function(unsigned char *fn, const unsigned char *names)
{
    for (int i = 0; i < N; i++) fn[i] = (unsigned char)(i * 7 + 3);
    memcpy(fn, "function g(e,t){var", 19);
    for (const uint8_t *l = DATA + D_MENUOLDNAMES; l[0] | l[1]; l += 2) fn[(l[0] | l[1] << 8) & 0xfff] = names ? names[l[1] >> 4] : 0;
}
static void menu(void)
{
    static const unsigned char names[3][6] = {"gudio", "Qabcd", "z$_xy"}; /* in the order of the lists: g u d i o */
    static const uint32_t at[] = {0, 1, 690, 691, 692, 700, 708, 709, 0x43d00b};
    unsigned char fn[N], was[N], *b = malloc(5 << 20);
    uint64_t h = 0xcbf29ce484222325ull;
    own_function(fn, NULL);
    for (int i = 0; i < N; i++) h = (h ^ fn[i]) * 0x100000001b3ull;
    memcpy(k + DATA_AT + D_MENUHASH, &h, 8);
    ub = b;
    for (size_t v = 0; v < 3 * (sizeof at / sizeof at[0]); v++) {
        const uint32_t p = at[v / 3];
        own_function(fn, names[v % 3]);
        for (int i = -1; i < N; i++) { /* -1 = as it is, else one byte is different */
            us = p + N + (uint32_t)(v & 1) * 1000;
            memset(b, 'f', us);
            if (p > 2000) memcpy(b + 1000, "function g(e,t){var r=1}", 24); /* one that only starts like it */
            memcpy(b + p, fn, N);
            int changed = 0;
            if (i >= 0) { /* a name used once can be anything, the others would no longer agree */
                b[p + (unsigned)i] ^= 1;
                changed = i != 9 && i != 642;
            }
            memcpy(was, b + p, N);
            stores = 0;
            check(!go(site("menu script", 0), b, (void *)(uintptr_t)us, 0, 0).a && stores == !changed, "menu entry only in its own function");
            if (changed) check(!memcmp(was, b + p, N), "another function stays");
            else {
                const unsigned char *n = names[v % 3], *m = DATA + D_MENUNEW;
                int same = b[p + 9] == was[9];
                for (int j = 0; j < N; j++) {
                    const int name = j > 0 && j < N - 2 && m[j + 1] == '(' && m[j + 2] == ')' && !isalnum(m[j - 1]) && m[j - 1] != '.';
                    const char *which = name ? strchr("gudio", m[j]) : NULL;
                    unsigned char want = which ? n[which - "gudio"] : m[j];
                    if (which && *which == 'o') want = was[642];
                    if (j != 9) same &= b[p + (unsigned)j] == want;
                }
                check(same, "menu entry with the script's own names");
            }
            if (i >= 0) i += i < 8 ? 0 : i < 650 && i > 600 ? 0 : 22;
        }
        memcpy(b + p, fn, N);
        us = p + N - 1; stores = 0;
        check(!go(site("menu script", 0), b, (void *)(uintptr_t)us, 0, 0).a && !stores, "script that is too short");
    }
    us = 0; copies = 0;
    check(!go(site("menu script", 0), b, NULL, 0, 0).a && !copies, "empty script");
    dec_rc = 22; stores = 0; us = 1000;
    check(go(site("menu script", 0), b, (void *)(uintptr_t)us, 0, 0).a == 22 && !copies && !stores, "failed decryption passed on");
    free(b);
}

/* ---- the finder ---- */
static int talk;
static void out(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    if (talk) vprintf(fmt, a);
    va_end(a);
}
static void finder(void)
{
    enum { SIZE = 0x20000, A = 0x1234, B = 0x9876, F = 0x15555 };
    static uint8_t b[SIZE];
    uint32_t s[4], seed = 1;
    for (int i = 0; i < SIZE; i++) { seed = seed * 1103515245u + 12345u; b[i] = (uint8_t)(seed >> 16); }
    memset(b + SIZE - 0x1000, 0x90, 0x1000);
    /* two pieces that both call F; the first also has a number */
    call_to(A + 20, F, b + A + 20); call_to(B + 8, F, b + B + 8);
    struct print p[2] = {{"a", 40, 0, get64(b + A), 0, 2, {21, 30}, 3, {{G_AT, 0, 20}, {G_TO, 1, 21}, {G_NUM, 2, 30}}},
                         {"b", 30, 14, get64(b + B + 14), 0, 1, {9}, 2, {{G_AT, 3, 0}, {G_TO, 1, 9}}}};
    const uint32_t at[2] = {A, B}, number = 0x160;
    memcpy(b + A + 30, &number, 4);
    for (int n = 0; n < 2; n++) {
        uint64_t h = 0xcbf29ce484222325ull;
        for (unsigned i = 0; i < p[n].n; i++) {
            int hole = 0;
            for (int j = 0; j < p[n].nholes; j++) hole |= i >= p[n].hole[j] && i < p[n].hole[j] + 4u;
            h = (h ^ (hole ? 0 : b[at[n] + i])) * 0x100000001b3ull;
        }
        p[n].hash = h;
    }
#define FIND (memset(s, 0, sizeof s), find_prints(p, 2, b, SIZE, 0x400000, s, out))
    check(!FIND && s[0] == 0x400000 + A + 20 && s[1] == 0x400000 + F && s[2] == number && s[3] == 0x400000 + B, "pieces found");
    b[A + 25] ^= 1; check(FIND == 1, "a changed piece"); b[A + 25] ^= 1;
    b[A + 21] ^= 1; check(FIND == 1, "pieces that call different functions"); b[A + 21] ^= 1;
    uint8_t save[40];
    memcpy(save, b + 0x3000, 40); memcpy(b + 0x3000, b + A, 40); check(FIND == 1, "a piece that is there twice"); memcpy(b + 0x3000, save, 40);
    check(!FIND, "all back");
    memcpy(b + SIZE - 40, b + A, 39); check(!FIND, "a cut off piece at the end");
    memset(b + SIZE - 40, 0x90, 40);
    check(find_room(b, SIZE, 0xe00, 0x100) == SIZE - 0xf00 && !find_room(b, SIZE, 0x1000, 0x100), "room at the end");
    b[SIZE - 1] = 0xc3; check(!find_room(b, SIZE, 16, 16), "no filler at the end");
    uint32_t none[S_ALL] = {0}, room;
    check(kernel_syms(b, SIZE, none, &room, out) == COUNT(KPRINTS), "code that isn't a kernel");
    /* our service code is recognised, but only while it is used */
    static uint8_t c[0x8000];
    const uint32_t us = 0x401000 + 0x6000, res = 0x401000 + 0x500;
    uint32_t v[S_ALL];
    for (int i = 0; i < S_ALL; i++) v[i] = 0x402000;
    v[S_BASE_END] = res + EDITS[0].n;
    memcpy(c + 0x6000, SERVICE, sizeof SERVICE);
    relocate(c + 0x6000, us, SERVICE_RELOC, COUNT(SERVICE_RELOC), v, 0);
    check(!service_is_on(c, sizeof c, 0x401000), "service code that isn't used");
    jump_to(c + 0x500, EDITS[0].n, res, us + EDITS[0].to);
    check(service_is_on(c, sizeof c, 0x401000), "service code that is on");
}
/* the table uses: a lea for each register, both tables, and the call that replaces it gives the same register the copy */
static void leas(void)
{
    static uint8_t b[0x2000];
    const uint32_t table[2] = {0x1800, 0x1c00};
    struct lea l[MAX_LEAS];
    memset(b, 0x90, sizeof b);
    int n = 0;
    for (int r = 0; r < 16 && n < MAX_LEAS; r += r == 3 ? 2 : 1, n++) { /* not rsp */
        const uint32_t at = 0x100 + (uint32_t)n * 0x20, d = table[n & 1] - at - LEA;
        const uint8_t c[3] = {(uint8_t)(r > 7 ? 0x4c : 0x48), 0x8d, (uint8_t)(5 | (r & 7) << 3)};
        memcpy(b + at, c, 3); memcpy(b + at + 3, &d, 4);
    }
    check(find_leas(b, sizeof b, table, l) == MAX_LEAS, "table uses found");
    for (int i = 0; i < MAX_LEAS; i++) {
        const int r = i < 4 ? i : i + 1;
        uint8_t s[STUB], c[LEA];
        uint64_t to;
        lea_stub(&l[i], 0x1122334455667788ull, s);
        memcpy(&to, s + 2, 8);
        check(l[i].at == 0x100u + (uint32_t)i * 0x20 && l[i].table == (i & 1) && to == 0x1122334455667788ull, "table use");
        check(s[0] == (r > 7 ? 0x49 : 0x48) && s[1] == 0xb8 + (r & 7) && s[10] == 0xc3, "same register");
        lea_call(&l[i], 0x1000, c);
        check(c[0] == 0xe8 && l[i].at + 5 + get32(c + 1) == 0x1000 && c[5] == 0x66 && c[6] == 0x90, "call instead of a table use");
    }
    memcpy(b + 0x1000, b + 0x100, LEA);
    const uint32_t d = table[0] - 0x1000 - LEA;
    memcpy(b + 0x1003, &d, 4);
    check(find_leas(b, sizeof b, table, l) == -1, "too many table uses");
}
static uint8_t *file(const char *name, size_t max, size_t *n)
{
    FILE *f = fopen(name, "rb");
    uint8_t *b = calloc(1, max);
    if (!f || !b) { perror(name); exit(1); }
    *n = fread(b, 1, max, f);
    fclose(f);
    return b;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        size_t n;
        uint32_t s[S_ALL] = {0}, room = 0;
        static const uint8_t none[512];
        talk = 1;
        uint8_t *b = file(argv[1], 0xc00000, &n);
        int no = kernel_syms(b, n, s, &room, out);
        printf("kernel: %s, room at %#x\n", no ? "NOT known" : "everything found", room);
        struct lea l[MAX_LEAS];
        const int uses = no ? 0 : find_leas(b, n, (const uint32_t[2]){s[S_TIMING], s[S_START]}, l);
        for (int i = 0; i < uses; i++) printf("table %d used at %#x\n", l[i].table, l[i].at);
        if (argc > 2) {
            b = file(argv[2], 0x1000000, &n);
            const int bad_s = service_syms(b, n, 0x400000, 0x538000, none, sizeof none, s, &room, out);
            printf("service: %s, room at %#x\n", bad_s ? "NOT known" : "everything found", room);
            no += bad_s;
        }
        for (int i = 0; i < S_ALL; i++) printf("%#x%s", s[i], i + 1 < S_ALL ? " " : "\n");
        return !!no;
    }
    k = mmap(NULL, 0x4000000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (k == MAP_FAILED) { perror("mmap"); return 1; }
    /* made-up places for everything the hooks use */
    static const struct { int s; uint32_t at; } where[] = {
        {S_SEND, 0x9a1000}, {S_PCLKCHK, 0x611000}, {S_VALID, 0x2a8000}, {S_REQCOPY, 0x2ab000}, {S_DPCHK, 0xb95000}, {S_DECRYPT, 0x2be000},
        {S_COPYIN, 0x26f000}, {S_COPYOUT, 0x26e000}, {S_DEPTH, 0x33c5000}, {S_COLOUR, 0x33c5100}, {S_HIGHRATE, 0x33c5200}, {S_FMTTIM, 0x240}};
    for (size_t i = 0; i < sizeof where / sizeof where[0]; i++) sym[where[i].s] = where[i].at;
    memcpy(k + CAVE_AT, CAVE, sizeof CAVE);
    for (int i = 0; i < COUNT(CAVE_RELOC); i++) check(CAVE_RELOC[i].abs == 2 || sym[CAVE_RELOC[i].sym] != 0, "an address the hooks need");
    relocate(k + CAVE_AT, CAVE_AT, CAVE_RELOC, COUNT(CAVE_RELOC), sym, (uint64_t)(uintptr_t)(k + DATA_AT));
    /* the kernel's tables, and our copies */
    for (uint32_t i = 0; i < D_MODES * 38; i++) memcpy(k + TIMING_AT + i * 4, &(uint32_t){i * 2654435761u}, 4);
    for (uint32_t i = 0; i < D_MODES; i++) memcpy(k + START_AT + i * 4, &(uint32_t){i + 1000}, 4);
    memcpy(k + TIMING_AT + 8 * 152, DATA + D_TOFF, 152); memcpy(k + TIMING_AT + 46 * 152, DATA + D_TOFF + 152, 152);
    memcpy(k + START_AT + 8 * 4, DATA + D_TOFF + 304, 4); memcpy(k + START_AT + 46 * 4, DATA + D_TOFF + 308, 4);
    memcpy(k + DATA_AT, DATA, sizeof DATA);
    memcpy(k + DATA_AT + D_TIMINGS, k + TIMING_AT, D_MODES * 152);
    memcpy(k + DATA_AT + D_STARTS, k + START_AT, D_MODES * 4);
    check(tables_are(k + DATA_AT, D_TOFF) && !tables_are(k + DATA_AT, D_TON), "tables as they were");
    leas();
    /* only running is allowed now, where the PC can do that (memory protection keys); a read of the hooks crashes */
    if (mprotect(k + CAVE_AT, 0x1000, PROT_EXEC)) perror("run only");
    puts(__builtin_cpu_supports("pku") ? "hooks can only run" : "this PC can't stop reads of the hooks");
    stub(site("chip setup", 1), (uintptr_t)f_send);
    stub(site("pixel clock", 1), (uintptr_t)f_clock);
    stub(site("display timing", 1), (uintptr_t)f_valid);
    stub(site("mode request", 1), (uintptr_t)f_copy);
    stub(site("link format", 1), (uintptr_t)f_fmt);
    stub(site("menu script", 1), (uintptr_t)f_decrypt);
    stub(sym[S_COPYIN], (uintptr_t)f_copyin);
    stub(sym[S_COPYOUT], (uintptr_t)f_copyout);
    hooks(0);
    check(pick(1), "1440p on"); check(pick(1), "on again");
    hooks(1);
    check(pick(0), "1440p off"); check(pick(0), "off again");
    hooks(0);
    menu();
    finder();
    /* times read on a console: just started, after two sleeps; then a clock that is a bit off */
    check(!was_asleep(1798312230.431, 137.622, 1798312092), "not asleep yet");
    check(was_asleep(1798312378.224, 286.827, 1798312122) && was_asleep(1798311772.952, 249.626, 1798311550), "was asleep");
    check(!was_asleep(1798312230, 137.6, 1798312094) && !was_asleep(1798312230, 137.6, 1798312000), "clock a bit off or set later");
    puts(bad ? "1440p hooks: FAILED" : "1440p hooks: ok");
    return bad;
}
