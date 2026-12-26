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
        relocate(s_code, s_at, SERVICE_RELOC, COUNT(SERVICE_RELOC), sym);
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
static int kput(uint64_t a, const void *src, size_t n)
{
    unsigned char b[sizeof CAVE];
    (void)kernel_copyin(src, (intptr_t)a, n);
    return !kernel_copyout((intptr_t)a, b, n) && !memcmp(b, src, n);
}
static int kernel_on(void)
{
    static unsigned char cave[sizeof CAVE], b[sizeof CAVE];
    unsigned char c[5];
    uint32_t cave_at = 0;
    const size_t size = kdata - ktext;
    uint8_t *code = kernel_read(size);
    if (!code) { step("  the kernel's code can't be read\n"); return 0; }
    const int bad = kernel_syms(code, size, sym, &cave_at, say);
    const uint8_t filler = code[size - 1];
    free(code);
    if (bad) { step("  this firmware's kernel is not known: NOTHING written\n"); return 0; }
    /* can all of it be written, and is it still what was found? */
    for (int i = 0; i < COUNT(SITES); i++) {
        const uint32_t at = sym[SITES[i].at];
        call_to(at, sym[SITES[i].orig], c);
        if (!is_open(ktext + at, 5, 1)) { step("  %s: can't be written\n", SITES[i].name); return 0; }
        if (kernel_copyout((intptr_t)(ktext + at), b, 5) || memcmp(b, c, 5)) { step("  %s: unexpected code\n", SITES[i].name); return 0; }
    }
    memcpy(cave, CAVE, sizeof cave);
    relocate(cave, cave_at, CAVE_RELOC, COUNT(CAVE_RELOC), sym);
    for (int i = 0; i < COUNT(TABS); i++) { /* the tables are written through the direct map: they are read-only */
        const uint64_t a = ktext + sym[TABS[i].at], pa = kextract(a);
        if (!pa || kextract(a + TABS[i].n - 1) != pa + TABS[i].n - 1) { step("  %s: not found\n", TABS[i].name); return 0; }
        const uint64_t d = dmap(pa);
        if (kernel_copyout((intptr_t)d, b, TABS[i].n) || memcmp(b, CAVE + CAVE_OFF + TABS[i].pos, TABS[i].n)) { step("  %s: unexpected table\n", TABS[i].name); return 0; }
        memcpy(cave + CAVE_VAR + 8 + i * 8, &d, 8);
    }
    const uint64_t at = ktext + cave_at;
    if (!is_open(at, sizeof cave, 1) || kernel_copyout((intptr_t)at, b, sizeof b)) { step("  padding can't be used\n"); return 0; }
    for (size_t i = 0; i < sizeof b; i++)
        if (b[i] != filler) { step("  padding is in use\n"); return 0; }
    /* the hooks, then the calls that go to them. They do nothing until the service switches them on */
    int ok = kput(at, cave, sizeof cave), n = 0;
    while (ok && n < COUNT(SITES)) {
        call_to(sym[SITES[n].at], cave_at + SITES[n].hook, c);
        ok = kput(ktext + sym[SITES[n].at], c, 5);
        n++;
    }
    if (!ok) { /* the hooks themselves stay: something may be in one right now */
        while (n--) { call_to(sym[SITES[n].at], sym[SITES[n].orig], c); (void)kput(ktext + sym[SITES[n].at], c, 5); }
        step("  kernel: a write failed, put back\n");
        return 0;
    }
    step("  kernel: %d calls changed\n", n);
    return 1;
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
