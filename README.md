# ps5-freesync-vrr-unlock

**VRR on PS5 for FreeSync monitors over HDMI 2.0(b)**, plus firmware 5.00 and older (no VRR option). With LFC
(low framerate compensation) for smooth, flicker-free low fps.

The PS5 has FreeSync built in, Sony just keeps it off :P This switches it on. Memory only: nothing in system settings
or files changes, and a reboot undoes it.

**In plain words:** with VRR (variable refresh rate) your screen waits for each new frame from the game instead of
refreshing at a fixed rate. That means no tearing and much less stutter when the frame rate moves around, for example
between 45 and 60 fps. Many PC monitors do this over HDMI with AMD FreeSync. The PS5 can too, but Sony only turns VRR
on for HDMI 2.1 displays. This payload turns it on for FreeSync monitors.

- [What you need](#what-you-need)
- [Quick start](#quick-start)
- [What the messages mean](#what-the-messages-mean)
- [Getting the best range](#getting-the-best-range)
- [LFC: low frame rates](#lfc-low-frame-rates)
- [Options](#options)
- [1440p on firmware 3.00 to 4.51](#1440p-on-firmware-300-to-451)
- [VRR at 1440p on firmware 7.00 and newer](#vrr-at-1440p-on-firmware-700-and-newer)
- [With other payloads](#with-other-payloads)
- [Troubleshooting](#troubleshooting)
- [Reporting a problem](#reporting-a-problem)
- [Build](#build)

## What you need

- **A jailbroken PS5** with a payload loader (the kind you send `.elf` files to, usually on port 9021).
- **A FreeSync monitor or TV on HDMI**, with FreeSync (sometimes called Adaptive-Sync) turned on in the monitor's own
  menu. Some monitors only have it on some HDMI inputs. A direct cable is best: switches and capture cards in between
  can hide it.
- **A supported firmware:**

| Firmware | VRR | 1440p | VRR at 1440p |
| --- | --- | --- | --- |
| 3.xx | ❌ | ✅ | ❌ |
| 4.xx | ✅ | ✅ | ✅ |
| 5.xx | ✅ | ❌ | ❌ |
| 6.xx | ✅ | ✅ | ❌ |
| 7.00-13.60 | ✅ | ✅ | ✅ |

Tested on 4.51 (everything), 11.60 and 13.60 (VRR only). The rest should work but hasn't been tried. If something it
needs isn't there, it leaves that part alone and tells you.

Want to help with 3.xx, 5.xx or 6.xx? Send `vrr-probe.elf` before `vrr-on.elf` and [open an issue](../../issues) with
`/data/vrr-probe.txt`. We also need the `/data/vrr-probe/` folder, but **only send that one privately**.

On firmware 5.02 and newer, HDMI 2.1 VRR TVs already work with Sony's own VRR setting and don't need this. LFC still
runs for them, and it can help below the TV's range. On firmware 4.00 to 5.00, the PS5 has no VRR option, but the
code for it is already in there, so this turns it on for HDMI 2.1 TVs as well. 3.xx doesn't have that code.

## Quick start

1. Jailbreak.
2. Download `vrr-on.elf` from [Releases](../../releases/latest).
3. Send `vrr-on.elf` to your payload loader (port 9021).
4. Wait for the notification, for example **"VRR on v1.3.9 (FreeSync 48-165 Hz) + LFC."** The number
   is the release you sent.
5. Firmware 5.02 and newer: if VRR doesn't kick in, set Settings > Screen and Video > Video Output > VRR to
   **Automatic**. You only need to do this once.
6. Launch your game. If it was already running, restart it: a running game keeps the video mode it started with.

It lasts until you reboot. To have it every boot, add `vrr-on.elf` to your autoloader. Load it **once** per boot:
sending it again later turns LFC off (see [LFC](#lfc-low-frame-rates)). A second send within the first minute changes
nothing.

**How to check that VRR works:** many FreeSync monitors can show the current refresh rate in their menu or as an
overlay. In a game whose frame rate moves, that number should move with it.

The release has two files:

| File | What it does |
| --- | --- |
| `vrr-on.elf` | Turns VRR on, then stays running for LFC and the display popups |
| `vrr-probe.elf` | Only reads and writes a report to `/data/vrr-probe.txt`. It never changes anything. You only need it when VRR doesn't turn on or your firmware isn't supported yet |

## What the messages mean

| Notification | What to do |
| --- | --- |
| VRR on v1.3.9 (FreeSync 48-165 Hz) + LFC. | Working. Launch your game (restart it if it's already running) |
| VRR on v1.3.9 (untested firmware) + LFC. | Working on a firmware nobody has tested yet. Please report how it goes |
| ...if VRR is not active, restart the game once. | Firmware 4.51 only: a game may get VRR from its second launch |
| 1440p is in the Resolution list. | See [1440p on firmware 3.00 to 4.51](#1440p-on-firmware-300-to-451) |
| 1440p comes when you close the game. | A game was running. Close it, and a popup says when 1440p is there |
| 1440p needs a PS5 restart after Rest Mode. | The PS5 was in Rest Mode before you sent `vrr-on.elf`. Restart it and send it again. Once 1440p is on, it stays on through Rest Mode |
| 1440p could not be added. | VRR still works. [Report it](#reporting-a-problem) with `/data/ps5-vrr-unlock.txt` |
| 1440p went wrong: restart the PS5... | Restart the PS5 before you start a game, then [report it](#reporting-a-problem) |
| For VRR at 1440p, run Test 1440p Output again in Video Output. | See [VRR at 1440p](#vrr-at-1440p-on-firmware-700-and-newer). Only shown once |
| VRR at 1440p is on too. | The `1440p-vrr` switch works |
| VRR: this display reports no FreeSync or HDMI 2.1 VRR. | Turn FreeSync on in the monitor's own menu (or try another HDMI input), then send again |
| VRR: this display has HDMI 2.1 VRR (+ LFC). | Your TV doesn't need this: use the PS5's own VRR setting. LFC still runs |
| VRR in this game: 48-120 Hz. | The range this game really gets, shown about 6 s after its display mode settles. Nothing to do |
| VRR in this game: 48-60 Hz. That is 60 Hz output... | It works, but the range is narrow. See [Getting the best range](#getting-the-best-range) |
| VRR is not active in this game... | Normal for PS4 games: the PS5 gives them no VRR. In a PS5 game, do what the popup says. A monitor whose range starts at 60 Hz has no VRR at 60 Hz output |
| VRR: this firmware is not supported yet. | Nothing was changed. Send `vrr-probe.elf` and [report it](#reporting-a-problem) |
| VRR: could not apply. Nothing changed. | Look at `/data/ps5-vrr-unlock.txt` and [report it](#reporting-a-problem) |
| VRR: could not apply. Part was changed: reboot before trying again. | Reboot first, then [report it](#reporting-a-problem) |
| VRR is already running. Sent twice: nothing changed. | You sent `vrr-on.elf` again within its first minute. Everything stays on. To turn LFC off, wait a minute and send it again |
| VRR: not turned on. unlockfps is set to 60 Hz... | See [GTA VI Unlock FPS](#gta-vi-unlock-fps) |
| LFC off, also after a reboot. | You sent `vrr-on.elf` again (or made the `lfc-off` switch). VRR stays on. Send it once more to turn LFC back on |
| LFC on. | LFC is back on |
| LFC: ours instead of the console's in this game. | The `lfc-takeover` switch works. You also get a popup when the game goes back to the console's LFC |
| VRR on (...), LFC off. | LFC was turned off earlier and that is remembered. Send `vrr-on.elf` again to turn it back on |

On 4.51 and 13.60, switching monitor, input or cable shows the new range in a popup, for example
"VRR on (FreeSync 48-144 Hz).". You can turn the popups off ([Options](#options)). The popup with
a game's range comes on every firmware while LFC is on, and `nowatch` hides it at once.

## Getting the best range

VRR only works between the lowest and highest refresh rate of its range, for example 48 to 120 Hz. **The top of the
range is the PS5's output refresh, not your monitor's maximum.** So a 48–165 Hz monitor at 120 Hz output gets
48–120 Hz.

- **Use 120 Hz output.** Turn on 120 Hz output in Settings > Screen and Video > Video Output, and pick the game's 120
  Hz or performance mode if it has one. That gives the widest range.
- **60 Hz output gives a narrow range** (48–60 Hz), where VRR and LFC can do much less. A monitor whose range starts at
  60 Hz gets no VRR at all at 60 Hz output.
- **HDMI 2.0 limits:** 120 Hz works at 1080p and 1440p. 4K only goes up to 60 Hz. HDR at 1440p120 or 4K60 is sent as
  4:2:2.

## LFC: low frame rates

When a game drops below the bottom of your VRR range (say under 48 fps on a 48 Hz floor), VRR alone can't follow it,
and you get stutter or even a black screen on some monitors. LFC (low framerate compensation) fixes that: it shows
each frame two, three or more times, so the screen stays inside its range. At 40 fps on a 48–120 Hz range, for
example, every frame is shown on 2 refreshes, and at 25 fps on 3.

- **LFC is on by default.** It switches itself on just above the bottom of your range and off again once the frame
  rate is back up. Between games it does nothing.
- **Turn it off or on:** send `vrr-on.elf` again while it's running. VRR stays on either way, and the console remembers
  your choice after a reboot.
- **When the console manages the range itself** (13.60 does in some games, for example GTA 6), LFC steps aside on its
  own and takes over again once the range has been left alone for 2 to 3 seconds. You don't need to do anything.
- **To use this LFC there too,** create an empty file or folder named `lfc-takeover` in `/data/ps5-vrr-unlock/`. It works
  in a running game, within a few seconds, and deleting it gives the game back to the console's LFC. The refreshes get
  more even, and frames stutter less below about 40 fps. Tested on one 13.60 console with GTA 6. If it doesn't work in a
  game, the console's LFC takes over again by itself and a popup says so.

### LFC styles: Window and Even

| Style | How it works | Pick it when |
| --- | --- | --- |
| **Window** (default) | Frames show as soon as they are ready. Lowest delay, and it copes best when the frame rate wobbles | Almost always |
| **Even** | Every repeated refresh has exactly the same length | Your monitor flickers in dark scenes at low fps with Window |

To use Even, create the `lfc-even` switch ([Options](#options)). It takes effect within a second, also in a
running game, so you can compare the two. Delete it to go back to Window.

## Options

Options are empty files (or folders) in `/data/ps5-vrr-unlock/` on the console. Create them with an FTP client or a
file manager. Their content doesn't matter, only the name. Create the folder too if it isn't there yet.

| Name | What it does | When it takes effect |
| --- | --- | --- |
| `lfc-even` | LFC style **Even** instead of Window | At once, also in a running game |
| `lfc-off` | LFC off, VRR stays on. Sending `vrr-on.elf` again makes or deletes this for you | At once |
| `lfc-takeover` | This LFC also in games where the console runs its own (GTA 6 on 13.60), see [LFC](#lfc-low-frame-rates) | Within a few seconds, also in a running game |
| `lfc-native` | Uses Sony's own LFC instead of this one, on firmware that has one (13.60 does). On firmware without it, this LFC runs anyway | Next boot (send `vrr-on.elf` after rebooting) |
| `no-1440p` | Firmware 3.00 to 4.51: 1440p isn't added to the Resolution setting | Next boot |
| `1440p-vrr` | Firmware 7.00 and newer: VRR at 1440p even if the PS5's own test didn't pass with it, see [VRR at 1440p](#vrr-at-1440p-on-firmware-700-and-newer) | Within a few seconds, then restart the game |
| `nowatch` | No popup when you switch monitor, input or cable | At once |

Delete the file to undo it.

## 1440p on firmware 3.00 to 4.51

Sony added 1440p in firmware 6.00. On 3.00 to 4.51, `vrr-on.elf` adds it to the Resolution setting, at 60 and 120 Hz
and with HDR. It also does that when your display has no VRR.

After you send `vrr-on.elf`, pick **1440p** in Settings > Screen and Video > Video Output > Resolution. If Settings was
open already, close it and open it again. The PS5 asks if you can see the picture. If you can't, wait and it goes back by
itself.

- It lasts until you reboot, like VRR. After a reboot the 1440p setting acts like Automatic until you send `vrr-on.elf`
  again. If the picture isn't 1440p then, pick 1080p and then 1440p.
- It stays on through Rest Mode, also with a game open. But send `vrr-on.elf` before you use Rest Mode: after it, 1440p
  can only be added once you restart the PS5.
- If a game is running when you send `vrr-on.elf`, 1440p is added once you close the game.
- The other resolutions work as before.
- With HDR at 120 Hz the picture is sent as 4:2:2, which is what Sony does too.
- **Only 4.51 is tested**, on one console with one monitor (MSI MAG274QRF). 4.00 to 4.50 have the same display library as
  4.51, so they should work the same. 3.xx is older and its display library has no VRR, so it's 1440p only there.
  `vrr-on.elf` looks for every part it needs first. If one is missing it says "1440p could not be added" and changes
  nothing for 1440p. Please [report](#reporting-a-problem) how it goes, with `/data/ps5-vrr-unlock.txt`.
- If the popup says 1440p is in the list but you don't see it, your version of Settings is a different one.
  [Report that](#reporting-a-problem) too.
- Firmware 5.xx and older than 3.00 doesn't get 1440p yet. 6.00 and newer has it already.
- **This part changes more of the console than VRR does** (the kernel's own code, in memory only). If you don't want it,
  create `no-1440p` ([Options](#options)) before you send `vrr-on.elf`.

## VRR at 1440p on firmware 7.00 and newer

VRR works at 4K or 1080p but not at 1440p? The PS5 only uses VRR at 1440p if its own 1440p test passed with VRR. If you
ran that test without `vrr-on.elf`, it never tried VRR on your FreeSync monitor.

1. Send `vrr-on.elf`.
2. Run **Test 1440p Output** again in Settings > Screen and Video > Video Output. The list should now have "VRR 48-60 Hz"
   and "VRR 48-120 Hz" in it. Say yes to each one you can see.
3. Restart your game.

If the screen goes black at one of the VRR steps, the PS5 leaves VRR off at 1440p. The 120 Hz step comes last, so a
monitor that fails at 60 Hz never gets to try it. To use VRR at 1440p anyway, create `1440p-vrr` ([Options](#options))
and restart the game. If you get a black screen, close the game and delete the file.

- The PS5 can remember the changed result for your monitor. Deleting `1440p-vrr` while `vrr-on.elf` runs puts the old one
  back. You can also reset it by running the test again, but delete `1440p-vrr` first: while it's there, `vrr-on.elf`
  forces VRR on again after about 2 seconds.
- **Nobody has tried `1440p-vrr` on a console yet.** It comes from reading 13.60's code. Please
  [report](#reporting-a-problem) how it goes, with `/data/ps5-vrr-unlock.txt`.
- Firmware 6.xx has 1440p, but Sony only added VRR for it in 7.00.

## With other payloads

### FGNG frame generation

[FGNG](https://github.com/Swordpdf/ps5-fgng) and LFC work together. LFC steps aside while FGNG starts a game and while
it measures your display, and when frame generation pauses it waits 3 s before it locks the refresh. With an FGNG
that has the VRR hold ([#267](https://github.com/Swordpdf/ps5-fgng/pull/267)), LFC is back as soon as frame generation
runs. Without it, LFC waits for the first 45 s of each game.

### GTA VI Unlock FPS

GTA VI Unlock FPS set to a fixed 60 Hz (`refresh_hz=60`) together with VRR crashes the console when GTA VI starts. So
`vrr-on.elf` doesn't turn VRR on while that setting is used, and warns you if it shows up later. Fix: set
`refresh_hz=auto` in `/data/gtavi-unlockfps/fps.txt`, then send `vrr-on.elf` again.

## Troubleshooting

- **No notification at all:** check that your payload loader is running and that you sent to the right port.
- **"No FreeSync or HDMI 2.1 VRR":** turn FreeSync on in the monitor's own menu. Try another HDMI input (some don't
  have it) and a direct cable without a switch. Then send again.
- **"VRR on", but the refresh doesn't follow the game:**
  - Restart the game. A game that was already running keeps its old video mode.
  - On 4.51, start the game a second time.
  - On 5.02 and newer, set Settings > Screen and Video > Video Output > VRR to Automatic.
  - Only at 1440p: see [VRR at 1440p](#vrr-at-1440p-on-firmware-700-and-newer).
  - Check that the frame rate is inside your range: see [Getting the best range](#getting-the-best-range). At 60 Hz
    output the range is narrow, or missing on 60 Hz-floor monitors.
- **Flicker at low fps:** try the **Even** style ([LFC styles](#lfc-styles-window-and-even)). If it still flickers,
  turn LFC off (send `vrr-on.elf` again) and [report it](#reporting-a-problem) with `/data/vrr-lfcd.txt`.
- **"LFC off" popup you didn't expect:** `vrr-on.elf` was sent twice, for example by your autoloader and by hand.
  Send it once more to turn LFC back on, and load it only once per boot.
- **"Could not apply":** see `/data/ps5-vrr-unlock.txt`. If the message says part was changed, reboot before you try
  again.
- **Still stuck:** see [Reporting a problem](#reporting-a-problem).

## Reporting a problem

1. Copy these files from the console (FTP or a file manager):

   | File | What's in it | When to send it |
   | --- | --- | --- |
   | `/data/ps5-vrr-unlock.txt` | What `vrr-on.elf` did on each run, and your monitor's range where it's known | Always, if it exists |
   | `/data/vrr-lfcd.txt` | The LFC log of this boot, with the range and display mode each game got | Problems in a game: no VRR, flicker, stutter at low fps |
   | `/data/vrr-lfcd-prev.txt` | The LFC log of the boot before | After a crash. It moves here the next time `vrr-on.elf` runs, so before that it's still `vrr-lfcd.txt` |
   | `/data/vrr-probe.txt` | The probe report | Only when VRR doesn't turn on, or your firmware isn't supported yet (step 2) |

2. **Only if `vrr-on.elf` says "could not apply" or "not supported yet", or shows no notification:** send `vrr-probe.elf`
   too. It only reads, so it's safe even with VRR on. Wait for "VRR probe: ...", then copy `/data/vrr-probe.txt`.
3. [Open an issue](../../issues/new/choose) with the "Not working" form: your firmware, your monitor (model and
   FreeSync range), the connection, what the notifications said, and the files above. You can attach the `.txt` files
   or a zip of them.

**Don't post the `/data/vrr-probe/` folder.** The probe also saves a memory copy of the console's video service there.
That's Sony's code: share it only if a developer asks, and only privately.

## Build

For developers. Needs the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk) (CI uses v0.50):

    PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh

With several LLVM versions installed, point the SDK at one with `LLVM_CONFIG` (CI uses `/usr/bin/llvm-config-18`).
The build makes `out/vrr-on.elf` and `out/vrr-probe.elf`. After a change to `src/1440p/*.s` or
`menu.js`, run `python3 src/1440p/gen.py`. `src/1440p/prints.h` is how it finds its way around each firmware;
`prints.py` makes it from memory dumps, which aren't here.

Host tests: `tests/unit.sh`, or `tests/run.sh <folder>...` with `vrr-probe` copies. How LFC's numbers were worked out:
[tools/lfc-calc.md](tools/lfc-calc.md). What changed in each release: [CHANGELOG.md](CHANGELOG.md).

## Credits

LFC idea from HSgod's [ViceTuner](https://github.com/HSgod/ps5-fpsunlocker-gta6). Original by [hadobedo](https://github.com/hadobedo/ps5-freesync-vrr-unlock). FreeSync idea and ongoing development: [ziernaht](https://github.com/ziernaht).

1440p gets into the kernel the way [ps5-linux](https://github.com/ps5-linux/ps5-linux-loader) does, which builds on
[cragson](https://github.com/cragson/ps5-hen)'s work.

## License

GPL-3.0, see [LICENSE](LICENSE).
