/* LFC daemon for PS5 (DCN 2.0), offset-free. Writes ONLY OTG0 V_TOTAL_MIN / MAX / MID.
 *
 * Invariants it relies on (checked at start, fails safe):
 *   - page-table root from the payload SDK (proc -> vmspace -> pmap: pm_pml4 - pm_cr3 = direct-map base)
 *   - GPU register BAR at physical 0xe0600000, mapped uncached 4K in the direct map (checked in the page tables)
 *   - AMD DCN 2.0 register layout, block base 0x34c0: OTG0 H_TOTAL +0x1b2a, V_TOTAL +0x1b2f, V_TOTAL_MIN/MAX/MID/CONTROL
 *     +0x1b30..+0x1b33 (stored value-1), frame count +0x1b4c, last refresh lines +0x1b97; HUBPn (stride 0xdc from
 *     +0x5a0) primary surface address +0x6a
 * Nothing Sony-specific is hard-coded: the VRR range is whatever the driver programmed (baseline MIN/MAX).
 *
 * Loop (~1.5 kHz):
 *   - TSC per line calibrated from refreshes (frame counter + hardware line count of the last refresh, +0x1b97).
 *   - flip = change of the primary surface address of the HUBP that changes most (the animating plane; on 4.51 the
 *     game is HUBP1, 3840x2160 source, UI is HUBP0); frame time = smoothed average of flip intervals (~20 frames, hitches ignored), in lines.
 *   - frame time > 0.92 x baseline MAX -> LFC on: k = smallest with F/k <= 0.85 x MAX, MIN = MAX = MID = F/k
 *     (clamped to the baseline range), rewritten when the target moves > 3%.
 *   - frame time < 0.85 x MAX (multiplier would be 1), or no flip for 4 x MAX -> baseline written back (VRR as the driver set it).
 *   - registers not ours and not baseline (mode change, HDR toggle, firmware's own LFC) -> hands off, waits until they
 *     are stable for 2 s, takes them as the new baseline.
 *   - /data/vrr-lfc-stop exists, or the game (big app) closes -> baseline restored, exit. Status every 5 s in
 *     /data/vrr-lfcd.txt.
 * Toggle: sending this payload while a daemon is running (pid file present + log written in the last 7 s) stops that daemon
 * instead of starting a second one. Starting needs a game running. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <ps5/kernel.h>
typedef struct { char useless1[45]; char message[3075]; } notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, unsigned long, int);
uint64_t sceKernelGetTscFrequency(void);
uint64_t sceKernelReadTsc(void);
int sceSystemServiceGetAppIdOfRunningBigApp(void);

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
#define STOPFILE "/data/vrr-lfc-stop"
#define PIDFILE "/data/vrr-lfcd.pid"
#define LOGFILE "/data/vrr-lfcd.txt"

static uint64_t regs;
static double hz;
static int kptr(uint64_t p) { return (p >> 48) == 0xffff && p != ~0UL; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; if (kptr(a)) (void)kernel_copyout((intptr_t)a, &v, 8); return v; }
static uint32_t rr(uint32_t idx) { uint32_t v = 0; (void)kernel_copyout((intptr_t)(regs + (uint64_t)idx * 4), &v, 4); return v; }
static void wr(uint32_t idx, uint32_t v) { (void)kernel_copyin(&v, (intptr_t)(regs + (uint64_t)idx * 4), 4); }
static void note(const char *m)
{
    notify_request_t n;
    memset(&n, 0, sizeof n);
    snprintf(n.message, sizeof n.message, "%s", m);
    sceKernelSendNotificationRequest(0, &n, sizeof n, 0);
}

/* vtotal range in lines (not minus 1); keeps MIN <= MAX at every step */
static void set_range(uint32_t mn, uint32_t mx)
{
    const uint32_t cur_max = rr(R_MAX) + 1;
    if (mn > cur_max) { wr(R_MAX, mx - 1); wr(R_MIN, mn - 1); }
    else { wr(R_MIN, mn - 1); wr(R_MAX, mx - 1); }
    wr(R_MID, mn - 1);
}

static int find_regs(FILE *t)
{
    const uint64_t proc = (uint64_t)kernel_get_proc(getpid()), vms = rq(proc + KERNEL_OFFSET_PROC_P_VMSPACE);
    const uint64_t pmap = vms + KERNEL_OFFSET_VMSPACE_VM_PMAP, pml4 = rq(pmap + 0x20), cr3 = rq(pmap + 0x28), dmap = pml4 - cr3;
    if (!kptr(pml4) || (cr3 & 0xfff) || (dmap & 0x3fffffffUL)) { fprintf(t, "pmap root not sane\n"); return 0; }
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

static int sane(uint32_t mn, uint32_t mx) { return mn >= 200 && mx >= mn && mx < 0x7fff; }

int main(void)
{
    notify_request_t r;
    memset(&r, 0, sizeof r);
    {
        FILE *pf = fopen(PIDFILE, "r");
        int opid = 0;
        struct stat st;
        if (pf) { if (fscanf(pf, "%d", &opid) != 1) opid = 0; fclose(pf); }
        if (opid > 0 && opid != getpid() && !stat(LOGFILE, &st) && time(NULL) - st.st_mtime < 7) {
            FILE *sf = fopen(STOPFILE, "w");
            if (sf) fclose(sf);
            snprintf(r.message, sizeof r.message, "LFC turning off...");
            goto out;
        }
    }
    const int app = sceSystemServiceGetAppIdOfRunningBigApp();
    if (app <= 0 || app == -1) {
        snprintf(r.message, sizeof r.message, "LFC: start a game first (big app %#x)", (unsigned)app);
        goto out;
    }
    FILE *t = fopen(LOGFILE, "w");
    if (!t) { snprintf(r.message, sizeof r.message, "LFC: cannot open log"); goto out; }
    (void)unlink(STOPFILE);
    {
        FILE *pf = fopen(PIDFILE, "w");
        if (pf) { fprintf(pf, "%d\n", getpid()); fclose(pf); }
    }
    hz = (double)sceKernelGetTscFrequency();
    fprintf(t, "game app id %#x\n", (unsigned)app);
    fprintf(t, "LFC daemon fw %#x tsc %.0f\n", kernel_get_fw_version(), hz);
    if (!find_regs(t)) { snprintf(r.message, sizeof r.message, "LFC: register check failed, not running"); goto done; }
    const uint32_t ht = rr(R_HT) + 1, vt = rr(R_VT) + 1;
    uint32_t bmin = rr(R_MIN) + 1, bmax = rr(R_MAX) + 1;
    const uint32_t ctl = rr(R_CTL);
    fprintf(t, "OTG0 H_TOTAL %u V_TOTAL %u MIN %u MAX %u CONTROL %#x\n", ht, vt, bmin, bmax, ctl);
    if (ht < 200 || vt < 200 || !sane(bmin, bmax) || bmin >= bmax || (ctl & 3) != 3) {
        fprintf(t, "OTG0 signature not sane or VRR not active, not running\n");
        snprintf(r.message, sizeof r.message, "LFC: VRR not active or registers unexpected");
        goto done;
    }
    fflush(t);
    note("LFC on (VRR low framerate compensation)");

    double tpl = 0;                         /* TSC ticks per line */
    uint64_t fl[6] = {0};                   /* last flip TSCs */
    int nfl = 0, active = 0, foreign = 0, switches = 0, writes = 0;
    uint32_t cur = 0, last_frame = rr(R_FRAME), surf[NHUBP], hits[NHUBP] = {0}, prev_hits[NHUBP] = {0};
    int game = -1;
    for (int n = 0; n < NHUBP; n++) surf[n] = rr(R_SURF(n));
    uint64_t next_pick = sceKernelReadTsc() + (uint64_t)hz, next_check = next_pick;
    const char *why = "stopped";
    uint64_t last_frame_tsc = sceKernelReadTsc(), stable_since = 0, next_status = last_frame_tsc + (uint64_t)(5 * hz);
    uint32_t fmn = 0, fmx = 0;
    double flast = 0, favg = 0;
    uint64_t fl_used = 0;
    for (;;) {
        const uint64_t now = sceKernelReadTsc();
        /* refresh: calibrate ticks per line from the hardware's own line count of the last refresh */
        const uint32_t fr = rr(R_FRAME);
        if (fr != last_frame) {
            const uint32_t lines = rr(R_LAST) >> 16;
            if (fr == last_frame + 1 && lines >= bmin && lines <= bmax + 2) {
                const double v = (double)(now - last_frame_tsc) / lines;
                tpl = tpl ? tpl * 0.95 + v * 0.05 : v;
            }
            last_frame = fr;
            last_frame_tsc = now;
        }
        /* flip: surface address change on the animating plane (re-picked every second) */
        for (int n = 0; n < NHUBP; n++) {
            const uint32_t a = rr(R_SURF(n));
            if (a == surf[n]) continue;
            surf[n] = a;
            hits[n]++;
            if (n == game) {
                memmove(fl, fl + 1, 5 * sizeof fl[0]);
                fl[5] = now;
                if (nfl < 6) nfl++;
            }
        }
        if (now >= next_pick) {
            next_pick = now + (uint64_t)hz;
            int best = -1;
            for (int n = 0; n < NHUBP; n++)
                if (hits[n] >= 5 && (best < 0 || hits[n] > hits[best])) best = n;
            if (best != game) { game = best; nfl = 0; favg = 0; }
            memcpy(prev_hits, hits, sizeof hits);
            memset(hits, 0, sizeof hits);
        }
        /* ownership check */
        const uint32_t mn = rr(R_MIN) + 1, mx = rr(R_MAX) + 1;
        const int ours = active ? (mn == cur && mx == cur) : (mn == bmin && mx == bmax);
        if (!ours) {
            if (!foreign) { fprintf(t, "registers changed to %u/%u by someone else, hands off\n", mn, mx); fflush(t); }
            if (!foreign || mn != fmn || mx != fmx) { foreign = 1; fmn = mn; fmx = mx; stable_since = now; active = 0; }
            else if (now - stable_since > (uint64_t)(2 * hz) && sane(mn, mx) && mn < mx) {
                bmin = mn; bmax = mx; foreign = 0; nfl = 0;
                fprintf(t, "new baseline %u/%u\n", bmin, bmax); fflush(t);
            }
        } else if (!foreign && tpl > 0) {
            /* frame time in lines: median of the last 3 intervals */
            double F = 0;
            const int stale = game < 0 || (nfl && (double)(now - fl[5]) > 4.0 * bmax * tpl);
            if (nfl == 6 && !stale) {
                double iv[5];
                for (int i = 0; i < 5; i++) iv[i] = (double)(fl[i + 1] - fl[i]);
                for (int i = 1; i < 5; i++)
                    for (int j = i; j > 0 && iv[j] < iv[j - 1]; j--) { const double x = iv[j]; iv[j] = iv[j - 1]; iv[j - 1] = x; }
                const double med = iv[2] / tpl, last_iv = (double)(fl[5] - fl[4]) / tpl;
                /* smoothed average (~20 frames); a frame more than 40% off the median (hitch) is ignored;
                   a sustained change (median 25% away from the average) resets it so real fps changes are followed fast */
                if (!favg || med > favg * 1.25 || med < favg * 0.75) favg = med;
                else if (fl[5] != fl_used && last_iv > med * 0.6 && last_iv < med * 1.4) favg = favg * 0.95 + last_iv * 0.05;
                fl_used = fl[5];
                F = favg;
                flast = F;
            }
            if (!active && F > 0.92 * bmax) {
                active = 1;
                switches++;
                cur = 0;
            }
            if (active && (stale || (F > 0 && F < 0.85 * bmax))) {
                set_range(bmin, bmax);
                writes++;
                active = 0;
                cur = 0;
            } else if (active && F > 0) {
                int k = 1;
                while (F / k > 0.85 * bmax) k++;
                uint32_t p = (uint32_t)(F / k + 0.5);
                if (p < bmin) p = bmin;
                if (p > bmax) p = bmax;
                if (!cur || (p > cur ? p - cur : cur - p) * 100 > 3 * cur) {
                    set_range(p, p);
                    writes++;
                    cur = p;
                }
            }
        }
        if (now >= next_check) {
            next_check = now + (uint64_t)hz;
            if (!access(STOPFILE, F_OK)) { why = "stop requested"; break; }
            if (sceSystemServiceGetAppIdOfRunningBigApp() != app) { why = "game closed"; break; }
            {
                FILE *pf = fopen(PIDFILE, "r");
                int p = 0;
                if (pf) { if (fscanf(pf, "%d", &p) != 1) p = 0; fclose(pf); }
                if (p != getpid()) { why = "another instance took over"; break; }
            }
        }
        if (now >= next_status) {
            next_status = now + (uint64_t)(5 * hz);
            fprintf(t, "status: %s%s plane %d (%u flips/s) frame %.0f lines (%.1f ms) target %u lines (%.1f Hz) | line %.3f us | switches %d writes %d\n",
                    active ? "LFC" : "VRR", foreign ? " (hands off)" : "", game, game >= 0 ? prev_hits[game] : 0, flast, flast * tpl * 1000 / hz, cur,
                    cur && tpl ? hz / (cur * tpl) : 0, tpl * 1e6 / hz, switches, writes);
            fflush(t);
        }
        usleep(500);
    }
    if (!foreign) set_range(bmin, bmax);
    fprintf(t, "%s, registers %u/%u\n", why, rr(R_MIN) + 1, rr(R_MAX) + 1);
    snprintf(r.message, sizeof r.message, "LFC off: %s", why);
    (void)unlink(STOPFILE);
done:
    fclose(t);
    {
        FILE *pf = fopen(PIDFILE, "r");
        int p = 0;
        if (pf) { if (fscanf(pf, "%d", &p) != 1) p = 0; fclose(pf); }
        if (p == getpid()) (void)unlink(PIDFILE);
    }
out:
    printf("%s\n", r.message);
    sceKernelSendNotificationRequest(0, &r, sizeof r, 0);
    return 0;
}
