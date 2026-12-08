/* fghold.h - when LFC stands down for ps5-mvfg's frame generation (lfcd.c: fg_hold). Pure logic: the host test
 * (tests/hostfghold.c) runs it on made-up readings.
 *
 * mvfg measures the display's refresh when frame generation loads, and again after its menu switches the output to
 * 120 Hz. A refresh measured under an LFC lock reads the locked rate (~60 Hz on a 120 Hz output) and frame generation
 * stays at one generated frame for the session. The handshake, both sides (mvfg: native/m3b3/lfc_hold.inc):
 *  - FG_MEASURING, a folder mvfg holds from just before it measures until it is done: LFC stands down (the display's
 *    range restored) while it is there and younger than FG_MEASURING_MAX_S (a game that crashed leaves it behind);
 *  - LFC_ACTIVE, there while LFC is armed for a game (touched about once a second, its pid in it): mvfg waits for it to
 *    go before it measures;
 *  - FG_HANDSHAKE, the pid of an mvfg launcher that speaks this. Only with an older launcher (no file, or not its pid)
 *    is its log read as before (fg_loading_legacy: from the game's start until frame generation runs). */
#ifndef FGHOLD_H
#define FGHOLD_H

#define FG_MEASURING_MAX_S 30

/* measuring_age_s: age of FG_MEASURING in seconds, < 0 when it is not there; launcher_pid: the running mvfg launcher
 * (0: none); other_mvfg: another mvfg payload runs (ps5-mvfg.elf without the launcher); handshake_pid: FG_HANDSHAKE's
 * pid (0: none); legacy_loading: the launcher's log says frame generation is loading (only read when it matters).
 * 1 = stand down */
static inline int fg_hold_decide(long measuring_age_s, int launcher_pid, int other_mvfg, int handshake_pid,
                                 int (*legacy_loading)(void))
{
    if (measuring_age_s >= 0 && measuring_age_s < FG_MEASURING_MAX_S)
        return 1;
    if (!launcher_pid && !other_mvfg)
        return 0;
    if (launcher_pid > 0 && handshake_pid == launcher_pid)
        return 0;
    return legacy_loading ? legacy_loading() : 0;
}

#endif
