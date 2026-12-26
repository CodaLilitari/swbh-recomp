/* Synthetic four-callback regression for the translated Windows host.
 *
 * Build both halves in an empty test directory outside any checkout.
 * Keep the test DLL there, away from the game and the regular host.
 *
 *   cl /nologo /LD /DTEST_CALLBACK_DLL check_file_callbacks.c /Fe:bink2w64.dll
 *   cl /nologo /Od check_file_callbacks.c bink2w64.lib /Fe:callbacks.exe
 *
 * Run callbacks.exe directly, then build a host for that fixture alone
 * and pass the absolute path to callbacks.exe as the host argument.
 * Both runs must print "file callbacks ok" and return zero.
 *
 * Only the import name and four pointer slots are under test. The mock
 * uses invented signatures and integer tokens. An additional test-only
 * import keeps the fixture from binding to a real media library.
 */
typedef int (*callback_t)(int);

#ifdef TEST_CALLBACK_DLL
__declspec(dllexport) int SyntheticFixtureId(void) { return 426; }

__declspec(dllexport) int BinkSetOSFileCallbacks(callback_t a, callback_t b,
                                               callback_t c, callback_t d)
{
    int mask = 0;
    if (a && a(10) == 11) mask |= 1;
    if (b && b(20) == 22) mask |= 2;
    if (c && c(30) == 33) mask |= 4;
    if (d && d(40) == 44) mask |= 8;
    return mask;
}
#else
#include <stdio.h>

__declspec(dllimport) int SyntheticFixtureId(void);
__declspec(dllimport) int BinkSetOSFileCallbacks(callback_t, callback_t,
                                               callback_t, callback_t);

static volatile unsigned order;
static int first(int x)  { order = order * 10 + 1; return x + 1; }
static int second(int x) { order = order * 10 + 2; return x + 2; }
static int third(int x)  { order = order * 10 + 3; return x + 3; }
static int fourth(int x) { order = order * 10 + 4; return x + 4; }

int main(void)
{
    if (SyntheticFixtureId() != 426) return 2;
    int mask = BinkSetOSFileCallbacks(first, second, third, fourth);
    int ok = mask == 15 && order == 1234;
    printf("file callbacks %s (mask=%d order=%u)\n", ok ? "ok" : "bad",
           mask, order);
    return ok ? 0 : 1;
}
#endif
