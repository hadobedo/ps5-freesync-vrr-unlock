/* 1440p in the Resolution setting on firmware 4.51 (1440p.c), added by vrr-on.elf */
#pragma once
#include <sys/types.h>
#define RES1440_FW 0x0451
enum { RES1440_NO, RES1440_ON, RES1440_REBOOT }; /* not added; added; the console needs a restart before a game starts */
int res1440_on(pid_t service); /* takes a few seconds; no game may be running */
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2))); /* vrr.c: the log */
void say_sync(void);           /* vrr.c: the log goes to the drive now */
