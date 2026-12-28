/* 1440p.c - adds 1440p to Settings > Screen and Video > Video Output > Resolution on firmware 3.00 to 4.51, at 60 and
 * 120 Hz and with HDR. Part of vrr-on.elf (vrr.c). Sony added 1440p in 6.00, so nothing is done there; 5.xx and
 * firmware before 3.00 need another way into the kernel (unlock.h).
 *
 * In memory only, a reboot undoes it. Three parts, all in data.h (made by gen.py):
 *  - kernel.s: while 1440p is picked, the kernel's two 1080p modes run with 1440p's timing and clock, and the HDMI chip
 *    is told the same. Every other mode is left alone;
 *  - service.s: the display service knows 1440p as a Resolution setting of its own and tells the kernel when it's picked;
 *  - menu.js: the entry in the Settings menu.
 * Where they go is found on the console (find.h). Unless every single piece is there, nothing is written. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/event.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <time.h>
#include "1440p.h"
#include "unlock.h"
#include "find.h"
static uint32_t sym[S_ALL]; /* what was found */

/* ---- the display service ---- */
static unsigned char s_code[sizeof SERVICE], s_orig[COUNT(EDITS)][18];
static uint32_t s_at;
static int service_read(pid_t pid, uint64_t at, uint8_t *b, size_t n)
{
    for (size_t o = 0; o < n; o += 0x4000)
        if (kernel_proc_copyout(pid, (intptr_t)(at + o), b + o, n - o < 0x4000 ? n - o : 0x4000)) return 0;
    return 1;
}
/* 1 = ours is in already, 0 = everything was found, -1 = not. Changes nothing */
static int service_find(pid_t pid, const vr_region *rg, int nr)
{
    const vr_region *code = NULL, *data = NULL;
    for (int i = 0; i < nr; i++)
        if ((rg[i].prot & 4) && (!code || rg[i].s < code->s)) code = &rg[i];
    if (!code || code->e > 0x40000000 || code->e - code->s > (32 << 20)) return -1;
    for (int i = 0; i < nr; i++) /* its variables come right after its code */
        if ((rg[i].prot & 6) == 2 && rg[i].s >= code->e && rg[i].e <= code->s + (16 << 20) && (!data || rg[i].e > data->e)) data = &rg[i];
    const size_t size = (size_t)(code->e - code->s);
    uint8_t *b = malloc(size), end[512];
    int rc = -1;
    if (b && data && data->e - data->s >= sizeof end && service_read(pid, code->s, b, size) && service_read(pid, data->e - sizeof end, end, sizeof end)) {
        const uint32_t base = (uint32_t)code->s;
        if (service_is_on(b, size, base)) rc = 1;
        else if (!service_syms(b, size, base, (uint32_t)data->e, end, sizeof end, sym, &s_at, say)) rc = 0;
    }
    if (!rc) {
        memcpy(s_code, SERVICE, sizeof s_code);
        relocate(s_code, s_at, SERVICE_RELOC, COUNT(SERVICE_RELOC), sym, 0);
        for (int i = 0; i < COUNT(EDITS); i++) memcpy(s_orig[i], b + (sym[EDITS[i].at] - code->s), EDITS[i].n);
    }
    free(b);
    return rc;
}
static int service_write(pid_t pid, intptr_t at, const void *src, size_t n)
{
    unsigned char b[sizeof SERVICE];
    const intptr_t page = at & ~0x3fffL;
    const size_t span = (size_t)(((at + (intptr_t)n - 1) & ~0x3fffL) - page) + 0x4000;
    const int prot = kernel_get_vmem_protection(pid, page, span);
    if (prot < 0 || kernel_mprotect(pid, page, span, prot | 2)) return 0;
    (void)kernel_proc_copyin(pid, src, at, n);
    (void)kernel_mprotect(pid, page, span, prot);
    return !kernel_proc_copyout(pid, at, b, n) && !memcmp(b, src, n);
}
static int service_on(pid_t pid)
{
    const uint32_t zero = 0; /* the last mode change was not to 1440p */
    int ok = !kernel_proc_copyin(pid, &zero, sym[S_LAST], 4) && service_write(pid, s_at, s_code, sizeof s_code);
    int i = COUNT(EDITS);
    while (ok && i) { /* the first one starts it all: last */
        unsigned char jump[18];
        i--;
        jump_to(jump, EDITS[i].n, sym[EDITS[i].at], s_at + EDITS[i].to);
        ok = service_write(pid, sym[EDITS[i].at], jump, EDITS[i].n);
        step("  service, %s: %s\n", EDITS[i].name, ok ? "changed" : "FAILED");
    }
    if (!ok)
        for (i = 0; i < COUNT(EDITS); i++) (void)service_write(pid, sym[EDITS[i].at], s_orig[i], EDITS[i].n);
    return ok;
}

/* ---- the kernel ---- */
/* its code; what isn't mapped stays 0 */
static uint8_t *kernel_read(size_t size)
{
    uint8_t *b = calloc(1, size);
    for (size_t o = 0; b && o < size;) {
        uint64_t page = 0;
        const uint64_t e = leaf(ktext + o, NULL, &page);
        size_t n = 0x4000 - (o & 0x3fff);
        if (!page) page = 0x1000;
        if (n > page - (o & (page - 1))) n = page - (o & (page - 1));
        if (n > size - o) n = size - o;
        if (e && (e & PTE_XO || kernel_copyout((intptr_t)(ktext + o), b + o, n))) { free(b); return NULL; }
        o += n;
    }
    return b;
}
/* up to 0x400 bytes, or our code */
_Static_assert(sizeof CAVE >= 0x400, "kput");
static int kput(uint64_t a, const void *src, size_t n)
{
    unsigned char b[sizeof CAVE + MAX_LEAS * STUB];
    (void)kernel_copyin(src, (intptr_t)a, n);
    return !kernel_copyout((intptr_t)a, b, n) && !memcmp(b, src, n);
}
static int kput_data(uint64_t a, const unsigned char *src, size_t n)
{
    int ok = 1;
    for (size_t o = 0; ok && o < n; o += 0x400) ok = kput(a + o, src + o, n - o < 0x400 ? n - o : 0x400);
    return ok;
}
/* kernel memory that is ours for good: the table an event queue has of its files, which the queue forgets about. 0 = none.
 * It has to be memory the kernel never takes back. A pipe's buffer isn't (this used to be one): the console gave its
 * memory to something else after a while, and the kernel read a wrong clock from our timing table (a grey home screen).
 * Our data can't be next to our code either: after Rest Mode the hypervisor lets the kernel's code only run (kernel.s) */
#define KQ_SIZE 0xb4 /* in struct kqueue: how many files the table has room for, 8 bytes each, then the table */
#define KQ_LIST 0xb8
static uint64_t keep_memory(size_t n)
{
    const int want = (int)(n / 8), room = (want | 0xff) + 1; /* the kernel makes it bigger by 256 files at a time */
    struct rlimit lim, more;
    struct kevent ev;
    uint64_t found = 0;
    int fd[2], high = -1;
    const int kq = kqueue();
    if (kq < 0) return 0;
    if (pipe2(fd, O_NONBLOCK)) { close(kq); return 0; }
    const int limited = !getrlimit(RLIMIT_NOFILE, &lim) && lim.rlim_cur <= (rlim_t)want;
    if (limited) {
        more = lim;
        more.rlim_cur = (rlim_t)want + 1;
        if (more.rlim_max < more.rlim_cur) more.rlim_max = more.rlim_cur;
        if (setrlimit(RLIMIT_NOFILE, &more)) step("  file limit %ld: can't be raised\n", (long)lim.rlim_cur);
    }
    const uint64_t q = (uint64_t)kernel_get_proc_file(-1, kq);
    if (in_kernel(q) && !k32(q + KQ_SIZE) && !k64(q + KQ_LIST) && (high = dup2(fd[0], want)) == want) {
        EV_SET(&ev, want, EVFILT_READ, EV_ADD | EV_DISABLE, 0, 0, NULL);
        const int added = !kevent(kq, &ev, 1, NULL, 0, NULL);
        EV_SET(&ev, want, EVFILT_READ, EV_DELETE, 0, 0, NULL);
        const uint64_t list = added && !kevent(kq, &ev, 1, NULL, 0, NULL) && k32(q + KQ_SIZE) == (uint32_t)room ? k64(q + KQ_LIST) : 0;
        int whole = in_kernel(list) && !(list & 7);
        for (uint64_t o = 0; whole && o < (uint64_t)room * 8; o += 8) whole = kextract(list + o) && !k64(list + o); /* there and empty */
        if (whole) {
            put64(q + KQ_LIST, 0); /* closing the queue no longer gives the table back */
            put32(q + KQ_SIZE, 0);
            if (!k64(q + KQ_LIST) && !k32(q + KQ_SIZE)) found = list;
        }
    }
    if (high >= 0) close(high);
    close(fd[0]);
    close(fd[1]);
    close(kq);
    if (limited) (void)setrlimit(RLIMIT_NOFILE, &lim);
    return found;
}
static int kernel_on(void)
{
    static unsigned char cave[sizeof CAVE + MAX_LEAS * STUB], b[sizeof cave], data[D_STARTS + D_MODES * 4];
    struct lea lea[MAX_LEAS];
    unsigned char c[LEA];
    uint32_t cave_at = 0;
    const size_t size = kdata - ktext;
    uint8_t *code = kernel_read(size);
    if (!code) { step("  the kernel's code can't be read\n"); return 0; }
    const int bad = kernel_syms(code, size, sym, &cave_at, say);
    const uint32_t table[2] = {sym[S_TIMING], sym[S_START]};
    const int leas = bad ? 0 : find_leas(code, size, table, lea);
    const uint8_t filler = code[size - 1];
    free(code);
    if (bad || leas < 2) { step("  this firmware's kernel is not known: NOTHING written\n"); return 0; }
    /* can all of it be written, and is it still what was found? */
    for (int i = 0; i < COUNT(SITES); i++) {
        const uint32_t at = sym[SITES[i].at];
        call_to(at, sym[SITES[i].orig], c);
        if (!is_open(ktext + at, 5, 1)) { step("  %s: can't be written\n", SITES[i].name); return 0; }
        if (kernel_copyout((intptr_t)(ktext + at), b, 5) || memcmp(b, c, 5)) { step("  %s: unexpected code\n", SITES[i].name); return 0; }
    }
    for (int i = 0; i < leas; i++)
        if (!is_open(ktext + lea[i].at, LEA, 1)) { step("  table use %d: can't be written\n", i); return 0; }
    if (sym[S_DEPTH] < size || sym[S_COLOUR] < size || sym[S_HIGHRATE] < size) { step("  chip colour: unexpected place\n"); return 0; }
    const uint64_t at = ktext + cave_at;
    if (!is_open(at, sizeof cave, 1) || kernel_copyout((intptr_t)at, b, sizeof b)) { step("  padding can't be used\n"); return 0; }
    for (size_t i = 0; i < sizeof b; i++)
        if (b[i] != filler) { step("  padding is in use\n"); return 0; }
    /* the data: ours, and copies of the kernel's two tables, which must have 1080p where we expect it */
    memcpy(data, DATA, sizeof DATA);
    if (kernel_copyout((intptr_t)(ktext + table[0]), data + D_TIMINGS, D_MODES * 152) || kernel_copyout((intptr_t)(ktext + table[1]), data + D_STARTS, D_MODES * 4)
        || !tables_are(data, D_TOFF)) { step("  unexpected timing tables\n"); return 0; }
    const uint64_t page = keep_memory(sizeof data);
    if (!page || !kput_data(page, data, sizeof data)) { step("  no memory\n"); return 0; }
    step("  data at %#lx\n", (unsigned long)page);
    memset(cave, filler, sizeof cave);
    memcpy(cave, CAVE, sizeof CAVE);
    relocate(cave, cave_at, CAVE_RELOC, COUNT(CAVE_RELOC), sym, page);
    for (int i = 0; i < leas; i++) lea_stub(&lea[i], page + (lea[i].table ? D_STARTS : D_TIMINGS), cave + sizeof CAVE + i * STUB);
    /* the hooks, then what goes to them. They do nothing until the service switches them on */
    int ok = kput(at, cave, sizeof cave), n = 0, m = 0;
    while (ok && m < leas) {
        lea_call(&lea[m], cave_at + (uint32_t)sizeof CAVE + (uint32_t)m * STUB, c);
        ok = kput(ktext + lea[m].at, c, LEA);
        m++;
    }
    while (ok && n < COUNT(SITES)) {
        call_to(sym[SITES[n].at], cave_at + SITES[n].hook, c);
        ok = kput(ktext + sym[SITES[n].at], c, 5);
        n++;
    }
    if (!ok) { /* the hooks themselves stay: something may be in one right now */
        while (n--) { call_to(sym[SITES[n].at], sym[SITES[n].orig], c); (void)kput(ktext + sym[SITES[n].at], c, 5); }
        while (m--) (void)kput(ktext + lea[m].at, lea[m].was, LEA);
        step("  kernel: a write failed, put back\n");
        return 0;
    }
    step("  kernel: %d calls and %d table uses changed\n", n, m);
    return 1;
}

/* The hypervisor is loaded again on a wake, and whether it can still be changed after that is not known */
static int slept(void)
{
    struct timespec now, up;
    struct timeval boot;
    size_t n = sizeof boot;
    if (clock_gettime(CLOCK_REALTIME, &now) || clock_gettime(CLOCK_MONOTONIC, &up) || sysctlbyname("kern.boottime", &boot, &n, NULL, 0)) return 0;
    return was_asleep((double)now.tv_sec + (double)now.tv_nsec / 1e9, (double)up.tv_sec + (double)up.tv_nsec / 1e9, (double)boot.tv_sec);
}

int res1440_fw(uint16_t fw) { return unlock_for(fw) != NULL; }
int res1440_on(uint16_t fw, pid_t pid, const vr_region *rg, int nr)
{
    const struct unlock *const u = unlock_for(fw);
    if (!u) return RES1440_NO;
    memset(sym, 0, sizeof sym);
    const int state = service_find(pid, rg, nr);
    if (state) {
        say("  1440p: %s\n", state == 1 ? "already on" : "the display service is not as expected, NOTHING written");
        return state == 1 ? RES1440_ON : RES1440_NO;
    }
    if (slept()) { say("  1440p: the PS5 was in Rest Mode since it started, NOTHING written\n"); return RES1440_SLEPT; }
    ktext = (uint64_t)KERNEL_ADDRESS_TEXT_BASE;
    kdata = (uint64_t)KERNEL_ADDRESS_DATA_BASE;
    uint64_t cores[2];
    const int have = !cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof cores, (cpuset_t *)cores);
    step("  1440p: opening the kernel's code\n");
    const int ok = unlock(u) && kernel_on() && service_on(pid);
    if (have) (void)cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof cores, (const cpuset_t *)cores);
    step("  1440p: %s\n", !ring_ok ? "the way into the kernel went WRONG" : ok ? "on" : "could not apply");
    return !ring_ok ? RES1440_REBOOT : ok ? RES1440_ON : RES1440_NO;
}
