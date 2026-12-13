/* host test for src/lfc/target.h: the MAX LFC writes for a frame time */
#include <stdio.h>
#include "../src/lfc/target.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

/* 1 = the frame time lies inside the window the display can show it in: after k - 1 repeats of mx */
static int centred(double f, uint32_t bmin, uint32_t mx)
{
    for (int k = 2; k < 64; k++) {
        const double lo = (double)(k - 1) * mx + bmin, hi = (double)k * mx;
        if (f >= lo && f <= hi) return f - lo > 0.4 * (hi - lo) && hi - f > 0.4 * (hi - lo);
    }
    return 0;
}

int main(void)
{
    /* lines for the arithmetic: 1000 lines = 20.8 ms, the 48 Hz refresh */
    const uint32_t b165 = 291, b120 = 400, b75 = 640, bmax = 1000, b60 = 800;
    uint32_t mx;
    mx = lfc_target_max(960, b165, bmax);
    CHECK(mx > b165 && mx < bmax && centred(960, b165, mx), "50 fps on 48-165 Hz: MAX lowered, frame time mid-window");
    mx = lfc_target_max(960, b120, bmax);
    CHECK(mx > b120 && mx < bmax && centred(960, b120, mx), "50 fps on 48-120 Hz: MAX lowered, frame time mid-window");
    CHECK(lfc_target_max(960, b120, bmax) == 507, "50 fps on 48-120 Hz: MAX = (2F - bmin) / 3");
    mx = lfc_target_max(1500, b120, bmax);
    CHECK(mx >= b120 && mx <= bmax && centred(1500, b120, mx), "27.8 fps on 48-120 Hz: two refreshes a frame");
    mx = lfc_target_max(2400, b120, bmax);
    CHECK(mx >= b120 && mx <= bmax && centred(2400, b120, mx), "20 fps on 48-120 Hz: three refreshes a frame");
    mx = lfc_target_max(1500, b75, bmax);
    CHECK(mx >= b75 && mx <= bmax && centred(1500, b75, mx), "27.8 fps on 48-75 Hz: two refreshes a frame fit");
    CHECK(lfc_target_max(1100, b75, bmax) == b75, "45 fps on 48-75 Hz: no window fits, locked at 75 Hz as before");
    CHECK(lfc_target_max(b60 * 1.0, b120, b60) == b120, "60 fps on 60-120 Hz: no room, locked at 120 Hz as before");
    for (double f = 920; f < 20000; f += 7) {
        const uint32_t m = lfc_target_max(f, b120, bmax);
        if (m < b120 || m > bmax) { CHECK(0, "MAX inside the range for every frame time"); break; }
        if (f >= 3 * b120 && !centred(f, b120, m)) { CHECK(0, "frame time mid-window whenever a window fits"); break; }
    }
    CHECK(lfc_target_max(1e7, b120, bmax) == bmax, "a frame time past 64 refreshes: the longest refresh");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
