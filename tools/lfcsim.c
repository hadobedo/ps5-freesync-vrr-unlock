/* lfcsim.c - frame pacing under the display's VRR range: no LFC (the range as the driver sets it; Sony's own VRR is
 * taken to do the same below its 48 Hz floor, the press reports no LFC in it), this project's LFC (src/lfc/target.h,
 * its window and its even lock, with the frame-time estimate and the on / off / rewrite rules of lfcd.c), and variants
 * of it. Host only, nothing to do with the console: it is for the arithmetic behind target.h's constants
 * (tools/lfc-calc.md has the results).
 *
 * Display model (DCN OTG with V_TOTAL_MIN / MAX): a refresh lasts at least MIN lines; a flip pending by then, or one
 * arriving between MIN and MAX, ends it and the new frame starts there; with no flip by MAX the last frame is shown
 * again (a repeat of MAX lines). Frames are queued, none is dropped. So after a frame starts at s, the next can start
 * only inside [j MAX + MIN, (j + 1) MAX] (j = 0, 1, ...): one arriving between j MAX and j MAX + MIN waits for that
 * repeat's MIN.
 * Game model: render times F (1 + sigma z) (z normal, a 1.6x hitch on 0.5% of frames), triple buffered (frame n starts
 * once frame n - 1 is done and frame n - 2 is on screen); the game's clock is the frame's start. Judder of a frame =
 * its time on screen minus the game time it moves on (|d delay|); a stutter = more than 4 ms off.
 * Estimate: flips seen when a frame goes on screen, at the daemon's poll (0.67 ms), median / mean of 5, the smoothed
 * average and its 25% reset as lfcd.c.
 *
 *   cc -O2 -o lfcsim tools/lfcsim.c -lm
 *   ./lfcsim > out.csv                                     every range, jitter, frame rate and policy (CSV)
 *   ./lfcsim one <min_hz> <max_hz> <fps> <sigma> <policy> [p] [engage]   one case
 *   ./lfcsim band <min_hz> <max_hz> <sigma> <policy> [p]   averaged: below the range, and from it to 1/0.85 x it
 *   ./lfcsim psweep                                        the window's placement p and LFC's step-in point (CSV)
 *   ./lfcsim engage                                        the step-in crossover per range and placement (CSV)
 * policy: one of POLICY[] (native, window, window-v1, even, ...). LFCSIM_POLL_MS (the daemon's pass, ms),
 * LFCSIM_ALPHA (its smoothing), LFCSIM_WAVE="<fps> <s>" (the frame rate swings by +-fps over s seconds) and
 * LFCSIM_OWN_WINDOWS=1 (OWN_WINDOWS) and LFCSIM_NO_HOLD=1 (NO_HOLD) change the model. Excess stutter = the share of frames more than 4 ms off, minus that share on a display that shows every frame
 * the moment it is done (< 0: smoother than that, early frames held to an even pace). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/lfc/target.h"

#define LINE_HZ 135000.0 /* 1080p120 / 4K60 timing: 297 MHz / 2200, or 594 MHz / 4400 */
static double POLL_MS = 0.667; /* lfcd.c's pass (500 us sleep + its reads, about 1.5 kHz); LFCSIM_POLL_MS */
static double ALPHA = 0.05;    /* lfcd.c's smoothing (about 20 frames); LFCSIM_ALPHA */
static double WAVE_FPS, WAVE_S; /* LFCSIM_WAVE: the frame rate swings by +-WAVE_FPS over WAVE_S seconds */
static int OWN_WINDOWS;         /* where nothing fits past a narrow range, window-p*: 0 = as target.h (LFC stays on with
                                   MAX = bmax where k - 1 at bmax hold F), 1 = LFC off in any of the range's own
                                   windows (tried, flaps); LFCSIM_OWN_WINDOWS */
static int NO_HOLD;             /* 1 = without lfc_hold (target.h), as before it; LFCSIM_NO_HOLD */
#define STUTTER_MS 4.0

typedef enum { M_NATIVE, M_WINDOW, M_EVEN, M_EVEN_MOST, M_NARROW, M_WINDOW_V1 } mode_t_;

typedef struct {
    const char *name;
    mode_t_ mode;
    double p;        /* window: where F sits in its window (target.h: LFC_WINDOW_AT; 0.5 = mid-window) */
    double engage;   /* LFC on past this x bmax (lfcd.c 0.92); < 0: at the crossover (engage_at) */
    double release;  /* LFC off under this x bmax (lfcd.c 0.85) */
    double retarget; /* rewrite when MAX moves more than this (target.h 0.03) */
    double w;        /* narrow window: MIN = (1 - w) MAX */
    int real;        /* 1 = the target from target.h itself (lfc_target), not this file's copy */
} policy_t;

static const policy_t POLICY[] = {
    {"native", M_NATIVE, 0, 0, 0, 0, 0, 0},
    {"window", M_WINDOW, LFC_WINDOW_AT, 0.92, 0.85, 0.03, 0, 1}, /* this project, default (target.h) */
    {"window-v1", M_WINDOW_V1, 0.5, 0.92, 0.85, 0.03, 0, 0},      /* the window before tools/lfc-calc.md */
    {"even", M_EVEN, 0, 0.92, 0.85, 0.03, 0, 1},             /* this project, lfc-even */
    {"window-p50", M_WINDOW, 0.5, 0.92, 0.85, 0.03, 0, 0},     /* mid-window, with this file's fallback */
    {"window-p50-auto", M_WINDOW, 0.5, -1, 0.85, 0.03, 0, 0},  /* mid-window, LFC on at the crossover */
    {"even-rt1", M_EVEN, 0, 0.92, 0.85, 0.01, 0, 0},         /* even lock, 1% rewrite */
    {"even-most", M_EVEN_MOST, 0, 0.92, 0.85, 0.03, 0, 0},   /* even lock, the shortest refresh >= MIN */
    {"even-most-rt1", M_EVEN_MOST, 0, 0.92, 0.85, 0.01, 0, 0},
    {"narrow15", M_NARROW, 0.5, 0.92, 0.85, 0.03, 0.15, 0},  /* MIN = 0.85 MAX: refreshes within 15% */
};
#define NPOLICY ((int)(sizeof POLICY / sizeof POLICY[0]))

/* --- the range for frame time F (lines) under a policy: MAX returned (0 = no LFC), *lo = MIN --- */

/* window, F at fraction p of its window: MAX = (F - (1 - p) bmin) / (k - 1 + p), fewest k >= 2 with MAX <= bmax */
static uint32_t target_window(double F, uint32_t bmin, uint32_t bmax, double p, uint32_t *lo)
{
    int k = 2;
    double mx = (F - (1 - p) * bmin) / (k - 1 + p);
    while (mx > bmax && k < 64) { k++; mx = (F - (1 - p) * bmin) / (k - 1 + p); }
    if (mx > bmax) mx = bmax;
    if (OWN_WINDOWS != 1 && mx < bmin && k > 2 && F <= (k - 1) * (double)bmax) mx = bmax; /* as target.h */
    if (mx < bmin) {   /* as target.h: VRR as it is inside the range, a lock at bmin past it */
        if (F <= bmax || (OWN_WINDOWS == 1 && F - floor(F / bmax) * bmax >= bmin)) return 0;
        *lo = bmin;
        return bmin;
    }
    *lo = bmin;
    return (uint32_t)(mx + 0.5);
}

/* target.h's window before tools/lfc-calc.md: F mid-window, a lock at bmin wherever nothing fits past bmax */
static uint32_t target_window_v1(double F, uint32_t bmin, uint32_t bmax, uint32_t *lo)
{
    int k = 2;
    double mx = (2 * F - bmin) / (2 * k - 1);
    while (mx > bmax && k < 64) { k++; mx = (2 * F - bmin) / (2 * k - 1); }
    if (mx > bmax) mx = bmax;
    if (mx < bmin) { if (F <= bmax) return 0; *lo = bmin; return bmin; }
    *lo = bmin;
    return (uint32_t)(mx + 0.5);
}

/* even lock, the most refreshes a frame that keep one refresh >= bmin (the shortest refresh: the finest step) */
static uint32_t target_even_most(double F, uint32_t bmin, uint32_t bmax, uint32_t *lo)
{
    int k = (int)(F / bmin);
    if (k > 64) k = 64;
    if (k < 2) { if (F <= bmax) return 0; *lo = bmin; return bmin; }
    double mx = F / k;
    if (mx > bmax) mx = bmax;
    const uint32_t hi = (uint32_t)(mx + 0.5);
    *lo = hi;
    return hi;
}

/* narrow window: MIN = (1 - w) MAX, F mid-window: MAX = F / (k - w / 2), fewest k with MAX <= LOCK_TOP bmax */
static uint32_t target_narrow(double F, uint32_t bmin, uint32_t bmax, double w, uint32_t *lo)
{
    int k = 1;
    double mx;
    do { k++; mx = F / (k - w / 2); } while (mx > LFC_LOCK_TOP * bmax && k < 64);
    if (mx > bmax) mx = bmax;
    double mn = (1 - w) * mx;
    if (mn < bmin) return target_window(F, bmin, bmax, 0.5, lo); /* the full window fits better */
    if (mx < bmin) { if (F <= bmax) return 0; *lo = bmin; return bmin; }
    *lo = (uint32_t)(mn + 0.5);
    return (uint32_t)(mx + 0.5);
}

static uint32_t target(const policy_t *P, double F, uint32_t bmin, uint32_t bmax, uint32_t *lo)
{
    switch (P->mode) {
    case M_WINDOW: return P->real ? lfc_target(F, bmin, bmax, 1, lo) : target_window(F, bmin, bmax, P->p, lo);
    case M_EVEN: return lfc_target(F, bmin, bmax, 0, lo);
    case M_EVEN_MOST: return target_even_most(F, bmin, bmax, lo);
    case M_WINDOW_V1: return target_window_v1(F, bmin, bmax, lo);
    case M_NARROW: return target_narrow(F, bmin, bmax, P->w, lo);
    default: return 0;
    }
}

/* the crossover: the frame time (x bmax) from which LFC's window leaves a late frame more room than the range as it
 * is. As it is, a frame at F has bmax - F before the display repeats; in LFC's window (k = 2) it has
 * (1 - p) (MAX - bmin) with MAX = (F - (1 - p) bmin) / (1 + p). They are equal at
 * F = ((1 + p) bmax + 2 (1 - p) bmin) / 2 (lfc-calc.md); found by a scan here, which also checks MAX >= bmin */
static double engage_at(uint32_t bmin, uint32_t bmax, double p)
{
    for (double x = 0.80; x < 1.0; x += 0.0005) {
        const double F = x * bmax, mx = (F - (1 - p) * bmin) / (1 + p);
        if (mx >= bmin && (1 - p) * (mx - bmin) >= bmax - F) return x;
    }
    return 1.0;
}

/* --- simulation --- */
static uint64_t rng = 88172645463325252ULL;
static double urand(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (double)(rng >> 11) / 9007199254740992.0; }
static double nrand(void) { double u = urand(), v = urand(); if (u < 1e-12) u = 1e-12; return sqrt(-2 * log(u)) * cos(6.283185307179586 * v); }

typedef struct {
    double judder_rms, stutter, latency, flick, near_floor, lfc_share, writes_s, mean_fps_shown;
    double ideal_judder, ideal_stutter; /* the same frames on a display that shows each one as soon as it is done */
} result_t;

/* the next frame's start: the first time >= a at which a frame may start after one that started at s */
static double accept(double a, double s, double mn, double mx)
{
    if (a < s + mn) return s + mn;
    const double r = a - s;
    const double j = floor(r / mx);          /* repeats begun before a */
    const double into = r - j * mx;           /* where a lies in the refresh it arrives in */
    if (j == 0) return a;                     /* inside [mn, mx] of the first refresh */
    if (into >= mn) return a;
    return s + j * mx + mn;
}

static result_t run(const policy_t *P, double hz_min, double hz_max, double fps, double sigma, int nframes)
{
    const uint32_t bmin = (uint32_t)(LINE_HZ / hz_max + 0.5), bmax = (uint32_t)(LINE_HZ / hz_min + 0.5);
    const double lms = 1000.0 / LINE_HZ; /* ms per line */
    const double F = 1000.0 / fps;
    const double eng = P->engage < 0 ? engage_at(bmin, bmax, P->p) : P->engage;
    double mn = bmin, mx = bmax;        /* the range in use, lines */
    uint32_t cur = 0, cur_lo = 0;
    int active = 0, writes = 0;
    double fl[6] = {0}, favg = 0, fl_used = -1;
    int nfl = 0;
    double c_prev = 0, s_prev = 0, s_prev2 = -1e9, start_prev = 0;
    double sum_j2 = 0, sum_lat = 0, sum_flick = 0, lfc_t = 0, sum_i2 = 0, d_prev = 0;
    long istut = 0, stut = 0, nref = 0, near = 0, nflick = 0, counted = 0;
    double last_ref = 0, t_first = 0;
    const double poll_phase = urand() * POLL_MS;
    for (int n = 0; n < nframes; n++) {
        const double Fn = WAVE_FPS ? 1000.0 / (fps + WAVE_FPS * sin(6.283185307179586 * c_prev / (WAVE_S * 1000))) : F;
        double d = Fn * (1 + sigma * nrand());
        if (urand() < 0.005) d *= 1.6;
        if (d < 0.3 * Fn) d = 0.3 * Fn;
        const double start = n ? fmax(c_prev, s_prev2) : 0;
        const double c = start + d;
        double s = n ? accept(c / lms, s_prev / lms, mn, mx) * lms : c;
        /* refreshes the last frame was on: whole repeats of MAX, then the one the new frame ended */
        if (n) {
            const double iv = (s - s_prev) / lms;
            int j = (int)floor((iv - mn) / mx + 1e-9);
            if (j < 0) j = 0;
            double rl[66];
            int nr = 0;
            for (int i = 0; i < j && nr < 64; i++) rl[nr++] = mx;
            rl[nr++] = iv - j * mx;
            for (int i = 0; i < nr; i++) {
                if (last_ref > 0) { sum_flick += fabs(rl[i] - last_ref) / fmax(rl[i], last_ref); nflick++; }
                if (rl[i] > 0.9 * bmax) near++;
                nref++;
                last_ref = rl[i];
            }
        }
        if (n > 200) { /* past the start */
            const double dj = (s - s_prev) - (start - start_prev);
            sum_j2 += dj * dj;
            if (fabs(dj) > STUTTER_MS) stut++;
            const double di = (c - start) - d_prev; /* ideal: on screen at c, so off by the render time's change */
            sum_i2 += di * di;
            if (fabs(di) > STUTTER_MS) istut++;
            sum_lat += s - c;
            if (active) lfc_t += s - s_prev;
            counted++;
            if (counted == 1) t_first = s_prev;
        }
        /* the daemon: the flip seen at its poll after the frame goes on screen */
        if (P->mode != M_NATIVE) {
            const double seen = (ceil((s - poll_phase) / POLL_MS) * POLL_MS + poll_phase) / lms;
            memmove(fl, fl + 1, 5 * sizeof fl[0]);
            fl[5] = seen;
            if (nfl < 6) nfl++;
            double Fe = 0;
            if (nfl == 6) {
                double iv[5];
                for (int i = 0; i < 5; i++) iv[i] = fl[i + 1] - fl[i];
                for (int i = 1; i < 5; i++)
                    for (int k = i; k > 0 && iv[k] < iv[k - 1]; k--) { const double x = iv[k]; iv[k] = iv[k - 1]; iv[k - 1] = x; }
                const int locked = active && cur;
                const double mean = (fl[5] - fl[0]) / 5, last_iv = fl[5] - fl[4];
                const double med = locked ? mean : iv[2];
                if (!favg || med > favg * 1.25 || med < favg * 0.75) favg = med;
                else if (fl[5] != fl_used && (locked || (last_iv > med * 0.6 && last_iv < med * 1.4)))
                    favg = favg * (1 - ALPHA) + (locked ? mean : last_iv) * ALPHA;
                fl_used = fl[5];
                Fe = favg;
            }
            if (Fe > 0) {
                uint32_t lo = 0;
                uint32_t p = target(P, Fe, bmin, bmax, &lo);
                if (!p && active && P->real && !NO_HOLD && lfc_hold(Fe, bmin, bmax)) p = lo = bmin; /* as lfcd.c */
                if (!active && Fe > eng * bmax && p) { active = 1; cur = 0; }
                if (active && (Fe < P->release * bmax || !p)) {
                    if (cur) writes++;
                    active = 0; cur = cur_lo = 0; mn = bmin; mx = bmax;
                } else if (active) {
                    const int rt = !cur || fabs((double)p - cur) > P->retarget * cur;
                    if (rt) { cur = p; cur_lo = lo; mn = lo; mx = p; writes++; }
                }
            }
        }
        c_prev = c; s_prev2 = s_prev; s_prev = s; start_prev = start; d_prev = c - start;
    }
    result_t r;
    const double span = s_prev - t_first;
    r.judder_rms = sqrt(sum_j2 / counted);
    r.stutter = 100.0 * stut / counted;
    r.latency = sum_lat / counted;
    r.flick = nflick ? 100.0 * sum_flick / nflick : 0;
    r.near_floor = nref ? 100.0 * near / nref : 0;
    r.lfc_share = span > 0 ? 100.0 * lfc_t / span : 0;
    r.writes_s = span > 0 ? writes / (span / 1000.0) : 0;
    r.mean_fps_shown = span > 0 ? counted / (span / 1000.0) : 0;
    r.ideal_judder = sqrt(sum_i2 / counted);
    r.ideal_stutter = 100.0 * istut / counted;
    return r;
}

static const policy_t *policy(const char *name)
{
    for (int i = 0; i < NPOLICY; i++) if (!strcmp(POLICY[i].name, name)) return &POLICY[i];
    return NULL;
}

int main(int argc, char **argv)
{
    const int N = 30000;
    if (getenv("LFCSIM_POLL_MS")) POLL_MS = atof(getenv("LFCSIM_POLL_MS"));
    if (getenv("LFCSIM_ALPHA")) ALPHA = atof(getenv("LFCSIM_ALPHA"));
    if (getenv("LFCSIM_OWN_WINDOWS")) OWN_WINDOWS = atoi(getenv("LFCSIM_OWN_WINDOWS"));
    if (getenv("LFCSIM_NO_HOLD")) NO_HOLD = atoi(getenv("LFCSIM_NO_HOLD"));
    if (getenv("LFCSIM_WAVE")) (void)sscanf(getenv("LFCSIM_WAVE"), "%lf %lf", &WAVE_FPS, &WAVE_S);
    if (argc >= 7 && !strcmp(argv[1], "one")) {
        const policy_t *P0 = policy(argv[6]);
        if (!P0) { fprintf(stderr, "no policy %s\n", argv[6]); return 1; }
        policy_t P = *P0;
        if (argc >= 8) { P.p = atof(argv[7]); P.real = 0; }
        if (argc >= 9) P.engage = atof(argv[8]);
        const result_t r = run(&P, atof(argv[2]), atof(argv[3]), atof(argv[4]), atof(argv[5]), N);
        printf("judder %.2f ms rms (ideal %.2f), stutter %.2f%% (ideal %.2f%%), latency +%.2f ms, refresh change %.1f%%, near floor %.1f%%, LFC %.0f%%, writes %.1f/s\n",
               r.judder_rms, r.ideal_judder, r.stutter, r.ideal_stutter, r.latency, r.flick, r.near_floor, r.lfc_share, r.writes_s);
        return 0;
    }
    if (argc >= 6 && !strcmp(argv[1], "band")) {   /* band <min_hz> <max_hz> <sigma> <policy> [p]: 20 fps to 1/0.85 x the floor */
        const policy_t *P0 = policy(argv[5]);
        if (!P0) { fprintf(stderr, "no policy %s\n", argv[5]); return 1; }
        policy_t P = *P0;
        if (argc >= 7) { P.p = atof(argv[6]); P.real = 0; }
        const double lo = atof(argv[2]), hi = atof(argv[3]), sg = atof(argv[4]);
        double xs[2] = {0}, lat[2] = {0}, fl[2] = {0}, wr[2] = {0};
        int n[2] = {0};
        for (double fps = 20; fps < lo / 0.85; fps += 0.5) {
            rng = 88172645463325252ULL ^ (uint64_t)(fps * 1000);
            const result_t r = run(&P, lo, hi, fps, sg, N);
            const int b = fps >= lo;
            xs[b] += r.stutter - r.ideal_stutter; lat[b] += r.latency; fl[b] += r.flick; wr[b] += r.writes_s; n[b]++;
        }
        printf("below the range: excess stutter %5.2f%% latency %.2f ms refresh change %4.1f%% writes %.1f/s | "
               "floor to 1/0.85 x floor: excess stutter %5.2f%% latency %.2f ms\n", xs[0] / n[0], lat[0] / n[0],
               fl[0] / n[0], wr[0] / n[0], xs[1] / n[1], lat[1] / n[1]);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "engage")) {   /* the crossover for each range and placement */
        static const double R[][2] = {{48, 120}, {60, 120}, {40, 120}, {48, 60}, {48, 144}, {48, 165}};
        printf("range,p,engage_x_bmax,engage_fps,release_fps_at_0.85\n");
        for (unsigned i = 0; i < sizeof R / sizeof R[0]; i++)
            for (double p = 0.25; p <= 0.501; p += 0.05) {
                const uint32_t bmin = (uint32_t)(LINE_HZ / R[i][1] + 0.5), bmax = (uint32_t)(LINE_HZ / R[i][0] + 0.5);
                const double x = engage_at(bmin, bmax, p);
                printf("%g-%g,%.2f,%.4f,%.1f,%.1f\n", R[i][0], R[i][1], p, x, R[i][0] / x, R[i][0] / 0.85);
            }
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "psweep")) {   /* the window's placement p and the step-in point, averaged */
        static const double R[][2] = {{48, 120}, {60, 120}, {40, 120}};
        static const double S[] = {0.01, 0.03, 0.06};
        static const double PP[] = {0.0, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35, 0.4, 0.5, 0.6};
        static const double E[] = {0.92, -1};
        printf("range,sigma,p,engage,band,excess_stutter_pct,excess_judder_ms,latency_ms,refresh_change_pct,near_floor_pct\n");
        for (unsigned ri = 0; ri < 3; ri++)
            for (unsigned si = 0; si < 3; si++)
                for (unsigned pi = 0; pi < sizeof PP / sizeof PP[0]; pi++)
                    for (unsigned ei = 0; ei < 2; ei++) {
                        policy_t P = POLICY[1];
                        P.real = 0; P.p = PP[pi]; P.engage = E[ei];
                        double acc[2][5] = {{0}}; int cnt[2] = {0};
                        for (double fps = 20; fps < R[ri][0] / 0.85; fps += 0.5) {
                            rng = 88172645463325252ULL ^ (uint64_t)(fps * 1000) ^ ((uint64_t)si << 40) ^ ((uint64_t)ri << 50);
                            const result_t r = run(&P, R[ri][0], R[ri][1], fps, S[si], N);
                            const int b = fps >= R[ri][0];
                            const double xj2 = r.judder_rms * r.judder_rms - r.ideal_judder * r.ideal_judder;
                            acc[b][0] += r.stutter - r.ideal_stutter; acc[b][1] += xj2 > 0 ? sqrt(xj2) : 0;
                            acc[b][2] += r.latency; acc[b][3] += r.flick; acc[b][4] += r.near_floor; cnt[b]++;
                        }
                        for (int b = 0; b < 2; b++)
                            printf("%g-%g,%.2f,%.2f,%s,%s,%.3f,%.3f,%.3f,%.2f,%.2f\n", R[ri][0], R[ri][1], S[si], PP[pi],
                                   E[ei] < 0 ? "auto" : "0.92", b ? "edge" : "below", acc[b][0] / cnt[b], acc[b][1] / cnt[b],
                                   acc[b][2] / cnt[b], acc[b][3] / cnt[b], acc[b][4] / cnt[b]);
                    }
        return 0;
    }
    static const double RANGES[][2] = {{48, 120}, {60, 120}, {48, 60}};
    static const double SIG[] = {0.01, 0.03, 0.06};
    printf("range,sigma,fps,policy,judder_rms_ms,stutter_pct,latency_ms,refresh_change_pct,near_floor_pct,lfc_pct,writes_s,ideal_judder_ms,ideal_stutter_pct\n");
    for (unsigned ri = 0; ri < sizeof RANGES / sizeof RANGES[0]; ri++)
        for (unsigned si = 0; si < sizeof SIG / sizeof SIG[0]; si++)
            for (double fps = 20; fps <= 70.01; fps += 0.5)
                for (int pi = 0; pi < NPOLICY; pi++) {
                    rng = 88172645463325252ULL ^ (uint64_t)(fps * 1000) ^ ((uint64_t)si << 40) ^ ((uint64_t)ri << 50);
                    const result_t r = run(&POLICY[pi], RANGES[ri][0], RANGES[ri][1], fps, SIG[si], N);
                    printf("%g-%g,%.2f,%.1f,%s,%.3f,%.3f,%.3f,%.2f,%.2f,%.1f,%.2f,%.3f,%.3f\n", RANGES[ri][0], RANGES[ri][1], SIG[si],
                           fps, POLICY[pi].name, r.judder_rms, r.stutter, r.latency, r.flick, r.near_floor, r.lfc_share,
                           r.writes_s, r.ideal_judder, r.ideal_stutter);
                }
    return 0;
}
