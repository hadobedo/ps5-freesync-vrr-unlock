# LFC calculations

What `tools/lfcsim.c` computes, what it found, and what changed in `src/lfc/target.h` because of it. Except for
the CPU time in section 5, nothing here was measured on a console: the numbers come from a model of the display engine and of a game (below), with the
daemon's real `lfc_target()` and a copy of `lfcd.c`'s frame-time estimate and on / off / rewrite rules in the loop.

    cc -O2 -o lfcsim tools/lfcsim.c -lm
    ./lfcsim band 48 120 0.03 window        # averaged over 20 fps to the floor, and from the floor to 1/0.85 x it
    ./lfcsim one 48 120 40 0.03 native      # one case
    ./lfcsim psweep > p.csv                 # the window's placement and LFC's step-in point

## The model

- **Display** (DCN OTG with V_TOTAL_MIN / MAX, as `lfcd.c` writes them): a refresh lasts at least MIN; a flip pending
  by then, or one arriving between MIN and MAX, ends it and the new frame starts at once; with no flip by MAX the last
  frame is shown again for another refresh. So after a frame goes on screen, the next one can go on only in
  `[j MAX + MIN, (j + 1) MAX]` (j = 0, 1, ...). A frame that arrives in `[j MAX, j MAX + MIN]`, just after a repeat has
  begun, waits for that repeat's MIN: up to a whole shortest refresh (8.3 ms on a 120 Hz range) late.
- **Sony's VRR** is the same display engine with the range as the driver sets it. With no LFC that is all it does
  below the floor (the press reports no LFC in Sony's system VRR; 13.60's own, seen in some games, is not modelled).
  That is the `native` policy: it is both Sony's VRR and this project with LFC off.
- **Game**: render times `F (1 + sigma z)`, z normal, plus a 1.6x hitch on 0.5% of frames; triple buffered; the game's
  clock for a frame is when it starts it. sigma 1% is a capped, steady game, 3% typical, 6% a busy one.
- **Metrics**: *excess stutter* is the share of frames whose time on screen is more than 4 ms off the game time they
  move on, minus the same share on an ideal display that shows every frame the moment it is done. Below 0: smoother
  than that (frames that come early are held to an even pace). *Latency* is the wait from a frame being done to it
  being shown. *Refresh change* is the mean change in length between one refresh and the next (what panels whose
  brightness follows the refresh time show as flicker).
- **Estimate**: flips are seen at the daemon's poll (0.67 ms), as in `lfcd.c` (median or mean of 5 intervals, the
  ~20-frame smoothed average and its 25% reset); LFC on past 0.92 x bmax, off under 0.85 x bmax, rewritten when MAX
  moves more than 3%.

The 135 kHz line rate (1080p120 or 4K60 timing) only sets the rounding of the range to whole lines.

## 1. This project and Sony's own VRR

### Below the floor, on a 48-120 Hz range

A FreeSync 48-165 Hz monitor over HDMI 2.0 with the game in its 120 Hz mode, or an HDMI 2.1 VRR TV with Sony's VRR:
the same 48-120 Hz range. Excess stutter / latency, sigma 3%:

| fps | Sony's VRR (no LFC) | window before | window now | even lock |
|---|---|---|---|---|
| 20 | -2.6% / 2.5 ms | 0.0% / 0.0 ms | -1.5% / 0.1 ms | 2.7% / 8.4 ms |
| 25 | 13.5% / 0.6 ms | 0.2% / 0.1 ms | -1.1% / 0.2 ms | 5.3% / 6.7 ms |
| 30 | 0.0% / 0.0 ms | 0.0% / 0.0 ms | -0.2% / 0.6 ms | 4.2% / 8.3 ms |
| 35 | 6.7% / 3.7 ms | 0.0% / 0.0 ms | 0.0% / 0.0 ms | 4.4% / 7.2 ms |
| 40 | 71.6% / 3.2 ms | 0.0% / 0.0 ms | 0.0% / 0.0 ms | 5.0% / 6.1 ms |
| 45 | 98.2% / 3.4 ms | 0.2% / 0.1 ms | 0.0% / 0.0 ms | 5.3% / 5.5 ms |
| 50 | 14.8% / 0.6 ms | 1.7% / 0.7 ms | 0.0% / 0.2 ms | 5.0% / 5.0 ms |
| 52 | 0.6% / 0.0 ms | 2.7% / 1.3 ms | 0.2% / 0.5 ms | 5.0% / 4.9 ms |
| 55 | 0.0% / 0.0 ms | 0.0% / 0.0 ms | 0.0% / 0.0 ms | 0.0% / 0.0 ms |

Sony's VRR is not bad everywhere below 48 fps, it is bad in bands. With repeats every 20.8 ms and a minimum of
8.3 ms, a frame is on time at 24-34 fps (one repeat, then the frame) and at 16-20 fps (two), and late at
**34-48 fps** and 20-24 fps, where it arrives during a repeat's minimum: at 40 or 45 fps that is nearly every frame. LFC removes those
bands. The even lock trades them for a steady 5% and 5-8 ms of latency (frames wait for the next refresh boundary).

Averaged over 20-47.5 fps (below) and 48-56 fps (the edge, where frames that run long fall off the range):

| range | sigma | Sony's VRR | window before | window now | even lock |
|---|---|---|---|---|---|
| 48-120 below | 1 / 3 / 6% | 41.9 / 40.8 / 32.8% | 0.0 / 0.2 / 2.1% | 0.0 / -0.4 / -4.6% | 2.9 / 5.1 / 2.1% |
| 48-120 edge | 1 / 3 / 6% | 5.6 / 12.4 / 21.9% | 0.0 / 1.5 / 5.8% | 0.0 / 0.2 / 2.0% | 1.4 / 3.6 / 6.5% |
| 60-120 below | 1 / 3 / 6% | 44.8 / 44.5 / 38.6% | 0.7 / 2.6 / 5.7% | 1.2 / 1.6 / 0.2% | 3.6 / 6.6 / 5.9% |
| 48-60 below | 1 / 3 / 6% | 76.4 / 75.4 / 62.5% | 63.5 / 62.8 / 52.0% | 60.4 / 59.3 / 49.4% | 73.3 / 71.2 / 58.5% |

Latency below 48-120's floor: Sony's VRR 2.1 ms, the window 0.1-0.7 ms, the even lock 6.8 ms. Refresh change:
Sony's VRR 41% (half its refreshes are the 20.8 ms repeat), the window before 22%, now 31%, the even lock 0%.

With the frame rate swinging by +-10 fps over 8 s (scene changes), sigma 3%:

| case | Sony's VRR | window before | window now | even lock |
|---|---|---|---|---|
| 48-120 Hz, 30-50 fps | 42.4% | 12.5% | 3.7% | 19.9% |
| 48-120 Hz, 35-55 fps | 33.8% | 11.4% | 5.2% | 13.8% |
| 60-120 Hz, 40-60 fps | 62.8% | 13.4% | 12.5% | 18.1% |

### The range a setup gets

The range's top is the output mode's refresh, not the display's: a refresh cannot be shorter than the mode's own
V_TOTAL (1080p120 and 4K60 have 45 and 90 lines of blanking), so a monitor's 165 Hz is never reached. What target.h
does with each:

| display | output | range | below the range |
|---|---|---|---|
| FreeSync 48-165 / 48-144 | 120 Hz (game's 120 Hz mode) | 48-120 Hz | LFC window down to 15 fps (2 refreshes a frame at 31-52 fps, 3 at 19-31, 4 at 15-19) |
| FreeSync 60-165 | 120 Hz | 60-120 Hz | LFC window down to 15 fps (2 at 37-60, 3 at 23-37 ...) |
| FreeSync 48-x, any | 60 Hz | 48-60 Hz | locked at 60 Hz at 30-48 and 20-24 fps (as VSync); a window at 26-30 and 17-20 fps, the range's own at 24-26 fps |
| FreeSync 60-x | 60 Hz | none (60-60) | VRR does not come on |
| HDMI 2.1 VRR TV, Sony's VRR | 120 Hz / 60 Hz | 48-120 / 48-60 Hz | nothing (repeats at 48 Hz, the bands above) |

So for LFC the game's 120 Hz mode matters more than the monitor: at 60 Hz output the range is 1.25 : 1 and nothing
can fill 30-48 fps but a fixed 60 Hz (59% excess stutter there against Sony's 75%, still poor).

### HDMI 2.0 against 2.1

The FreeSync path runs over HDMI 2.0 (TMDS, 600 MHz at most); Sony's VRR needs HDMI 2.1. TMDS clock per mode
(RGB / 4:4:4; 10-bit is 1.25x, 4:2:2 1x at any depth):

| mode | pixel clock | 8-bit | 10-bit (HDR) | over HDMI 2.0 |
|---|---|---|---|---|
| 1080p120 | 297 MHz | 297 | 371 | yes, HDR in RGB |
| 1440p120 (CVT-RB timing assumed) | 498 MHz | 498 | 622 | yes; HDR only as 4:2:2 |
| 4K60 | 594 MHz | 594 | 743 | yes (60 Hz only); HDR only as 4:2:2 |
| 4K120 | 1188 MHz | 1188 | 1485 | no: HDMI 2.1 (FRL) |

The 48-120 Hz range over HDMI 2.0 is 1080p or 1440p; Sony's VRR on an HDMI 2.1 TV gets it at 4K, but with nothing
below 48 Hz. This project's LFC also runs on HDMI 2.1 displays (FW 5.02+), and there it is the only thing that
fills the 34-48 fps band.

## 2. Changed: where the frame sits in the window

The window had F mid-window. But the two edges of the window cost differently: a frame that comes early only waits
for the window to open (a small, smooth delay), one that comes late falls into the next repeat and waits a whole MIN.
So F is now `LFC_WINDOW_AT` = 0.25 into the window, with three quarters of it for late frames:
`MAX = (F - 0.75 bmin) / (k - 0.75)` (was `(2F - bmin) / (2k - 1)`).

Excess stutter on 48-120 Hz for each placement (LFC on at 0.92):

| placement | below, sigma 1 / 3 / 6% | edge, sigma 1 / 3 / 6% | latency below | refresh change |
|---|---|---|---|---|
| 0 (where it opens) | 3.0 / 2.0 / -3.9% | 0.5 / 0.7 / 1.3% | 2.5-3.1 ms | 36% |
| 0.10 | 0.3 / -0.3 / -6.4% | 0.1 / 0.3 / 0.9% | 0.5-1.5 ms | 35% |
| 0.15 | 0.1 / -0.5 / -6.3% | 0.0 / 0.1 / 1.1% | 0.2-1.1 ms | 34% |
| 0.20 | 0.0 / -0.5 / -5.6% | 0.0 / 0.1 / 1.3% | 0.1-0.8 ms | 32% |
| **0.25** | **0.0 / -0.4 / -4.6%** | **0.0 / 0.2 / 1.9%** | **0.1-0.7 ms** | **31%** |
| 0.30 | 0.0 / -0.3 / -3.5% | 0.0 / 0.2 / 2.6% | 0.0-0.6 ms | 29% |
| 0.40 | 0.0 / -0.1 / -1.0% | 0.0 / 0.7 / 4.1% | 0.0-0.5 ms | 25% |
| 0.50 (before) | 0.0 / 0.2 / 2.1% | 0.0 / 1.4 / 5.5% | 0.0-0.7 ms | 22% |
| 0.60 | 0.0 / 0.8 / 6.4% | 0.1 / 2.5 / 6.8% | 0.0-0.9 ms | 18% |

0.15-0.25 is best; 0.25 has the least latency and refresh change of those, and on 60-120 Hz with steady frames
(sigma 1%) the lower placements lose (60-120 below: 2.2% at 0.10, 1.2% at 0.25, 0.8% at 0.50). Over 48-60, 48-75,
48-90, 48-100, 48-120 and 60-120 Hz it beats mid-window below the floor on every range from sigma 3% (with section
3's rule on the narrow ones), and at the edge it is within 0.25 percentage points except on 48-120 Hz (1.5% to 0.2%);
with very steady frames (sigma 1%) it is up to 0.5 points worse in a few of them. The cost: one frame's refreshes differ more (at
40 fps on 48-120 Hz 15.0 and 10.0 ms, was 13.9 and 11.1 ms). Panels that flicker with that have the even lock.

## 3. Changed: narrow ranges, where nothing fits

On a range under 1.8 : 1 (48-60 Hz above all) the quarter placement alone loses a window: k refreshes can be shorter
than bmin where k - 1 are longer than bmax (25-26 fps on 48-60 Hz, where mid-window still fit 2), and the refresh was
locked at bmin there. 48-60 Hz below the floor got worse with the placement alone: 66.4 / 65.3 / 53.2% against 63.5 /
62.8 / 52.0% mid-window. Now the window takes k - 1 refreshes with MAX = bmax while they still hold F
(`F <= (k - 1) bmax`): the range's own window, with LFC still on. 48-60 Hz: 60.4 / 59.3 / 49.4%, with 0.1 range writes
a second. Wider ranges never get there (from 1.8 : 1, k + 1 refreshes are never shorter than bmin where k are longer
than bmax), so 48-120 and 60-120 Hz are unchanged by it.

LFC's range is then the baseline itself. `lfcd.c` marks a range of LFC's that a mode change left in the registers so
it is never taken for the driver's (`left_in_place`); a baseline left that way would have held off the next game in
the same mode, so it is not marked (`left_ours`). Rounding could already produce that before (a MAX within half a
line of bmax).

Tried and not taken: LFC off in all of the range's own windows (they repeat at bmax, then show the frame anywhere from
bmin to bmax, so F from `j bmax + bmin` to `(j + 1) bmax`). Without LFC a frame that misses the window reads as a 25%
longer frame time, the estimate resets, and LFC turns on, then off again: up to 5.6 on / off a second (each a write and
a log line with an fsync) at 24-25 fps on 48-60 Hz. Hysteresis on the way back (10-30% of the window) did not stop it.
The even lock keeps its lock in all these cases: the range's own windows repeat its longest refresh.

## 4. Checked, left as it is

- **LFC's step-in, 0.92 x bmax.** LFC's window leaves a late frame more room than the range as it is from
  `F = ((1 + a) bmax + 2 (1 - a) bmin) / 2` on (a = the placement): 0.95 x bmax (50.5 fps) on 48-120 Hz mid-window,
  0.925 (51.9 fps) with a = 0.25. Mid-window, stepping in at the crossover took the edge's stutter from 1.4% to 0.8%
  (sigma 3%); with a = 0.25 the crossover is 0.92, the value lfcd.c already has. For comparison, AMD's Linux driver
  (`modules/freesync/freesync.c`) steps in at `max - margin / 2` and out at `max - 1.5 margin`, margin =
  `min(max - 2 min, 2.5 ms)`: on 48-120 Hz 0.94 and 0.82 x bmax (51.1 and 58.5 fps). Here 0.92 and 0.85 (52.2 and
  56.5 fps). Wider ranges cross earlier (40-120 Hz: 0.88 with a = 0.25), so 0.92 there is a little late but safe.
- **The even lock's refresh count.** It uses the fewest refreshes a frame (the longest refresh up to 0.85 x bmax).
  The most refreshes (the shortest refresh; AMD's driver takes the count whose refresh is nearest the middle of the
  range) cut latency from 6.8 to 4.9 ms but stutter more (7.6% against 5.0% below 48-120 Hz, sigma 3%): a finer grid
  is crossed more often. Rewriting at
  1% instead of 3% was worse for both (7.0%): each rewrite moves the grid under the frames.
- **The smoothing, ~20 frames (0.05).** 10 frames (0.1) follows a changing frame rate much better (below 48-120 Hz,
  sigma 3%: with +-10 fps swings over 8 s 18.0% to 13.0%, +-8 fps over 30 s 3.7% to 0.9%), but with steady frames on
  60-120 Hz it is worse (1.6% to 3.7%) and rewrites three times as often. A trade, so not changed; game frame-time logs would settle it.
- **A narrow window** (MIN = 0.85 MAX, refreshes within 15% of each other): between the window and the even lock
  (48-120 below: 3.5% stutter, 3.0 ms, refresh change 11%, sigma 3%). A possible third style for flicker-prone panels
  that the even lock judders on; it needs a panel to judge, so it is not in target.h.

## 5. CPU: the full-rate poll

A full-rate pass is every 2 ms (idle.h: LFC_PASS_US). It reads the frame counter and the game plane's surface, MIN /
MAX every 3rd pass, the other 3 planes every 2nd pass in one second of 4 (plane.h: plane_others) and the last refresh's
line count once a refresh: about 1,570 register reads a second at 470 passes (each a kernel copy, several system
calls). The slow poll (idle.h) reads 3 every 20 ms, 150 a second. Over the console's own LFC (takeover.h) the pass is
0.5 ms, as LFC writes early in each refresh there.

Before, every pass was 0.5 ms (the other planes every 4th, MIN / MAX every 8th). Measured then on a 13.60 console (60 Hz
output, 48-60 Hz, Dec 2026, the log's `cost` lines): 5.1% of a core at the full rate (1,560 passes and 4,750 reads a
second, so a pass took 0.64 ms with its 0.5 ms sleep), 0.5% at the slow poll. The 2 ms pass measured
on the same console (48-60 and 48-120 Hz, LFC on): 2.1%, 467 passes and about 1,600 reads a second.

The frame-time estimate does not need the finer pass: in the model a 1, 2 or 4 ms pass gives the same stutter and
latency as 0.67 ms (48-120 Hz at 35, 42, 50 fps, sigma 3%, all within 0.1 percentage points). The ticks-per-line
calibration does depend on it, but less than one refresh's error suggests, because the errors of consecutive
refreshes cancel: after the 0.05 smoothing it is off by 0.11% at 0.67 ms, 0.34% at 2 ms and 0.68% at 4 ms (120 Hz
refreshes), all well under the 3% rewrite step. The tables here are with 0.67 ms (`LFCSIM_POLL_MS`).

A new flip history (after the slow poll, or on a new plane) is still timed at 0.5 ms until it has its 6 flips (idle.h:
lfc_fresh): LFC starts on 2 of its intervals there, nothing smooths them yet, and 2 ms steps are 10% of a frame. In the
simulated loop (lfcd.c itself, 48-120 Hz, frames of 17.2 ms +-2 ms, 12 runs of 70 s) LFC started by mistake 103 times
without that and never with it, as with 0.5 ms throughout.

From the slow poll, a drop to 40 fps is seen at the next 20 ms pass (a refresh past 0.88 x bmax). That refresh counts
as the first slow frame and two more in a row start LFC (lfc_idle_dropped): it is on about 0.13 s after the drop, as
from the full rate. With 6 new flips, as before, it was 0.2 s.

## 6. Right at two refreshes (60 fps on 60-120 Hz)

With bmax = 2 x bmin the limit where nothing fits (target.h) is the range's own bottom, and a 60 fps game sits on it: LFC
goes on and off all the time. Once on, LFC now keeps the lock at bmin until F is 5% inside the range (lfc_hold), on
ranges of 1.8 : 1 and wider. Stutter above the game's own and range writes a second, sigma 2%, window:

| Range, fps | Without | With |
|---|---|---|
| 60-120 Hz, 59.4 | 48.3%, 13.2 | 4.2%, 1.1 |
| 60-120 Hz, 60 | 54.6%, 7.2 | 3.3%, 0.2 |
| 60-120 Hz, 61.8 | 11.8%, 0.0 | 8.9%, 0.0 |
| 48-90 Hz, 48 | 45.8%, 0.5 | 14.4%, 0.0 |
| 48-90 Hz, 49.4 | 11.5%, 0.0 | 15.2%, 0.0 |
| 48-100 Hz, 50.4 | 1.3%, 0.1 | 4.1%, 0.1 |

The last two are the price: a little above the limit the lock is worse than no LFC. 48-120 Hz never gets there, and on
48-75 and 48-60 Hz the lock itself judders, so nothing is kept there. The tables above are without it
(`LFCSIM_NO_HOLD=1`).

## Limits

- No real frame-time traces: Gaussian jitter, rare hitches and slow swings stand in for games. Games that pace
  themselves to a fixed vblank (a 40 fps mode as 3 x 120 Hz) behave differently.
- The display model has no fixed delay between a flip and the end of the front porch, and no panel: refresh change is
  a proxy for flicker, not a measure of it.
- Sony's 13.60 LFC (it rewrites MAX every frame in some games, lfcd.c then hands off) is not modelled.
