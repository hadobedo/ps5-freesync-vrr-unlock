/* LFC daemon for PS5 (DCN 2.0), offset-free. Writes ONLY OTG0 V_TOTAL_MIN / MAX / MID.
 * Idea: HSgod's ViceTuner (github.com/HSgod/ps5-fpsunlocker-gta6), which does LFC inside one game through its flip
 * rate. This is a different method (display controller registers, every game); no code from it.
 *
 * Invariants it relies on (checked at start, fails safe):
 *   - page-table root from the payload SDK (proc -> vmspace -> pmap: pm_pml4 - pm_cr3 = direct-map base)
 *   - GPU register BAR at physical 0xe0600000, mapped uncached 4K in the direct map (checked in the page tables)
 *   - AMD DCN 2.0 register layout, block base 0x34c0: OTG0 H_TOTAL +0x1b2a, V_TOTAL +0x1b2f, V_TOTAL_MIN/MAX/MID/CONTROL
 *     +0x1b30..+0x1b33 (stored value-1), frame count +0x1b4c, last refresh lines +0x1b97; HUBPn (stride 0xdc from
 *     +0x5a0) primary surface address +0x6a
 * Nothing Sony-specific is hard-coded: the VRR range is whatever the driver programmed (baseline MIN/MAX).
 * Firmware with its own LFC (its strings in kernel data, see native_lfc): runs anyway (Sony's may not cover FreeSync
 * over HDMI, and how it is switched on is not known); /data/ps5-vrr-unlock/lfc-native leaves it to Sony's instead.
 *
 * Loop (~470 Hz; ~1.5 kHz over the console's own LFC and for a new flip history; 50 Hz while the frame time is well
 * inside the range; see idle.h).
 * Each register read is a kernel copy (several system calls), so a pass reads only the frame counter and the game
 * plane's surface; the other planes now and then (plane.h: plane_others; LFC_OTHER_PLANES over the console's LFC), the
 * range every LFC_RANGE_EVERY passes and again just before any write. Hands off
 * (below) a pass reads the range alone, and 50 times a second while someone keeps rewriting it (13.60 does, every frame
 * for as long as a game runs; idle.h):
 *   - TSC per line calibrated from refreshes (frame counter + hardware line count of the last refresh, +0x1b97); the
 *     first refresh seen after a start or a wake is not timed (its start was not seen).
 *   - flip = change of the primary surface address of the animating plane (on 4.51 the game is HUBP1, 3840x2160
 *     source, UI is HUBP0), kept until it stops flipping or another plane leads for 3 s (plane.h); frame time = smoothed average of flip intervals (~20 frames, hitches ignored), in lines.
 *   - frame time > 0.92 x baseline MAX -> LFC on (target.h): only MAX lowered with F a quarter into the window, the
 *     rest of it for late frames (default), or with
 *     /data/ps5-vrr-unlock/lfc-even the even lock MIN = MAX = F/k (looked for every second, so it can be tried in a
 *     running game); rewritten when MAX moves > 3%. Where nothing fits
 *     and the frame time is still inside the range, LFC stays off (VRR shows it as it is); past it on a range under
 *     1.8 : 1 the window may keep the range's own MAX, a range LFC writes that is the baseline (left_ours).
 *   - frame time < 0.85 x MAX (multiplier would be 1), no flip for 4 x MAX, or nothing needed (target.h; on a range of
 *     about 2 : 1 only once the frame time is 5% inside it: lfc_hold) -> baseline
 *     written back (VRR as the driver set it).
 *   - every write only into the display mode LFC armed for, over the range it left there (modeguard.h).
 *   - registers not ours and not baseline (mode change, HDR toggle, firmware's own LFC) -> hands off, waits until they
 *     are stable for 2 s, takes them as the new baseline (the old one back too: VRR off and on again).
 *   - the console's own LFC there (it keeps writing two values of its own) and LFC_TAKEOVER: LFC corrects its MAX
 *     early in each refresh instead of the hands off (takeover.h).
 *   - FGNG (ps5-fgng): stands down (baseline restored) while it measures the display (looked for every 100 ms) and,
 *     its loader running, for the start of each game; during frame generation LFC locks only once the low frame time
 *     has lasted 3 s (fghold.h).
 *   - once a game's display mode has held for 6 s, the refresh is timed for 24 refreshes (about 0.2-0.5 s, reads only)
 *     and a popup says which range the game got, or that VRR is not active in it (gamepopup.h). Also while LFC stands
 *     down for FGNG's start.
 *   - every LFC on / off / held and plane change is logged with the console's time of day.
 *   - game (big app) closes (seen within 0.1 s) -> baseline restored, waits for the next game. Status every 5 s in
 *     /data/vrr-lfcd.txt, with what LFC costs (its CPU time, passes and register reads a second) and, when the game
 *     ends, a line for all of it; the boot before's in /data/vrr-lfcd-prev.txt. Past 1 MB a new one is begun and the
 *     full one kept as /data/vrr-lfcd-full.txt.
 *   - SIGTERM -> baseline restored, exit (SIGKILL cannot be caught).
 * Part of vrr-on.elf: after VRR is turned on the payload stays resident (lfc_start + lfc_run; the display watch runs in
 * the same loop). Toggle: sending vrr-on.elf while it runs (pid file present + log written in the last 7 s) creates
 * /data/vrr-lfc-toggle (lfc_toggle_running): the resident one turns LFC off (VRR range restored) or back on, and
 * remembers it over a reboot in /data/ps5-vrr-unlock/lfc-off. Making or deleting that file does the same. */
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <stdlib.h>
#include "lfcd.h"
#include "fghold.h"
#include <ps5/kernel.h>
#include "idle.h"
#include "takeover.h"
#include "plane.h"
#include "resend.h"
#include "modeguard.h"
#include "unlockfps.h"
#include "gamepopup.h"
#include "target.h"
#include "../version.h"
uint64_t sceKernelGetTscFrequency(void);
uint64_t sceKernelReadTsc(void);
int sceSystemServiceGetAppIdOfRunningBigApp(void);
typedef struct { char useless1[45]; char message[3075]; } lfc_notify_t;
int sceKernelSendNotificationRequest(int, lfc_notify_t *, unsigned long, int);

#define GPU_REG_PA 0xe0600000UL
#define BLK 0x34c0u
#define R_HT (BLK + 0x1b2a)
#define R_VT (BLK + 0x1b2f)
#define R_MIN (BLK + 0x1b30)
#define R_MAX (BLK + 0x1b31)
#define R_MID (BLK + 0x1b32)
#define R_CTL (BLK + 0x1b33)
#define R_FRAME (BLK + 0x1b4c)
#define R_LAST (BLK + 0x1b97)
#define R_SURF(n) (BLK + 0x5a0 + (n) * 0xdc + 0x6a) /* HUBPn primary surface address (low) */
#define NHUBP 4
#define AMASK 0x000FFFFFFFFFF000UL
#define TOGGLEFILE "/data/vrr-lfc-toggle"
#define LFC_NATIVE "/data/ps5-vrr-unlock/lfc-native"
#define LFC_OFF "/data/ps5-vrr-unlock/lfc-off"   /* LFC stays off (the display watch goes on) */
#define LFC_EVEN "/data/ps5-vrr-unlock/lfc-even" /* the even lock instead of the window (target.h) */
#define LFC_TAKEOVER "/data/ps5-vrr-unlock/lfc-takeover" /* LFC over the console's own (takeover.h) */
#define PIDFILE "/data/vrr-lfcd.pid"
#define LOGFILE "/data/vrr-lfcd.txt"
#define PREVLOG "/data/vrr-lfcd-prev.txt" /* the boot before's log (a crash's last lines) */
#define FULLLOG "/data/vrr-lfcd-full.txt" /* this boot's log up to 1 MB, when a new one was begun */
#define NOWATCH "/data/ps5-vrr-unlock/nowatch" /* no range popups (vrr.c), these included */
#define LFC_ACTIVE "/data/ps5-vrr-unlock/lfc-active" /* there while LFC is armed for a game (fghold.h) */
#define LFC_OTHER_PLANES 4 /* over the console's own LFC, the planes other than the game's: read every this many passes */
#define LFC_RANGE_EVERY 3  /* MIN / MAX: read every this many passes, about 6 ms (and before every write) */

static uint64_t regs, g_pml4, g_dmap;
static double hz;
static int kptr(uint64_t p) { return (p >> 48) == 0xffff && p != ~0UL; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; if (kptr(a)) (void)kernel_copyout((intptr_t)a, &v, 8); return v; }
static unsigned long g_reads; /* register reads since the start (cost_line) */
static uint32_t rr(uint32_t idx) { uint32_t v = 0; g_reads++; (void)kernel_copyout((intptr_t)(regs + (uint64_t)idx * 4), &v, 4); return v; }
static void wr(uint32_t idx, uint32_t v) { (void)kernel_copyin(&v, (intptr_t)(regs + (uint64_t)idx * 4), 4); }

static lfc_mode_t mode_now(void) { lfc_mode_t m = {rr(R_HT) + 1, rr(R_VT) + 1, rr(R_CTL)}; return m; }

/* vtotal range in lines (not minus 1); keeps MIN <= MAX at every step. Only into the mode LFC armed for, over the range
 * it expects there (modeguard.h): 0 = not written */
static int set_range_guarded(lfc_mode_t armed, uint32_t want_mn, uint32_t want_mx, uint32_t mn, uint32_t mx)
{
    const uint32_t cur_min = rr(R_MIN) + 1, cur_max = rr(R_MAX) + 1;
    if (!lfc_may_write(armed, mode_now(), cur_min, cur_max, want_mn, want_mx)) return 0;
    if (mn > cur_max) { wr(R_MAX, mx - 1); wr(R_MIN, mn - 1); }
    else { wr(R_MIN, mn - 1); wr(R_MAX, mx - 1); }
    wr(R_MID, mn - 1);
    return 1;
}

static int find_regs(FILE *t)
{
    const uint64_t proc = (uint64_t)kernel_get_proc(getpid()), vms = rq(proc + KERNEL_OFFSET_PROC_P_VMSPACE);
    const uint64_t pmap = vms + KERNEL_OFFSET_VMSPACE_VM_PMAP, pml4 = rq(pmap + 0x20), cr3 = rq(pmap + 0x28), dmap = pml4 - cr3;
    if (!kptr(pml4) || (cr3 & 0xfff) || (dmap & 0x3fffffffUL)) { fprintf(t, "pmap root not sane\n"); return 0; }
    g_pml4 = pml4;
    g_dmap = dmap;
    const uint64_t va = dmap + GPU_REG_PA;
    uint64_t e = rq(pml4 + ((va >> 39) & 0x1ff) * 8);
    for (int l = 0, sh = 30; (e & 1) && l < 3; l++, sh -= 9) {
        if (l && (e & 0x80)) { fprintf(t, "register page is a large page, refusing\n"); return 0; }
        e = rq(dmap + (e & AMASK) + ((va >> sh) & 0x1ff) * 8);
    }
    fprintf(t, "dmap %#lx regs va %#lx pte %#lx\n", (unsigned long)dmap, (unsigned long)va, (unsigned long)e);
    if (!(e & 1) || !((e >> 4) & 1) || (e & AMASK) != GPU_REG_PA) { fprintf(t, "register page not an uncached map of the BAR\n"); return 0; }
    regs = va;
    return 1;
}

/* bytes readable at va (up to the end of its page; 4K, 2M or 1G), 0 when not mapped: nothing unmapped is ever read */
static uint64_t mapped(uint64_t va)
{
    uint64_t e = rq(g_pml4 + ((va >> 39) & 0x1ff) * 8);
    for (int l = 0, sh = 30; l < 3; l++, sh -= 9) {
        if (!(e & 1)) return 0;
        e = rq(g_dmap + (e & AMASK) + ((va >> sh) & 0x1ff) * 8);
        if (!(e & 1)) return 0;
        if (l < 2 && (e & 0x80)) return (1UL << sh) - (va & ((1UL << sh) - 1));
    }
    return 0x1000 - (va & 0xfff);
}

/* Sony's own LFC (newer firmware: seen in 13.60's display driver, "lfc active:%d insert:%d,%d, count:%d"; 4.51 has
 * none): its strings in the kernel's data segment (read-only scan of the first 32 MB, mapped pages only).
 * 1 = found, 0 = not found */
static int native_lfc(FILE *t)
{
    static const char *const pat[] = {"lfc active:", "lfc mode "};
    static unsigned char b[0x10000 + 16];
    const uint64_t base = (uint64_t)KERNEL_ADDRESS_DATA_BASE, end = base + 0x2000000;
    uint64_t scanned = 0;
    size_t keep = 0;
    for (uint64_t va = base; va < end;) {
        uint64_t n = mapped(va);
        if (!n) { va = (va | 0xfff) + 1; keep = 0; continue; }
        if (n > 0x10000) n = 0x10000;
        if (va + n > end) n = end - va;
        if (kernel_copyout((intptr_t)va, b + keep, n)) { va += n; keep = 0; continue; }
        const size_t len = keep + n;
        for (unsigned i = 0; i < sizeof pat / sizeof pat[0]; i++) {
            const size_t pl = strlen(pat[i]);
            for (size_t o = 0; o + pl <= len; o++)
                if (b[o] == (unsigned char)pat[i][0] && !memcmp(b + o, pat[i], pl)) {
                    fprintf(t, "firmware has its own LFC (\"%s\" at kdata+%#lx)\n", pat[i], (unsigned long)(va - keep + o - base));
                    return 1;
                }
        }
        keep = len < 16 ? len : 16; /* a string across two reads */
        memmove(b, b + len - keep, keep);
        scanned += n;
        va += n;
    }
    fprintf(t, "no LFC of the firmware's own (%lu MB of kernel data scanned)\n", (unsigned long)(scanned >> 20));
    return 0;
}

static int sane(uint32_t mn, uint32_t mx) { return mn >= 200 && mx >= mn && mx < 0x7fff; }

static FILE *t;
/* a line that matters after a crash: on the disk at once */
static void sync_log(void) { if (t) { fflush(t); (void)fsync(fileno(t)); } }
/* the console's local time of day for log lines (the log is compared with what is seen on the screen) */
static const char *ts(void)
{
    static char b[16];
    const time_t now = time(NULL);
    struct tm tm;
    if (!localtime_r(&now, &tm) || !strftime(b, sizeof b, "%H:%M:%S", &tm)) snprintf(b, sizeof b, "--:--:--");
    return b;
}
static void note(const char *m)
{
    lfc_notify_t n;
    memset(&n, 0, sizeof n);
    snprintf(n.message, sizeof n.message, "%s", m);
    sceKernelSendNotificationRequest(0, &n, sizeof n, 0);
}

/* what LFC costs the console, in the log: this payload's CPU time and register reads (each one 5 system calls) */
typedef struct { double cpu; uint64_t tsc; unsigned long reads, passes; } lfc_cost_t;
static lfc_cost_t cost_now(unsigned long passes)
{
    struct rusage u;
    memset(&u, 0, sizeof u);
    (void)getrusage(RUSAGE_SELF, &u);
    return (lfc_cost_t){(double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6,
                        sceKernelReadTsc(), g_reads, passes};
}
/* since `from` (s seconds): "cpu 0.42% of a core, 1502 passes/s, 4592 reads/s" */
static double cost_text(char *b, size_t n, const lfc_cost_t *from, const lfc_cost_t *to)
{
    const double s = (double)(to->tsc - from->tsc) / hz;
    if (s <= 0) { snprintf(b, n, "-"); return 0; }
    snprintf(b, n, "cpu %.2f%% of a core, %.0f passes/s, %.0f reads/s", 100 * (to->cpu - from->cpu) / s,
             (double)(to->passes - from->passes) / s, (double)(to->reads - from->reads) / s);
    return s;
}

static int read_pid(void)
{
    FILE *pf = fopen(PIDFILE, "r");
    int p = 0;
    if (pf) { if (fscanf(pf, "%d", &p) != 1) p = 0; fclose(pf); }
    return p;
}

/* LFC_ACTIVE: made when a game's LFC is armed, touched about once a second, removed once the range is back */
static void lfc_active(int on)
{
    if (!on) { (void)unlink(LFC_ACTIVE); return; }
    (void)mkdir("/data/ps5-vrr-unlock", 0755);
    FILE *f = fopen(LFC_ACTIVE, "w");
    if (f) { fprintf(f, "%d\n", getpid()); fclose(f); }
}

int lfc_toggle_running(void)
{
    struct stat st;
    const int opid = read_pid();
    if (opid <= 0 || opid == getpid() || stat(LOGFILE, &st) || time(NULL) - st.st_mtime >= 7)
        return 0;
    if (!stat(PIDFILE, &st) && lfc_resend_ignored((long)(time(NULL) - st.st_mtime))) { /* (written once, at its start) */
        note("VRR is already running.\nSent twice: nothing changed. To turn LFC off or on, send it again in a minute.");
        return 1;
    }
    FILE *sf = fopen(TOGGLEFILE, "w");
    if (sf) fclose(sf);
    return 1;
}

/* LFC on or off now, and whether LFC_OFF was there when last looked at (only a change of the file counts, so a console
 * that cannot write it can still turn LFC off until the reboot) */
static int g_on = 1, g_off_file;
int lfc_is_on(void) { return g_on; }

int lfc_start(void)
{
    (void)rename(LOGFILE, PREVLOG);
    (void)unlink(FULLLOG);
    t = fopen(LOGFILE, "w");
    if (!t) return -1;
    (void)unlink(TOGGLEFILE);
    lfc_active(0); /* one left by a run that ended without its cleanup (a reboot ends it too) */
    FILE *pf = fopen(PIDFILE, "w");
    if (pf) { fprintf(pf, "%d\n", getpid()); fclose(pf); }
    hz = (double)sceKernelGetTscFrequency();
    fprintf(t, "LFC daemon " VRR_VERSION " fw %#x tsc %.0f\n", kernel_get_fw_version(), hz);
    if (!find_regs(t)) { fclose(t); t = NULL; (void)unlink(PIDFILE); return -1; }
    /* our LFC runs on every firmware; LFC_NATIVE hands it to Sony's own where the firmware has one (only then is the
     * kernel scanned) */
    if (!access(LFC_NATIVE, F_OK) && native_lfc(t)) {
        fprintf(t, LFC_NATIVE " exists: Sony's LFC is used, this one does not run\n");
        fclose(t); t = NULL; (void)unlink(PIDFILE); return 1;
    }
    g_off_file = !access(LFC_OFF, F_OK);
    g_on = !g_off_file;
    if (!g_on) fprintf(t, LFC_OFF " exists: LFC starts off\n");
    fflush(t);
    return 0;
}

enum { S_CLOSED, S_TOGGLE, S_SWITCH, S_TAKEOVER, S_INACTIVE, S_FG, S_TERM };

/* set by SIGTERM: the loops end and give the display its range back, instead of dying with the refresh locked */
static volatile sig_atomic_t g_term;
static void on_term(int sig) { (void)sig; g_term = 1; }

/* other payloads, from one reading of the process list (about once a second): FGNG's loader (ps5-fg-ng) and GTA VI
 * Unlock FPS (unlockfps.h) */
static int g_fgng, g_unlockfps;
/* the end of the two names a record of the process list is read for */
#define KI_END(f) (offsetof(struct kinfo_proc, f) + sizeof ((struct kinfo_proc *)0)->f)
#define KI_NAMES_END (KI_END(ki_comm) > KI_END(ki_tdname) ? KI_END(ki_comm) : KI_END(ki_tdname))
static time_t g_game_t0; /* when lfc_run first saw this game (FGNG's start hold) */
static void scan_procs(void)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t len = 0;
    if (sysctl(mib, 4, NULL, &len, NULL, 0) || !len) return;
    len += len / 4;
    unsigned char *buf = malloc(len);
    if (!buf || sysctl(mib, 4, buf, &len, NULL, 0)) { free(buf); return; }
    int fgng = 0, unlockfps = 0;
    for (unsigned char *q = buf; q + sizeof(int) <= buf + len;) {
        const struct kinfo_proc *ki = (const struct kinfo_proc *)q;
        if (ki->ki_structsize <= 0 || (size_t)ki->ki_structsize > (size_t)(buf + len - q)) break;
        if ((size_t)ki->ki_structsize < KI_NAMES_END) break; /* not the record layout the SDK knows (as vrr.c) */
        if (strstr(ki->ki_comm, "ps5-fg-ng") || strstr(ki->ki_tdname, "ps5-fg-ng")) fgng = 1;
        else if (strstr(ki->ki_comm, "unlockfps") || strstr(ki->ki_tdname, "unlockfps")) unlockfps = 1;
        q += ki->ki_structsize;
    }
    free(buf);
    g_fgng = fgng, g_unlockfps = unlockfps;
}
/* FGNG's folders (fghold.h): 1 = there, and touched in the last FG_FRESH_S seconds */
static int fg_mark(const char *path)
{
    struct stat st;
    if (stat(path, &st)) return 0;
    return fg_mark_live((long)(time(NULL) - st.st_mtime));
}
/* 1 = a frame generation session (lfc_may_engage); why the last stand-down was: 1 = FGNG measures, 2 = its game start.
 * Both updated by fg_hold, about once a second */
static int g_fg_session, g_fg_why;
/* 1 = LFC must not touch the refresh now (fghold.h) */
static int fg_hold(void)
{
    scan_procs();
    const int gen = fg_mark(FG_GENERATING);
    g_fg_session = g_fgng || gen;
    g_fg_why = fg_mark(FG_MEASURING) ? 1
               : fgng_start_hold(g_fgng, g_game_t0 ? (double)(time(NULL) - g_game_t0) : -1, gen) ? 2 : 0;
    return g_fg_why != 0;
}
static const char *fg_why_text(void)
{
    return g_fg_why == 1 ? "FGNG measures the display" : "FGNG starting with the game";
}

/* the once-a-second work of the resident payload (the display watch); 0 = no more of it */
static int (*g_tick)(void);
static void tick(void) { if (g_tick && !g_tick()) g_tick = NULL; }

/* LFC on <-> off: vrr-on.elf sent again (S_TOGGLE: remembered in LFC_OFF), or LFC_OFF made or deleted (S_SWITCH) */
static void lfc_turn(int why)
{
    g_on = !g_on;
    if (why == S_TOGGLE) {
        if (g_on) (void)unlink(LFC_OFF);
        else {
            (void)mkdir("/data/ps5-vrr-unlock", 0755);
            FILE *f = fopen(LFC_OFF, "w");
            if (f) fclose(f);
        }
        g_off_file = !access(LFC_OFF, F_OK);
    }
    const int kept = g_off_file == !g_on; /* 0: the file could not be written, a reboot forgets it */
    fprintf(t, "%s LFC turned %s (%s%s)\n", ts(), g_on ? "on" : "off", why == S_TOGGLE ? "vrr-on.elf sent again" : LFC_OFF,
            kept ? "" : ", not remembered: " LFC_OFF " not written");
    sync_log();
    note(g_on   ? "LFC on."
         : kept ? "LFC off, also after a reboot.\nVRR stays on. Send again to turn LFC back on."
                : "LFC off.\nVRR stays on until reboot. Send again to turn LFC back on.");
}

/* toggle asked (vrr-on.elf sent again, or LFC_OFF changed) / another instance, checked about once a second */
static int stop_reason(void)
{
    if (g_term) return S_TERM;
    if (!access(TOGGLEFILE, F_OK)) { (void)unlink(TOGGLEFILE); return S_TOGGLE; }
    const int off = !access(LFC_OFF, F_OK);
    if (off != g_off_file) {
        g_off_file = off;
        if (off == g_on) return S_SWITCH;
    }
    if (read_pid() != getpid()) return S_TAKEOVER;
    return -1;
}

/* takeover.h: MAX alone, over the value just read there, in the armed mode; 0 = not written */
static int co_write(lfc_mode_t armed, uint32_t bmin, uint32_t over, uint32_t mx)
{
    if (!lfc_may_write(armed, mode_now(), rr(R_MIN) + 1, rr(R_MAX) + 1, bmin, over)) return 0;
    wr(R_MAX, mx - 1);
    return 1;
}
/* the takeover ends: the console's last value again. Mostly it writes that itself at the next refresh; where it does
 * not, LFC does, right after a refresh begins (0.15 s at most). 0 = LFC's is still there (another mode, no refreshes) */
static int co_put_back(const lfc_co_t *co, lfc_mode_t armed, uint32_t bmin)
{
    if (co->seen == co->con) return 1;
    const uint64_t t0 = sceKernelReadTsc();
    uint32_t fr = rr(R_FRAME);
    while (sceKernelReadTsc() - t0 < (uint64_t)(0.15 * hz)) {
        usleep(300);
        const uint32_t f = rr(R_FRAME);
        const int began = f != fr;
        fr = f;
        if (rr(R_MAX) + 1 != co->seen) return 1;
        if (began && co_write(armed, bmin, co->seen, co->con)) return 1;
    }
    return 0;
}

/* LFC's own range (MIN / MAX, lines) that it had to leave in the registers because the display mode changed under it
 * (modeguard.h: never written into another mode). It is not the driver's range: never taken as a baseline, here or in
 * the next game, until the registers read something else (0 / 0: none) */
static uint32_t g_left_lo, g_left_hi;
static void left_in_place(uint32_t lo, uint32_t hi) { g_left_lo = lo, g_left_hi = hi; }
/* the same for LFC's range at the end of its use; one that is the baseline itself (target.h keeps the range's own MAX
 * on narrow ranges) leaves nothing of LFC's there, so it is not marked (it would hold off the next game in this mode) */
static void left_ours(uint32_t lo, uint32_t hi, uint32_t bmin, uint32_t bmax) { if (lo != bmin || hi != bmax) left_in_place(lo, hi); }
static int is_left(uint32_t mn, uint32_t mx) { return g_left_hi && mn == g_left_lo && mx == g_left_hi; }

/* the game's popup (gamepopup.h), one look a second; every result is in the log, the popup too unless NOWATCH is there */
static game_popup_t g_popup;
static void popup_show(const char *m)
{
    const int quiet = !access(NOWATCH, F_OK);
    fprintf(t, "%s popup%s: ", ts(), quiet ? " (not shown, " NOWATCH ")" : "");
    for (const char *c = m; *c; c++) fputc(*c == '\n' ? ' ' : *c, t);
    fputc('\n', t);
    fflush(t);
    if (!quiet) note(m);
}
/* VRR on in this mode (mn_seen / mx_seen: the shortest MIN and longest MAX of the driver's range since the last look,
 * 0: not known). 1 = the refresh was timed, which takes a while: what the caller timed before is stale */
static int popup_on(long game, uint32_t mn_seen, uint32_t mx_seen)
{
    const lfc_mode_t m = mode_now();
    if (!sane(mn_seen, mx_seen)) mn_seen = ~0u, mx_seen = 0;
    if (!game_popup_due(&g_popup, game, m, 0, mx_seen)) return 0;
    /* the widest range seen: LFC's own is inside it, and 13.60 moves MAX every frame */
    uint32_t lo = mn_seen, hi = g_popup.mx, last = rr(R_FRAME);
    uint64_t t0 = sceKernelReadTsc(), at = t0, ticks = 0, lines = 0;
    for (int n = 0, timed = 0; n < 24 && at - t0 < (uint64_t)hz;) {
        usleep(500);
        const uint32_t fr = rr(R_FRAME), mn = rr(R_MIN) + 1, mx = rr(R_MAX) + 1;
        const uint64_t now = sceKernelReadTsc();
        if (sane(mn, mx)) { if (mn < lo) lo = mn; if (mx > hi) hi = mx; }
        if (fr == last) { if (now - t0 >= (uint64_t)hz) break; continue; }
        if (timed && fr == last + 1) { lines += rr(R_LAST) >> 16; ticks += now - at; n++; }
        last = fr, at = now, timed = 1;
    }
    char b[256];
    if (lines && lfc_same_mode(m, mode_now()) && game_popup_range(&g_popup, lo, hi, (double)ticks / lines / hz, b, sizeof b)) popup_show(b);
    return 1;
}
/* VRR not active in this mode */
static void popup_off(long game, lfc_mode_t m)
{
    static uint32_t frame;
    static uint64_t at;
    const int due = game_popup_due(&g_popup, game, m, 1, 0);
    const uint32_t fr = rr(R_FRAME);
    const uint64_t now = sceKernelReadTsc();
    if (g_popup.held == 1) frame = fr, at = now; /* the refreshes since the first look are the refresh rate */
    if (!due) return;
    char b[384];
    game_popup_off(&g_popup, now > at ? (double)(fr - frame) * hz / (double)(now - at) : 0,
                   (kernel_get_fw_version() >> 16) >= 0x0502, b, sizeof b);
    popup_show(b);
}
/* a look while LFC is not armed: 0.1 s of readings, as 13.60 can write MIN = MAX for a frame while VRR is on */
static void popup_look(long game)
{
    uint32_t lo = ~0u, hi = 0;
    const lfc_mode_t m = mode_now();
    for (int i = 0; i < 20; i++) {
        const uint32_t mn = rr(R_MIN) + 1, mx = rr(R_MAX) + 1;
        if (sane(mn, mx) && mn < mx) { if (mn < lo) lo = mn; if (mx > hi) hi = mx; }
        usleep(5000);
    }
    const lfc_mode_t after = mode_now();
    if (after.ht != m.ht || after.vt != m.vt || after.ctl != m.ctl) return; /* it is just changing: the next look */
    if (hi && (m.ctl & 3) == 3) (void)popup_on(game, lo, hi);
    else popup_off(game, m);
}

/* one game: runs until the game closes, a stop is asked, or VRR is not active (S_INACTIVE, nothing written) */
static int session(int app)
{
    static int logged_app, logged_state;
    static lfc_mode_t logged_mode;
    const uint32_t ht = rr(R_HT) + 1, vt = rr(R_VT) + 1;
    uint32_t bmin = rr(R_MIN) + 1, bmax = rr(R_MAX) + 1;
    const uint32_t ctl = rr(R_CTL);
    if (!is_left(bmin, bmax)) left_in_place(0, 0);
    const int inactive = ht < 200 || vt < 200 || !sane(bmin, bmax) || bmin >= bmax || (ctl & 3) != 3 || is_left(bmin, bmax);
    const int state = inactive ? S_INACTIVE : fg_hold() ? S_FG : 0;
    lfc_mode_t armed = {ht, vt, ctl};
    const long game_id = (long)g_game_t0 << 16 ^ app; /* this launch of this game (gamepopup.h) */
    /* Preserve the last sampled mode even if the game never gets past the startup hold. */
    if (!state || app != logged_app || state != logged_state ||
        ht != logged_mode.ht || vt != logged_mode.vt || ctl != logged_mode.ctl) {
        fprintf(t, "%s game %#x: OTG0 H_TOTAL %u V_TOTAL %u MIN %u MAX %u CONTROL %#x, %s\n",
                ts(), (unsigned)app, ht, vt, bmin, bmax, ctl,
                is_left(bmin, bmax) ? "LFC's range from before a mode change is still there, waiting for the driver's"
                : inactive ? "VRR not active, waiting" : state == S_FG ? "VRR active, LFC waiting for FG" : "LFC armed");
        sync_log();
        logged_app = app;
        logged_state = state;
        logged_mode = armed;
    }
    /* (nothing extra while FGNG measures the display) */
    if (inactive ? !is_left(bmin, bmax) : state == S_FG && g_fg_why == 2) popup_look(game_id);
    if (state) return state;
    lfc_active(1);
    int window = access(LFC_EVEN, F_OK) != 0; /* target.h: the window, or the even lock with LFC_EVEN */
    int restyle = 0;                          /* LFC_EVEN changed: write the other style's range */

    double tpl = 0;                         /* TSC ticks per line */
    uint64_t fl[6] = {0};                   /* last flip TSCs */
    int nfl = 0, active = 0, foreign = 0, switches = 0, writes = 0, rc = S_CLOSED;
    uint32_t cur = 0, cur_lo = 0, last_frame = rr(R_FRAME), surf[NHUBP], hits[NHUBP] = {0}, prev_hits[NHUBP] = {0};
    int game = -1;
    for (int n = 0; n < NHUBP; n++) surf[n] = rr(R_SURF(n));
    uint64_t next_pick = sceKernelReadTsc() + (uint64_t)hz, next_check = next_pick, next_fast = next_pick;
    uint64_t last_frame_tsc = sceKernelReadTsc(), stable_since = 0, next_status = last_frame_tsc + (uint64_t)(5 * hz);
    uint32_t fmn = 0, fmx = 0;
    lfc_busy_t busy = {0, 0}; /* hands off: someone keeps rewriting the range (idle.h) */
    unsigned co_seen = 0;     /* ... changes in a row to one of the console's own LFC's two values (takeover.h) */
    /* hands off, per status line: how often the range changed, and the MIN / MAX seen */
    unsigned fchg = 0;
    uint32_t fs_mn_lo = ~0u, fs_mn_hi = 0, fs_mx_lo = ~0u, fs_mx_hi = 0;
    double flast = 0, favg = 0;
    uint64_t fl_used = 0, calm_since = 0, low_since = 0, full_at = 0; /* full_at: a refresh ran to MAX (fghold.h) */
    uint64_t woke_at = 0; /* the slow poll ended (0: not yet) */
    int woke_slow = 0;    /* ... for a long refresh, and its first flips are being timed (lfc_idle_dropped) */
    int idle = 0, idles = 0, held_logged = 0, timed = 0; /* timed: last_frame_tsc is a refresh's start */
    unsigned pass = 0, picks = 0;
    /* takeover.h: co = LFC runs over the console's own */
    static time_t co_given_up;   /* the game (its start) it did not work in */
    static time_t co_proved;     /* the game it has worked in: a time without it there is only a break */
    static time_t co_told;       /* the game the popup said LFC has taken over in */
    static const lfc_co_t co_none;
    int own = !access(LFC_TAKEOVER, F_OK), co = 0;
    unsigned co_k = 2;           /* refreshes a frame gets */
    lfc_co_t cs = co_none;
    uint64_t prev_pass = 0, ref_lo = 0, co_quiet = 0, co_again = 0; /* ref_lo: the last moment the refresh had not begun */
    int co_flip = 0;             /* a plane flipped in this refresh */
    plane_pick_t pp = {-1, 0};
    unsigned long passes = 0;
    uint64_t slow = 0; /* TSC ticks spent at the slow poll */
    const lfc_cost_t cost0 = cost_now(0);
    lfc_cost_t cost = cost0;
    char cb[96];
    for (;;) {
        if (g_term) { rc = S_TERM; break; }
        passes++;
        const uint64_t now = sceKernelReadTsc();
        /* the slow poll (idle.h): only the line count of the last refresh and the range, until one of them says wake */
        uint32_t last_lines = 0;
        if (idle && lfc_idle_wake(last_lines = rr(R_LAST) >> 16, bmin, bmax, rr(R_MIN) + 1, rr(R_MAX) + 1)) {
            idle = 0;
            woke_slow = lfc_idle_wake(last_lines, bmin, bmax, bmin, bmax);
            woke_at = now;
            nfl = 0;
            favg = 0;
            calm_since = 0;
            for (int n = 0; n < NHUBP; n++) { surf[n] = rr(R_SURF(n)); hits[n] = 0; }
            next_pick = now + (uint64_t)hz;
            last_frame = rr(R_FRAME);
            last_frame_tsc = now;
            timed = 0;
        }
        if (!idle) {
            pass++;
            /* ownership check (every LFC_RANGE_EVERY passes; a write checks again first). Read before the frame counter:
               over the console's LFC a refresh that begins between the two is then only seen a pass later. The other way
               round its new MAX was there with the refresh not yet counted, and the frame's first refresh, taken for
               its second, was left open (takeover.h: rep) */
            const int check = foreign || co || pass % LFC_RANGE_EVERY == 0;
            /* the range as LFC left it: its own (cur_lo / cur), else the baseline (cur = 0: nothing written yet) */
            const uint32_t want_mn = active && cur ? cur_lo : bmin, want_mx = active && cur ? cur : bmax;
            const uint32_t mn = check ? rr(R_MIN) + 1 : want_mn;
            uint32_t mx = check ? rr(R_MAX) + 1 : want_mx;
            /* (over the console's: a value nobody writes is read again, the console may be writing it) */
            const uint32_t cmx = co && mx != cs.seen && !lfc_co_value(mn, mx, bmin, bmax) ? rr(R_MAX) + 1 : mx;
            /* refresh: calibrate ticks per line from the hardware's own line count of the last refresh. Hands off,
               nothing but the range is read: the frame counter and the surfaces start again when it ends */
            const uint32_t fr = foreign ? last_frame : rr(R_FRAME);
            const uint32_t started = fr - last_frame;
            uint32_t ref_lines = 0;
            if (fr != last_frame) {
                const uint32_t lines = ref_lines = rr(R_LAST) >> 16;
                ref_lo = prev_pass;
                if (lines + 2 >= bmax) full_at = now;
                if (timed && fr == last_frame + 1 && lines >= bmin && lines <= bmax + 2) {
                    const double v = (double)(now - last_frame_tsc) / lines;
                    tpl = tpl ? tpl * 0.95 + v * 0.05 : v;
                }
                last_frame = fr;
                last_frame_tsc = now;
                timed = 1;
            }
            /* flip: surface address change on the animating plane (re-picked every second); the other planes are only
               counted for that pick, so they are read less often */
            const int others = co ? game < 0 || pass % LFC_OTHER_PLANES == 0 || started
                                  : plane_others(&pp, game, game < 0 ? 0 : hits[game], pass, picks);
            for (int n = 0; n < NHUBP; n++) {
                if (foreign || (n != game && !others)) continue;
                const uint32_t a = rr(R_SURF(n));
                if (a == surf[n]) continue;
                surf[n] = a;
                hits[n]++;
                co_flip = 1;
                if (n == game) {
                    memmove(fl, fl + 1, 5 * sizeof fl[0]);
                    fl[5] = now;
                    if (nfl < 6) nfl++;
                }
            }
            if (!foreign && now >= next_pick) {
                next_pick = now + (uint64_t)hz;
                picks++;
                const int best = plane_pick(&pp, game, hits, NHUBP);
                if (best != game) {
                    fprintf(t, "%s plane %d -> %d (flips last second:", ts(), game, best);
                    for (int n = 0; n < NHUBP; n++) fprintf(t, " %u", hits[n]);
                    fprintf(t, ")\n");
                    fflush(t);
                    game = best; nfl = 0; favg = 0; woke_slow = 0;
                }
                memcpy(prev_hits, hits, sizeof hits);
                memset(hits, 0, sizeof hits);
            }
            /* hands off: every reading, the baseline's too, has to stay put for 2 s before LFC takes it (13.60's own
               LFC rewrites MAX on every frame below the range: LFC stays out of that, with one log line) */
            int ours = !foreign && mn == want_mn && mx == want_mx;
            if (co) {
                const unsigned cw = cs.con_writes;
                const lfc_co_res_t res = lfc_co_step(&cs, started, ref_lines, co_flip, mn, cmx, bmin, bmax, active ? cur : 0);
                if (cs.con_writes != cw) co_quiet = now;
                if (started) co_flip = 0;
                if (cs.proved) co_proved = g_game_t0;
                const int stall = now - last_frame_tsc > (uint64_t)(0.5 * hz);
                ours = res == CO_OK && own && !stall;
                if (!ours) {
                    if (res != CO_FOREIGN && !co_put_back(&cs, armed, bmin)) left_in_place(bmin, cs.seen);
                    /* it worked in this game before (the home screen in front of it, a pause): only a break, without
                       a popup. Else, or with a refresh out of the range, it is over for this game */
                    const int brk = (res == CO_LOST || stall) && res != CO_RANGE && co_proved == g_game_t0;
                    if (brk) co_again = now + (uint64_t)(LFC_CO_AGAIN_S * hz);
                    else if (res == CO_LOST || res == CO_RANGE || stall) {
                        co_given_up = g_game_t0;
                        co_told = 0;
                        note("LFC: could not take over from the console's own.\nIt is the console's again in this game.");
                    }
                    fprintf(t, "%s takeover %s: %s (last refresh %u lines, %u of %u corrected refreshes ran on)\n", ts(),
                            brk ? "pauses" : "ends", res == CO_FOREIGN ? "another range" : stall ? "no refreshes" : res == CO_STOPPED ? "the console stopped writing"
                            : res == CO_LOST ? "not working here" : res == CO_RANGE ? "a refresh out of the range" : "switched off", ref_lines, cs.won, cs.tries);
                    co = 0;
                    mx = rr(R_MAX) + 1;
                } else if (!active && now - co_quiet > (uint64_t)(2 * hz) && cmx == bmax) {
                    co = 0; /* the console's LFC is not running (a high frame rate): the plain watch again */
                    fprintf(t, "%s the console's LFC is quiet, LFC watching\n", ts());
                }
            }
            if (!ours) {
                if (!foreign) { fprintf(t, "%s registers changed to %u/%u by someone else, hands off\n", ts(), mn, mx); sync_log(); }
                if (mn < fs_mn_lo) fs_mn_lo = mn;
                if (mn > fs_mn_hi) fs_mn_hi = mn;
                if (mx < fs_mx_lo) fs_mx_lo = mx;
                if (mx > fs_mx_hi) fs_mx_hi = mx;
                const int changed = !foreign || mn != fmn || mx != fmx;
                if (!foreign) { busy = (lfc_busy_t){0, 0}; co_seen = 0; }
                if (lfc_busy_step(&busy, changed, changed ? 0 : (double)(now - stable_since) / hz)) stable_since = now;
                if (changed) {
                    fchg++;
                    foreign = 1; fmn = mn; fmx = mx; stable_since = now; active = 0; cur = cur_lo = 0;
                }
                else if (now - stable_since > (uint64_t)(2 * hz) && sane(mn, mx) && mn < mx && !is_left(mn, mx)) {
                    const int back = mn == bmin && mx == bmax && lfc_same_mode(armed, mode_now());
                    bmin = mn; bmax = mx; foreign = 0; nfl = 0; favg = 0; low_since = 0; held_logged = 0; calm_since = 0;
                    armed = mode_now(); /* (a new mode: this is the one LFC may write into from now on) */
                    /* not read while hands off: the surfaces and the frame counter from now, as after the slow poll
                       (the plane kept until the next pick); ticks per line anew unless the range and the mode are the
                       ones before (another range or mode: the refresh's clock may be another) */
                    for (int n = 0; n < NHUBP; n++) { surf[n] = rr(R_SURF(n)); hits[n] = 0; }
                    last_frame = rr(R_FRAME); last_frame_tsc = now; timed = 0;
                    if (!back) tpl = 0;
                    next_pick = now + (uint64_t)hz;
                    if (back) fprintf(t, "%s registers back to %u/%u for 2 s, LFC watching again\n", ts(), bmin, bmax);
                    else fprintf(t, "%s new baseline %u/%u (H_TOTAL %u V_TOTAL %u)\n", ts(), bmin, bmax, armed.ht, armed.vt);
                    sync_log();
                }
                /* the console's own LFC for certain (20 changes in a row, nothing but its two values): over it. Counted
                   apart from `busy`: whatever is written, the poll is slow while it goes on */
                if (foreign && own) co_seen = lfc_co_seen(co_seen, changed, lfc_co_value(mn, mx, bmin, bmax) || lfc_co_value(mn, rr(R_MAX) + 1, bmin, bmax));
                if (foreign && own && busy.slow && co_seen >= LFC_CO_SEEN && co_given_up != g_game_t0 && now >= co_again && lfc_same_mode(armed, mode_now())) {
                    co = 1; foreign = 0; cs = co_none; cs.con = cs.seen = mx == bmin ? bmin : bmax; co_quiet = now;
                    nfl = 0; favg = 0; low_since = 0; held_logged = 0; calm_since = 0;
                    for (int n = 0; n < NHUBP; n++) { surf[n] = rr(R_SURF(n)); hits[n] = 0; }
                    last_frame = rr(R_FRAME); last_frame_tsc = now; timed = 0; ref_lo = 0;
                    next_pick = now + (uint64_t)hz;
                    fprintf(t, "%s the console's own LFC runs here: LFC over it (" LFC_TAKEOVER ")\n", ts());
                    sync_log();
                }
            } else if (tpl > 0) {
                /* frame time in lines, from the last 5 flip intervals (smoothed below) */
                double F = 0;
                const int stale = game < 0 || (nfl && (double)(now - fl[5]) > 4.0 * bmax * tpl);
                if (nfl == 6 || active || stale) woke_slow = 0;
                if (woke_slow && !g_fg_session && (F = lfc_idle_dropped(fl, nfl, tpl, bmax)) > 0) flast = favg = F;
                if (nfl == 6 && !stale) {
                    double iv[5];
                    for (int i = 0; i < 5; i++) iv[i] = (double)(fl[i + 1] - fl[i]);
                    for (int i = 1; i < 5; i++)
                        for (int j = i; j > 0 && iv[j] < iv[j - 1]; j--) { const double x = iv[j]; iv[j] = iv[j - 1]; iv[j - 1] = x; }
                    /* Without LFC the median and the last interval, which a hitch does not move. Under LFC's range
                       the frames are shown on its refreshes, so each interval is a whole number of them (40 fps on a
                       1455-line lock: 1455 and 2910) and neither the median nor the hitch filter is the frame time
                       (they settle on the long ones and the lock stays where it was, off by 8%: a steady judder). The
                       mean of the 5 intervals is the frame time there (frames are not shown faster than they come) */
                    const int locked = active && cur;
                    const double mean = (double)(fl[5] - fl[0]) / 5 / tpl, last_iv = (double)(fl[5] - fl[4]) / tpl;
                    const double med = locked ? mean : iv[2] / tpl;
                    /* smoothed average (~20 frames); without LFC a frame more than 40% off the median (hitch) is
                       ignored; a sustained change (median 25% away from the average) resets it so real fps changes are
                       followed fast */
                    if (!favg || med > favg * 1.25 || med < favg * 0.75) favg = med;
                    else if (fl[5] != fl_used && (locked || (last_iv > med * 0.6 && last_iv < med * 1.4)))
                        favg = favg * 0.95 + (locked ? mean : last_iv) * 0.05;
                    fl_used = fl[5];
                    F = favg;
                    flast = F;
                }
                if (co || !lfc_idle_calm(F, bmax, active))
                    calm_since = 0;
                else if (!calm_since)
                    calm_since = now;
                else if (now - calm_since > (uint64_t)(lfc_idle_need(woke_at ? (double)(now - woke_at) / hz : -1) * hz)) {
                    idle = 1;
                    idles++;
                }
                /* LFC on: the frame time past 0.92 x MAX; during a frame generation session only once that has lasted
                   FG_ENGAGE_S (fghold.h: a pause in generation must not lock the refresh under it) */
                uint32_t lo = 0;
                uint32_t p = F <= 0 ? 0 : co ? lfc_co_target(F, bmin, bmax, &co_k) : lfc_target(F, bmin, bmax, window, &lo); /* 0: VRR shows F as it is */
                if (!p && F > 0 && active && !co && lfc_hold(F, bmin, bmax)) p = lo = bmin; /* (no on and off at the limit) */
                if (!active && F > 0.92 * bmax && p && fg_low_real(g_fg_session, co, full_at ? (double)(now - full_at) / hz : -1)) {
                    if (!low_since) low_since = now;
                    const double low_s = (double)(now - low_since) / hz;
                    if (lfc_may_engage(low_s, g_fg_session)) {
                        active = 1;
                        switches++;
                        cur = 0;
                        held_logged = 0;
                        fprintf(t, "%s LFC on: plane %d frame %.1f ms (%.1f fps)%s\n", ts(), game, F * tpl * 1000 / hz,
                                hz / (F * tpl), g_fg_session ? ", frame generation session: low for 3 s" : "");
                        sync_log();
                    } else if (!held_logged && low_s >= FG_HELD_LOG_S) {
                        held_logged = 1;
                        fprintf(t, "%s LFC held: plane %d frame %.1f ms, frame generation session (waits %.0f s)\n", ts(), game,
                                F * tpl * 1000 / hz, FG_ENGAGE_S);
                        fflush(t);
                    }
                } else if (!active && F > 0) {
                    if (low_since && held_logged) { fprintf(t, "%s LFC not needed: frame %.1f ms again\n", ts(), F * tpl * 1000 / hz); fflush(t); }
                    low_since = 0;
                    held_logged = 0;
                }
                if (active && (stale || (F > 0 && (F < 0.85 * bmax || !p)))) {
                    fprintf(t, "%s LFC off: %s\n", ts(), stale ? "no flips on the plane (stale)" : "frame time back inside the range");
                    if (!stale) fprintf(t, "%s   frame %.1f ms (%.1f fps)\n", ts(), F * tpl * 1000 / hz, hz / (F * tpl));
                    sync_log();
                    low_since = 0;
                    if (cur && !co) { /* (cur 0: nothing written yet) */
                        if (set_range_guarded(armed, cur_lo, cur, bmin, bmax)) writes++;
                        else { fprintf(t, "%s the display mode changed: range left to the system\n", ts()); sync_log(); left_ours(cur_lo, cur, bmin, bmax); }
                    }
                    active = 0;
                    cur = cur_lo = 0;
                } else if (co) { /* (written further down, in time with the refresh) */
                    if (active && F > 0 && lfc_retarget(p, cur)) { cur = p; cur_lo = bmin; }
                } else if (active && F > 0) {
                    if (restyle || lfc_retarget(p, cur)) {
                        if (set_range_guarded(armed, cur ? cur_lo : bmin, cur ? cur : bmax, lo, p)) { writes++; cur = p; cur_lo = lo; restyle = 0; }
                        else {   /* the mode changed or someone wrote the range: hands off (the ownership check takes it from here) */
                            fprintf(t, "%s the display mode changed: LFC off, hands off\n", ts()); sync_log();
                            if (cur) left_ours(cur_lo, cur, bmin, bmax);
                            active = 0; cur = cur_lo = 0; foreign = 1; fmn = rr(R_MIN) + 1; fmx = rr(R_MAX) + 1; stable_since = now;
                        }
                    }
                }
            }
        }
        if (co) {
            /* LFC's MAX over the console's, or the console's last one once LFC is off again */
            const uint32_t want = active && cur ? lfc_co_max(&cs, cur, co_k, bmax) : cs.con;
            if (cs.seen != want && tpl > 0) {
                if (ref_lo && lfc_co_in_time((double)(sceKernelReadTsc() - ref_lo) / tpl, bmin)) {
                    if (co_write(armed, bmin, cs.seen, want)) {
                        lfc_co_wrote(&cs, want, bmin);
                        writes++;
                        if (active && co_told != g_game_t0) { co_told = g_game_t0; note("LFC: ours instead of the console's in this game."); }
                    }
                } else if (cs.late_at != last_frame) { cs.late++; cs.late_at = last_frame; }
            }
        }
        prev_pass = now;
        if (now >= next_fast) {   /* a game closing changes the mode soon after: stop writing at once */
            next_fast = now + (uint64_t)(hz / 10);
            if (sceSystemServiceGetAppIdOfRunningBigApp() != app) { rc = S_CLOSED; break; }
            if (fg_mark(FG_MEASURING)) { g_fg_why = 1; rc = S_FG; break; } /* the range back before FGNG's vblank waits */
        }
        if (now >= next_check) {
            next_check = now + (uint64_t)hz;
            tick();
            own = !access(LFC_TAKEOVER, F_OK);
            if (!own && co_told == g_game_t0 && co_told) { co_told = 0; note("LFC: the console's own again in this game."); }
            const int sr = stop_reason();
            if (sr >= 0) { rc = sr; break; }
            if ((access(LFC_EVEN, F_OK) != 0) != window) {
                window = !window;
                restyle = 1;
                fprintf(t, "%s LFC style: %s\n", ts(), window ? "window" : "even");
                fflush(t);
            }
            if (fg_hold()) { rc = S_FG; break; }
            (void)utimes(LFC_ACTIVE, NULL);
            /* a game that went to a mode without VRR after LFC armed (hands off, MIN = MAX for 5 s: 13.60 also writes that
               for a frame now and then) has none either */
            const lfc_mode_t look = mode_now();
            if ((look.ctl & 3) != 3 || (foreign && fmn >= fmx && now - stable_since > (uint64_t)(5 * hz)))
                popup_off(game_id, look);
            else if (popup_on(game_id, foreign ? fs_mn_lo : bmin, foreign ? fs_mx_hi : bmax)) { /* the flips meanwhile were not seen: the history starts again */
                nfl = 0;
                for (int n = 0; n < NHUBP; n++) surf[n] = rr(R_SURF(n));
                last_frame = rr(R_FRAME); last_frame_tsc = sceKernelReadTsc(); timed = 0;
            }
        }
        if (now >= next_status) {
            next_status = now + (uint64_t)(5 * hz);
            if (ftell(t) > (1 << 20)) { fclose(t); (void)rename(LOGFILE, FULLLOG); t = fopen(LOGFILE, "w"); if (!t) { rc = S_TAKEOVER; break; } }
            if (idle)   /* the slow poll times no flips: what it reads is the last refresh's line count */
                fprintf(t, "%s status: VRR%s (slow poll) last refresh %u lines (%.1f Hz), range %u/%u | switches %d writes %d slow polls %d\n",
                        ts(), foreign ? " (hands off)" : "", rr(R_LAST) >> 16, tpl ? hz / ((rr(R_LAST) >> 16) * tpl + 1e-9) : 0,
                        rr(R_MIN) + 1, rr(R_MAX) + 1, switches, writes, idles);
            else
            fprintf(t, "%s status: %s%s%s plane %d (%u flips/s) frame %.0f lines (%.1f ms) target %u lines (%.1f Hz) | line %.3f us | switches %d writes %d slow polls %d\n",
                    ts(), active ? "LFC" : "VRR", foreign ? " (hands off)" : "", idle ? " (slow poll)" : "", game,
                    game >= 0 && !foreign ? prev_hits[game] : 0, flast,
                    flast * tpl * 1000 / hz, cur, cur && tpl ? hz / (cur * tpl) : 0, tpl * 1e6 / hz, switches, writes, idles);
            if (foreign && fs_mx_hi)   /* who else writes the range, and how: once a frame (13.60's own) or once */
                fprintf(t, "%s   hands off: range changed %u times in 5 s%s, MIN %u-%u MAX %u-%u\n", ts(), fchg,
                        busy.slow ? " (slow poll, not all seen)" : "", fs_mn_lo, fs_mn_hi, fs_mx_lo, fs_mx_hi);
            if (co)
                fprintf(t, "%s   takeover: console wrote %u, LFC %u, too late %u, %u of %u corrected refreshes ran on\n", ts(),
                        cs.con_writes, cs.writes, cs.late, cs.won, cs.tries);
            const lfc_cost_t c = cost_now(passes);
            (void)cost_text(cb, sizeof cb, &cost, &c);
            fprintf(t, "%s   cost: %s\n", ts(), cb);
            cost = c;
            fchg = 0; fs_mn_lo = fs_mx_lo = ~0u; fs_mn_hi = fs_mx_hi = 0;
            fflush(t);
        }
        const int slowly = idle || (foreign && busy.slow);
        /* (the first flips after the slow poll or a new plane decide alone whether LFC starts: timed finely) */
        const int fresh = lfc_fresh(nfl, nfl ? (double)(now - fl[5]) / hz : -1, woke_at ? (double)(now - woke_at) / hz : -1);
        usleep(slowly ? LFC_IDLE_US : co || foreign || fresh ? LFC_PASS_FINE_US : LFC_PASS_US);
        if (slowly) slow += sceKernelReadTsc() - now;
    }
    /* put the range back only if LFC's range is still there, untouched, in the same mode (modeguard.h): a closing game
       has often changed the mode already, and the old range written into the new mode can stall the display */
    if (co) { if (!co_put_back(&cs, armed, bmin)) left_in_place(bmin, cs.seen); }
    else if (!foreign && active && cur && !set_range_guarded(armed, cur_lo, cur, bmin, bmax)) {
        left_ours(cur_lo, cur, bmin, bmax);
        fprintf(t, "%s range left as the system set it (%u/%u, V_TOTAL %u, was %u)\n", ts(), rr(R_MIN) + 1, rr(R_MAX) + 1,
                rr(R_VT) + 1, armed.vt);
    }
    lfc_active(0); /* after the range is back */
    if (t) {
        fprintf(t, "%s %s, registers %u/%u\n", ts(), rc == S_TOGGLE || rc == S_SWITCH ? "LFC goes off" : rc == S_TAKEOVER ? "another instance took over"
                    : rc == S_TERM ? "stopped by SIGTERM"
                    : rc == S_FG ? fg_why_text() : "game closed",
                rr(R_MIN) + 1, rr(R_MAX) + 1);
        const lfc_cost_t c = cost_now(passes);
        const double s = cost_text(cb, sizeof cb, &cost0, &c);
        fprintf(t, "%s   in %.0f s: LFC on %d times, %d range writes, slow poll %.0f%% of the time, %s\n", ts(), s, switches, writes,
                s > 0 ? 100 * (double)slow / hz / s : 0, cb);
        sync_log();
    }
    return rc;
}

void lfc_run(int (*every_second)(void))
{
    int rc = S_TAKEOVER, fg_logged = 0;
    g_tick = every_second;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_term;
    sa.sa_flags = SA_RESTART; /* a kernel read or write in flight is not cut short */
    sigemptyset(&sa.sa_mask);
    (void)sigaction(SIGTERM, &sa, NULL);
    for (;;) {
        const int sr = stop_reason();
        if (sr == S_TOGGLE || sr == S_SWITCH) {
            lfc_turn(sr);
        } else if (sr >= 0) {
            rc = sr;
            break;
        }
        static int last_app;
        const int app = g_on ? sceSystemServiceGetAppIdOfRunningBigApp() : 0;
        if (app != last_app) {
            last_app = app;
            g_game_t0 = app > 0 && app != -1 ? time(NULL) : 0;
            scan_procs();
            if (g_game_t0 && g_unlockfps && unlockfps_risky(1)) {   /* (vrr-on refuses this at start; this is a late one) */
                fprintf(t, "%s game %#x: %s\n", ts(), (unsigned)app, UNLOCKFPS_WARN);
                sync_log();
                note("VRR: " UNLOCKFPS_WARN ", or close the game now.");
            }
        }
        if (app > 0 && app != -1) {
            rc = session(app);
            if (rc == S_TAKEOVER || rc == S_TERM || !t) break;
            if (rc == S_TOGGLE || rc == S_SWITCH) lfc_turn(rc);
            if (rc == S_FG && fg_logged != g_fg_why) {
                if (g_fg_why == 2) fprintf(t, "%s FGNG starting with the game: LFC stands down (up to %d s, until frame generation runs)\n", ts(), FGNG_START_HOLD_S);
                else fprintf(t, "%s FGNG measures the display: LFC stands down until it is done\n", ts());
                fflush(t);
            }
            fg_logged = rc == S_FG ? g_fg_why : 0;
        }
        (void)utimes(LOGFILE, NULL); /* heartbeat: a running daemon is one whose log changed in the last 7 s */
        usleep(1000000);
        tick();
    }
    if (t) { fprintf(t, "exit: %s\n", rc == S_TAKEOVER ? "another instance took over" : "stopped"); fclose(t); }
    (void)unlink(TOGGLEFILE);
    lfc_active(0);
    if (read_pid() == getpid()) (void)unlink(PIDFILE);
}
