/* idle.h - when LFC (lfcd.c) may poll slowly. Pure logic: the host test (tests/hostidle.c) runs it on made-up readings.
 *
 * LFC polls the display every 0.5 ms (about 1.5 kHz) to time each flip. That is only needed near the bottom of the VRR
 * range, where it may have to step in. With the frame time well inside the range for a while (frame generation at 60 or
 * 120 fps, most games at 60), it polls every LFC_IDLE_US instead and watches the hardware's line count of each sampled
 * refresh: a refresh near the range's bottom (a frame running long, or the display refreshing by itself with no flip)
 * or registers that changed wake it, and the flip history starts again at full rate. Frame times and line counts are in
 * lines; bmax is the range's longest refresh (its lowest rate).
 *
 * Hands off, a writer that keeps changing the range (13.60's own LFC, about once a frame for as long as a game runs) is
 * polled slowly too: which values it writes does not matter, only when it stops. The 2 s LFC waits before it takes a
 * range are never counted at the slow poll, where a short rewrite between two readings goes unseen: once the range has
 * read the same for LFC_BUSY_SETTLE_S the poll is back at full rate and the 2 s start there. A few changes (VRR off and
 * on, a mode change) never slow it. */
#ifndef LFC_IDLE_H
#define LFC_IDLE_H
#include <stdint.h>

#define LFC_IDLE_US 20000     /* the slow poll: 50 a second */
#define LFC_IDLE_ENTER 0.80   /* frame time below this x bmax ... */
#define LFC_IDLE_CALM_S 2     /* ... for this long: poll slowly */
#define LFC_IDLE_WAKE 0.88    /* a sampled refresh longer than this x bmax: full rate (LFC steps in at 0.92) */

/* 1 = this frame time (lines; 0 = not known) counts towards the slow poll */
static inline int lfc_idle_calm(double frame_lines, uint32_t bmax, int lfc_on)
{
    return !lfc_on && frame_lines > 0 && frame_lines < LFC_IDLE_ENTER * bmax;
}

/* 1 = leave the slow poll: last_lines = the hardware's line count of the last refresh; mn / mx = the range now */
static inline int lfc_idle_wake(uint32_t last_lines, uint32_t bmin, uint32_t bmax, uint32_t mn, uint32_t mx)
{
    return mn != bmin || mx != bmax || last_lines > LFC_IDLE_WAKE * bmax;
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
