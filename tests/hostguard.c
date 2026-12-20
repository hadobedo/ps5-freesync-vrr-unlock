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
    /* someone else's range: never (MIN or MAX) */
    CHECK(!lfc_may_write(m120, m120, 1125, 2700, 1125, 2800));
    CHECK(!lfc_may_write(m120, m120, 1400, 1400, 1300, 1400));
    /* the even lock as left (MIN = MAX): write */
    CHECK(lfc_may_write(m120, m120, 1400, 1400, 1400, 1400));
    printf("modeguard: %s\n", fails ? "FAILED" : "passed");
    return fails != 0;
}
