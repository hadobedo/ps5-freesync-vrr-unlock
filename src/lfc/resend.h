/* resend.h - vrr-on.elf sent again while it runs (lfcd.c: lfc_toggle_running). Pure logic, tests/hostresend.c.
 *
 * A second send turns LFC off, or back on. In the first minute it is nearly always an accident (the autoloader sends
 * it and then the player does, or it is in the autoloader's list twice), and LFC went off without anyone wanting it.
 * So a send that early changes nothing and only says so. */
#ifndef LFC_RESEND_H
#define LFC_RESEND_H

#define LFC_RESEND_S 60

/* age_s: seconds since the running payload started; < 0 when the clock went back (then the send counts, as before).
 * 1 = too early to be meant: change nothing */
static inline int lfc_resend_ignored(long age_s)
{
    return age_s >= 0 && age_s < LFC_RESEND_S;
}

#endif
