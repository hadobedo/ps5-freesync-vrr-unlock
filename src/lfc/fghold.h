/* fghold.h - LFC and FGNG's frame generation (FrameGen NextGeneration, github.com/Swordpdf/ps5-fgng). Pure logic: the
 * host test (tests/hostfghold.c) runs it on made-up readings.
 *
 * FGNG puts its core in while the game starts, may switch the output to 120 Hz, measures the display's refresh (three
 * vblank waits) when frame generation starts, and again after a Frame Rates change that asks for 120 Hz. A refresh
 * measured under an LFC lock reads the locked rate, and FGNG then adds fewer frames or misses the screen's VRR for the
 * whole session; a range written while the output mode changes can stall the display (modeguard.h).
 *  - FGNG with its VRR hold (Swordpdf/ps5-fgng#267, loader/vrr_hold.h) keeps two folders, touched every FG_TOUCH_S s:
 *    FG_MEASURING from before its core measures until the measure is in (LFC stands down, looked for every 100 ms) and
 *    FG_GENERATING while frame generation runs. A folder not touched for FG_FRESH_S is one a gone loader left behind.
 *  - Its loader seen (process name ps5-fg-ng), LFC also stands down for the first FGNG_START_HOLD_S of each game: the
 *    launch and the output switch come before any folder. With FGNG's VRR hold that ends as soon as FG_GENERATING is
 *    there (the launch is over, the measure was announced by FG_MEASURING); an FGNG without it holds the whole time.
 *  - During a frame generation session (its loader runs, or FG_GENERATING) LFC locks only once the low rate has lasted
 *    FG_ENGAGE_S: a pause in generation must not lock the refresh under FGNG's pacing.
 *  - FGNG hands the flips of a frame (its added ones, then the game's own) to the system in one burst. With the game
 *    slower than they take at the range's top (30 to 60 under 30 fps, on 48-60 Hz) the first one ends the refresh at
 *    once and the next one follows it into the surface register sooner than LFC looks again: it counts one flip where
 *    the screen gets two, 34.5 ms for frames 17.3 ms apart. LFC then went on every few seconds and off again within one
 *    (101 times in one log). The refreshes tell: in the range the driver set, one ends before MAX only for a flip, and
 *    a frame time past MAX runs into it. So in a session a low rate counts only with a refresh of full length in the
 *    last FG_FULL_S. Not over the console's own LFC (takeover.h), which writes MAX itself.
 * LFC_ACTIVE (lfcd.c, its pid in it) is there while LFC is armed for a game: FGNG names it in its black box. */
#ifndef FGHOLD_H
#define FGHOLD_H

#define FG_MEASURING "/data/ps5-fg-ng/state/measuring"
#define FG_GENERATING "/data/ps5-fg-ng/state/generating"
#define FG_TOUCH_S 2          /* FGNG touches a folder it holds this often */
#define FG_FRESH_S 8          /* ... so one older than this is stale */
#define FGNG_START_HOLD_S 45  /* FGNG's loader seen: LFC off for this long from the game's start */
#define FG_ENGAGE_S 3.0       /* in a frame generation session: low this long before LFC locks */
#define FG_FULL_S 0.5         /* ... with a refresh that ran to MAX this recently */
#define FG_HELD_LOG_S 1.0     /* ... and this long before the log says that LFC waits */

/* age_s: seconds since the folder was last touched (now - mtime), < 0 when it is not there or from the future (the
 * clock went back: a live loader touches it again within FG_TOUCH_S). 1 = the folder holds */
static inline int fg_mark_live(long age_s)
{
    return age_s >= 0 && age_s < FG_FRESH_S;
}

/* 1 = LFC stands down for FGNG's game start: its loader runs, the game is younger than FGNG_START_HOLD_S (game_age_s
 * < 0: no game) and FGNG has not said that frame generation runs */
static inline int fgng_start_hold(int fgng_running, double game_age_s, int generating)
{
    return fgng_running && !generating && game_age_s >= 0 && game_age_s < FGNG_START_HOLD_S;
}

/* low_s: how long the frame time has been past LFC's threshold (seconds); fg_session: a frame generation session.
 * 1 = LFC may lock the refresh now */
static inline int lfc_may_engage(double low_s, int fg_session)
{
    return !fg_session || low_s >= FG_ENGAGE_S;
}

/* full_s: seconds since a refresh last ran to the range's MAX (< 0: none yet); over_console: LFC runs over the console's
 * own. 1 = a low frame rate read from the flips is one on the screen too */
static inline int fg_low_real(int fg_session, int over_console, double full_s)
{
    return !fg_session || over_console || (full_s >= 0 && full_s < FG_FULL_S);
}

#endif
