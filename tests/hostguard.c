/* when LFC may write the display's range (src/lfc/modeguard.h), on made-up readings. cc tests/hostguard.c && ./a.out */
#include <stdio.h>
#include "../src/lfc/modeguard.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    const lfc_mode_t m120 = {4400, 1125, 0x103}, m60 = {4400, 2250, 0x103}, off = {4400, 1125, 0x100};
    /* same mode, the range as left: write */
    CHECK(lfc_may_write(m120, m120, 1125, 2800, 1125, 2800));
    /* the mode changed (120 -> 60 Hz, a game closing): never */
    CHECK(!lfc_may_write(m120, m60, 1125, 2800, 1125, 2800));
    /* VRR switched off by the system: never */
    CHECK(!lfc_may_write(m120, off, 1125, 2800, 1125, 2800));
    /* someone else's range: never */
    CHECK(!lfc_may_write(m120, m120, 1125, 2700, 1125, 2800));
    /* the end of a game: only LFC's own lock, untouched, in the same mode, is undone */
    CHECK(lfc_restore_at_end(1, 1125, 2600, m120, m120, 1125, 2600));
    CHECK(!lfc_restore_at_end(0, 1125, 0, m120, m120, 1125, 2800));     /* LFC off: nothing to undo */
    CHECK(!lfc_restore_at_end(1, 1125, 2600, m120, m60, 1125, 2600));   /* the mode changed under it */
    CHECK(!lfc_restore_at_end(1, 1125, 2600, m120, m120, 2250, 2250));  /* the system wrote its own */
    /* FGNG: hold while its game starts */
    CHECK(fgng_hold(1, 0) && fgng_hold(1, 44.9) && !fgng_hold(1, 45) && !fgng_hold(0, 3) && !fgng_hold(1, -1));
    printf("modeguard: %s\n", fails ? "FAILED" : "passed");
    return fails != 0;
}
