/* vrr-probe.elf - READ-ONLY. Collects what vrr-enable needs to support another firmware, and writes it to
 * /data/vrr-probe.txt (and stdout):
 *  - the firmware version;
 *  - SceSysAvControl's memory map;
 *  - every place its code loads the /VIDEOOUT/vrr key id (0x0A720000), with the bytes around it;
 *  - its video settings table (keys 0x0A030000, 0x0A210000, 0x0A040000, ... at a 0x10 stride): every entry, and the
 *    words vrr-enable reads past it (+0x1b0 VRR, +0x1b4 monitor type on 4.51);
 *  - the strings in its memory that name VRR;
 *  - on 4.51 only: the kernel's VRR flag (dce), the monitor's VRR support as SceSysAvControl read it from the EDID,
 *    and the kernel's display-port VRR state.
 * Nothing is written anywhere except the report file. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <unistd.h>
#include <ps5/kernel.h>

#define KEY_VRR 0x0A720000u
#define REPORT "/data/vrr-probe.txt"
#define CHUNK 0x10000
#define MAX_CODE_HITS 32
#define MAX_STR_HITS 40
#define MAX_TABLES 8

static FILE *g_out;

static void say(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    if (g_out) {
        va_start(a, fmt);
        vfprintf(g_out, fmt, a);
        va_end(a);
    }
}

static pid_t find_pid(const char *name)
{
    for (pid_t p = 1; p < 4096; p++) {
        int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, p};
        unsigned char kp[2048];
        size_t len = sizeof kp;
        if (sysctl(mib, 4, kp, &len, NULL, 0) || len < 0x1bf + 20)
            continue;
        if (strstr((const char *)kp + 0x1bf, name))
            return p;
    }
    return -1;
}

static void hexdump(pid_t pid, uint64_t from, size_t n)
{
    uint8_t b[16];
    for (size_t o = 0; o < n; o += 16) {
        if (kernel_proc_copyout(pid, from + o, b, 16)) {
            say("    %#011lx  (unreadable)\n", (unsigned long)(from + o));
            continue;
        }
        say("    %#011lx ", (unsigned long)(from + o));
        for (int i = 0; i < 16; i++)
            say(" %02x", b[i]);
        say("\n");
    }
}

struct region {
    uint64_t s, e;
    int prot, type;
};

int main(void)
{
    g_out = fopen(REPORT, "w");
    const uint32_t fw = kernel_get_fw_version();
    say("vrr-probe 2 | firmware %#010x (%x.%02x)\n", fw, (fw >> 24) & 0xff, (fw >> 16) & 0xff);

    const pid_t pid = find_pid("SceSysAvControl");
    say("SceSysAvControl pid %d\n", pid);
    if (pid < 0) {
        say("SceSysAvControl not found: nothing else to report\n");
        if (g_out)
            fclose(g_out);
        return 1;
    }

    /* the memory map (sysctl kern.proc.vmmap: struct kinfo_vmentry, size at +0, start +8, end +16, prot +56) */
    int mib[4] = {CTL_KERN, KERN_PROC, 32 /* KERN_PROC_VMMAP */, pid};
    size_t len = 0;
    if (sysctl(mib, 4, NULL, &len, NULL, 0) || !len) {
        say("vmmap size query failed\n");
        return 1;
    }
    len += 8192;
    unsigned char *vm = malloc(len);
    if (!vm || sysctl(mib, 4, vm, &len, NULL, 0)) {
        say("vmmap failed\n");
        return 1;
    }
    static struct region rg[512];
    int nr = 0;
    for (size_t o = 0; o + 64 < len && nr < 512;) {
        const int ss = *(int *)(vm + o);
        if (ss <= 0)
            break;
        rg[nr].s = *(uint64_t *)(vm + o + 8);
        rg[nr].e = *(uint64_t *)(vm + o + 16);
        rg[nr].prot = *(int *)(vm + o + 56);
        rg[nr].type = *(int *)(vm + o + 4);
        nr++;
        o += ss;
    }
    free(vm);
    say("\n== memory map: %d regions (prot 1 r, 2 w, 4 x)\n", nr);
    for (int i = 0; i < nr; i++)
        say("  %#011lx-%#011lx prot %d type %d (%lu KiB)\n", (unsigned long)rg[i].s, (unsigned long)rg[i].e, rg[i].prot,
            rg[i].type, (unsigned long)((rg[i].e - rg[i].s) >> 10));

    static uint8_t buf[CHUNK + 16];
    uint64_t code_hits[MAX_CODE_HITS], tables[MAX_TABLES], patched[4];
    int ncode = 0, ntab = 0, nstr = 0, npatched = 0;

    for (int r = 0; r < nr; r++) {
        /* readable or executable (the image's code is execute-only, prot 4, but kernel_proc_copyout reads it) */
        if (!(rg[r].prot & 5) || rg[r].e - rg[r].s > 0x8000000)
            continue;
        for (uint64_t a = rg[r].s; a < rg[r].e; a += CHUNK) {
            const size_t n = (rg[r].e - a) < CHUNK ? (size_t)(rg[r].e - a) : CHUNK;
            if (kernel_proc_copyout(pid, a, buf, n))
                break;
            for (size_t i = 0; i + 16 <= n; i++) {
                /* code: an instruction carrying the key as its 32-bit immediate (mov r32, imm: b8+r; mov
                 * r/m32, imm: c7; cmp: 3d / 81) - the byte before the key's 4 bytes, listed whatever it is */
                if ((rg[r].prot & 4) && buf[i] == 0x00 && buf[i + 1] == 0x00 && buf[i + 2] == 0x72 &&
                    buf[i + 3] == 0x0a && ncode < MAX_CODE_HITS && i >= 1)
                    code_hits[ncode++] = a + i - 1;
                /* vrr-enable's 4.51 patch already in place ("mov eax, 2; jmp +0x70"): the key's read is gone from it */
                if ((rg[r].prot & 4) && npatched < 4 && buf[i] == 0xb8 && buf[i + 1] == 0x02 && buf[i + 2] == 0 &&
                    buf[i + 3] == 0 && buf[i + 4] == 0 && buf[i + 5] == 0xeb && buf[i + 6] == 0x70)
                    patched[npatched++] = a + i;
                /* the table: three known keys at a 0x10 stride */
                if (!(rg[r].prot & 4) && (i & 3) == 0 && i + 0x24 <= n && ntab < MAX_TABLES) {
                    uint32_t k0, k1, k2;
                    memcpy(&k0, buf + i, 4);
                    memcpy(&k1, buf + i + 0x10, 4);
                    memcpy(&k2, buf + i + 0x20, 4);
                    if (k0 == 0x0A030000u && k1 == 0x0A210000u && k2 == 0x0A040000u)
                        tables[ntab++] = a + i;
                }
                /* strings that name VRR (case-insensitive "vrr") */
                if (!(rg[r].prot & 4) && nstr < MAX_STR_HITS && (buf[i] | 0x20) == 'v' && (buf[i + 1] | 0x20) == 'r' &&
                    (buf[i + 2] | 0x20) == 'r') {
                    size_t b0 = i;
                    while (b0 > 0 && i - b0 < 48 && buf[b0 - 1] >= 0x20 && buf[b0 - 1] < 0x7f)
                        b0--;
                    char s[112] = {0};
                    size_t k = 0;
                    for (size_t j = b0; j < n && k < sizeof s - 1 && buf[j] >= 0x20 && buf[j] < 0x7f; j++)
                        s[k++] = (char)buf[j];
                    if (k >= 4) {
                        if (nstr == 0)
                            say("\n== strings with \"vrr\" (read-only / data regions)\n");
                        say("  %#011lx  \"%s\"\n", (unsigned long)(a + b0), s);
                        nstr++;
                        i += k;
                    }
                }
            }
        }
    }

    say("\n== code loading the key %#x: %d place(s) (the line marked > holds the instruction)\n", KEY_VRR, ncode);
    for (int h = 0; h < ncode; h++) {
        uint8_t op = 0;
        kernel_proc_copyout(pid, code_hits[h], &op, 1);
        say("  #%d at %#lx (the byte before the key: %02x)\n", h, (unsigned long)code_hits[h], op);
        hexdump(pid, (code_hits[h] & ~0xfUL) - 0x60, 0x60);
        say("  > ");
        hexdump(pid, code_hits[h] & ~0xfUL, 0x10);
        hexdump(pid, (code_hits[h] & ~0xfUL) + 0x10, 0xa0);
    }

    for (int h = 0; h < npatched; h++)
        say("  vrr-enable's patch (b8 02 00 00 00 eb 70) found at %#lx: VRR was already enabled this boot, the original "
            "read is gone - run the probe after a reboot for the unpatched code\n", (unsigned long)patched[h]);

    say("\n== video settings table: %d found\n", ntab);
    for (int t = 0; t < ntab; t++) {
        say("  table #%d at %#lx\n", t, (unsigned long)tables[t]);
        /* entries: key (0xKKKK0000), stored value, a pointer to the setting's name, 0 */
        for (int e = 0; e < 64; e++) {
            uint32_t w[4] = {0};
            if (kernel_proc_copyout(pid, tables[t] + (uint64_t)e * 0x10, w, 16))
                break;
            if (w[0] == 0 || (w[0] & 0xffff) != 0 || w[3] != 0) {
                say("    entry %2d: %08x %08x %08x %08x  (not an entry: the list ends)\n", e, w[0], w[1], w[2], w[3]);
                break;
            }
            char name[40] = {0};
            if (w[2] >= 0x400000 && kernel_proc_copyout(pid, w[2], name, sizeof name - 1) == 0)
                for (size_t k = 0; k < sizeof name; k++)
                    if (name[k] && (name[k] < 0x20 || name[k] >= 0x7f))
                        name[k] = 0;
            say("    entry %2d (+%#05x): key %#010x value %u name@%#x \"%s\"%s\n", e, e * 0x10, w[0], w[1], w[2], name,
                w[0] == KEY_VRR ? "   <- /VIDEOOUT/vrr" : "");
        }
        say("  the words after it (4.51: +0x1b0 VRR working value, +0x1b4 monitor type):\n");
        hexdump(pid, tables[t] + 0x180, 0x60);
    }

    /* 4.51 only: the kernel's VRR flag (the dce global vrrdce found); other firmware keep it elsewhere */
    if ((fw >> 16) == 0x0451) {
        uint64_t v = 0;
        kernel_copyout(KERNEL_ADDRESS_TEXT_BASE + 0x32c1848, &v, 8);
        say("\n== kernel VRR flag (4.51 dce global): %#lx\n", (unsigned long)v);

        /* the monitor's VRR support as SceSysAvControl parsed it from the EDID. Its VRR policy (0x41a610) reads two
         * sink records of the object at 0x4cc058: A = +0x39a8 (A+0x368 HDMI 2.1 VRR, A+0x365 bit 0 FreeSync) and
         * B = +0x35a8 (B+0x369 flag, B+0x36a/+0x36c u16 HDMI 2.1 range, B+0x366/+0x367 u8 FreeSync range). */
        static const struct { const char *n; uint64_t a; } sinks[2] = {{"A (0x4cc058+0x39a8)", 0x4cfa00},
                                                                      {"B (0x4cc058+0x35a8)", 0x4cf600}};
        say("\n== monitor VRR support (SceSysAvControl sink records, 4.51)\n");
        for (int k = 0; k < 2; k++) {
            uint8_t b[16] = {0};
            uint16_t lo = 0, hi = 0;
            kernel_proc_copyout(pid, sinks[k].a + 0x360, b, 16);
            memcpy(&lo, b + 0xa, 2);
            memcpy(&hi, b + 0xc, 2);
            say("  sink %s +0x360:", sinks[k].n);
            for (int j = 0; j < 16; j++)
                say(" %02x", b[j]);
            say("\n    FreeSync bit %d range %u-%u Hz | HDMI 2.1 VRR %u flag %u range %u-%u Hz\n", b[5] & 1, b[6], b[7],
                b[8], b[9], lo, hi);
        }
        uint32_t w[2] = {0};
        kernel_proc_copyout(pid, 0x4cc058 + 0x2b60, w, 8);
        say("  SceSysAvControl VRR working value %u, monitor type %u\n", w[0], w[1]);

        /* the kernel side of the display ports (dce array 0x15ec830, stride 0x498): +0x360 "on vrr", +0x280 the
         * game's DRR range (cmd 0x3b), and the DRR owner */
        uint32_t owner = 0;
        kernel_copyout(KERNEL_ADDRESS_TEXT_BASE + 0x15f3b70, &owner, 4);
        say("\n== kernel display ports (4.51): DRR owner %#x\n", owner);
        for (int port = 0; port < 2; port++) {
            const uint64_t pa = KERNEL_ADDRESS_TEXT_BASE + 0x15ec830 + (uint64_t)port * 0x498;
            uint8_t on = 0, blk[8] = {0};
            uint32_t drr[10] = {0};
            kernel_copyout(pa + 0x360, &on, 1);
            kernel_copyout(pa + 0x128, blk, 8);
            kernel_copyout(pa + 0x280, drr, sizeof drr);
            say("  port %d: on vrr %u | VRR block type %u range %u-%u | DRR range en %u vmin %u vmax %u %u %u mHz\n", port, on,
                blk[0], blk[4] | blk[5] << 8, blk[6] | blk[7] << 8, drr[0] & 0xff, drr[1], drr[2], drr[3], drr[4]);
        }
    }

    say("\ndone: %d code place(s), %d table(s), %d string(s). Report: " REPORT "\n", ncode, ntab, nstr);
    if (g_out)
        fclose(g_out);
    return 0;
}
