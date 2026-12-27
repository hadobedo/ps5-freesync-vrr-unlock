/* host test of src/lfc/takeover.h: the console's writes, LFC's over them, and every way out */
#include <stdio.h>
#include "../src/lfc/takeover.h"
#define LO 1125
#define HI 2815
static int bad;
static void ck(const char *w, int got, int want)
{
    if (got != want) { bad++; printf("takeover: %s: %d, expected %d\n", w, got, want); }
}
static int flip; /* a plane flips in every refresh */
/* one refresh as in the recording: it starts, the console writes, LFC writes over it; `len` = the refresh before */
static lfc_co_res_t refresh(lfc_co_t *s, uint32_t con, uint32_t ours, uint32_t len)
{
    const lfc_co_res_t r = lfc_co_step(s, 1, len, flip, LO, con, LO, HI, ours);
    if (r == CO_OK && s->seen != ours) lfc_co_wrote(s, ours, LO);
    return r;
}
int main(void)
{
    ck("console bmin", lfc_co_value(LO, LO, LO, HI), 1);
    ck("console bmax", lfc_co_value(LO, HI, LO, HI), 1);
    unsigned seen = 0;
    for (int i = 0; i < 19; i++) seen = lfc_co_seen(lfc_co_seen(seen, 1, 1), 0, 1);
    ck("19 changes to its two values: not sure yet", seen >= LFC_CO_SEEN, 0);
    ck("... 20: the console's own LFC", lfc_co_seen(seen, 1, 1) >= LFC_CO_SEEN, 1);
    ck("... another value: from the start", lfc_co_seen(seen, 1, 0), 0);
    ck("half-written read", lfc_co_value(LO, 1279, LO, HI), 0);
    ck("MIN moved", lfc_co_value(HI, HI, LO, HI), 0);
    ck("start of a refresh", lfc_co_in_time(100, LO), 1);
    ck("too late", lfc_co_in_time(700, LO), 0);
    ck("unknown", lfc_co_in_time(-1, LO), 0);
    ck("165 Hz: under the half-written value", lfc_co_in_time(394, 655), 0);

    lfc_co_t s = {.con = HI, .seen = HI};
    lfc_co_res_t r = CO_OK;
    for (int i = 0; i < 500 && r == CO_OK; i++) r = refresh(&s, i & 1 ? HI : LO, 1800, i & 1 ? 1800 : 1500);
    ck("works: goes on", r, CO_OK);

    s = (lfc_co_t){.con = HI, .seen = HI}; r = CO_OK;
    int n = 0;
    for (; n < 500 && r == CO_OK; n++) r = refresh(&s, n & 1 ? HI : LO, 1800, n & 1 ? LO : 1500);
    ck("its values do not count: gives up", r, CO_LOST);
    ck("... after about 120 refreshes", n > 100 && n < 130, 1);
    ck("... and it has never worked", s.proved, 0);

    s = (lfc_co_t){.con = HI, .seen = HI}; r = CO_OK;
    for (n = 0; n < 200 && r == CO_OK; n++) r = refresh(&s, n & 1 ? HI : LO, 1800, n & 1 ? 1800 : 1500);
    ck("200 refreshes in a game: it works", s.proved, 1);
    flip = 1;
    for (n = 0; n < 500 && r == CO_OK; n++) r = refresh(&s, n & 1 ? HI : LO, 1200, LO);
    ck("home screen: its flips end the refreshes at bmin", r, CO_OK);
    flip = 0;
    for (n = 0; n < 500 && r == CO_OK; n++) r = refresh(&s, n & 1 ? HI : LO, 1800, n & 1 ? LO : 1500);
    ck("then its values do not count: still seen", r, CO_LOST);

    s = (lfc_co_t){.con = HI, .seen = HI};
    (void)refresh(&s, LO, 1800, 1500);
    ck("a refresh out of the range", lfc_co_step(&s, 1, HI + 100, 0, LO, 1800, LO, HI, 1800), CO_RANGE);

    s = (lfc_co_t){.con = HI, .seen = HI};
    (void)refresh(&s, LO, 1800, 1500);
    for (n = 0, r = CO_OK; n < 20 && r == CO_OK; n++) r = lfc_co_step(&s, 1, 1800, 0, LO, 1800, LO, HI, 1800);
    ck("VRR off (bmin, then nothing)", r, CO_STOPPED);
    ck("... within 4 refreshes", n, LFC_CO_QUIET);

    s = (lfc_co_t){.con = HI, .seen = HI};
    (void)refresh(&s, LO, 1800, 1500); (void)refresh(&s, HI, 1800, 1800);
    for (n = 0, r = CO_OK; n < 20 && r == CO_OK; n++) r = lfc_co_step(&s, 1, 1800, 0, LO, 1800, LO, HI, 1800);
    ck("a long frame (bmax, then nothing) is fine", r, CO_OK);

    unsigned k;
    ck("40 fps: two equal refreshes", lfc_co_target(3375, LO, HI, &k), 1688); ck("... k", k, 2);
    ck("25 fps: three", lfc_co_target(5400, LO, HI, &k), 1800); ck("... k", k, 3);
    ck("narrow range, nothing fits", lfc_co_target(2700, 2250, 2815, &k), 0);
    s = (lfc_co_t){.con = HI, .seen = HI};
    (void)lfc_co_step(&s, 1, 1500, 0, LO, LO, LO, HI, 1688);
    ck("a new frame's first refresh", lfc_co_max(&s, 1688, 2, HI), 1688);
    (void)lfc_co_step(&s, 1, 1688, 0, LO, HI, LO, HI, 1688);
    ck("... its last one is open", lfc_co_max(&s, 1688, 2, HI), HI);
    ck("... with three, not yet", lfc_co_max(&s, 1688, 3, HI), 1688);

    ck("MIN changed", lfc_co_step(&s, 0, 0, 0, LO + 5, 1800, LO, HI, 1800), CO_FOREIGN);
    ck("another MAX", lfc_co_step(&s, 0, 0, 0, LO, 2000, LO, HI, 1800), CO_FOREIGN);
    printf(bad ? "takeover: %d wrong\n" : "takeover: ok\n", bad);
    return bad != 0;
}
