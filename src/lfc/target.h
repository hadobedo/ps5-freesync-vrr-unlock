/* target.h - the range LFC (lfcd.c) writes while it is on. Pure logic: the host test (tests/hosttarget.c) runs it on
 * made-up frame times.
 *
 * LFC used to lock the refresh: MIN = MAX = F / k (the frame time over a whole number of refreshes). A locked refresh
 * makes every frame wait for the next refresh boundary (half a refresh on average), and a frame a little late waits a
 * whole one. Now only MAX is lowered; MIN stays the range's shortest refresh (bmin). The display then repeats the
 * last frame every MAX lines, and after k - 1 repeats it can show the new frame anywhere from (k - 1) x MAX + bmin to
 * k x MAX lines after the last one. MAX is picked so that the frame time sits in the middle of that window:
 *   MAX = (2F - bmin) / (2k - 1), with k the fewest refreshes per frame (at least 2) for which MAX <= bmax.
 * The window is MAX - bmin wide, so the fewest refreshes leave the most room for frame times that vary.
 * When no MAX fits (MAX < bmin: a narrow range, as 48-75 Hz, with a frame time below 2 x bmin) the refresh is locked at
 * bmin, the shortest refresh, as before.
 * Frame times and the range are in lines; lfc_target_max returns the MAX to write (bmin = locked). */
#ifndef LFC_TARGET_H
#define LFC_TARGET_H
#include <stdint.h>

static inline uint32_t lfc_target_max(double frame_lines, uint32_t bmin, uint32_t bmax)
{
    double mx = 0;
    for (int k = 2; k < 64; k++) {
        mx = (2 * frame_lines - bmin) / (2 * k - 1);
        if (mx <= bmax) break;
    }
    if (mx > bmax) mx = bmax; /* a frame time past 64 refreshes: no window fits, the longest refresh is the closest */
    if (mx < bmin) return bmin;
    return (uint32_t)(mx + 0.5);
}

#endif
