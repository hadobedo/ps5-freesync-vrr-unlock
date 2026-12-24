/* gamepopup.h - the popup with the VRR range a game really gets (lfcd.c). Pure logic, tests/hostpopup.c.
 *
 * The popup at the start shows the monitor's range, but a game gets the range of the output mode it runs in: a
 * 48-165 Hz monitor is 48-120 Hz in a 120 Hz mode, 48-60 Hz at 60 Hz output, and none at all there if its range starts
 * at 60 Hz. So once a game's display mode has held for a while, lfcd.c measures the refresh and says what it found:
 *  - a game often starts in the system's mode and switches a few seconds later: nothing is said before the mode has
 *    held for POPUP_ON_S (VRR on) or POPUP_OFF_S (VRR not active; longer, as loading screens can turn it off);
 *  - the same range is not shown twice in a game, and no more than POPUP_MAX popups are shown in one;
 *  - "not active" is only said in a game that has shown no range yet. */
#ifndef LFC_GAMEPOPUP_H
#define LFC_GAMEPOPUP_H
#include <stdint.h>
#include <stdio.h>
#include "modeguard.h"

#define POPUP_ON_S 10
#define POPUP_OFF_S 20
#define POPUP_MAX 3

typedef struct {
    long game;          /* the game this is about (any number that differs for each launch) */
    lfc_mode_t mode;    /* the display mode of the last look */
    int off;            /* ... and whether VRR was not active in it */
    int held, done;     /* looks (one a second) it has held for; measured already */
    int shown, lo, hi;  /* popups in this game, the last range shown (Hz) */
} game_popup_t;

/* one look a second. 1 = measure now (once for each mode that holds) */
static inline int game_popup_due(game_popup_t *p, long game, lfc_mode_t now, int off)
{
    if (p->game != game) {
        const game_popup_t fresh = {game, now, off, 0, 0, 0, 0, 0};
        *p = fresh;
    } else if (p->mode.ht != now.ht || p->mode.vt != now.vt || p->mode.ctl != now.ctl || p->off != off) {
        p->mode = now;
        p->off = off;
        p->held = p->done = 0;
    }
    if (p->done || p->shown >= POPUP_MAX || (off && p->shown)) return 0;
    if (++p->held < (off ? POPUP_OFF_S : POPUP_ON_S)) return 0;
    return p->done = 1;
}

/* Hz, rounded; 60 and 120 Hz outputs (59.94, 119.88) read as such with the measurement up to 1% off */
static inline double game_popup_hz(double hz)
{
    if (hz > 59.3 && hz < 60.7) return 60;
    if (hz > 118.7 && hz < 121.3) return 120;
    return hz;
}

/* the popup for the range lo..hi lines, line_s = seconds per line. 1 = show it, 0 = the same as the last one, or no
 * sense in it */
static inline int game_popup_range(game_popup_t *p, uint32_t lo, uint32_t hi, double line_s, char *b, size_t n)
{
    if (!lo || hi <= lo || line_s <= 0) return 0;
    const double top = game_popup_hz(1 / (lo * line_s)), low = top * lo / hi;
    const int thi = (int)(top + 0.5), tlo = (int)(low + 0.5);
    if (tlo < 10 || thi > 500) return 0;
    if (p->shown && thi - p->hi <= 1 && p->hi - thi <= 1 && tlo - p->lo <= 1 && p->lo - tlo <= 1) return 0;
    p->shown++;
    p->lo = tlo;
    p->hi = thi;
    snprintf(b, n, "VRR in this game: %d-%d Hz.%s", tlo, thi,
             thi <= 60 ? "\nThat is 60 Hz output. With 120 Hz output and the game's 120 Hz mode the range is wider." : "");
    return 1;
}

/* the popup for a game without VRR; hz = the refresh measured (0: not known), setting = the firmware has a VRR setting */
static inline void game_popup_off(game_popup_t *p, double hz, int setting, char *b, size_t n)
{
    p->shown++;
    const int sixty = game_popup_hz(hz) == 60;
    snprintf(b, n, "VRR is not active in this game%s.\n%sestart the game.%s", sixty ? " (60 Hz output)" : "",
             sixty ? "Turn on 120 Hz output and the game's 120 Hz mode if it has one, then r" : "R",
             setting ? " Also check that VRR is set to Automatic in Settings > Screen and Video > Video Output." : "");
}

#endif
