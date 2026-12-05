/* Known-good firmware profiles: the exact bytes and addresses tested on real consoles. Firmware without a profile is
 * handled by the finders in src/find (vrr-check.elf reports what they find there without writing anything). */
#ifndef VRR_PROFILES_H
#define VRR_PROFILES_H
#include <stdint.h>
#include "find/find.h"

typedef struct {
    uint32_t key, value;
    uint64_t patch_at;
    int patch_len;
    uint8_t orig[VR_MAX_PATCH], patched[VR_MAX_PATCH];
    uint64_t stored;  /* table entry's stored value */
    uint64_t current; /* value in use (0: not written) */
} vr_patch;

typedef struct {
    uint16_t fw;     /* major.minor, e.g. 0x0451 */
    const char *tested;
    uint64_t table;  /* the live settings table (checked before any write) */
    uint64_t sink;   /* monitor record: +0x365 bit 0 FreeSync, +0x366/+0x367 range, +0x368 HDMI 2.1 VRR (0: unknown) */
    uint64_t kflag;  /* kernel VRR flag, offset from kernel text (0: not needed) */
    int npatch;
    vr_patch p[2];
} vr_profile;

static const vr_profile PROFILES[] = {
    /* 4.51: no VRR setting at all; v_vrr is forced to 2 (on). Tested by the author (FreeSync 48-165 Hz, HDMI).
     * The kernel flag lets a game get VRR on its first launch. */
    {0x0451, "4.51 (FreeSync monitor over HDMI)", 0x4cea08, 0x4cc058 + 0x39a8, 0x32c1848, 1,
     {{VR_KEY_VRR, 2, 0x414069, 7, {0xbf, 0x00, 0x00, 0x72, 0x0a, 0xeb, 0x20}, {0xb8, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x70},
       0x4cea08 + 0x144, 0}}},
    /* 13.60: v_vrr_monitor_type is forced to 2 (FreeSync); 13.60 has the rest. Tested by a user (FreeSync 60-165 Hz,
     * HDMI 2.0): VRR engages with one game launch. */
    {0x1360, "13.60 (FreeSync monitor over HDMI 2.0)", 0x4eb348, 0x4ec4b8, 0, 1,
     {{VR_KEY_MONITOR_TYPE, 2, 0x404db3, 23,
       {0x80, 0xbd, 0x30, 0xfd, 0xff, 0xff, 0x00, 0x0f, 0x85, 0x10, 0x02, 0x00,
        0x00, 0xbf, 0x00, 0x00, 0x73, 0x0a, 0xe9, 0x46, 0x02, 0x00, 0x00},
       {0xb8, 0x02, 0x00, 0x00, 0x00, 0xe9, 0xaf, 0x02, 0x00, 0x00, 0x90, 0x90,
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90},
       0x4eb348 + 0x224, 0x4eb348 + 0x2e4}}},
};

#endif
