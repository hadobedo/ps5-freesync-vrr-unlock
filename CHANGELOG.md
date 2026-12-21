# Changelog

What changed in each release. A release's notes on GitHub are its section here, under "What's new:", with the table of
the files below it (`.github/workflows/tests.yml`): write the section before the release is made. v1.3.3 and older:
see their [release pages](https://github.com/hadobedo/ps5-freesync-vrr-unlock/releases).

## v1.3.7

- **LFC should handle uneven frame times better.** When a game's frame time wobbles, LFC now leaves more room for frames that come in a little late, so fewer of them wait an extra refresh. This helps most just below your VRR range (about 48-56 fps on a 48-120 Hz range) and when the frame rate keeps changing, with the same delay as before. If your screen flickers, `lfc-even` still gives every refresh the same length ([#13](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/13))
- At 60 Hz output (a 48-60 Hz range), LFC keeps your screen's own range at 25-26 fps instead of locking to 60 Hz
- Fixed a rare case where LFC stayed off for the next game after the display mode changed
- How this was worked out, and how it compares with Sony's own VRR (which has no LFC): [tools/lfc-calc.md](https://github.com/hadobedo/ps5-freesync-vrr-unlock/blob/v1.3.7/tools/lfc-calc.md). It comes from a simulation and is not tested on a console yet

## v1.3.6

- **Lighter on the CPU while the console runs its own LFC.** On firmware 13.60 (e.g. GTA 6) the console rewrites the refresh range every frame, and LFC stays out of its way. While it does, LFC now only watches the range, with less than half the reads it did before. Tested on 13.60: 8 minutes with the range rewritten about 60 times a second, one log line, no writes ([#12](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/12))
- A safety check when LFC looks for FGNG and GTA VI Unlock FPS in the process list

## v1.3.5

- **LFC steps aside when the console manages the refresh range itself.** On firmware 13.60 (e.g. GTA 6) the console rewrites the range about once a frame. LFC now stays out of that with one log line and no writes, and takes over again once the range has been left alone for 2 s (e.g. after VRR off and on). Before, it stayed off for the rest of the game. Tested on 13.60 with a FreeSync 60-165 Hz monitor ([#9](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/9))
- **New option for screens that flicker.** LFC keeps the window from v1.3.3 by default, so frames show as soon as they come, with the lowest delay. If your screen flickers in dark scenes at low frame rates, create `/data/ps5-vrr-unlock/lfc-even` and every refresh gets the same length instead
- **Works with FGNG's VRR hold** ([Swordpdf/ps5-fgng#267](https://github.com/Swordpdf/ps5-fgng/pull/267)). LFC stands down while FGNG measures the display, and the wait at the start of a game ends as soon as frame generation runs. ps5-mvfg is no longer looked for: FGNG is the frame generation payload now
- LFC reads the frame rate correctly while it is on. Before, it could read it too low and hold the wrong refresh (a steady judder), or switch off by mistake
- On narrow ranges (e.g. 60-120 Hz), LFC no longer locks the refresh while the frame rate is still inside your range, so VRR follows it exactly
- LFC no longer mistakes its own range for your screen's after a display mode change
