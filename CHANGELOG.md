# Changelog

What changed in each release. A release's notes on GitHub are its section here, under "What's new:", with the table of
the files below it (`.github/workflows/tests.yml`): write the section before the release is made. v1.3.3 and older:
see their [release pages](https://github.com/hadobedo/ps5-freesync-vrr-unlock/releases).

## v1.4.0

- **1440p on firmware 3.00 to 4.51.** `vrr-on.elf` now adds 1440p to the Resolution setting, at 60 and 120 Hz and with HDR. It lasts until you reboot. Only tested on 4.51 so far, please report how it goes on 3.00 to 4.50. If you don't want it, create `/data/ps5-vrr-unlock/no-1440p`
- **VRR at 1440p on firmware 7.00 and newer.** The PS5 leaves VRR off at 1440p until its own 1440p test passes with it. A popup now tells you to run the test again when that's why. If your monitor doesn't pass, create `/data/ps5-vrr-unlock/1440p-vrr` to turn it on anyway. Not tried on a console yet, please report how it goes

## v1.3.9

- **`lfc-takeover` stays on after a visit to the home screen.** In v1.3.8, going to the home screen could hand GTA 6 back to the console's LFC until the game was restarted. Now ours is back a few seconds after you return to the game, without a popup
- **LFC no longer switches on by mistake with FGNG.** With 30 to 60 on a 48-60 Hz range and the game a little under 30 fps, LFC took FGNG's two frames for one slow one, and went on and off again every few seconds. It also filled the log ([#25](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/25))

## v1.3.8

- **New option: our LFC in GTA 6 on 13.60.** There the console runs its own LFC, and ours used to stay out of it. Create an empty file or folder `/data/ps5-vrr-unlock/lfc-takeover` and ours is used instead, also in a running game. The refresh rate stays much steadier, and frames stutter less below about 40 fps. Delete it and the console's is back. A popup says so both ways. Off without the file. Tested on one 13.60 console with GTA 6 ([#22](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/22))
- **A popup with the VRR range each game really gets**, for example "VRR in this game: 48-120 Hz.". It also says when 60 Hz output makes the range narrow, or when VRR isn't active ([#20](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/20))
- **"LFC off" is remembered after a reboot** (`lfc-off`). Send `vrr-on.elf` again while it runs to turn LFC back on. `lfc-even` and `nowatch` now work at once, without a game restart or a reboot ([#19](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/19))
- **Sending `vrr-on.elf` twice by accident no longer turns LFC off.** A second send within a minute changes nothing ([#17](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/17))
- The version is in the popup and the logs, for bug reports ([#18](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/18))
- LFC no longer drops out for about 5 s when a popup is on the screen ([#21](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/21))
- Lighter on the CPU while the console runs its own LFC: about 50 readings a second instead of about 1,500 ([#16](https://github.com/hadobedo/ps5-freesync-vrr-unlock/pull/16))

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
