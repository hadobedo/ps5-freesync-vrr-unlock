# ps5-freesync-vrr-unlock

**Enables VRR on PS5 for FreeSync monitors over HDMI 2.0(b).** Also enables VRR on firmware 5.00 and older (which lacks VRR options).

Normally, the PS5 only does VRR on displays with HDMI 2.1 VRR. But surprisingly, it has FreeSync support built in too;
Sony just keeps it switched off :P 
This payload simply switches it on, so your HDMI 2.0(b) FreeSync monitor can finally
enjoy butter-smooth VRR on your PS5 :)

It only changes the running video service in memory: no system setting or system file is changed (it writes only
its own log and notes in `/data`), and a reboot undoes it. On FW 5.02+ it makes Sony's own VRR setting work with
FreeSync monitors; on 5.00 and older (no VRR setting) it turns VRR on directly.

## How to use

1. Jailbreak.
2. Send `vrr-on.elf` (from [Releases](../../releases/latest)) to port 9021.
3. FW 5.02+: if VRR doesn't kick in, set Settings > Screen and Video > Video Output > VRR to Automatic (once; it's remembered).
4. Launch your game.

Lasts until reboot. Add to your payload autoloader or similar.
To turn off: reboot.

When it works, the notification says "VRR on" (on tested firmware with the display's VRR range, e.g. "VRR on
(FreeSync 48-165 Hz)" or "VRR on (HDMI 2.1 VRR 48-120 Hz)"). If your monitor can show its current refresh rate, it
now follows the game's frame rate.

On tested firmware `vrr-on` then stays running and shows the new display's VRR range whenever you switch monitor,
input or cable. It only reads; to turn the popups off, create the folder `/data/ps5-vrr-unlock/nowatch`.

## Support

| FW | Status |
| --- | --- |
| 4.51 | Tested (FreeSync 48–165 Hz) |
| 13.60 | Tested by a user (FreeSync over HDMI 2.0, 60–165 Hz) |
| Others | Should work: `vrr-on` finds what it needs in your firmware by itself, and changes nothing if it can't |

- Your monitor needs FreeSync over HDMI. VRR only works within its HDMI FreeSync range.
- **HDMI 2.1 VRR displays on FW 5.02+ don't need this.**

## Troubleshooting

- **"This display reports no FreeSync or HDMI 2.1 VRR"**: turn FreeSync (or Adaptive-Sync) on in the monitor's own
  menu; on some monitors only some HDMI inputs have it. Then send `vrr-on.elf` again.
- **"VRR on", but no VRR in the game**:
  - Restart the game if it was already running when you sent the payload.
  - FW 5.02+: Settings > Screen and Video > Video Output > VRR must be Automatic or On. For games without VRR support,
    Sony's "Apply to Unsupported Games" option below it can help (Sony advises turning it off if a game misbehaves).
  - The game's frame rate must be inside the monitor's HDMI FreeSync range. Over HDMI it is often narrower than over
    DisplayPort.
- **"Could not apply"**: the details are in `/data/ps5-vrr-unlock.txt`. If the notification says part was changed,
  reboot before trying again.
- **Still not working**: send `vrr-probe.elf` (read-only) and [open an issue](../../issues/new/choose) with
  `/data/vrr-probe.txt`, your FW and your monitor. Don't post the `/data/vrr-probe/` folder: it is a copy of Sony's
  code; send it only if asked, privately.

## Build

    PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh

Tests on a PC (no console needed): `tests/unit.sh`. With `vrr-probe` memory copies: `tests/run.sh <folder>...`.

## License

GPL-3.0, see [LICENSE](LICENSE).
