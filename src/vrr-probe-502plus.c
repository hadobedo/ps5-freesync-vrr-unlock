/* vrr-probe-502+.elf - READ-ONLY probe for firmware that HAS the VRR setting (5.02 and newer), where the toggle is
 * greyed out because the display isn't an HDMI 2.1 VRR display (for example a FreeSync monitor over HDMI 2.0).
 * Nothing on the console is changed. It writes only:
 *  - /data/vrr-probe-502.txt: the report (also printed);
 *  - /data/vrr-probe-502/: a copy of the video service's (SceSysAvControl's) memory, one file per region, named
 *    <start address>-<protection>.bin, plus map.txt - for offline analysis of how this firmware decides on VRR.
 * The report has:
 *  - the firmware version and SceSysAvControl's memory map;
 *  - every place its code loads the /VIDEOOUT/vrr key id (0x0A720000), with the bytes around it;
 *  - its video settings table: every entry, and the current values the service works with (the u32 array right
 *    after the table on 4.51: table + N * 0x10, one value per entry);
 *  - every EDID (the monitor's own description, which holds its FreeSync / VRR range) found in its memory, with
 *    the bytes before and after it, to find where the service keeps what it parsed from it;
 *  - the strings in its memory that name VRR or FreeSync. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <unistd.h>
#include <ps5/kernel.h>

#define KEY_VRR 0x0A720000u
#define REPORT "/data/vrr-probe-502.txt"
#define DUMPDIR "/data/vrr-probe-502"
#define CHUNK 0x10000
#define MAX_CODE_HITS 32
#define MAX_STR_HITS 80
#define MAX_TABLES 8
#define MAX_EDID 8
#define DUMP_REGION_MAX (32UL << 20) /* a region bigger than this is not copied (heaps of other data) */
#define DUMP_TOTAL_MAX (192UL << 20)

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

static int ci_has(const uint8_t *b, size_t n, const char *w)
{
    const size_t k = strlen(w);
    if (n < k)
        return 0;
    for (size_t i = 0; i < k; i++)
        if ((b[i] | 0x20) != w[i])
            return 0;
    return 1;
}

struct region {
    uint64_t s, e;
    int prot, type;
};

int main(void)
{
    g_out = fopen(REPORT, "w");
    const uint32_t fw = kernel_get_fw_version();
    say("vrr-probe-502+ 1 | firmware %#010x (%x.%02x)\n", fw, (fw >> 24) & 0xff, (fw >> 16) & 0xff);

    const pid_t pid = find_pid("SceSysAvControl");
    say("SceSysAvControl pid %d\n", pid);
    if (pid < 0) {
        say("SceSysAvControl not found: nothing else to report\n");
        if (g_out)
            fclose(g_out);
        return 1;
    }

    /* the memory map (sysctl kern.proc.vmmap: struct kinfo_vmentry, size at +0, type +4, start +8, end +16, prot +56) */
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

    /* the memory copy */
    mkdir(DUMPDIR, 0777);
    FILE *map = fopen(DUMPDIR "/map.txt", "w");
    if (map)
        fprintf(map, "firmware %#010x SceSysAvControl pid %d\n", fw, pid);
    static uint8_t buf[CHUNK + 16];
    uint64_t total = 0;
    int ndumped = 0;
    for (int r = 0; r < nr; r++) {
        const uint64_t sz = rg[r].e - rg[r].s;
        if (!(rg[r].prot & 5) || sz > DUMP_REGION_MAX || total + sz > DUMP_TOTAL_MAX) {
            if (map)
                fprintf(map, "%#lx-%#lx prot %d type %d: not copied\n", (unsigned long)rg[r].s, (unsigned long)rg[r].e,
                        rg[r].prot, rg[r].type);
            continue;
        }
        char path[128];
        snprintf(path, sizeof path, DUMPDIR "/%09lx-p%d.bin", (unsigned long)rg[r].s, rg[r].prot);
        FILE *f = fopen(path, "wb");
        if (!f)
            continue;
        uint64_t bad = 0;
        for (uint64_t a = rg[r].s; a < rg[r].e; a += CHUNK) {
            const size_t n = (rg[r].e - a) < CHUNK ? (size_t)(rg[r].e - a) : CHUNK;
            if (kernel_proc_copyout(pid, a, buf, n)) {
                memset(buf, 0, n);
                bad += n;
            }
            fwrite(buf, 1, n, f);
        }
        fclose(f);
        total += sz;
        ndumped++;
        if (map)
            fprintf(map, "%#lx-%#lx prot %d type %d: %s%s\n", (unsigned long)rg[r].s, (unsigned long)rg[r].e, rg[r].prot,
                    rg[r].type, path + sizeof DUMPDIR, bad ? " (some parts unreadable, zero-filled)" : "");
    }
    if (map)
        fclose(map);
    say("\n== memory copy: %d region(s), %lu KiB in " DUMPDIR "/ (map.txt lists them)\n", ndumped,
        (unsigned long)(total >> 10));

    /* one pass: key loads in code, the settings table, EDIDs, strings */
    uint64_t code_hits[MAX_CODE_HITS], tables[MAX_TABLES], edids[MAX_EDID];
    int ncode = 0, ntab = 0, nedid = 0, nstr = 0;
    static const uint8_t EDID_HDR[8] = {0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00};
    for (int r = 0; r < nr; r++) {
        if (!(rg[r].prot & 5) || rg[r].e - rg[r].s > 0x8000000)
            continue;
        for (uint64_t a = rg[r].s; a < rg[r].e; a += CHUNK) {
            const size_t n = (rg[r].e - a) < CHUNK ? (size_t)(rg[r].e - a) : CHUNK;
            if (kernel_proc_copyout(pid, a, buf, n))
                break;
            for (size_t i = 0; i + 16 <= n; i++) {
                if ((rg[r].prot & 4) && buf[i] == 0x00 && buf[i + 1] == 0x00 && buf[i + 2] == 0x72 &&
                    buf[i + 3] == 0x0a && ncode < MAX_CODE_HITS && i >= 1)
                    code_hits[ncode++] = a + i - 1;
                if (rg[r].prot & 4)
                    continue;
                if ((i & 3) == 0 && i + 0x24 <= n && ntab < MAX_TABLES) {
                    uint32_t k0, k1, k2;
                    memcpy(&k0, buf + i, 4);
                    memcpy(&k1, buf + i + 0x10, 4);
                    memcpy(&k2, buf + i + 0x20, 4);
                    if (k0 == 0x0A030000u && k1 == 0x0A210000u && k2 == 0x0A040000u)
                        tables[ntab++] = a + i;
                }
                if (nedid < MAX_EDID && !memcmp(buf + i, EDID_HDR, 8))
                    edids[nedid++] = a + i;
                if (nstr < MAX_STR_HITS && (ci_has(buf + i, n - i, "vrr") || ci_has(buf + i, n - i, "freesync") ||
                                            ci_has(buf + i, n - i, "adaptive"))) {
                    size_t b0 = i;
                    while (b0 > 0 && i - b0 < 64 && buf[b0 - 1] >= 0x20 && buf[b0 - 1] < 0x7f)
                        b0--;
                    char s[128] = {0};
                    size_t k = 0;
                    for (size_t j = b0; j < n && k < sizeof s - 1 && buf[j] >= 0x20 && buf[j] < 0x7f; j++)
                        s[k++] = (char)buf[j];
                    if (k >= 4) {
                        if (nstr == 0)
                            say("\n== strings with \"vrr\", \"freesync\" or \"adaptive\"\n");
                        say("  %#011lx  \"%s\"\n", (unsigned long)(a + b0), s);
                        nstr++;
                        i = b0 + k;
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

    say("\n== video settings table: %d found\n", ntab);
    for (int t = 0; t < ntab; t++) {
        say("  table #%d at %#lx\n", t, (unsigned long)tables[t]);
        static char names[64][40];
        int ne = 0;
        for (int e = 0; e < 64; e++) {
            uint32_t w[4] = {0};
            if (kernel_proc_copyout(pid, tables[t] + (uint64_t)e * 0x10, w, 16))
                break;
            if (w[0] == 0 || (w[0] & 0xffff) != 0 || w[3] != 0)
                break;
            memset(names[e], 0, sizeof names[e]);
            if (w[2] >= 0x400000 && kernel_proc_copyout(pid, w[2], names[e], sizeof names[e] - 1) == 0)
                for (size_t k = 0; k < sizeof names[e]; k++)
                    if (names[e][k] && (names[e][k] < 0x20 || names[e][k] >= 0x7f))
                        names[e][k] = 0;
            say("    entry %2d (+%#05x): key %#010x stored %u \"%s\"%s\n", e, e * 0x10, w[0], w[1], names[e],
                w[0] == KEY_VRR ? "   <- /VIDEOOUT/vrr" : "");
            ne++;
        }
        /* on 4.51 the values the service works with follow the table: table + N * 0x10, one u32 per entry */
        const uint64_t vals = tables[t] + (uint64_t)ne * 0x10;
        say("  %d entries; the words after the table (on 4.51 the current values, one per entry, at %#lx):\n", ne,
            (unsigned long)vals);
        for (int e = 0; e < ne; e++) {
            uint32_t v = 0;
            kernel_proc_copyout(pid, vals + (uint64_t)e * 4, &v, 4);
            say("    [%2d] %-32s %u (%#x)\n", e, names[e], v, v);
        }
        hexdump(pid, vals, 0x100);
    }

    say("\n== EDIDs (the monitor's description) in memory: %d\n", nedid);
    for (int h = 0; h < nedid; h++) {
        say("  #%d at %#lx: 0x80 bytes before, then 0x200 from the EDID's start\n", h, (unsigned long)edids[h]);
        hexdump(pid, edids[h] - 0x80, 0x80);
        say("  > EDID\n");
        hexdump(pid, edids[h], 0x200);
    }

    say("\ndone: %d code place(s), %d table(s), %d EDID(s), %d string(s), %d region(s) copied.\n"
        "Send " REPORT " and the folder " DUMPDIR "/ (FTP).\n",
        ncode, ntab, nedid, nstr, ndumped);
    if (g_out)
        fclose(g_out);
    return 0;
}
