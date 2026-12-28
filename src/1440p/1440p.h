/* 1440p in the Resolution setting on firmware 3.00 to 4.51 (1440p.c), added by vrr-on.elf */
#pragma once
#include <sys/types.h>
#include "../find/find.h"
enum { RES1440_NO, RES1440_ON, RES1440_REBOOT, RES1440_SLEPT }; /* not added; added; the console needs a restart before a game
     * starts; not tried, because the console was in Rest Mode before */
int res1440_fw(uint16_t fw); /* 1 = firmware this is for */
/* the display service and its memory. Takes a few seconds; no game may be running */
int res1440_on(uint16_t fw, pid_t service, const vr_region *rg, int nr);
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2))); /* vrr.c: the log */
void say_sync(void);           /* vrr.c: the log goes to the drive now */
