/* Host test for src/vrr1440.h: which results of the 1440p test become ones with VRR, and when they are written. */
#include "../src/vrr1440.h"
#include <stdio.h>
static int bad;
#define CHECK(what, got, want)                                                                                         \
    do {                                                                                                               \
        if ((got) != (want))                                                                                           \
            printf("  FAIL %s: got %d, expected %d\n", what, (int)(got), (int)(want)), bad++;                          \
    } while (0)

int main(void)
{
    CHECK("6.50", v1440_fw(0x0650), 0);
    CHECK("7.00", v1440_fw(0x0700), 1);
    CHECK("13.60", v1440_fw(0x1360), 1);
    static const uint32_t MAP[] = {0, 7, 8, 11, 12, 5, 6, 7, 8, 11, 12, 11, 12, 13};
    for (uint32_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++)
        CHECK("map", v1440_with_vrr(i), MAP[i]);

    v1440_t s = {0, 0, 4};
    CHECK("no switch: nothing", v1440_step(&s, 4, 0), 4);
    CHECK("switch: 120 Hz HDR gets VRR", v1440_step(&s, 4, 1), 12);
    CHECK("stays", v1440_step(&s, 12, 1), 12);
    CHECK("the service reads its settings again: wait one", v1440_step(&s, 4, 1), 4);
    CHECK("... then again", v1440_step(&s, 4, 1), 12);
    CHECK("switch deleted: the test's own result is back", v1440_step(&s, 12, 0), 4);
    CHECK("... once", v1440_step(&s, 4, 0), 4);
    CHECK("switch made in between", v1440_step(&s, 4, 1), 12);
    CHECK("the test starts over", v1440_step(&s, 0, 1), 0);
    CHECK("... an untested display is left alone", v1440_step(&s, 0, 1), 0);
    CHECK("... it says no 1440p", v1440_step(&s, 6, 1), 6);
    CHECK("... which stays", v1440_step(&s, 6, 1), 6);
    CHECK("... and with the switch deleted too", v1440_step(&s, 6, 0), 6);
    s = (v1440_t){0, 0, 12};
    CHECK("a result that has VRR by itself", v1440_step(&s, 12, 1), 12);
    CHECK("... is not taken back", v1440_step(&s, 12, 0), 12);
    printf(bad ? "1440p VRR: %d FAILURE(S)\n" : "1440p VRR: ok\n", bad);
    return bad ? 1 : 0;
}
