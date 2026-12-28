/* unlock.h - makes the kernel's code writable on firmware 3.00 to 4.51, in memory only.
 *
 * The console's hypervisor keeps kernel code read-only. The way past it is ps5-linux's (source/hv_defeat_0304.c, GPL-3.0,
 * https://github.com/ps5-linux/ps5-linux-loader), which uses cragson's work (https://github.com/cragson/ps5-hen):
 *  1. open the protected memory ranges (TMR) that cover the hypervisor's per-core state (VMCB);
 *  2. switch nested paging off in each VMCB, written by the IOMMU, and make every core reload it (vmmcall);
 *  3. clear the execute-only bit and allow writes in the kernel's page tables.
 *  4. allow writes in the nested page tables and switch nested paging back on: left off, the console froze in our tests.
 *
 * The IOMMU command ring belongs to another processor of the console (A53), which keeps its own write position. So every
 * batch here is exactly one lap of the ring, filled up with commands that do nothing, and ends where it started. Moving
 * the position made GTA hang and the console panic. */
#ifndef UNLOCK_H
#define UNLOCK_H
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/param.h>
#include <sys/cpuset.h>
#include <ps5/kernel.h>

/* a line in vrr-on's log, on the drive before the next step: a panic still leaves how far it got */
#define step(...) do { say(__VA_ARGS__); say_sync(); } while (0)

/* what differs between firmware versions (from ps5-linux): the first core's VMCB in memory, and the kernel's pointer to
 * its IOMMU data, from the start of the kernel's code */
static const struct unlock { uint16_t from, to; uint64_t vmcb, iommu; } UNLOCK[] = {
    {0x0300, 0x0321, 0x6290b000, 0x33175e0}, {0x0400, 0x0451, 0x62a05000, 0x33c7680}};
static const uint16_t UNLOCK_FW[] = {0x0300, 0x0310, 0x0320, 0x0321, 0x0400, 0x0402, 0x0403, 0x0450, 0x0451};
static const struct unlock *unlock_for(uint16_t fw)
{
    for (size_t i = 0; i < sizeof UNLOCK_FW / sizeof UNLOCK_FW[0]; i++)
        for (size_t j = 0; UNLOCK_FW[i] == fw && j < sizeof UNLOCK / sizeof UNLOCK[0]; j++)
            if (fw >= UNLOCK[j].from && fw <= UNLOCK[j].to) return &UNLOCK[j];
    return NULL;
}
#define VM_PMAP        0x1d0 /* the pointer in struct vmspace, 3.00 to 4.51 (the SDK has where the pmap itself is) */
#define VMCB_STRIDE    0x3000UL
#define VMCB_NP        0x90 /* nested paging and its like: 9 when on */
#define VMCB_NCR3      0xb0
#define N_CORES        16

/* TMR registers over ECAM: bus 0, device 0x18, function 2 */
#define TMR_PA         (0xf0000000UL + 0x18 * 0x8000 + 2 * 0x1000)
#define TMR_CONFIG(n)  ((uint32_t)(n) * 0x10 + 8)
#define TMR_OPEN       0x3f07u

#define RING_HEAD      0xa000
#define RING_TAIL      0xa008
#define RING_MASK      0x1fffUL
#define RING_CMD       16
#define RING_SLOTS     ((int)((RING_MASK + 1) / RING_CMD))

#define PTE_P    (1UL << 0)
#define PTE_RW   (1UL << 1)
#define PTE_PS   (1UL << 7)
#define PTE_G    (1UL << 8)
#define PTE_XO   (1UL << 58)
#define PTE_NX   (1UL << 63)
#define PTE_ADDR 0x000ffffffffff000UL
#define PA_END   (1UL << 36) /* no memory address is above this */

static uint64_t ktext, kdata, vmcb_pa, pml4, dmap_base, tmr_base, ring_mmio, ring_mem, ring_pos;
static int ring_ok = 1, ring_cmds; /* 0 = the ring is not where it was: only a reboot helps */

static uint64_t k64(uint64_t a) { uint64_t v = 0; (void)kernel_copyout((intptr_t)a, &v, 8); return v; }
static uint32_t k32(uint64_t a) { uint32_t v = 0; (void)kernel_copyout((intptr_t)a, &v, 4); return v; }
static void put64(uint64_t a, uint64_t v) { (void)kernel_copyin(&v, (intptr_t)a, 8); }
static void put32(uint64_t a, uint32_t v) { (void)kernel_copyin(&v, (intptr_t)a, 4); }
static int in_kernel(uint64_t a) { return (a >> 48) == 0xffff; }
static uint64_t dmap(uint64_t pa) { return dmap_base + pa; }

static uint32_t tmr_read(uint32_t reg) { put32(tmr_base + 0x80, reg); return k32(tmr_base + 0x84); }
static void tmr_write(uint32_t reg, uint32_t v) { put32(tmr_base + 0x80, reg); put32(tmr_base + 0x84, v); }

static void pin(int core)
{
    const uint64_t m[2] = {1UL << core, 0};
    (void)cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof m, (const cpuset_t *)m);
}

/* ---- the IOMMU's command ring ---- */
static void ring_send(const uint32_t cmd[4])
{
    if (k64(ring_mmio + RING_TAIL) != ring_pos) { ring_ok = 0; return; } /* somebody else used it meanwhile */
    const uint64_t next = (ring_pos + RING_CMD) & RING_MASK;
    if (kernel_copyin(cmd, (intptr_t)(ring_mem + ring_pos), RING_CMD) < 0) { ring_ok = 0; return; }
    put64(ring_mmio + RING_TAIL, next);
    ring_pos = next;
    ring_cmds++;
    for (int spin = 0; spin < 200000; spin++)
        if (k64(ring_mmio + RING_HEAD) == next) return;
    ring_ok = 0;
}
/* nested paging := v on every core, as one full lap of the ring. 1 = done and the ring is back where it was */
static int nested_paging(uint64_t v)
{
    static const uint32_t nothing[4] = {0, 0x10000000, 0, 0}; /* COMPLETION_WAIT without a store */
    const uint64_t start = ring_pos = k64(ring_mmio + RING_TAIL);
    if (k64(ring_mmio + RING_HEAD) != start || start > RING_MASK || start % RING_CMD) { step("  IOMMU ring busy\n"); if (ring_cmds) ring_ok = 0; return 0; }
    for (int i = 0; i < RING_SLOTS && ring_ok; i++) {
        const uint64_t pa = vmcb_pa + (uint64_t)i * VMCB_STRIDE + VMCB_NP;
        const uint32_t store[4] = {(uint32_t)pa | 5, (uint32_t)(pa >> 32) | 0x10000000, (uint32_t)v, (uint32_t)(v >> 32)};
        ring_send(i < N_CORES ? store : nothing);
    }
    ring_ok &= k64(ring_mmio + RING_TAIL) == start && k64(ring_mmio + RING_HEAD) == start;
    step("  nested paging = %lu on %d cores, ring %s\n", (unsigned long)v, N_CORES, ring_ok ? "back where it was" : "NOT BACK");
    return ring_ok;
}

/* every core leaves to the hypervisor once and comes back with the changed VMCB */
static sigjmp_buf vm_env;
static void on_sigill(int sig) { (void)sig; siglongjmp(vm_env, 1); }
static void reload_vmcbs(void)
{
    void (*const old)(int) = signal(SIGILL, on_sigill);
    for (int i = 0; i < N_CORES; i++) {
        pin(i);
        if (!sigsetjmp(vm_env, 1)) __asm__ volatile("vmmcall");
    }
    (void)signal(SIGILL, old);
}

/* ---- the kernel's page tables ---- */
/* the entry that maps va and its size, *at = where the entry is. 0 = not mapped */
static uint64_t leaf(uint64_t va, uint64_t *at, uint64_t *size)
{
    uint64_t table = pml4;
    for (int shift = 39;; shift -= 9) {
        const uint64_t a = table + ((va >> shift) & 0x1ff) * 8, e = k64(a);
        if (!(e & PTE_P)) return 0;
        if (shift == 12 || (shift < 39 && (e & PTE_PS))) {
            if (at) *at = a;
            if (size) *size = 1UL << shift;
            return e;
        }
        table = dmap(e & PTE_ADDR);
    }
}
/* where va is in memory, 0 when not mapped */
static uint64_t kextract(uint64_t va)
{
    uint64_t size;
    const uint64_t e = leaf(va, NULL, &size);
    return e ? (e & PTE_ADDR & ~(size - 1)) | (va & (size - 1)) : 0;
}
/* 1 = n bytes at va can be written (and run, for code) */
static int is_open(uint64_t va, size_t n, int code)
{
    for (int i = 0; i < 2; i++) {
        const uint64_t e = leaf(i ? va + n - 1 : va, NULL, NULL);
        if (!(e & PTE_P) || !(e & PTE_RW) || (code && (e & PTE_NX))) return 0;
    }
    return 1;
}
static uint64_t opened(uint64_t e) { return (e | PTE_RW) & ~(PTE_XO | PTE_NX); }
static int open_entry(uint64_t at, uint64_t e)
{
    if (opened(e) == e) return 0;
    put64(at, opened(e));
    return 1;
}
/* kernel code: writes allowed, execute-only off, at every level */
static int open_text(void)
{
    int n = 0;
    for (uint64_t va = ktext & ~0x1fffffUL; va < kdata; va += 0x200000) {
        uint64_t table = pml4;
        for (int shift = 39; shift >= 21; shift -= 9) {
            const uint64_t a = table + ((va >> shift) & 0x1ff) * 8, e = k64(a);
            if (!(e & PTE_P)) { table = 0; break; }
            n += open_entry(a, e);
            if (shift < 39 && (e & PTE_PS)) { table = 0; break; }
            table = dmap(e & PTE_ADDR);
        }
        for (int i = 0; table && i < 512; i++) {
            const uint64_t e = k64(table + (uint64_t)i * 8);
            if (e & PTE_P) n += open_entry(table + (uint64_t)i * 8, e);
        }
    }
    return n;
}
/* drops every core's cached translations, global ones too: the kernel does that when it unmaps a pipe's buffer whose
 * page has lost its global bit */
static int flush_all(void)
{
    static char data[0x10000];
    int fd[2], ok = 0;
    if (pipe2(fd, O_NONBLOCK)) return 0;
    const ssize_t n = write(fd[1], data, sizeof data);
    close(fd[1]);
    if (n > 0) {
        const uint64_t p = (uint64_t)kernel_get_proc_file(-1, fd[0]), buf = in_kernel(p) ? k64(p + 0x10) : 0;
        uint64_t at;
        const uint64_t e = in_kernel(buf) ? leaf(buf, &at, NULL) : 0;
        if (e) { put64(at, e & ~PTE_G); ok = 1; }
    }
    close(fd[0]);
    return ok;
}
/* the nested page tables: writes allowed, execute-only off */
static int open_nested(int level, uint64_t pa)
{
    int n = 0;
    for (int i = 0; i < 512; i++) {
        const uint64_t a = dmap(pa + (uint64_t)i * 8), e = k64(a), w = (e | PTE_RW) & ~PTE_XO;
        if (!(e & PTE_P)) continue;
        if (w != e) { put64(a, w); n++; }
        if (level < 3 && !(level && (e & PTE_PS))) n += open_nested(level + 1, e & PTE_ADDR);
    }
    return n;
}

/* our own page tables, which share the kernel's half with every process, and where the kernel has all memory mapped.
 * 0 = not as expected */
static int find_dmap(void)
{
    const uint64_t proc = (uint64_t)kernel_get_proc(getpid()), vm = in_kernel(proc) ? k64(proc + (uint64_t)KERNEL_OFFSET_PROC_P_VMSPACE) : 0;
    const uint64_t pmap = in_kernel(vm) ? k64(vm + VM_PMAP) : 0;
    if (!in_kernel(pmap)) return 0;
    pml4 = k64(pmap + 0x20);
    const uint64_t cr3 = k64(pmap + 0x28);
    dmap_base = pml4 - cr3;
    if (!in_kernel(pml4) || !cr3 || cr3 >= PA_END || cr3 & 0xfff || !in_kernel(dmap_base) || dmap_base & 0x3fffffff) return 0;
    const uint64_t pa = kextract(kdata);
    return pa && pa < PA_END && k64(dmap(pa)) == k64(kdata);
}
/* 1 = kernel code can be written now. 0 = nothing was changed that matters, unless !ring_ok */
static int unlock(const struct unlock *u)
{
    static const int cfg[] = {5, 16, 17, 18};
    if (!find_dmap()) { step("  page tables not as expected\n"); return 0; }
    const uint64_t sc = k64(ktext + u->iommu);
    if (!in_kernel(sc)) { step("  no IOMMU\n"); return 0; }
    ring_mmio = k64(sc + 0x40);
    ring_mem = k64(sc + 0x78);
    if (!in_kernel(ring_mmio) || !in_kernel(ring_mem)) { step("  unexpected addresses\n"); return 0; }
    vmcb_pa = u->vmcb;
    pin(0);
    tmr_base = dmap(TMR_PA);
    for (int i = 0; i < 4; i++) {
        tmr_write(TMR_CONFIG(cfg[i]), TMR_OPEN);
        if (tmr_read(TMR_CONFIG(cfg[i])) != TMR_OPEN) { step("  protected range %d stays closed\n", cfg[i]); return 0; }
    }
    pin(9);
    if (!nested_paging(0)) return 0;
    reload_vmcbs();
    step("  %d page table entries opened\n", open_text());
    if (!flush_all()) step("  flush failed\n"); /* kernel_on() checks what can be written */
    const uint64_t ncr3 = k64(dmap(vmcb_pa + VMCB_NCR3)) & PTE_ADDR;
    if (!ncr3 || ncr3 >= PA_END) { step("  the nested page tables are not where expected\n"); return ring_ok = 0; }
    step("  %d nested entries opened\n", open_nested(0, ncr3));
    const int ok = nested_paging(9);
    reload_vmcbs();
    return ok;
}
#endif
