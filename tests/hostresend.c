/* host test for src/lfc/resend.h: which second send of vrr-on.elf turns LFC off or on */
#include <stdio.h>
#include "../src/lfc/resend.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

int main(void)
{
    CHECK(lfc_resend_ignored(0), "sent twice in the same second: ignored");
    CHECK(lfc_resend_ignored(59), "59 s after the start: ignored");
    CHECK(!lfc_resend_ignored(60), "a minute after the start: turns LFC off or on");
    CHECK(!lfc_resend_ignored(7200), "two hours in: turns LFC off or on");
    CHECK(!lfc_resend_ignored(-5), "the clock went back: counts, as before");
    printf(fails ? "FAIL\n" : "PASS\n");
    return fails != 0;
}
