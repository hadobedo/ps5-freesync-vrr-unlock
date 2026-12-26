/* 1440p.c - adds 1440p to Settings > Screen and Video > Video Output > Resolution on firmware 4.51, at 60 and 120 Hz
 * and with HDR. Part of vrr-on.elf (vrr.c). Sony added 1440p in 6.00, so nothing is done there; other firmware before
 * that is not supported yet.
 *
 * In memory only, a reboot undoes it. Three parts, all in data.h (made by gen.py):
 *  - kernel.s: while 1440p is picked, the kernel's two 1080p modes run with 1440p's timing and clock, and the HDMI chip
 *    is told the same. Every other mode is left alone;
 *  - service.s: the display service knows 1440p as a Resolution setting of its own and tells the kernel when it's picked;
 *  - menu.js: the entry in the Settings menu.
 * Every byte is compared with what 4.51 has there before it is replaced, and read back after. */
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>
#include "1440p.h"
#include "unlock.h"
#include "data.h"
#define COUNT(a) (sizeof(a) / sizeof(a)[0])

/* ---- the display service ---- */
/* 1 = ours is in, 0 = as Sony made it, -1 = anything else */
static int service_state(pid_t pid)
{
    static const unsigned char none[sizeof SERVICE];
    unsigned char b[sizeof SERVICE];
    if (kernel_proc_copyout(pid, SERVICE_AT, b, sizeof b)) return -1;
    int on = !memcmp(b, SERVICE, sizeof b), off = !memcmp(b, none, sizeof b);
    for (size_t i = 0; i < COUNT(EDITS); i++) {
        if (kernel_proc_copyout(pid, EDITS[i].at, b, EDITS[i].n)) return -1;
        on &= !memcmp(b, EDITS[i].want, EDITS[i].n);
        off &= !memcmp(b, EDITS[i].orig, EDITS[i].n);
    }
    return on ? 1 : off ? 0 : -1;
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
    int ok = !kernel_proc_copyin(pid, &zero, SERVICE_LAST, 4) && service_write(pid, SERVICE_AT, SERVICE, sizeof SERVICE);
    size_t i = COUNT(EDITS);
    while (ok && i) { /* the first one starts it all: last */
        i--;
        ok = service_write(pid, EDITS[i].at, EDITS[i].want, EDITS[i].n);
        step("  service, %s: %s\n", EDITS[i].name, ok ? "changed" : "FAILED");
    }
    if (!ok)
        for (i = 0; i < COUNT(EDITS); i++) (void)service_write(pid, EDITS[i].at, EDITS[i].orig, EDITS[i].n);
    return ok;
}

/* ---- the kernel ---- */
static int kput(uint64_t a, const void *src, size_t n)
{
    unsigned char b[sizeof CAVE];
    (void)kernel_copyin(src, (intptr_t)a, n);
    return !kernel_copyout((intptr_t)a, b, n) && !memcmp(b, src, n);
}
static void call_to(unsigned at, unsigned to, unsigned char b[5])
{
    const uint32_t d = to - (at + 5);
    b[0] = 0xe8;
    memcpy(b + 1, &d, 4);
}
static int kernel_on(void)
{
    static unsigned char cave[sizeof CAVE], b[sizeof CAVE];
    unsigned char c[5];
    if ((uint64_t)KERNEL_ADDRESS_DATA_BASE != ktext + KDATA_OFFSET) { step("  kernel layout is different\n"); return 0; }
    /* everything as 4.51 has it? */
    for (size_t i = 0; i < COUNT(SITES); i++) {
        const uint64_t a = ktext + SITES[i].at;
        call_to(SITES[i].at, SITES[i].orig, c);
        if (!is_open(a, 5, 1)) { step("  %s: can't be written\n", SITES[i].name); return 0; }
        if (kernel_copyout((intptr_t)a, b, 5) || memcmp(b, c, 5)) { step("  %s: unexpected code\n", SITES[i].name); return 0; }
    }
    memcpy(cave, CAVE, sizeof cave);
    for (size_t i = 0; i < COUNT(TABS); i++) { /* the tables are written through the direct map: they are read-only */
        const uint64_t a = ktext + TABS[i].at, pa = kextract(a);
        if (!pa || kextract(a + TABS[i].n - 1) != pa + TABS[i].n - 1) { step("  %s: not found\n", TABS[i].name); return 0; }
        const uint64_t d = dmap(pa);
        if (kernel_copyout((intptr_t)d, b, TABS[i].n) || memcmp(b, CAVE + CAVE_OFF + TABS[i].pos, TABS[i].n)) { step("  %s: unexpected table\n", TABS[i].name); return 0; }
        memcpy(cave + CAVE_VAR + 8 + i * 8, &d, 8);
    }
    const uint64_t at = ktext + CAVE_AT;
    if (!is_open(at, sizeof cave, 1) || kernel_copyout((intptr_t)at, b, sizeof b)) { step("  padding can't be used\n"); return 0; }
    for (size_t i = 0; i < sizeof b; i++)
        if (b[i] != 0x90) { step("  padding is in use\n"); return 0; }
    /* the hooks, then the calls that go to them. They do nothing until the service switches them on */
    int ok = kput(at, cave, sizeof cave);
    size_t n = 0;
    while (ok && n < COUNT(SITES)) {
        call_to(SITES[n].at, SITES[n].hook, c);
        ok = kput(ktext + SITES[n].at, c, 5);
        n++;
    }
    if (!ok) { /* the hooks themselves stay: something may be in one right now */
        while (n--) { call_to(SITES[n].at, SITES[n].orig, c); (void)kput(ktext + SITES[n].at, c, 5); }
        step("  kernel: a write failed, put back\n");
        return 0;
    }
    step("  kernel: %zu calls changed\n", n);
    return 1;
}

int res1440_on(pid_t pid)
{
    const int state = service_state(pid);
    if (state) {
        say("  1440p: %s\n", state == 1 ? "already on" : "the display service is not as expected, NOTHING written");
        return state == 1 ? RES1440_ON : RES1440_NO;
    }
    ktext = (uint64_t)KERNEL_ADDRESS_TEXT_BASE;
    uint64_t cores[2];
    const int have = !cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof cores, (cpuset_t *)cores);
    step("  1440p: opening the kernel's code\n");
    int ok = unlock_begin();
    if (ok) {
        ok = kernel_on();
        unlock_end();
        ok = ok && ring_ok && service_on(pid);
    }
    if (have) (void)cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof cores, (const cpuset_t *)cores);
    step("  1440p: %s\n", !ring_ok ? "the IOMMU ring is NOT BACK" : ok ? "on" : "could not apply");
    return !ring_ok ? RES1440_REBOOT : ok ? RES1440_ON : RES1440_NO;
}
