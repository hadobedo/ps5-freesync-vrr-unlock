/* plane.h - which display plane LFC times flips on (lfcd.c). Pure logic: the host test (tests/hostplane.c) runs it on
 * made-up readings.
 *
 * Every second LFC counts surface address changes per HUBP (plane). The game is the plane that flips; on 4.51 the game
 * is HUBP1 and the system UI HUBP0. Taking whichever plane changed most in each second let a brief dip on the game
 * plane (a pause in frame generation, a loading frame) hand the choice to the UI plane, whose animation (~40 a second)
 * then read as a 25 ms frame time and switched LFC on; every change of plane also restarted the flip history. So the
 * plane kept is changed only when it stops flipping, or when another plane has flipped clearly more
 * (PLANE_LEAD) for PLANE_SWITCH_S seconds in a row. Clearly: while a popup is on the screen the UI plane flips along
 * with the game, 37 to its 36 (13.60, GTA 6), and stops when the popup goes: LFC dropped out for 5 s then.
 * The other planes only matter for that choice, so with a steady game plane they are counted in one second of
 * PLANE_OTHERS_S (plane_others). In every second again as soon as the game's plane has not flipped yet in this one, or
 * another plane leads: a game that stops flipping is left as fast as before, a plane that takes the lead while the
 * game's goes on is seen up to PLANE_OTHERS_S - 1 seconds later. */
#ifndef LFC_PLANE_H
#define LFC_PLANE_H
#include <stdint.h>

#define PLANE_MIN_HITS 5   /* flips in a second for a plane to count as flipping */
#define PLANE_SWITCH_S 3   /* seconds another plane must lead before the choice moves to it */
#define PLANE_LEAD 1.25    /* ... with this many times the flips of the plane in use */
#define PLANE_OTHERS_S 4   /* a steady game plane: the others are counted in one second of this many ... */
#define PLANE_OTHERS_EVERY 2 /* ... every this many passes (about 4 ms: a 120 fps plane flips every 8.3 ms) */

typedef struct { int lead; int lead_s; } plane_pick_t; /* the plane leading the current one, and for how many seconds */

/* cur: the plane in use (-1: none); hits: flips per plane in the last second. Returns the plane to use (-1: none) */
static inline int plane_pick(plane_pick_t *s, int cur, const uint32_t *hits, int n)
{
    int best = -1;
    for (int i = 0; i < n; i++)
        if (hits[i] >= PLANE_MIN_HITS && (best < 0 || hits[i] > hits[best])) best = i;
    if (cur < 0 || cur >= n || hits[cur] < PLANE_MIN_HITS || best < 0) { s->lead = -1; s->lead_s = 0; return best; }
    if (best == cur || hits[best] < PLANE_LEAD * hits[cur]) { s->lead = -1; s->lead_s = 0; return cur; }
    if (s->lead == best) s->lead_s++;
    else { s->lead = best; s->lead_s = 1; }
    if (s->lead_s >= PLANE_SWITCH_S) { s->lead = -1; s->lead_s = 0; return best; }
    return cur;
}

/* 1 = count the other planes in this pass. cur: the plane in use (-1: none); cur_hits: its flips in this second so far;
 * second: the seconds (picks) so far */
static inline int plane_others(const plane_pick_t *s, int cur, uint32_t cur_hits, unsigned pass, unsigned second)
{
    if (cur < 0) return 1;
    if (pass % PLANE_OTHERS_EVERY) return 0;
    return second % PLANE_OTHERS_S == 0 || s->lead >= 0 || cur_hits < PLANE_MIN_HITS;
}

#endif
