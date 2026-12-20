/* unlockfps.h - GTA VI Unlock FPS (gtavi-unlockfps) with a fixed 60 Hz output (refresh_hz=60) and system VRR
 * together crash the console when the game starts (kernel panic, seen on 4.51 with fps=40). vrr-on does not turn VRR
 * on while that setup is in use, and warns if it shows up later. Text parsing is pure: tests/hostunlockfps.c. */
#ifndef LFC_UNLOCKFPS_H
#define LFC_UNLOCKFPS_H
#include <stdio.h>
#include <string.h>

#define UNLOCKFPS_CFG "/data/gtavi-unlockfps/fps.txt"
#define UNLOCKFPS_AUTOLOAD "/data/pldmgr/autoload.txt"

/* 1 = this fps.txt text sets refresh_hz=60 (a line of its own, # comments and spaces ignored) */
static inline int unlockfps_fixed60(const char *s)
{
    while (s && *s) {
        const char *e = strchr(s, '\n');
        const size_t n = e ? (size_t)(e - s) : strlen(s);
        char l[64];
        size_t k = 0;
        for (size_t i = 0; i < n && k < sizeof l - 1; i++)
            if (s[i] != ' ' && s[i] != '\t' && s[i] != '\r') l[k++] = s[i];
        l[k] = 0;
        if (l[0] != '#' && !strncmp(l, "refresh_hz=", 11)) return !strcmp(l + 11, "60");
        s = e ? e + 1 : NULL;
    }
    return 0;
}

/* 1 = this autoload.txt text loads a payload with "unlockfps" in its name (lines starting with ! are waits) */
static inline int unlockfps_autoloaded(const char *s)
{
    while (s && *s) {
        const char *e = strchr(s, '\n');
        const size_t n = e ? (size_t)(e - s) : strlen(s);
        if (*s != '!' && *s != '#')
            for (size_t i = 0; i + 9 <= n; i++)
                if (!strncmp(s + i, "unlockfps", 9)) return 1;
        s = e ? e + 1 : NULL;
    }
    return 0;
}

/* a file's first 8 KiB as text ("" when missing) */
static inline const char *unlockfps_read(const char *path, char *b, size_t cap)
{
    b[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return b;
    const size_t n = fread(b, 1, cap - 1, f);
    b[n] = 0;
    fclose(f);
    return b;
}

/* 1 = unlockfps is set to a fixed 60 Hz; running = its process runs now */
static inline int unlockfps_risky(int running)
{
    static char b[8192];
    if (!unlockfps_fixed60(unlockfps_read(UNLOCKFPS_CFG, b, sizeof b))) return 0;
    return running || unlockfps_autoloaded(unlockfps_read(UNLOCKFPS_AUTOLOAD, b, sizeof b));
}

#define UNLOCKFPS_WARN "unlockfps is set to 60 Hz (refresh_hz=60), which crashes the console with VRR when GTA VI starts. " \
                       "Set refresh_hz=auto in " UNLOCKFPS_CFG
#endif
