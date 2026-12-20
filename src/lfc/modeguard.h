/* modeguard.h - when LFC (lfcd.c) may write the display's VRR range. Pure logic: the host test (tests/hostguard.c)
 * runs it on made-up readings.
 *
 * LFC writes OTG0's V_TOTAL_MIN / MAX / MID through the kernel. A write that lands while the system changes the display
 * mode (a game starting or closing, 60 <-> 120 Hz, HDR on or off, frame generation asking for 120 Hz) puts the old
 * mode's range into the new mode's timing, and the display engine can stall with the whole console (seen: the console
 * went down at the second game start of a boot, with FGNG switching the output to 120 Hz). So every write checks first,
 * on fresh readings, that the mode is still the one LFC armed for and the range is still the one it expects; and when a
 * game closes, the range is put back only if LFC changed it and nobody has touched it since. */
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

/* at the end of a game's session: 1 = put the baseline back. Only when LFC's range is on (active, MIN bmin, MAX cur),
 * it still reads as LFC wrote it, and the mode is the same; anything else is the system's (or nothing to undo) and is
 * left alone */
static inline int lfc_restore_at_end(int active, uint32_t bmin, uint32_t cur, lfc_mode_t armed, lfc_mode_t now,
                                     uint32_t mn, uint32_t mx)
{
    return active && cur && lfc_may_write(armed, now, mn, mx, bmin, cur);
}

/* FGNG (Swordpdf/ps5-fgng) has no handshake: it puts its core in while the game starts, measures the display and may
 * switch the output to 120 Hz. With its loader running, LFC stays off for the first FGNG_START_HOLD_S of each game. */
#define FGNG_START_HOLD_S 45
static inline int fgng_hold(int fgng_running, double game_age_s)
{
    return fgng_running && game_age_s >= 0 && game_age_s < FGNG_START_HOLD_S;
}

#endif
