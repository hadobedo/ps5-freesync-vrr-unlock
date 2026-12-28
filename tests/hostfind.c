/* Host test for src/find: runs the finders on a vrr-probe memory copy (the folder with map.txt and the .bin
 * files) and compares the results with the addresses verified by hand for that firmware.
 *   hostfind <dump folder> [--starts <file>]   (--starts writes every decoded instruction start, for checking the
 *                                               decoder against objdump)
 * Exit status 0 when everything matches (or the firmware has no expected values: results are printed only). */
#include "../src/find/find.h"
#include "../src/profiles.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    vr_region rg[VR_MAX_REGIONS];
    char file[VR_MAX_REGIONS][512];
    int nr;
    unsigned fw; /* major.minor, 0x0451 */
} dump;

static int dread(void *u, uint64_t a, void *buf, size_t n)
{
    dump *d = u;
    for (int i = 0; i < d->nr; i++)
        if (a >= d->rg[i].s && a + n <= d->rg[i].e) {
            FILE *f = fopen(d->file[i], "rb");
            if (!f)
                return -1;
            const int ok = !fseek(f, (long)(a - d->rg[i].s), SEEK_SET) && fread(buf, 1, n, f) == n;
            fclose(f);
            if (!ok)
                return -1;
            /* the 4.51 reference copy was taken with vrr-enable on: show the finders the original bytes there */
            static const uint8_t NEWB[7] = {0xb8, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x70};
            static const uint8_t ORIG[7] = {0xbf, 0x00, 0x00, 0x72, 0x0a, 0xeb, 0x20};
            const uint64_t at = 0x414069;
            if (d->fw == 0x0451 && a <= at && a + n >= at + 7 && !memcmp((uint8_t *)buf + (at - a), NEWB, 7)) {
                memcpy((uint8_t *)buf + (at - a), ORIG, 7);
                printf("  (4.51: vrr-enable's patch at %#lx shown as the original bytes)\n", (unsigned long)at);
            }
            return 0;
        }
    return -1;
}

static void logf_(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
}

typedef struct {
    uint32_t fw;
    uint64_t table;
    int n;
    struct {
        uint32_t key;
        int idx;
        uint32_t field;
        uint64_t site, fn, store, patch_at;
        int patch_len;
    } s[2];
} expect;

/* verified by hand (disassembly + the payloads that work on these consoles) */
static const expect EXP[] = {
    {0x0451, 0x4cea08, 22,
     {{VR_KEY_VRR, 20, 0x1b0, 0x414069, 0x414090, 0x4140e0, 0x41405c, 20},
      {VR_KEY_MONITOR_TYPE, 21, 0x1b4, 0x413f8b, 0x414090, 0x4140e0, 0x413f7e, 23}}},
    {0x1360, 0x4eb348, 40,
     {{VR_KEY_VRR, 33, 0x2fc, 0x404ecb, 0x405010, 0x405065, 0x404ebe, 23},
      {VR_KEY_MONITOR_TYPE, 34, 0x2e4, 0x404dc0, 0x405010, 0x405065, 0x404db3, 23}}},
};

static int bad;
#define CHECK(what, got, want)                                                                                         \
    do {                                                                                                               \
        if ((uint64_t)(got) != (uint64_t)(want)) {                                                                     \
            printf("  FAIL %s: got %#" PRIx64 ", expected %#" PRIx64 "\n", what, (uint64_t)(got), (uint64_t)(want));   \
            bad++;                                                                                                     \
        }                                                                                                              \
    } while (0)

static void hexb(const char *t, const uint8_t *b, int n)
{
    printf("    %s:", t);
    for (int i = 0; i < n; i++)
        printf(" %02x", b[i]);
    printf("\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <dump folder> [--starts <file>]\n", argv[0]);
        return 2;
    }
    static dump d;
    char path[512];
    snprintf(path, sizeof path, "%s/map.txt", argv[1]);
    FILE *m = fopen(path, "r");
    if (!m) {
        perror(path);
        return 2;
    }
    char line[768];
    unsigned fw = 0;
    while (fgets(line, sizeof line, m)) {
        unsigned long s, e;
        int prot, type;
        char f[256];
        if (sscanf(line, "firmware %x", &fw) == 1)
            continue;
        if (sscanf(line, "%lx-%lx prot %d type %d: %255s", &s, &e, &prot, &type, f) == 5 && strstr(f, ".bin") &&
            d.nr < VR_MAX_REGIONS) {
            d.rg[d.nr] = (vr_region){s, e, prot};
            snprintf(d.file[d.nr], sizeof d.file[0], "%s/%s", argv[1], f);
            d.nr++;
        }
    }
    fclose(m);
    d.fw = fw >> 16;
    printf("dump %s: firmware %#x, %d regions\n", argv[1], fw, d.nr);
    const vr_mem mem = {dread, &d, d.rg, d.nr};
    vr_ctx *c = vr_open(&mem, logf_);
    if (!c)
        return 1;
    if (argc >= 4 && !strcmp(argv[2], "--starts")) {
        FILE *o = fopen(argv[3], "w");
        for (int i = 0; o && i < d.nr; i++)
            if (d.rg[i].prot & 4)
                for (uint64_t a = d.rg[i].s; a < d.rg[i].e; a++)
                    if (vr_is_insn(c, a))
                        fprintf(o, "%" PRIx64 "\n", a);
        if (o)
            fclose(o);
    }

    const expect *x = NULL;
    for (size_t i = 0; i < sizeof EXP / sizeof EXP[0]; i++)
        if (EXP[i].fw == fw >> 16)
            x = &EXP[i];
    vr_table t;
    if (vr_find_table(c, &t)) {
        printf("FAIL: settings table\n");
        return 1;
    }
    printf("table %#" PRIx64 " (%d entries)\n", t.addr, t.n);
    if (x) {
        CHECK("table", t.addr, x->table);
        CHECK("entries", t.n, x->n);
    }
    const uint32_t keys[2] = {VR_KEY_VRR, VR_KEY_MONITOR_TYPE};
    for (int k = 0; k < 2; k++) {
        vr_setting s;
        if (vr_find_setting(c, &t, keys[k], 2, &s)) {
            printf("FAIL: key %#x\n", keys[k]);
            bad++;
            continue;
        }
        printf("key %#x: entry %d, stored %#" PRIx64 ", current %#" PRIx64 " (+%#x), read at %#" PRIx64
               " -> %#" PRIx64 ", store %#" PRIx64 ", patch %#" PRIx64 " (%d bytes)\n",
               s.key, s.idx, s.stored, s.current, s.field, s.read_site, s.read_fn, s.store, s.patch_at, s.patch_len);
        hexb("orig   ", s.orig, s.patch_len);
        hexb("patched", s.patched, s.patch_len);
        if (x) {
            CHECK("idx", s.idx, x->s[k].idx);
            CHECK("field", s.field, x->s[k].field);
            CHECK("read site", s.read_site, x->s[k].site);
            CHECK("read fn", s.read_fn, x->s[k].fn);
            CHECK("store", s.store, x->s[k].store);
            CHECK("patch at", s.patch_at, x->s[k].patch_at);
            CHECK("patch len", s.patch_len, x->s[k].patch_len);
        }
        /* the tested profile for this firmware: same addresses as the finders, and its original bytes in memory */
        for (size_t i = 0; i < sizeof PROFILES / sizeof PROFILES[0]; i++)
            for (int j = 0; PROFILES[i].fw == d.fw && j < PROFILES[i].npatch; j++) {
                const vr_patch *pp = &PROFILES[i].p[j];
                if (pp->key != s.key)
                    continue;
                uint8_t cur[VR_MAX_PATCH];
                CHECK("profile table", PROFILES[i].table, t.addr);
                CHECK("profile stored", pp->stored, s.stored);
                if (pp->current)
                    CHECK("profile current", pp->current, s.current);
                CHECK("profile patch inside the finders' range",
                      pp->patch_at >= s.patch_at && pp->patch_at + pp->patch_len <= s.patch_at + s.patch_len, 1);
                CHECK("profile original bytes in memory",
                      !dread(&d, pp->patch_at, cur, pp->patch_len) && !memcmp(cur, pp->orig, pp->patch_len), 1);
                printf("  profile %s: consistent\n", PROFILES[i].tested);
            }
    }
    if (d.fw >= 0x0700) {
        vr_setting s;
        if (vr_find_value(c, &t, VR_KEY_1440P, &s))
            printf("FAIL: key %#x\n", VR_KEY_1440P), bad++;
        else {
            uint32_t v = 0;
            dread(&d, s.current, &v, 4);
            printf("key %#x: entry %d, current %#" PRIx64 " (+%#x) = %u\n", s.key, s.idx, s.current, s.field, v);
            if (d.fw == 0x1360)
                CHECK("1440p test result", s.field, 0x300);
        }
    }
    vr_close(c);
    printf(x ? (bad ? "%d FAILURE(S)\n" : "all as expected\n") : "(no expected values for this firmware)\n", bad);
    return bad ? 1 : 0;
}
