/* host test for src/lfc/fghold.h: when LFC stands down or waits for FGNG's frame generation */
#include <stdio.h>
#include "../src/lfc/fghold.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

int main(void)
{
    CHECK(fg_mark_live(-1) == 0, "no folder: LFC runs");
    CHECK(fg_mark_live(0) == 1, "folder just touched: it holds");
    CHECK(fg_mark_live(FG_FRESH_S - 1) == 1, "folder a few touches late (a busy loader): it holds");
    CHECK(fg_mark_live(FG_FRESH_S) == 0, "folder not touched for FG_FRESH_S: stale (the loader is gone)");
    CHECK(FG_FRESH_S >= 3 * FG_TOUCH_S, "a missed touch or two does not end a hold");
    CHECK(fgng_start_hold(1, 0, 0) && fgng_start_hold(1, 44.9, 0), "FGNG's loader, game starting: stand down");
    CHECK(!fgng_start_hold(1, FGNG_START_HOLD_S, 0), "FGNG's loader, game past the start hold: LFC runs");
    CHECK(!fgng_start_hold(1, 10, 1), "FGNG says frame generation runs (its VRR hold): the start hold ends early");
    CHECK(!fgng_start_hold(0, 3, 0), "no FGNG: no start hold");
    CHECK(!fgng_start_hold(1, -1, 0), "no game: no start hold");
    CHECK(lfc_may_engage(0.0, 0) == 1, "no frame generation session: LFC may lock at once");
    CHECK(lfc_may_engage(2.9, 1) == 0, "frame generation session, low for 2.9 s (a pause in generation): held");
    CHECK(lfc_may_engage(FG_ENGAGE_S, 1) == 1, "frame generation session, low for 3 s (generation off): LFC may lock");
    CHECK(fg_low_real(0, 0, -1) == 1, "no frame generation session: the flips alone tell");
    CHECK(fg_low_real(1, 0, -1) == 0, "session, no refresh ran to MAX: the flips came in bursts, not a low rate");
    CHECK(fg_low_real(1, 0, 0.02) == 1, "session, a refresh just ran to MAX: a low rate");
    CHECK(fg_low_real(1, 0, FG_FULL_S) == 0, "session, the last one that did is FG_FULL_S ago: no more");
    CHECK(fg_low_real(1, 1, -1) == 1, "session over the console's own LFC (it writes MAX): the flips alone tell");
    CHECK(FG_HELD_LOG_S < FG_ENGAGE_S, "the log says that LFC waits before it goes on");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
