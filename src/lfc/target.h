/* target.h - the range LFC (lfcd.c) writes while it is on. Pure logic: the host test (tests/hosttarget.c) runs it on
 * made-up frame times. Frame times and the range are in lines; bmin / bmax are the range's shortest / longest refresh.
 *
 * Two ways, picked per game session (lfcd.c: LFC_EVEN):
 *  - the even lock (/data/ps5-vrr-unlock/lfc-even): MIN = MAX = F / k, with k the fewest refreshes per frame that
 *    bring one refresh to LFC_LOCK_TOP x bmax or shorter. Every refresh has the same length, away from the range's
 *    longest one, as AMD's own LFC does (no brightness change between refreshes on panels whose brightness follows the
 *    refresh time). A frame that comes a little late waits for the next refresh boundary.
 *  - the window (default): MIN stays bmin and only MAX is lowered. The display repeats the last frame every MAX lines
 *    and can show the new one anywhere from (k - 1) x MAX + bmin to k x MAX. A frame that comes a little early only
 *    waits for the window to open, which is shown smoothly, but one a little late misses it: a repeat has begun and
 *    the frame waits for its bmin, a jump of up to bmin (a stutter). So F sits LFC_WINDOW_AT into the window, with
 *    the rest of it for frames that come late: MAX = (F - (1 - a) bmin) / (k - 1 + a), a = LFC_WINDOW_AT, with the
 *    fewest k (>= 2) for which MAX <= bmax (tools/lfc-calc.md: fewer stutters than mid-window, a = 0.5, for frame
 *    times that vary by 3% or more, and when the frame rate keeps changing). Frames that vary are shown on time, but
 *    one frame's refreshes differ in length (e.g. 15.0 and 10.0 ms at 40 fps on a 48-120 Hz range), which some panels
 *    show as flicker: the even lock is for those.
 *    On a range under 1.8 : 1, k refreshes can be shorter than bmin where k - 1 are longer than bmax (25-26 fps on
 *    48-60 Hz). Then k - 1 with MAX = bmax, the range's own window, while it still holds F (F <= (k - 1) bmax): LFC
 *    stays on with the baseline's MAX (lfcd.c: left_ours) instead of the lock at bmin below. Not LFC off there: a
 *    frame that misses the window reads as a 25% longer frame time without LFC and turns it on and off.
 * Either way, when nothing fits (a narrow range, as 48-75 Hz or 60-120 Hz, with F / 2 below bmin):
 *  - F still inside the range (F <= bmax, LFC's 0.92 margin): no LFC, VRR shows it as it is (0 returned). A lock at
 *    bmin there would turn a frame time VRR follows exactly into one rounded to the shortest refresh;
 *  - F past the range: the refresh is locked at bmin, the closest even repeat.
 * On a range of about 2 : 1 (60-120 Hz) that limit is right at two refreshes of bmin: a 60 fps game sits on it, and LFC
 * went on and off up to several times a second, each time with a stutter. There the lock at bmin shows such a frame on
 * two refreshes, and leaving it is worse than staying: so LFC, once on, keeps it until F is clearly shorter (lfc_hold).
 * Not on a range under 1.8 : 1: two refreshes of bmin are longer than bmax there and the lock itself stutters. */
#ifndef LFC_TARGET_H
#define LFC_TARGET_H
#include <stdint.h>

#define LFC_LOCK_TOP 0.85  /* a locked refresh is at most this x bmax */
#define LFC_RETARGET 0.03  /* the range is written again when MAX moves by more than this */
#define LFC_HOLD 0.95      /* the lock at bmin is kept down to this x the frame time from which it is used ... */
#define LFC_HOLD_RATIO 1.8 /* ... on a range at least this wide (bmax / bmin) */
#define LFC_WINDOW_AT 0.25 /* the window: where F sits in it (0 = where it opens, 1 = where the display repeats) */

/* the range for frame time F: returns MAX (0 = no LFC needed, leave the range as the driver set it), *lo = MIN */
static inline uint32_t lfc_target(double F, uint32_t bmin, uint32_t bmax, int window, uint32_t *lo)
{
    double mx;
    if (window) {
        const double a = LFC_WINDOW_AT;
        int k = 2;
        mx = (F - (1 - a) * bmin) / (k - 1 + a);
        while (mx > bmax && k < 64) { k++; mx = (F - (1 - a) * bmin) / (k - 1 + a); }
        if (mx > bmax) mx = bmax; /* past 64 refreshes a frame: the longest refresh is the closest */
        if (mx < bmin && k > 2 && F <= (k - 1) * (double)bmax) mx = bmax; /* k - 1 refreshes at bmax still hold F */
    } else {
        int k = 1;
        while (k < 64 && F / k > LFC_LOCK_TOP * bmax) k++;
        mx = F / k;
        if (mx > bmax) mx = bmax;
    }
    if (mx < bmin) {
        if (F <= bmax) return 0;
        *lo = bmin;
        return bmin;
    }
    const uint32_t hi = (uint32_t)(mx + 0.5);
    *lo = window ? bmin : hi;
    return hi;
}

/* LFC is on and lfc_target returns 0 (nothing fits, F inside the range): 1 = stay on, with the lock at bmin */
static inline int lfc_hold(double F, uint32_t bmin, uint32_t bmax)
{
    const double from = 2.0 * bmin < bmax ? 2.0 * bmin : bmax; /* where lfc_target begins to give a range */
    return bmax >= LFC_HOLD_RATIO * bmin && F > LFC_HOLD * from;
}

/* 1 = MAX cur (0: nothing written yet) is to be written again as p */
static inline int lfc_retarget(uint32_t p, uint32_t cur)
{
    return !cur || (double)(p > cur ? p - cur : cur - p) > LFC_RETARGET * cur;
}

#endif
