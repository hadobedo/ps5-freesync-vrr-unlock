/* VRR at 1440p on firmware 7.00 and newer. There the display service only gives 1440p VRR when Test 1440p Output
 * passed with it: it keeps the test's result (v_display_1440p_confirmed) and drops VRR at 1440p, and only there, for
 * the others. A test made without vrr-on never tried VRR on a FreeSync monitor. The results (13.60's code):
 *   0 not tested    1, 2 60 Hz    3, 4 120 Hz    5, 6 no 1440p
 *   7, 8 60 Hz with VRR    9, 10 120 Hz, VRR only at 60    11, 12 VRR at 60 and 120
 * (odd: SDR, even: HDR). Pure functions, for the host test. */
#ifndef VRR1440_H
#define VRR1440_H
#include <stdint.h>

/* 1440p came in 6.00, its VRR in 7.00 */
static inline int v1440_fw(uint16_t fw) { return fw >= 0x0700; }
/* the same result with VRR wherever 1440p itself worked; everything else stays as it is */
static inline uint32_t v1440_with_vrr(uint32_t v)
{
    switch (v) {
    case 1: case 2: return v + 6;
    case 3: case 4: return v + 8;
    case 9: case 10: return v + 2;
    default: return v;
    }
}

typedef struct {
    uint32_t was;  /* the test's own result, while `set` is in its place */
    uint32_t set;  /* what we wrote, 0 = nothing */
    uint32_t last; /* the reading before */
} v1440_t;

/* one reading a second. force: the 1440p-vrr switch is there. Returns the value to write, or `now` for nothing: only
 * once a reading has held for two in a row, as the service writes it itself (the test, another display) */
static inline uint32_t v1440_step(v1440_t *s, uint32_t now, int force)
{
    const int held = now == s->last;
    s->last = now;
    if (!held)
        return now;
    if (s->set && now != s->set)
        s->set = 0; /* the service has put another one there */
    if (force) {
        const uint32_t v = v1440_with_vrr(now);
        if (v != now)
            s->was = now, s->set = v, s->last = v;
        return v;
    }
    if (s->set) {
        s->set = 0;
        s->last = s->was;
        return s->was;
    }
    return now;
}
#endif
