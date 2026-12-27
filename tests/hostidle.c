/* host test for src/lfc/idle.h: when LFC polls slowly and when it wakes */
#include <stdio.h>
#include "../src/lfc/idle.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

int main(void)
{
    /* a 48-165 Hz FreeSync range: bmax = the 48 Hz refresh; 1000 lines for the arithmetic */
    const uint32_t bmin = 291, bmax = 1000;
    CHECK(lfc_idle_calm(400, bmax, 0), "120 fps on a 48 Hz floor (400 lines): calm");
    CHECK(lfc_idle_calm(727, bmax, 0), "66 fps (727 lines): calm");
    CHECK(lfc_idle_calm(800, bmax, 0), "60 fps on a 48 Hz floor (800 lines): calm");
    CHECK(lfc_idle_calm(2250 * 1.03, 2815, 0) && lfc_idle_calm(1125 * 1.03, 1406, 0),
          "60 fps in the console's lines (120 and 60 Hz output), read 3% long: calm");
    CHECK(!lfc_idle_calm(850, bmax, 0), "56 fps on a 48 Hz floor: not calm, near where LFC steps in");
    CHECK(lfc_idle_need(-1) == LFC_IDLE_CALM_S && lfc_idle_need(5) == LFC_IDLE_CALM_S, "calm for 2 s before the slow poll");
    CHECK(lfc_idle_need(0.4) == LFC_IDLE_AGAIN_S, "... 0.3 s when one slow frame has just ended it");
    CHECK(!lfc_idle_calm(400, bmax, 1), "LFC on: never calm");
    CHECK(!lfc_idle_calm(0, bmax, 0), "frame time not known: not calm");
    CHECK(!lfc_idle_wake(400, bmin, bmax, bmin, bmax), "short refresh, range as set: stay slow");
    CHECK(!lfc_idle_wake(880, bmin, bmax, bmin, bmax), "refresh at 0.88 x bmax: stay slow");
    CHECK(lfc_idle_wake(881, bmin, bmax, bmin, bmax), "refresh past 0.88 x bmax (frames slowing): wake");
    CHECK(lfc_idle_wake(1000, bmin, bmax, bmin, bmax), "display refreshing by itself at the floor: wake");
    CHECK(lfc_idle_wake(400, bmin, bmax, bmin, 900), "range changed by someone else: wake");
    CHECK(LFC_IDLE_WAKE < 0.92 && LFC_IDLE_WAKE > LFC_IDLE_ENTER, "wakes before LFC's 0.92 step-in, above the calm line");

    /* the slow poll ended for a long refresh: LFC starts from two more slow frames (100 ticks a line) */
    const uint64_t drop[6] = {0, 0, 0, 1000000, 1120000, 1240000}, hitch[6] = {0, 0, 0, 1000000, 1120000, 1200000};
    CHECK(lfc_idle_dropped(drop, 3, 100, bmax) == 1200, "60 fps down to 40, two frames of 1200 lines after the wake: LFC starts");
    CHECK(!lfc_idle_dropped(drop, 2, 100, bmax), "... only one yet: not");
    CHECK(!lfc_idle_dropped(hitch, 3, 100, bmax), "one slow frame, the next at 60 fps again: not");
    CHECK(!lfc_idle_dropped(drop, 3, 0, bmax), "the line time not known yet: not");

    /* the first flips are timed finely */
    CHECK(lfc_fresh(0, -1, 0.01) && lfc_fresh(3, 0.02, 0.06), "just out of the slow poll: fine passes until 6 flips are timed");
    CHECK(lfc_fresh(2, 0.02, -1) && !lfc_fresh(6, 0.02, 0.1), "a new plane: the same, and not with a full history");
    CHECK(!lfc_fresh(0, -1, -1) && !lfc_fresh(0, -1, 3) && !lfc_fresh(3, 3, 3), "no flips (a still picture): not for long");

    /* hands off: the writer that keeps at it */
    lfc_busy_t b = {0, 0};
    CHECK(!lfc_busy_step(&b, 1, 0) && !b.slow, "hands off begins: full rate");
    CHECK(!lfc_busy_step(&b, 1, 0) && !b.slow, "VRR off and on (two changes): full rate");
    CHECK(!lfc_busy_step(&b, 0, 1.9) && !b.slow && !b.changes, "held 1.9 s without ever slowing: the 2 s go on, the count starts again");
    for (int i = 1; i < LFC_BUSY_CHANGES; i++) (void)lfc_busy_step(&b, 1, 0);
    CHECK(!b.slow, "one change short: still full rate");
    CHECK(!lfc_busy_step(&b, 1, 0) && b.slow, "changed 20 times in a row: slow poll");
    CHECK(!lfc_busy_step(&b, 0, 0.4) && b.slow, "the same for 0.4 s (readings can fall together): still slow");
    CHECK(lfc_busy_step(&b, 0, 0.5) && !b.slow, "the same for 0.5 s: full rate, and the 2 s start now");
    CHECK(!lfc_busy_step(&b, 0, 0.1) && !b.slow, "at full rate: the hold is not started again");
    CHECK(!lfc_busy_step(&b, 1, 0) && !b.slow, "one more change: full rate, 20 are needed again");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
