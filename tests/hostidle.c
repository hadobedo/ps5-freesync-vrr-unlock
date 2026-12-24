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
    CHECK(!lfc_idle_calm(800, bmax, 0), "60 fps on a 48 Hz floor (800 lines): not calm, full rate as before");
    CHECK(!lfc_idle_calm(400, bmax, 1), "LFC on: never calm");
    CHECK(!lfc_idle_calm(0, bmax, 0), "frame time not known: not calm");
    CHECK(!lfc_idle_wake(400, bmin, bmax, bmin, bmax), "short refresh, range as set: stay slow");
    CHECK(!lfc_idle_wake(880, bmin, bmax, bmin, bmax), "refresh at 0.88 x bmax: stay slow");
    CHECK(lfc_idle_wake(881, bmin, bmax, bmin, bmax), "refresh past 0.88 x bmax (frames slowing): wake");
    CHECK(lfc_idle_wake(1000, bmin, bmax, bmin, bmax), "display refreshing by itself at the floor: wake");
    CHECK(lfc_idle_wake(400, bmin, bmax, bmin, 900), "range changed by someone else: wake");
    CHECK(LFC_IDLE_WAKE < 0.92 && LFC_IDLE_WAKE > LFC_IDLE_ENTER, "wakes before LFC's 0.92 step-in, above the calm line");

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
