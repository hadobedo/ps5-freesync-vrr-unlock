# ps5-vrr-unlock

**VRR for PS5 FWs <= 5.00 (which lack VRR options)**

_**4.51 only for now; testers/logs needed from other firmware (see below)**_

## How to use

1. Jailbreak and run kstuff.
2. Send the `vrr-enable.elf` payload (port 9021).
3. Launch your game! Your screen's refresh rate (& FPS on your TV/monitor's OSD) should now follow the frame rate.

**It lasts until you reboot: send it once per boot. To turn it off, reboot or send `vrr-disable.elf`.**

## Support matrix

- Tested only on my base PS5, 4.51, with a FreeSync monitor (48–165 Hz) at 120 Hz output, using
  [ps5-mvfg](https://github.com/Swordpdf/ps5-mvfg), whose frame generation paces its frames for VRR (on main since
  V0.10 TEST 2, and in my [test builds](https://github.com/hadobedo/ps5-mvfg/releases)).
- **Other firmware isn't supported yet!** See below.

## Help support your firmware

I only have a FW 4.51 PS5 within the relevant FW range, so I need reports from others to add support for more FWs! Run `vrr-probe.elf` and grab `/data/vrr-probe.txt` for me. `vrr-probe.elf` is **read-only**: it reads & logs video
service (SceSysAvControl) data and writes what `vrr-enable` would need for your firmware to `/data/vrr-probe.txt`, including:

- your firmware version;
- the video service's memory map;
- every place its code uses the VRR setting, with the bytes around it;
- its video settings table, with each setting's name;
- the strings in it that mention VRR (these show whether your firmware has VRR code at all).

Instructions (much the same as above):

1. Jailbreak and run kstuff.
2. Send the `vrr-probe.elf` payload (port 9021).
3. Fetch `/data/vrr-probe.txt` over FTP and open an issue with it attached, as well as your firmware.

## Build

    PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh

## License

GPL-3.0, see [LICENSE](LICENSE).
