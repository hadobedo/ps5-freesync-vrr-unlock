/* host test for src/lfc/gamepopup.h: when a game's VRR range is measured, and what the popup says */
#include <stdio.h>
#include <string.h>
#include "../src/lfc/gamepopup.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

/* looks until it is due (0: not within 60) */
static int due_after(game_popup_t *p, long game, lfc_mode_t m, int off)
{
    for (int i = 1; i <= 60; i++) if (game_popup_due(p, game, m, off, off ? 0 : 2815)) return i;
    return 0;
}

int main(void)
{
    const lfc_mode_t m60 = {2200, 1125, 0x113}, m120 = {2200, 1130, 0x113}, off = {2200, 1125, 0};
    const double L = 1 / (119.88 * 1125), L60 = 1 / (59.94 * 1125); /* seconds a line */
    game_popup_t p;
    char b[512];
    memset(&p, 0, sizeof p);
    CHECK(due_after(&p, 100, m60, 0) == POPUP_ON_S, "a mode with VRR: measured once it has held 6 s");
    CHECK(!due_after(&p, 100, m60, 0), "... and only once");
    CHECK(game_popup_range(&p, 1125, 1406, L60, b, sizeof b) && !strncmp(b, "VRR in this game: 48-60 Hz.\n", 28) && strstr(b, "60 Hz output"),
          "60 Hz output: 48-60 Hz, and what to do about it");
    CHECK(due_after(&p, 100, m120, 0) == POPUP_ON_S, "the game goes to 120 Hz: measured again");
    CHECK(game_popup_range(&p, 1125, 2815, L, b, sizeof b) && !strcmp(b, "VRR in this game: 48-120 Hz."), "48-120 Hz (13.60's 1125/2815 lines)");
    CHECK(due_after(&p, 100, m60, 0) == POPUP_ON_S && due_after(&p, 100, m120, 0) == POPUP_ON_S &&
          !game_popup_range(&p, 1125, 2815, L * 1.005, b, sizeof b), "the same range again, measured 0.5% off: no popup");
    CHECK(!due_after(&p, 100, off, 1), "VRR off later in a game that had it (a loading screen, a video): nothing said");
    CHECK(game_popup_range(&p, 1125, 1406, L60, b, sizeof b) && p.shown == POPUP_MAX && !due_after(&p, 100, m60, 0), "three popups in a game at most");

    CHECK(due_after(&p, 200, off, 1) == POPUP_OFF_S, "the next game, without VRR: said after 20 s");
    game_popup_off(&p, 59.9, 1, b, sizeof b);
    CHECK(strstr(b, "not active in this game (60 Hz output).\nPS4 games don't get VRR. For a PS5 game: turn on 120 Hz") && strstr(b, "then restart") && strstr(b, "Automatic"), "... with 60 Hz output and the VRR setting named");
    CHECK(!due_after(&p, 200, off, 1), "... once");
    game_popup_off(&p, 119.9, 0, b, sizeof b);
    CHECK(!strcmp(b, "VRR is not active in this game.\nRestart the game."), "120 Hz output, firmware without a VRR setting: no more than that");

    int due = 0;
    for (int i = 0; i < 60; i++) due |= game_popup_due(&p, 300, m60, i % 15 == 0, i % 15 ? 2815 : 0);
    CHECK(due && p.done && !p.held, "VRR reads off for a second now and then (13.60 between two frames): never called not active");

    /* GTA 6 on 13.60: 60 and 120 Hz output are the same mode in the registers, only MAX tells them apart */
    memset(&p, 0, sizeof p);
    for (int i = 0; i < 3; i++) game_popup_due(&p, 400, m60, 0, 1407);
    int n = 1;
    while (n < 60 && !game_popup_due(&p, 400, m60, 0, 2815)) n++;
    CHECK(n == POPUP_ON_S && p.mx == 2815, "60 to 120 Hz output while it holds: the 6 s start again");
    for (n = 1; n < 60 && !game_popup_due(&p, 400, m60, 0, 1407); n++) ;
    CHECK(n == POPUP_LOW_S && p.mx == 1407, "back to 60 Hz output later: measured again");
    for (n = 1; n < 60 && !game_popup_due(&p, 400, m60, 0, 2815); n++) ;
    CHECK(n == POPUP_ON_S, "and to 120 Hz again");
    due = 0;
    for (int i = 0; i < 60; i++) due |= game_popup_due(&p, 400, m60, 0, i % 4 ? 1200 + 100 * (i % 7) : i % 8 ? 2815 : 0);
    CHECK(!due && p.mx == 2815, "a MAX that moves every frame (13.60 below the range): the same mode");

    /* GTA 6 on 13.60 (a console's log): seconds of VRR off, on, off ... from the launch on, 20 s off in all */
    static const int secs[] = {1, 5, 5, 1, 1, 2, 1, 5, 2, 1, 3, 4, 3, 1, 1, 3, 1, 2, 1, 1, 1};
    memset(&p, 0, sizeof p);
    due = 0;
    for (unsigned i = 0; i < sizeof secs / sizeof secs[0]; i++)
        for (int s = 0; s < secs[i]; s++) {
            const int d = game_popup_due(&p, 500, m60, i % 2 == 0, i % 2 ? 2815 : 0);
            if (d && i % 2 == 0) fails++, printf("FAIL: not active in a game that turns VRR off and on\n");
            due += d;
            if (d) game_popup_range(&p, 1125, 2815, L, b, sizeof b);
        }
    CHECK(due == 1 && p.done, "VRR off and on again while the game starts: measured once, never called not active");
    memset(&p, 0, sizeof p);
    game_popup_due(&p, 600, m60, 0, 2815);
    CHECK(due_after(&p, 600, off, 1) == POPUP_SEEN_OFF_S, "VRR seen, then off (a long loading screen): not active only after 60 s");

    memset(&p, 0, sizeof p);
    CHECK(!game_popup_range(&p, 1125, 1125, L, b, sizeof b) && !game_popup_range(&p, 0, 2250, L, b, sizeof b) &&
          !game_popup_range(&p, 1125, 2250, 0, b, sizeof b) && !p.shown, "no range or no measurement: no popup");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
