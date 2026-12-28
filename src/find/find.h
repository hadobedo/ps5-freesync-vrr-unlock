/* Firmware-agnostic discovery of what the VRR unlock patches in SceSysAvControl, from its memory alone.
 * Every result is anchored on the video settings' registry key ids (0x0Axx0000), which stay the same across
 * firmware; nothing here depends on an address. Pure C: it runs on the console (reading the process) and on a PC
 * (reading a vrr-probe memory copy, for tests). Any ambiguity (no match or more than one) is a failure. */
#ifndef VRR_FIND_H
#define VRR_FIND_H
#include <stddef.h>
#include <stdint.h>

#define VR_KEY_FIRST 0x0A030000u        /* v_mode: the first entry of the settings table */
#define VR_KEY_VRR 0x0A720000u          /* v_vrr */
#define VR_KEY_MONITOR_TYPE 0x0A730000u /* v_vrr_monitor_type */
#define VR_KEY_1440P 0x0A2A0000u        /* v_display_1440p_confirmed: the result of Test 1440p Output */
#define VR_MAX_REGIONS 64
#define VR_MAX_PATCH 32

typedef struct {
    uint64_t s, e;
    int prot; /* 1 read, 2 write, 4 execute */
} vr_region;

typedef struct {
    int (*read)(void *user, uint64_t addr, void *buf, size_t n); /* 0 on success */
    void *user;
    const vr_region *rg;
    int nr;
} vr_mem;

typedef void (*vr_logf)(const char *fmt, ...);

/* the live settings table: entries of 0x10 bytes (key, stored value, ...), then the current values */
typedef struct {
    uint64_t addr;
    int n;
} vr_table;

/* one setting: where its current value lives, and the code patch that makes every read of it give `value` */
typedef struct {
    uint32_t key, value;
    int idx;            /* entry index in the table */
    uint64_t stored;    /* table + idx * 0x10 + 4: the stored value */
    uint64_t current;   /* table + field: the value the service works with */
    uint32_t field;
    uint64_t read_site; /* mov edi, key */
    uint64_t read_fn;   /* the shared registry read it jumps to */
    uint64_t store;     /* where the read's result is stored (just after loading it back) */
    uint64_t patch_at;  /* start of the patched range (the "reset" check before the read when there is one) */
    int patch_len;
    uint8_t orig[VR_MAX_PATCH], patched[VR_MAX_PATCH];
} vr_setting;

typedef struct vr_ctx vr_ctx;

/* reads the code and writable data of the process; NULL on failure. log may be NULL */
vr_ctx *vr_open(const vr_mem *mem, vr_logf log);
void vr_close(vr_ctx *c);
/* code instruction starts and direct-branch targets (for tests): 1 if `a` starts an instruction */
int vr_is_insn(const vr_ctx *c, uint64_t a);
int vr_find_table(vr_ctx *c, vr_table *t);
/* only where a setting is kept (idx, stored, current, field): enough for one whose value is written, not patched */
int vr_find_value(vr_ctx *c, const vr_table *t, uint32_t key, vr_setting *s);
int vr_find_setting(vr_ctx *c, const vr_table *t, uint32_t key, uint32_t value, vr_setting *s);

#endif
