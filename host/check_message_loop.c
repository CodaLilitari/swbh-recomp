/* Message-only Windows test. No visible window, real input, game or SDK.
 * Alternate changes and nested queries on the same thread. The local array
 * must survive re-entry into the translated window procedure. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

enum { STEP = WM_APP + 3, QUERY = WM_APP + 4, ROUNDS = 1024 };
static unsigned selected, steps, queries, failures;

static LRESULT CALLBACK receive(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == QUERY) {
        ++queries;
        return (LRESULT)(selected + w + (unsigned)l);
    }
    if (msg == STEP) {
        volatile unsigned local[32];
        for (unsigned i = 0; i < 32; ++i) local[i] = steps + i;
        selected = (selected + (unsigned)w) % 7;
        LRESULT got = SendMessageW(hwnd, QUERY, steps, 17);
        if (got != (LRESULT)(selected + steps + 17)) ++failures;
        for (unsigned i = 0; i < 32; ++i)
            if (local[i] != steps + i) ++failures;
        ++steps;
        return selected;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

int main(void)
{
    WNDCLASSEXW wc = { 0 };
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = receive;
    wc.lpszClassName = L"SWBHMessageTest";
    wc.hInstance = GetModuleHandleW(NULL);
    if (!RegisterClassExW(&wc)) return 2;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
                                 HWND_MESSAGE, NULL, wc.hInstance, NULL);
    if (!hwnd) return 3;
    unsigned expected = 0;
    int pause = GetEnvironmentVariableW(L"SWBH_CHECK_DELAY", NULL, 0) != 0;
    for (unsigned i = 0; i < ROUNDS; ++i) {
        MSG msg;
        /* By round three all first-use notices have already fired. */
        if (pause && i == 2) Sleep(2100);
        unsigned step = i % 3 == 0 ? 6 : 1;
        expected = (expected + step) % 7;
        if (!PostMessageW(hwnd, STEP, step, 0)) return 4;
        if (i == 0) {
            if (GetMessageW(&msg, hwnd, STEP, STEP) <= 0) return 5;
        } else if (!PeekMessageW(&msg, hwnd, STEP, STEP, PM_REMOVE)) return 5;
        if (DispatchMessageW(&msg) != (LRESULT)expected) ++failures;
    }
    if (!DestroyWindow(hwnd) || !UnregisterClassW(wc.lpszClassName, wc.hInstance)) return 6;
    int ok = steps == ROUNDS && queries == ROUNDS && !failures && selected == expected;
    printf("message loop %s (steps=%u nested=%u failures=%u selected=%u)\n",
           ok ? "ok" : "bad", steps, queries, failures, selected);
    return !ok;
}
