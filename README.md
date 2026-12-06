# ps5-freesync-vrr-unlock

**Enables VRR on PS5 for FreeSync monitors over HDMI 2.0(b).** Also enables VRR on firmware 5.00 and older (which lacks VRR options).

Normally, the PS5 only does VRR on displays with HDMI 2.1 VRR. But surprisingly, it has FreeSync support built in too;
Sony just keeps it switched off :P 
This payload simply switches it on, so your HDMI 2.0(b) FreeSync monitor can finally
enjoy butter-smooth VRR on your PS5 :)

## How to use

1. Jailbreak.
2. Send `vrr-on.elf` (port 9021).
3. FW 5.02+: if VRR doesn't kick in, set Settings > Screen and Video > Video Output > VRR to Automatic (once; it's remembered).
4. Launch your game.

Lasts until reboot. Add to your payload autoloader or similar.
To turn off: reboot.

## Support

| FW | Status |
| --- | --- |
| 4.51 | Tested (FreeSync 48–165 Hz) |
| 13.60 | Tested by a user (FreeSync over HDMI 2.0, 60–165 Hz) |
| Others | Should work: `vrr-on` finds what it needs in your firmware by itself, and changes nothing if it can't |

- Your monitor needs FreeSync over HDMI. VRR only works within its HDMI FreeSync range.
- **HDMI 2.1 VRR displays on FW 5.02+ don't need this.**

Not working? Send `vrr-probe.elf` (read-only) and open an issue with `/data/vrr-probe.txt`, your FW and your monitor.

## Build

    PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh

Tests on a PC (no console needed): `tests/unit.sh`. With `vrr-probe` memory copies: `tests/run.sh <folder>...`.

## License

GPL-3.0, see [LICENSE](LICENSE).
