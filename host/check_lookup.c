/* Exercise the local translation table as data. No guest function is called.
 * Link in place of host.c against the objects for any completed local lift.
 * Imports here are invented sorted numbers. Do not load an image or library. */
#define main unused_host_entry
#include "host.c"
#undef main

#define REQUIRE(x) do { if (!(x)) { \
    fprintf(stderr, "lookup check failed at line %d: %s\n", __LINE__, #x); \
    return 1; } } while (0)

typedef void (*guest_fn_t)(CPU *);
static guest_fn_t reference(uint64_t target)
{
    uint32_t lo = 0, hi = recomp_dispatch_count;
    while (lo < hi) {
        uint32_t k = lo + (hi - lo) / 2;
        if (recomp_dispatch_table[k].va < target) lo = k + 1;
        else hi = k;
    }
    return lo < recomp_dispatch_count && recomp_dispatch_table[lo].va == target
        ? recomp_dispatch_table[lo].fn : NULL;
}

enum { QUERIES = 65536, REPEATS = 16 };
static uint64_t queries[QUERIES];
static volatile uintptr_t sink;

static void measure(const char *name, uint32_t span, int gaps)
{
    LARGE_INTEGER start, end, freq;
    uint32_t seed = 17;
    uintptr_t sum = 0;
    for (unsigned i = 0; i < QUERIES; ++i) {
        seed = seed * 1664525u + 1013904223u;
        uint32_t k = (uint32_t)(((uint64_t)seed * span) >> 32);
        queries[i] = recomp_dispatch_table[k].va + (gaps ? 1 : 0);
    }
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    for (unsigned j = 0; j < REPEATS; ++j) {
        for (unsigned i = 0; i < QUERIES; ++i) {
            uint32_t import;
            if (import_index_by_addr(queries[i], &import)) sum += import;
            else sum += (uintptr_t)find_fn(queries[i]);
        }
    }
    QueryPerformanceCounter(&end);
    sink = sum;
    printf("%s %.3f ns/query\n", name, 1e9 * (end.QuadPart - start.QuadPart)
           / freq.QuadPart / QUERIES / REPEATS);
}

int main(void)
{
    const uint32_t n = recomp_dispatch_count;
    uint32_t ix;
    const hle_import_t crt_tests[] = {
        {0, "vcruntime140.DLL", "memcpy"},
        {0, "api-ms-win-crt-heap-l1-1-0.dll", "free"},
        {0, "api-ms-win-crt-string-l1-1-0.dll", "_stricmp"},
        {0, "some_other.dll", "_stricmp"},
        {0, "some_other.dll", "memcpy"},
        {0, "VCRUNTIME140.dll", "_CxxThrowException"},
        {0, "VCRUNTIME140.dll", "memcpy_s"},
        {0, "VCRUNTIME140.dll", "free"},
        {0, "api-ms-win-crt-heap-l1-1-0.dll", "qsort"},
        {0, "ole32.dll", "CoCreateFreeThreadedMarshaler"}
    };
    for (unsigned j = 0; j < sizeof crt_tests / sizeof *crt_tests; ++j)
        REQUIRE(is_plain_crt(&crt_tests[j]) == (j < 3));
    MEMORY_BASIC_INFORMATION mbi;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    REQUIRE(!active_limit(0));
    t_stack = alloc_guest_stack(GUEST_STACK_BYTES);
    t_cbstack = alloc_guest_stack(CALLBACK_STACK_BYTES);
    REQUIRE(t_stack && t_cbstack);
    for (int k = 0; k < 2; ++k) {
        uintptr_t lo = (uintptr_t)(k ? t_cbstack : t_stack);
        uintptr_t hi = lo + (k ? CALLBACK_STACK_BYTES : GUEST_STACK_BYTES);
        if (!k) {
            uint64_t entry = thread_guest_stack_top() - ARG_BYTES - 8;
            REQUIRE((entry & 15) == 8 && entry + 8 + ARG_BYTES == hi);
        }
        REQUIRE(!active_limit(lo - 1) && !active_limit(hi));
        REQUIRE(swbh_stack_limit(lo) == lo && swbh_stack_limit(hi - 8) == lo);
        REQUIRE(VirtualQuery((const void *)(lo - 1), &mbi, sizeof mbi));
        REQUIRE(mbi.State == MEM_RESERVE && (uintptr_t)mbi.BaseAddress == lo - si.dwPageSize);
        REQUIRE(VirtualQuery((const void *)lo, &mbi, sizeof mbi));
        REQUIRE(mbi.State == MEM_COMMIT && mbi.RegionSize == hi - lo);
        REQUIRE(VirtualFree(mbi.AllocationBase, 0, MEM_RELEASE));
        if (k) t_cbstack = NULL; else t_stack = NULL;
    }
    MSG key = {0};
    key.message = WM_KEYDOWN;
    key.wParam = VK_RETURN;
    key.lParam = 1;
    REQUIRE(game_scan(&key) && key.lParam == 0x001c0001);
    REQUIRE(!game_scan(&key) && key.lParam == 0x001c0001);
    key.lParam = 0x01000001;
    REQUIRE(!game_scan(&key) && key.lParam == 0x01000001);
    key.lParam = 0x002a0001;
    REQUIRE(!game_scan(&key) && key.lParam == 0x002a0001);
    key.message = WM_KEYUP;
    key.lParam = (LPARAM)(int32_t)0xc0000001;
    REQUIRE(game_scan(&key) && key.lParam == (LPARAM)(int32_t)0xc01c0001);
    key.message = WM_CHAR;
    key.lParam = 1;
    REQUIRE(!game_scan(&key) && key.lParam == 1);
    key.message = WM_KEYDOWN;
    key.wParam = VK_PACKET;
    REQUIRE(!game_scan(&key) && key.lParam == 1);
    key.wParam = VK_DOWN;
    REQUIRE(!game_scan(&key) && key.lParam == 1);
    key.wParam = VK_SPACE;
    REQUIRE(game_scan(&key) && key.lParam == 0x00390001);
    REQUIRE(n > 0);
    REQUIRE(!import_index_by_addr(123, &ix));
    for (uint32_t i = 0; i < HLE_COUNT; ++i) {
        g_imports_by_addr[i].addr = UINT64_C(0x7ff000000000) + 64 * i;
        g_imports_by_addr[i].idx = HLE_COUNT - 1 - i;
    }
    g_imports_by_addr_n = HLE_COUNT;
    for (uint32_t i = 0; i < HLE_COUNT; ++i) {
        uint64_t p = g_imports_by_addr[i].addr;
        REQUIRE(import_index_by_addr(p, &ix) && ix == HLE_COUNT - 1 - i);
        REQUIRE(!import_index_by_addr(p - 1, &ix));
        REQUIRE(!import_index_by_addr(p + 1, &ix));
    }
    REQUIRE(!import_index_by_addr(0, &ix));
    REQUIRE(!import_index_by_addr(UINT64_MAX, &ix));
    for (uint32_t i = 0; i < n; ++i) {
        REQUIRE(!i || recomp_dispatch_table[i-1].va < recomp_dispatch_table[i].va);
        REQUIRE(find_fn(recomp_dispatch_table[i].va) == recomp_dispatch_table[i].fn);
    }
#ifdef SWBH_INDEXED_LOOKUP
    REQUIRE(init_dispatch_index());
#endif
    for (uint32_t i = 0; i < n; ++i) {
        uint64_t va = recomp_dispatch_table[i].va;
        REQUIRE(find_fn(va) == recomp_dispatch_table[i].fn);
        REQUIRE(find_fn(va-1) == reference(va-1));
        REQUIRE(find_fn(va+1) == reference(va+1));
        REQUIRE(find_fn(va ^ (UINT64_C(1)<<32)) == reference(va ^ (UINT64_C(1)<<32)));
    }
    REQUIRE(find_fn(0) == reference(0));
    REQUIRE(find_fn(UINT64_MAX) == reference(UINT64_MAX));
    printf("lookup ok entries=%u imports=%u\n", n, (unsigned)HLE_COUNT);
    measure("hot64", n > 64 ? 64 : n, 0);
    measure("uniform", n, 0);
    measure("adjacent", n, 1);
    return 0;
}
