/* A guest PINIT_ONCE_FN handed to InitOnceExecuteOnce — the kernel32
 * callback that stopped win08. KERNEL32 invokes the function pointer it
 * is given synchronously on first use, so an untranslated guest address
 * faults; through the host's callback thunk it runs lifted, exactly once,
 * and this prints "initonce ok".
 *
 * Run it like check_import_pointer.c: compile this file, lift it, link
 * the host against that lift, and run the host on the compiled exe. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

static long calls;

static BOOL CALLBACK init_once(PINIT_ONCE once, PVOID param, PVOID *context)
{
    (void)once;
    InterlockedIncrement(&calls);
    if (context) *context = param;
    return TRUE;
}

int main(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    void *ctx = NULL;
    int token = 42;
    BOOL a = InitOnceExecuteOnce(&once, init_once, &token, &ctx);
    void *ctx2 = NULL;
    BOOL b = InitOnceExecuteOnce(&once, init_once, &token, &ctx2);
    int ok = a && b && calls == 1 && ctx == &token && ctx2 == &token;
    printf("initonce %s (calls=%ld)\n", ok ? "ok" : "bad", calls);
    return ok ? 0 : 1;
}
