/* modeguard.h - when LFC (lfcd.c) may write the display's VRR range. Pure logic: the host test (tests/hostguard.c)
 * runs it on made-up readings.
 *
 * LFC writes OTG0's V_TOTAL_MIN / MAX / MID through the kernel. A write that lands while the system changes the display
 * mode (a game starting or closing, 60 <-> 120 Hz, HDR on or off, frame generation asking for 120 Hz) puts the old
 * mode's range into the new mode's timing, and the display engine can stall with the whole console (seen: the console
 * went down at the second game start of a boot, with FGNG switching the output to 120 Hz). So every write checks first,
 * on fresh readings, that the mode is still the one LFC armed for and the range is still the one it expects (so when a
 * game closes, the range is put back only if LFC changed it and nobody has touched it since). */
#ifndef LFC_MODEGUARD_H
#define LFC_MODEGUARD_H
#include <stdint.h>

typedef struct { uint32_t ht, vt, ctl; } lfc_mode_t; /* OTG0 H_TOTAL, V_TOTAL (lines, not minus 1), V_TOTAL_CONTROL */

/* the same display mode, with VRR still on (V_TOTAL_CONTROL's MIN / MAX select bits) */
static inline int lfc_same_mode(lfc_mode_t armed, lfc_mode_t now)
{
    return armed.ht == now.ht && armed.vt == now.vt && (now.ctl & 3) == 3 && now.ctl == armed.ctl;
}

/* 1 = LFC may write the range now: same mode, and the range reads (mn, mx) as LFC left it (want_mn, want_mx) */
static inline int lfc_may_write(lfc_mode_t armed, lfc_mode_t now, uint32_t mn, uint32_t mx, uint32_t want_mn, uint32_t want_mx)
{
    return lfc_same_mode(armed, now) && mn == want_mn && mx == want_mx;
}

#endif
