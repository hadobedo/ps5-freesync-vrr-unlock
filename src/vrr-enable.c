/* vrr-enable.elf / vrr-disable.elf - standalone system VRR switch for PS5 4.51 (SceSysAvControl).
 * Retail 4.51 has no /VIDEOOUT/vrr registry entry, so SceSysAvControl never enables VRR. This:
 *  1. code patch at 0x414069 (its /VIDEOOUT/vrr read): bf 00 00 72 0a eb 20 -> b8 02 00 00 00 eb 70
 *     (the key always reads as 2 = adaptive), page protection restored afterwards;
 *  2. video table (0x4cea08) entry 20 stored value (0x4ceb4c) = 2, so partial re-reads also give 2.
 *  3. the kernel's VRR flag (dce cmd 0x26 = 7, kernel global ktext+0x32c1848), only if SceSysAvControl found
 *     FreeSync or HDMI 2.1 VRR in the monitor's EDID. A game reads this flag when it opens its video port and
 *     then hands the kernel its VRR range; SceSysAvControl would set it itself, but only during the launch's
 *     mode switch, after the port is open - hence the old "launch, close, launch again".
 * Then launch the game once: SceSysAvControl's mode switch turns VRR on for the display, and the range the game
 * gave at port open is applied by the same commit.
 * Every write is refused unless the current bytes/table are exactly what 4.51 has. Reboot undoes it.
 * VRR_ON=1 enable, 0 disable (original bytes + value 0). Nothing else is touched. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <ps5/kernel.h>

#ifndef VRR_ON
#define VRR_ON 1
#endif
#define CODE  0x414069UL
#define TBL   0x4cea08UL
#define E20V  (TBL + 0x144)
#define SINK  (0x4cc058UL + 0x39a8)   /* SceSysAvControl's sink record: +0x365 bit 0 FreeSync, +0x368 HDMI 2.1 VRR */
#define KFLAG 0x32c1848UL             /* kernel VRR flag (dce cmd 0x26) */
static const uint8_t ORIG[7] = {0xbf, 0x00, 0x00, 0x72, 0x0a, 0xeb, 0x20};
static const uint8_t NEWB[7] = {0xb8, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x70};

/* on-screen notification (ps5-payload-sdk samples/hello_world), for people who send the payload from a GUI or a
 * phone and never see the text output; also printed */
typedef struct notify_request {
    char useless1[45];
    char message[3075];
} notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);
static void notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void notify(const char *fmt, ...)
{
    notify_request_t req;
    memset(&req, 0, sizeof req);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(req.message, sizeof req.message, fmt, ap);
    va_end(ap);
    printf("  [notification] %s\n", req.message);
    fflush(stdout);
    (void)sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}
#define FAIL_MSG "VRR unlock: could not apply.\nReboot and try again."

static pid_t find_pid(const char *name)
{
    for (pid_t p = 1; p < 4096; p++) {
        int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, p};
        unsigned char kp[2048]; size_t len = sizeof kp;
        if (sysctl(mib, 4, kp, &len, NULL, 0) || len < 0x1bf + 20) continue;
        if (strstr((const char *)kp + 0x1bf, name)) return p;
    }
    return -1;
}
static uint32_t rd(pid_t pid, uint64_t a) { uint32_t v = 0xdeadbeef; kernel_proc_copyout(pid, a, &v, 4); return v; }
static void hx(const char *t, const uint8_t *b) { printf("  %s:", t); for (int i = 0; i < 7; i++) printf(" %02x", b[i]); printf("\n"); }

static int set_code(pid_t pid, const uint8_t *want, const uint8_t *other)
{
    uint8_t cur[7] = {0};
    if (kernel_proc_copyout(pid, CODE, cur, 7)) { printf("  code: read failed\n"); return -1; }
    hx("code now", cur);
    if (!memcmp(cur, want, 7)) { printf("  code: already as wanted\n"); return 0; }
    if (memcmp(cur, other, 7)) { printf("  code: unexpected bytes (not 4.51?), NOT writing\n"); return -1; }
    const intptr_t page = CODE & ~0x3fffUL;
    int prot = kernel_get_vmem_protection(pid, page, 0x4000);
    if (prot < 0) { printf("  code: cannot read protection, NOT writing\n"); return -1; }
    if (kernel_mprotect(pid, page, 0x4000, prot | 2)) { printf("  code: mprotect failed, NOT writing\n"); return -1; }
    int rc = kernel_proc_copyin(pid, want, CODE, 7);
    int rc2 = kernel_mprotect(pid, page, 0x4000, prot);
    kernel_proc_copyout(pid, CODE, cur, 7);
    hx("code after", cur);
    printf("  code: write rc=%d, protection %#x restored rc=%d -> %s\n", rc, prot, rc2, memcmp(cur, want, 7) ? "MISMATCH" : "OK");
    return (rc || memcmp(cur, want, 7)) ? -1 : 0;
}

static uint64_t kflag(void) { uint64_t v = 0; kernel_copyout(KERNEL_ADDRESS_TEXT_BASE + KFLAG, &v, 8); return v; }

/* the kernel's VRR flag through /dev/dce cmd 0x26, the call libSceVideoOut's SetVrrSetting makes (needs cap bit 62) */
static int set_kflag(uint64_t want)
{
    uint64_t cur = kflag();
    if (cur == want) { printf("  kernel VRR flag already %lu\n", (unsigned long)want); return 0; }
    if (cur > 7) { printf("  kernel VRR flag %#lx unexpected, NOT writing\n", (unsigned long)cur); return -1; }
    uint8_t caps[16] = {0};
    kernel_get_ucred_caps(getpid(), caps);
    if (!((caps[7] >> 6) & 1)) { printf("  no cap bit 62, kernel VRR flag NOT set\n"); return -1; }
    int fd = open("/dev/dce", O_RDWR);
    if (fd < 0) { printf("  open /dev/dce failed errno=%d, kernel VRR flag NOT set\n", errno); return -1; }
    uint8_t req[32];
    memset(req, 0, sizeof req);
    *(uint32_t *)(req + 0x00) = 0x26;
    *(uint64_t *)(req + 0x18) = want;
    int rc = ioctl(fd, 0x80208218, req);
    int err = rc ? errno : 0;
    close(fd);
    printf("  kernel VRR flag %lu -> %lu rc=%d errno=%d (readback %lu)\n", (unsigned long)cur, (unsigned long)want, rc, err,
           (unsigned long)kflag());
    return (rc || kflag() != want) ? -1 : 0;
}

int main(void)
{
    const uint32_t fw = kernel_get_fw_version();
    if ((fw >> 16) != 0x0451) {
        printf("vrr-enable: firmware %#x is not 4.51, NOTHING written\n", fw);
        notify("VRR unlock: firmware %x.%02x is not supported yet (4.51 only).\nNothing changed.", fw >> 24, (fw >> 16) & 0xff);
        return 1;
    }
    pid_t pid = find_pid("SceSysAvControl");
    printf("vrr-%s pid=%d\n", VRR_ON ? "enable" : "disable", pid);
    if (pid < 0) { printf("  SceSysAvControl not found\n"); notify(FAIL_MSG); return 1; }

    uint32_t k0 = rd(pid, TBL), k20 = rd(pid, TBL + 0x140), k21 = rd(pid, TBL + 0x150);
    uint32_t e20 = rd(pid, E20V), work = rd(pid, TBL + 0x1b0), mt = rd(pid, TBL + 0x1b4);
    printf("  table: key0 %#x k20 %#x k21 %#x | v_vrr stored %u working %u | monitor_type %u\n", k0, k20, k21, e20, work, mt);
    if (k0 != 0x0A030000 || k20 != 0x0A720000 || k21 != 0x0A730000) { printf("  table not found (not 4.51?), NOTHING written\n"); notify(FAIL_MSG); return 1; }

    if (set_code(pid, VRR_ON ? NEWB : ORIG, VRR_ON ? ORIG : NEWB)) { notify(FAIL_MSG); return 1; }

    uint32_t v = VRR_ON ? 2 : 0;
    if (e20 == v)
        printf("  v_vrr stored value already %u\n", v);
    else if (e20 > 2)
        { printf("  v_vrr stored value %u unexpected, NOT writing\n", e20); notify(FAIL_MSG); return 1; }
    else {
        int rc = kernel_proc_copyin(pid, &v, E20V, 4);
        printf("  v_vrr stored value %u -> %u rc=%d (readback %u)\n", e20, v, rc, rd(pid, E20V));
    }
    /* the kernel flag: on only when the monitor reported VRR (a fixed-refresh TV keeps the game's video port as is) */
    int kf = 0, vrr_monitor = 0;
    if (VRR_ON) {
        uint8_t sk[4] = {0};
        kernel_proc_copyout(pid, SINK + 0x365, sk, 4);
        const int fs = sk[0] & 1, hdmi = sk[3] != 0;
        printf("  monitor: FreeSync %d (%u-%u Hz) HDMI 2.1 VRR %d\n", fs, sk[1], sk[2], hdmi);
        vrr_monitor = fs || hdmi;
        if (vrr_monitor)
            kf = set_kflag(7);
        else
            printf("  the monitor reports no VRR: kernel VRR flag left alone (VRR stays off on this display)\n");
    } else
        kf = set_kflag(0);

    if (VRR_ON && !vrr_monitor)
        notify("VRR unlock: this display reports no VRR (FreeSync / HDMI 2.1 VRR).\nNothing will change on it.");
    else if (VRR_ON && !kf)
        notify("VRR on. Launch your game.\n(Already running? Close it and launch it again.)");
    else if (VRR_ON)
        notify("VRR on. Launch your game, close it,\nthen launch it again.");
    else
        notify("VRR off");
    fflush(stdout);
    return 0;
}
