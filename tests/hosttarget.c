/* host test for src/lfc/target.h: the range LFC writes for a frame time, the even lock and the window */
#include <stdio.h>
#include "../src/lfc/target.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

/* 1 = in the window (MIN lo, MAX hi) the frame time lies mid-window: after k - 1 repeats of hi */
static int centred(double f, uint32_t lo, uint32_t hi)
{
    for (int k = 2; k < 64; k++) {
        const double a = (double)(k - 1) * hi + lo, b = (double)k * hi;
        if (f >= a && f <= b) return f - a > 0.4 * (b - a) && b - f > 0.4 * (b - a);
    }
    return 0;
}

int main(void)
{
    /* lines for the arithmetic: 1000 lines = 20.8 ms, the 48 Hz refresh */
    const uint32_t bmax = 1000, b165 = 291, b120 = 400, b75 = 640, b60_120 = 500;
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
    CHECK(hi == 507 && lo == b120 && centred(960, lo, hi), "window, 50 fps on 48-120 Hz: MAX = (2F - MIN) / 3, mid-window");
    hi = lfc_target(1500, b75, bmax, 1, &lo);
    CHECK(lo == b75 && hi <= bmax && centred(1500, lo, hi), "window, 27.8 fps on 48-75 Hz: two refreshes a frame fit");
    CHECK(lfc_target(950, b60_120, bmax, 1, &lo) == 0, "window, 63 fps on 60-120 Hz (inside the range, nothing fits): no LFC");
    CHECK(lfc_target(1100, b75, bmax, 1, &lo) == b75 && lo == b75, "window, 45 fps on 48-75 Hz (past the range): locked at 75 Hz");
    int mid = 1;
    for (double f = 920; f < 20000; f += 7) {
        hi = lfc_target(f, b120, bmax, 1, &lo);
        if (hi < b120 || hi > bmax) { mid = 0; break; }
        if (f >= 3 * b120 && !centred(f, lo, hi)) { mid = 0; break; }
    }
    CHECK(mid, "window: inside the range, mid-window whenever a window fits");
    CHECK(lfc_target(1e7, b120, bmax, 1, &lo) == bmax, "window, a frame time past 64 refreshes: the longest refresh");
    /* retarget */
    CHECK(lfc_retarget(800, 0) && !lfc_retarget(820, 800) && lfc_retarget(825, 800) && lfc_retarget(775, 800),
          "written again only when MAX moves > 3%");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
