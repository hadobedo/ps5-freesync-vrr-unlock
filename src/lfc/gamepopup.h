/* gamepopup.h - the popup with the VRR range a game really gets (lfcd.c). Pure logic, tests/hostpopup.c.
 *
 * The popup at the start shows the monitor's range, but a game gets the range of the output mode it runs in: a
 * 48-165 Hz monitor is 48-120 Hz in a 120 Hz mode, 48-60 Hz at 60 Hz output, and none at all there if its range starts
 * at 60 Hz. So once a game's display mode has held for a while, lfcd.c measures the refresh and says what it found:
 *  - a game often starts in the system's mode and switches a few seconds later: nothing is said before VRR was on for
 *    POPUP_ON_S in the same mode, or not active for POPUP_OFF_S in a row (longer, as loading screens can turn it off).
 *    GTA 6 on 13.60 turns VRR off and on again up to ten times in its first 45 s: the seconds on in between add up;
 *  - 60 and 120 Hz output can be the same mode in the registers (13.60: 1125 lines both, only the line's length in time
 *    differs), so a longest MAX that moved by more than 5% counts as another mode. 13.60 moves MAX every frame: a longer
 *    one counts at once, a shorter one only after POPUP_LOW_S looks without the longer;
 *  - the same range is not shown twice in a game, and no more than POPUP_MAX popups are shown in one;
 *  - "not active" is only said in a game that has shown no range yet, and only after POPUP_SEEN_OFF_S
 *    if VRR was on at any look in it. */
#ifndef LFC_GAMEPOPUP_H
#define LFC_GAMEPOPUP_H
#include <stdint.h>
#include <stdio.h>
#include "modeguard.h"

#define POPUP_ON_S 6
#define POPUP_OFF_S 20
#define POPUP_SEEN_OFF_S 60
#define POPUP_LOW_S 15
#define POPUP_MAX 3

typedef struct {
    long game;           /* the game this is about (any number that differs for each launch) */
    lfc_mode_t mode;     /* the display mode of the last look with VRR on */
    uint32_t mx, low_mx; /* the longest MAX (lines) in it, and in the last `low` looks, which had only shorter ones */
    int low;
    int on, done;        /* looks (one a second) with VRR on in that mode; measured already */
    int held, seen;      /* looks in a row with VRR not active; VRR was on at a look in this game */
    int shown, lo, hi;   /* popups in this game, the last range shown (Hz) */
} game_popup_t;

/* one look a second; mx = the longest MAX seen since the last look (0: not known). 1 = measure now (once for each mode
 * that holds) */
static inline int game_popup_due(game_popup_t *p, long game, lfc_mode_t now, int off, uint32_t mx)
{
    const int moved = p->mode.ht != now.ht || p->mode.vt != now.vt || p->mode.ctl != now.ctl;
    if (p->game != game) {
        const game_popup_t fresh = {game, now, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        *p = fresh;
    }
    if (off) {
        if (p->done && !p->shown) p->on = p->done = 0; /* the measurement gave nothing: once more */
        return ++p->held == (p->seen ? POPUP_SEEN_OFF_S : POPUP_OFF_S) && !p->shown;
    }
    p->held = 0;
    p->seen = 1;
    if (moved || mx > p->mx + p->mx / 20) {
        p->mode = now;
        p->mx = mx;
        p->low = p->on = p->done = 0;
    } else if (mx && mx < p->mx - p->mx / 20) {
        if (!p->low++ || mx > p->low_mx) p->low_mx = mx;
        if (p->low >= POPUP_LOW_S) { /* it has held long enough: due now */
            p->mx = p->low_mx;
            p->low = p->done = 0;
            p->on = POPUP_ON_S;
        }
    } else if (mx) {
        if (mx > p->mx) p->mx = mx;
        p->low = 0;
    }
    if (p->done || p->shown >= POPUP_MAX || ++p->on < POPUP_ON_S) return 0;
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
    snprintf(b, n, "VRR is not active in this game%s.\n%s%sestart the game.%s", sixty ? " (60 Hz output)" : "",
             setting ? "PS4 games don't get VRR. For a PS5 game: " : "",
             sixty ? setting ? "turn on 120 Hz output and its 120 Hz mode if it has one, then r"
                             : "Turn on 120 Hz output and the game's 120 Hz mode if it has one, then r"
                   : setting ? "r" : "R",
             setting ? " Also check that VRR is set to Automatic in Settings > Screen and Video > Video Output." : "");
}

#endif
