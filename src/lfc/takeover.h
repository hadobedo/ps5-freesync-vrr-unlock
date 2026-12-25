/* takeover.h - LFC (lfcd.c) in games where the console's own LFC runs (13.60, e.g. GTA 6), only with LFC_TAKEOVER.
 * Pure logic: the host test (tests/hosttakeover.c) runs it on made-up readings.
 *
 * What the console's LFC does (recorded on 13.60 in GTA 6, 25 Dec 2026, 13166 writes): MIN stays bmin and only MAX is
 * written, always one of two values, always right after a refresh starts: bmin (repeat this frame at once) on a new
 * frame, bmax on the refresh after it. A MAX written then counts for the refresh it is written in. So LFC does not have
 * to switch it off: it writes its own MAX over the console's, early in the same refresh.
 *
 * Which MAX: a frame of F lines is shown k times. The first k - 1 refreshes end at MAX = F / k and the last one is left
 * open to bmax, so it ends when the next frame comes. A steady frame time gives refreshes of one length (no swings a
 * panel shows as flicker; the console's own swing between bmin and the rest), a late frame has all of bmax - F / k
 * before it would run into another repeat, an early one F / k - bmin. LFC alone cannot do that: it would have to write
 * in every refresh. Here it does, and with k = 2 the open refresh is what the console writes anyway: one write a frame.
 *
 * Why two writers are safe here:
 *  - only MAX is ever written, and always inside [bmin, bmax]: whoever wrote last, every refresh stays one the display
 *    takes. A write that comes too late or never leaves the console's value, which is what runs without LFC;
 *  - it is written only while the refresh is well short of its shortest length: a MAX that the refresh is already past
 *    would not end it (lfc_co_in_time). A register is not copied as one word (MAX was read half old, half new 9 times in
 *    the recording), so the value in between has to be out of reach too;
 *  - stopping needs nothing: the console writes its own value at the next refresh. When it has stopped writing (VRR
 *    turned off: MIN = MAX = bmin for good) its last value is put back.
 * Not with the even lock: that one moves MIN, which the console never writes back.
 *
 * It gives up for the rest of the game (GIVEUP) when a refresh comes out of the range, or when its values do not count
 * (the refreshes end at the console's MAX all the same). */
#ifndef LFC_TAKEOVER_H
#define LFC_TAKEOVER_H
#include <stdint.h>

#define LFC_CO_QUIET 4      /* the console asked for bmin and wrote nothing for this many refreshes: it has stopped */
#define LFC_CO_TRIES 60     /* refreshes LFC corrected before it is judged ... */
#define LFC_CO_WON_MIN 0.7  /* ... at least this share of them has to run past bmin */
#define LFC_CO_SLACK 8      /* lines */

typedef struct {
    uint32_t con;            /* the console's last MAX */
    uint32_t seen;           /* MAX as last read, or written by LFC */
    unsigned rep;            /* refreshes this frame has had before the one now (the console writes bmin on a new frame) */
    unsigned silent;         /* refreshes begun since the console last wrote */
    int fought;              /* this refresh: LFC's MAX is over the console's bmin */
    unsigned tries, won;     /* refreshes fought, and those that ran past bmin */
    unsigned con_writes, writes, late; /* late: refreshes left at the console's value */
    uint32_t late_at;        /* ... the last of them */
} lfc_co_t;

/* the range as the console's LFC writes it */
static inline int lfc_co_value(uint32_t mn, uint32_t mx, uint32_t bmin, uint32_t bmax)
{
    return mn == bmin && (mx == bmin || mx == bmax);
}

/* early enough in the refresh to write MAX: `lines` = since it began, counted from the last moment it had not */
static inline int lfc_co_in_time(double lines, uint32_t bmin)
{
    const uint32_t torn = (bmin - 1) & ~0xffu; /* the smallest value while the two bytes differ */
    const double top = 0.6 * bmin;
    return lines >= 0 && lines < (top < torn ? top : (double)torn);
}

/* a frame of F lines: the length of its first refreshes (0: the range cannot repeat it, the console's own way stays),
 * *k = how many refreshes it gets. The fewest k that leave a late frame 0.15 x bmax in the last one */
static inline uint32_t lfc_co_target(double F, uint32_t bmin, uint32_t bmax, unsigned *k)
{
    unsigned n = 2;
    while (n < 64 && F / n > 0.85 * bmax) n++;
    *k = n;
    if (F / n > bmax) return bmax;
    return F / n < bmin ? 0 : (uint32_t)(F / n + 0.5);
}
/* MAX for the refresh now: ours = lfc_co_target */
static inline uint32_t lfc_co_max(const lfc_co_t *s, uint32_t ours, unsigned k, uint32_t bmax)
{
    return s->rep + 1 < k ? ours : bmax;
}

typedef enum { CO_OK, CO_FOREIGN, CO_STOPPED, CO_GIVEUP } lfc_co_res_t;

/* one pass: started = refreshes begun since the last pass, lines = the length of the last one, mn / mx = the range now,
 * ours = LFC's MAX (0: LFC is off). CO_FOREIGN: a range neither of them wrote. CO_STOPPED: the console has stopped */
static inline lfc_co_res_t lfc_co_step(lfc_co_t *s, uint32_t started, uint32_t lines, uint32_t mn, uint32_t mx,
                                       uint32_t bmin, uint32_t bmax, uint32_t ours)
{
    if (started) {
        if (started == 1 && s->writes && (lines + LFC_CO_SLACK < bmin || lines > bmax + LFC_CO_SLACK)) return CO_GIVEUP;
        if (started == 1 && s->fought) {
            s->tries++;
            s->won += lines > bmin + LFC_CO_SLACK;
            if (s->tries >= LFC_CO_TRIES) {
                if (s->won < LFC_CO_WON_MIN * s->tries) return CO_GIVEUP;
                s->tries /= 2, s->won /= 2; /* the recent ones count */
            }
        }
        s->fought = 0;
        s->silent += started;
        s->rep += started;
    }
    if (mn != bmin) return CO_FOREIGN;
    if (mx != s->seen) {
        if (!lfc_co_value(mn, mx, bmin, bmax)) return CO_FOREIGN;
        s->con = s->seen = mx;
        s->silent = 0;
        if (mx == bmin) s->rep = 0;
        s->con_writes++;
    }
    if (ours && s->con == bmin && s->seen != s->con && s->silent >= LFC_CO_QUIET) return CO_STOPPED;
    return CO_OK;
}

/* LFC wrote mx */
static inline void lfc_co_wrote(lfc_co_t *s, uint32_t mx, uint32_t bmin)
{
    s->seen = mx;
    s->writes++;
    s->fought = s->con == bmin && mx > bmin + 2 * LFC_CO_SLACK && s->silent == 0;
}
#endif
