/* An imported function pointer read as a value, then handed to a native
 * API that calls it - the second-window-class pattern that stopped win04,
 * without any game code. Under a sentinel IAT the native CallWindowProcW
 * tries to execute the sentinel; with real export addresses in the slots
 * it reaches the real DefWindowProcW and this prints "import-pointer ok".
 *
 * Run it the same way as the EH probe: compile this file, disassemble and
 * lift it with the toolkit, link the host against that lift, and run the
 * host on the compiled exe. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

static WNDPROC saved_proc;

int main(void)
{
    LRESULT r;
    saved_proc = DefWindowProcW;             /* reads the IAT slot as data */
    r = CallWindowProcW(saved_proc, NULL, WM_NULL, 0, 0);
    printf("import-pointer %s\n", r == 0 ? "ok" : "bad");
    return r != 0;
}
