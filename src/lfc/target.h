/* target.h - the range LFC (lfcd.c) writes while it is on. Pure logic: the host test (tests/hosttarget.c) runs it on
 * made-up frame times. Frame times and the range are in lines; bmin / bmax are the range's shortest / longest refresh.
 *
 * Two ways, picked per game session (lfcd.c: LFC_EVEN):
 *  - the even lock (/data/ps5-vrr-unlock/lfc-even): MIN = MAX = F / k, with k the fewest refreshes per frame that
 *    bring one refresh to LFC_LOCK_TOP x bmax or shorter. Every refresh has the same length, away from the range's
 *    longest one, as AMD's own LFC does (no brightness change between refreshes on panels whose brightness follows the
 *    refresh time). A frame that comes a little late waits for the next refresh boundary.
 *  - the window (default): MIN stays bmin and only MAX is lowered. The display repeats the last frame every MAX lines
 *    and can show the new one anywhere from (k - 1) x MAX + bmin to k x MAX, so
 *    MAX = (2F - bmin) / (2k - 1) puts F mid-window, with the fewest k (>= 2) for which MAX <= bmax. Frames that vary
 *    are shown on time, but one frame's refreshes differ in length (e.g. about 1230 and 2160 lines at 30 fps on a
 *    48-165 Hz range), which some panels show as flicker: the even lock is for those.
 * Either way, when nothing fits (a narrow range, as 48-75 Hz or 60-120 Hz, with F / 2 below bmin):
 *  - F still inside the range (F <= bmax, LFC's 0.92 margin): no LFC, VRR shows it as it is (0 returned). A lock at
 *    bmin there would turn a frame time VRR follows exactly into one rounded to the shortest refresh;
 *  - F past the range: the refresh is locked at bmin, the closest even repeat. */
#ifndef LFC_TARGET_H
#define LFC_TARGET_H
#include <stdint.h>

#define LFC_LOCK_TOP 0.85  /* a locked refresh is at most this x bmax */
#define LFC_RETARGET 0.03  /* the range is written again when MAX moves by more than this */

/* the range for frame time F: returns MAX (0 = no LFC needed, leave the range as the driver set it), *lo = MIN */
static inline uint32_t lfc_target(double F, uint32_t bmin, uint32_t bmax, int window, uint32_t *lo)
{
    double mx;
    if (window) {
        int k = 2;
        mx = (2 * F - bmin) / (2 * k - 1);
        while (mx > bmax && k < 64) { k++; mx = (2 * F - bmin) / (2 * k - 1); }
        if (mx > bmax) mx = bmax; /* past 64 refreshes a frame: the longest refresh is the closest */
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

/* 1 = MAX cur (0: nothing written yet) is to be written again as p */
static inline int lfc_retarget(uint32_t p, uint32_t cur)
{
    return !cur || (double)(p > cur ? p - cur : cur - p) > LFC_RETARGET * cur;
}

#endif
