/* host test for src/lfc/target.h: the range LFC writes for a frame time, the even lock and the window */
#include <stdio.h>
#include "../src/lfc/target.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

/* 1 = in the window (MIN lo, MAX hi) the frame time lies LFC_WINDOW_AT into it (after k - 1 repeats of hi), the rest
 * of the window after it for frames that come late */
static int placed(double f, uint32_t lo, uint32_t hi)
{
    for (int k = 2; k < 64; k++) {
        const double a = (double)(k - 1) * hi + lo, b = (double)k * hi;
        if (f >= a && f <= b) return (f - a) / (b - a) > LFC_WINDOW_AT - 0.1 && (f - a) / (b - a) < LFC_WINDOW_AT + 0.1;
    }
    return 0;
}

int main(void)
{
    /* lines for the arithmetic: 1000 lines = 20.8 ms, the 48 Hz refresh */
    const uint32_t bmax = 1000, b165 = 291, b120 = 400, b75 = 640, b60_120 = 500, b60 = 800;
    uint32_t lo = 0, hi;
    /* the even lock */
    hi = lfc_target(1600, b165, bmax, 0, &lo);
    CHECK(hi == 800 && lo == 800, "lock, 30 fps on 48-165 Hz: 60 Hz, MIN = MAX");
    CHECK(lfc_target(960, b165, bmax, 0, &lo) == 480 && lo == 480, "lock, 50 fps on 48-165 Hz: 100 Hz");
    CHECK(lfc_target(2400, b120, bmax, 0, &lo) == 800, "lock, 20 fps on 48-120 Hz: three refreshes a frame (60 Hz)");
    CHECK(lfc_target(1500, b75, bmax, 0, &lo) == 750, "lock, 27.8 fps on 48-75 Hz: two refreshes a frame");
    CHECK(lfc_target(950, b60_120, bmax, 0, &lo) == 0, "lock, 63 fps on 60-120 Hz (inside the range, nothing fits): no LFC");
    CHECK(lfc_target(1100, b75, bmax, 0, &lo) == b75 && lo == b75, "lock, 45 fps on 48-75 Hz (past the range): locked at 75 Hz");
    int inside = 1, top = 1;
    for (double f = 920; f < 20000; f += 7) {
        hi = lfc_target(f, b120, bmax, 0, &lo);
        if (hi < b120 || hi > bmax || lo != hi) inside = 0;
        if (hi > LFC_LOCK_TOP * bmax + 1) top = 0;
    }
    CHECK(inside, "lock: inside the range, MIN = MAX, for every frame time");
    CHECK(top, "lock: never next to the range's longest refresh");
    /* the window */
    hi = lfc_target(960, b120, bmax, 1, &lo);
    CHECK(hi == 528 && lo == b120 && placed(960, lo, hi),
          "window, 50 fps on 48-120 Hz: MAX = (F - 0.75 MIN) / 1.25, a quarter into the window");
    hi = lfc_target(1500, b75, bmax, 1, &lo);
    CHECK(lo == b75 && hi <= bmax && placed(1500, lo, hi), "window, 27.8 fps on 48-75 Hz: two refreshes a frame fit");
    hi = lfc_target(1700, b60, bmax, 1, &lo);
    CHECK(hi == 880 && lo == b60 && placed(1700, lo, hi), "window, 28.2 fps on 48-60 Hz: two refreshes a frame fit");
    CHECK(lfc_target(1500, b60, bmax, 1, &lo) == b60 && lo == b60, "window, 32 fps on 48-60 Hz (nothing fits): locked at 60 Hz");
    hi = lfc_target(1900, b60, bmax, 1, &lo);
    CHECK(hi == bmax && lo == b60, "window, 25.3 fps on 48-60 Hz (3 refreshes too short, 2 too long): the range's own window");
    CHECK(lfc_target(2100, b60, bmax, 1, &lo) == b60 && lo == b60,
          "window, 22.9 fps on 48-60 Hz (past the range's own window): locked at 60 Hz");
    CHECK(lfc_target(1900, b60, bmax, 0, &lo) == b60 && lo == b60, "lock, 25.3 fps on 48-60 Hz: locked at 60 Hz");
    CHECK(lfc_target(950, b60_120, bmax, 1, &lo) == 0, "window, 63 fps on 60-120 Hz (inside the range, nothing fits): no LFC");
    CHECK(lfc_target(1100, b75, bmax, 1, &lo) == b75 && lo == b75, "window, 45 fps on 48-75 Hz (past the range): locked at 75 Hz");
    int mid = 1;
    for (double f = 920; f < 20000; f += 7) {
        hi = lfc_target(f, b120, bmax, 1, &lo);
        if (hi < b120 || hi > bmax) { mid = 0; break; }
        if (!placed(f, lo, hi)) { mid = 0; break; }
    }
    CHECK(mid, "window: inside the range, a quarter into the window, for every frame time (48-120 Hz: never the "
               "range's own window)");
    CHECK(lfc_target(1e7, b120, bmax, 1, &lo) == bmax, "window, a frame time past 64 refreshes: the longest refresh");
    /* the lock at bmin, kept once LFC is on (60-120 Hz: 60 fps is 1000 lines here, 63 fps 952) */
    CHECK(lfc_target(1001, b60_120, bmax, 1, &lo) == b60_120 + 1 && !lfc_target(999, b60_120, bmax, 1, &lo),
          "60 fps on 60-120 Hz: right at the limit between a lock and no LFC");
    CHECK(lfc_hold(999, b60_120, bmax) && lfc_hold(955, b60_120, bmax), "... LFC on: kept from 60 to 62.8 fps");
    CHECK(!lfc_hold(950, b60_120, bmax), "... given up at 63.2 fps");
    CHECK(lfc_hold(925, 480, bmax) && !lfc_hold(910, 480, bmax), "48-100 Hz: from the limit there, two refreshes at 100 Hz");
    CHECK(!lfc_hold(999, b75, bmax) && !lfc_hold(999, b60, bmax), "48-75 and 48-60 Hz: never kept inside the range");
    /* retarget */
    CHECK(lfc_retarget(800, 0) && !lfc_retarget(820, 800) && lfc_retarget(825, 800) && lfc_retarget(775, 800),
          "written again only when MAX moves > 3%");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
