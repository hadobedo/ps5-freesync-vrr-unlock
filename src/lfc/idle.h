/* idle.h - when LFC (lfcd.c) may poll slowly. Pure logic: the host test (tests/hostidle.c) runs it on made-up readings.
 *
 * LFC polls the display every LFC_PASS_US to time each flip. That is only needed near the bottom of the VRR
 * range, where it may have to step in. With the frame time well inside the range for a while (frame generation at 60 or
 * 120 fps, most games at 60), it polls every LFC_IDLE_US instead and watches the hardware's line count of each sampled
 * refresh: a refresh near the range's bottom (a frame running long, or the display refreshing by itself with no flip)
 * or registers that changed wake it, and the flip history starts again at full rate. Frame times and line counts are in
 * lines; bmax is the range's longest refresh (its lowest rate).
 * LFC_IDLE_ENTER: 60 fps on a 48 Hz floor is 0.80 x bmax (2250 of 2815 lines at 120 Hz output, 1125 of 1406 at 60 Hz,
 * where no refresh is shorter), so it has to lie above that for a 60 fps game to get here at all: 0.84 is 57 fps. One
 * slow frame wakes the poll. Where it was only that, LFC goes back to the slow poll after LFC_IDLE_AGAIN_S.
 *
 * Hands off, a writer that keeps changing the range (13.60's own LFC, about once a frame for as long as a game runs) is
 * polled slowly too: which values it writes does not matter, only when it stops. The 2 s LFC waits before it takes a
 * range are never counted at the slow poll, where a short rewrite between two readings goes unseen: once the range has
 * read the same for LFC_BUSY_SETTLE_S the poll is back at full rate and the 2 s start there. A few changes (VRR off and
 * on, a mode change) never slow it. */
#ifndef LFC_IDLE_H
#define LFC_IDLE_H
#include <stdint.h>

#define LFC_PASS_US 2000      /* the full rate: about 470 passes a second. The frame time is a mean over flips, so finer
                                 steps add nothing to it (tools/lfc-calc.md, section 5) */
#define LFC_PASS_FINE_US 500  /* over the console's own LFC (takeover.h: LFC writes early in each refresh), while it is
                                 not clear yet who writes the range, and for a new flip history (lfc_fresh) */
#define LFC_FRESH_S 0.25      /* ... at most this long after the slow poll, or after the last flip */
#define LFC_IDLE_US 20000     /* the slow poll: 50 a second */
#define LFC_IDLE_ENTER 0.84   /* frame time below this x bmax ... */
#define LFC_IDLE_CALM_S 2     /* ... for this long: poll slowly */
#define LFC_IDLE_AGAIN_S 0.3  /* ... or only this long, when the slow poll ended less than LFC_IDLE_RECENT_S ago */
#define LFC_IDLE_RECENT_S 2
#define LFC_IDLE_WAKE 0.88    /* a sampled refresh longer than this x bmax: full rate (LFC steps in at 0.92) */

/* 1 = a new flip history is being filled: pass at LFC_PASS_FINE_US. LFC starts on two flip intervals after the slow poll
 * (lfc_idle_dropped) and on the median of 5 else, before any smoothing: 2 ms steps make a 17.2 ms frame look like 19.2 ms
 * there, and 57 to 60 fps games with uneven frames got LFC for half a second again and again (48-120 Hz).
 * nfl: flips timed so far; flip_s: seconds since the last one; woke_s: since the slow poll ended (< 0: never) */
static inline int lfc_fresh(int nfl, double flip_s, double woke_s)
{
    return nfl < 6 && ((nfl > 0 && flip_s < LFC_FRESH_S) || (woke_s >= 0 && woke_s < LFC_FRESH_S));
}

/* 1 = this frame time (lines; 0 = not known) counts towards the slow poll */
static inline int lfc_idle_calm(double frame_lines, uint32_t bmax, int lfc_on)
{
    return !lfc_on && frame_lines > 0 && frame_lines < LFC_IDLE_ENTER * bmax;
}

/* how long the frame time has to be calm; woke_s: seconds since the slow poll ended (< 0: not yet in this game) */
static inline double lfc_idle_need(double woke_s)
{
    return woke_s >= 0 && woke_s < LFC_IDLE_RECENT_S ? LFC_IDLE_AGAIN_S : LFC_IDLE_CALM_S;
}

/* 1 = leave the slow poll: last_lines = the hardware's line count of the last refresh; mn / mx = the range now */
static inline int lfc_idle_wake(uint32_t last_lines, uint32_t bmin, uint32_t bmax, uint32_t mn, uint32_t mx)
{
    return mn != bmin || mx != bmax || last_lines > LFC_IDLE_WAKE * bmax;
}

/* The slow poll ended for a long refresh and nfl flips were timed since (fl[5] the newest, in ticks; tpl = ticks per
 * line). LFC's usual 5 intervals would come on top of the refresh that ended it, and LFC would start 0.1 s later than
 * from the full rate. That refresh is the first slow frame, two more in a row are enough: their mean in lines, 0 = not
 * (yet). Three slow frames, as many as the median of 5 needs. */
#define LFC_IDLE_SLOW 0.92    /* slow: longer than this x bmax (where LFC steps in) */
static inline double lfc_idle_dropped(const uint64_t fl[6], int nfl, double tpl, uint32_t bmax)
{
    if (nfl < 3 || tpl <= 0) return 0;
    const double a = (double)(fl[5] - fl[4]) / tpl, b = (double)(fl[4] - fl[3]) / tpl;
    return a > LFC_IDLE_SLOW * bmax && b > LFC_IDLE_SLOW * bmax ? (a + b) / 2 : 0;
}

/* hands off, a writer that keeps at it */
#define LFC_BUSY_CHANGES 20    /* this many changes, each within LFC_BUSY_SETTLE_S of the last: poll slowly */
#define LFC_BUSY_SETTLE_S 0.5  /* no change seen for this long: full rate again */
typedef struct { int changes, slow; } lfc_busy_t; /* {0, 0} when hands off begins */

/* one reading of the range while hands off: changed = not the reading before; held_s = how long it has read the same.
 * s->slow: poll slowly. Returns 1 when the slow poll has just ended: the hold starts again now, at full rate */
static inline int lfc_busy_step(lfc_busy_t *s, int changed, double held_s)
{
    if (changed) {
        if (!s->slow && ++s->changes >= LFC_BUSY_CHANGES) s->slow = 1;
        return 0;
    }
    if (held_s < LFC_BUSY_SETTLE_S) return 0;
    const int ended = s->slow;
    s->changes = s->slow = 0;
    return ended;
}

#endif
