/* vrr-test-1360-on.elf / vrr-test-1360-off.elf - TEST for PS5 firmware 13.60: FreeSync over HDMI.
 * 13.60's video service (SceSysAvControl) has a complete FreeSync path (VRR display modes with the monitor's FreeSync
 * range), but it only runs when the stored setting v_vrr_monitor_type (registry key 0x0A730000) is exactly 2; it is
 * 0 by default and not in the Settings menu (4.51 accepted 0 or 2). In the video service's memory only (nothing is
 * written to the registry; a reboot undoes everything), this:
 *  1. code patch at 0x404db3 (its read of 0x0A730000, including the "reset" check before it):
 *     80 bd 30 fd ff ff 00 0f 85 10 02 00 00 bf 00 00 73 0a e9 46 02 00 00
 *     -> b8 02 00 00 00 e9 af 02 00 00 + 13 x 90  (mov eax,2; jmp to the store at 0x40506c), so every re-read gives 2;
 *  2. the settings block (0x4eb348) entry 34 stored value (+0x224) = 2, so partial re-reads also give 2;
 *  3. the current value v_vrr_monitor_type (+0x2e4) = 2.
 * Then launch the game (one launch is enough on 13.60; if it is running already, close it and launch it again).
 * Verified by a tester (FreeSync monitor over HDMI 2.0, 60-165 Hz): VRR engages.
 * Every write is refused unless the current bytes/values are exactly what 13.60 has. Reports to /data/vrr-test-1360.txt.
 * VRR_ON=1 test on, 0 undo (original bytes + value 0). Nothing else is touched. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>
#include <ps5/kernel.h>

#ifndef VRR_ON
#define VRR_ON 1
#endif
#define REPORT "/data/vrr-test-1360.txt"
#define CODE  0x404db3UL
#define CODEN 23
#define CTX   0x4eb348UL                /* settings block: 40 entries x 0x10, then the current values */
#define E34V  (CTX + 0x224)             /* entry 34 (v_vrr_monitor_type) stored value */
#define MTYPE (CTX + 0x2e4)             /* current v_vrr_monitor_type */
#define SINK  0x4ec4b8UL                /* monitor record: +0x365 bit 0 FreeSync, +0x366/+0x367 range, +0x368 HDMI 2.1 VRR */
static const uint8_t ORIG[CODEN] = {0x80, 0xbd, 0x30, 0xfd, 0xff, 0xff, 0x00, 0x0f, 0x85, 0x10, 0x02, 0x00,
                                    0x00, 0xbf, 0x00, 0x00, 0x73, 0x0a, 0xe9, 0x46, 0x02, 0x00, 0x00};
static const uint8_t NEWB[CODEN] = {0xb8, 0x02, 0x00, 0x00, 0x00, 0xe9, 0xaf, 0x02, 0x00, 0x00, 0x90, 0x90,
                                    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};

static FILE *g_out;
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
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
        fflush(g_out);
    }
    fflush(stdout);
}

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
    say("  [notification] %s\n", req.message);
    (void)sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}
#define FAIL_MSG "VRR test: could not apply.\nNothing or only part was changed; reboot to be safe."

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
static uint32_t rd(pid_t pid, uint64_t a) { uint32_t v = 0xdeadbeef; kernel_proc_copyout(pid, a, &v, 4); return v; }
static void hx(const char *t, const uint8_t *b)
{
    say("  %s:", t);
    for (int i = 0; i < CODEN; i++)
        say(" %02x", b[i]);
    say("\n");
}

static void state(pid_t pid, const char *when)
{
    uint8_t sk[5] = {0};
    kernel_proc_copyout(pid, SINK + 0x364, sk, 5);
    say("  [%s] monitor: FreeSync %d (%u-%u Hz) HDMI 2.1 VRR %d | v_vrr_monitor_type now %u (stored %u)"
        " | vrr working %u | v_vrr %u | limit range %u | e37 %u\n",
        when, sk[1] & 1, sk[2], sk[3], sk[4] != 0, rd(pid, MTYPE), rd(pid, E34V), rd(pid, CTX + 0x2e0),
        rd(pid, CTX + 0x2fc), rd(pid, CTX + 0x2e8), rd(pid, CTX + 0x2f0));
}

static int set_code(pid_t pid, const uint8_t *want, const uint8_t *other)
{
    uint8_t cur[CODEN] = {0};
    if (kernel_proc_copyout(pid, CODE, cur, CODEN)) { say("  code: read failed\n"); return -1; }
    hx("code now  ", cur);
    if (!memcmp(cur, want, CODEN)) { say("  code: already as wanted\n"); return 0; }
    if (memcmp(cur, other, CODEN)) { say("  code: unexpected bytes (not 13.60?), NOT writing\n"); return -1; }
    const intptr_t page = CODE & ~0x3fffUL;
    int prot = kernel_get_vmem_protection(pid, page, 0x4000);
    if (prot < 0) { say("  code: cannot read protection, NOT writing\n"); return -1; }
    if (kernel_mprotect(pid, page, 0x4000, prot | 2)) { say("  code: mprotect failed, NOT writing\n"); return -1; }
    int rc = kernel_proc_copyin(pid, want, CODE, CODEN);
    int rc2 = kernel_mprotect(pid, page, 0x4000, prot);
    kernel_proc_copyout(pid, CODE, cur, CODEN);
    hx("code after", cur);
    say("  code: write rc=%d, protection %#x restored rc=%d -> %s\n", rc, prot, rc2,
        memcmp(cur, want, CODEN) ? "MISMATCH" : "OK");
    return (rc || memcmp(cur, want, CODEN)) ? -1 : 0;
}

static int set_val(pid_t pid, const char *what, uint64_t a, uint32_t v)
{
    uint32_t cur = rd(pid, a);
    if (cur == v) { say("  %s already %u\n", what, v); return 0; }
    if (cur > 2) { say("  %s is %u (unexpected), NOT writing\n", what, cur); return -1; }
    int rc = kernel_proc_copyin(pid, &v, a, 4);
    say("  %s %u -> %u rc=%d (readback %u)\n", what, cur, v, rc, rd(pid, a));
    return (rc || rd(pid, a) != v) ? -1 : 0;
}

int main(void)
{
    g_out = fopen(REPORT, "a");
    const uint32_t fw = kernel_get_fw_version();
    say("\nvrr-test-1360-%s 1 | firmware %#010x\n", VRR_ON ? "on" : "off", fw);
    if ((fw >> 16) != 0x1360) {
        say("  firmware is not 13.60, NOTHING written\n");
        notify("VRR test: firmware %x.%02x is not 13.60.\nNothing changed.", (fw >> 24) & 0xff, (fw >> 16) & 0xff);
        return 1;
    }
    pid_t pid = find_pid("SceSysAvControl");
    say("  SceSysAvControl pid %d\n", pid);
    if (pid < 0) { say("  SceSysAvControl not found, NOTHING written\n"); notify(FAIL_MSG); return 1; }

    uint32_t k0 = rd(pid, CTX), k33 = rd(pid, CTX + 0x210), k34 = rd(pid, CTX + 0x220);
    say("  settings block: key0 %#x k33 %#x k34 %#x\n", k0, k33, k34);
    if (k0 != 0x0A030000 || k33 != 0x0A720000 || k34 != 0x0A730000) {
        say("  settings block not where 13.60 has it, NOTHING written\n");
        notify(FAIL_MSG);
        return 1;
    }
    state(pid, "before");
    uint8_t fs = 0;
    kernel_proc_copyout(pid, SINK + 0x365, &fs, 1);
    if (VRR_ON && !(fs & 1)) {
        say("  this display reports no FreeSync, NOTHING written\n");
        notify("VRR test: this display reports no FreeSync.\nNothing changed.");
        return 1;
    }

    const uint32_t v = VRR_ON ? 2 : 0;
    if (set_code(pid, VRR_ON ? NEWB : ORIG, VRR_ON ? ORIG : NEWB) || set_val(pid, "stored value", E34V, v) ||
        set_val(pid, "v_vrr_monitor_type", MTYPE, v)) {
        state(pid, "after");
        notify(FAIL_MSG);
        return 1;
    }
    state(pid, "after");
    if (VRR_ON)
        notify("VRR test on (until reboot).\nLaunch your game and check the monitor's refresh readout.\n(Already running? Close it and launch it again.)");
    else
        notify("VRR test off.");
    if (g_out)
        fclose(g_out);
    return 0;
}
