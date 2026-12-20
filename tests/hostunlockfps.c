/* host test of src/lfc/unlockfps.h */
#include "../src/lfc/unlockfps.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main(void)
{
    CHECK(unlockfps_fixed60("# refresh_hz: auto=...\nfps=40\nrefresh_hz=60\noutput_res=0\n"));
    CHECK(unlockfps_fixed60("refresh_hz = 60\r\n"));
    CHECK(!unlockfps_fixed60("fps=40\nrefresh_hz=auto\n"));
    CHECK(!unlockfps_fixed60("refresh_hz=120\n"));
    CHECK(!unlockfps_fixed60("# refresh_hz=60\n"));
    CHECK(!unlockfps_fixed60(""));
    CHECK(unlockfps_autoloaded("local/vi-patch\n!1000\nlocal/gtavi.unlockfps\n"));
    CHECK(!unlockfps_autoloaded("local/vi-patch\n!1000\nlocal/vrr-on\n"));
    CHECK(!unlockfps_autoloaded("#local/gtavi.unlockfps\n"));
    printf("unlockfps: %s\n", fails ? "FAILED" : "passed");
    return fails != 0;
}
