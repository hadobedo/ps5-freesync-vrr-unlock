/* plane.h - which display plane LFC times flips on (lfcd.c). Pure logic: the host test (tests/hostplane.c) runs it on
 * made-up readings.
 *
 * Every second LFC counts surface address changes per HUBP (plane). The game is the plane that flips; on 4.51 the game
 * is HUBP1 and the system UI HUBP0. Taking whichever plane changed most in each second let a brief dip on the game
 * plane (a pause in frame generation, a loading frame) hand the choice to the UI plane, whose animation (~40 a second)
 * then read as a 25 ms frame time and switched LFC on; every change of plane also restarted the flip history. So the
 * plane kept is changed only when it stops flipping, or when another plane has flipped clearly more
 * (PLANE_LEAD) for PLANE_SWITCH_S seconds in a row. Clearly: while a popup is on the screen the UI plane flips along
 * with the game, 37 to its 36 (13.60, GTA 6), and stops when the popup goes: LFC dropped out for 5 s then. */
#ifndef LFC_PLANE_H
#define LFC_PLANE_H
#include <stdint.h>

#define PLANE_MIN_HITS 5   /* flips in a second for a plane to count as flipping */
#define PLANE_SWITCH_S 3   /* seconds another plane must lead before the choice moves to it */
#define PLANE_LEAD 1.25    /* ... with this many times the flips of the plane in use */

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

#endif
