/* Synthetic host table test. Compile this file instead of host.c and
 * link the usual bridge, EH and generated objects for a tiny test.
 * The host entry point is never called. Keys are invented integers and
 * returned handles are compared only, never dereferenced or invoked. */
#define main unused_host_entry
#include "host.c"
#undef main

enum { SERIAL = 1536, WORKERS = 4, BATCH = 256,
       TOTAL = SERIAL + (WORKERS + 1) * BATCH };
_Static_assert(TOTAL < THUNK_MAX, "leave space for an unpublished slot");

#define REQUIRE(test) do { if (!(test)) { \
    fprintf(stderr, "pool check failed at line %d: %s\n", __LINE__, #test); \
    return 1; } } while (0)

static HANDLE start_event;

static uint64_t key(unsigned n)
{
    return UINT64_C(0x100000000) + (uint64_t)n * 64;
}

static int round_trip(unsigned n)
{
    uint64_t handle = guest_thunk(key(n)), result = 0;
    return handle == guest_thunk(key(n)) &&
           thunk_guest_va(handle, &result) && result == key(n);
}

static DWORD WINAPI exercise(void *arg)
{
    unsigned id = *(const unsigned *)arg;
    REQUIRE(WaitForSingleObject(start_event, 10000) == WAIT_OBJECT_0);
    for (unsigned i = 0; i < BATCH; ++i) {
        REQUIRE(round_trip(SERIAL + i));                 /* shared new keys */
        REQUIRE(round_trip(SERIAL + (id + 1) * BATCH + i));
        REQUIRE(round_trip(i));                          /* published keys */
    }
    return 0;
}

int main(void)
{
    HANDLE threads[WORKERS];
    unsigned ids[WORKERS];
    uint64_t result = 0;
    uint8_t src[ARG_BYTES], dst[ARG_BYTES];
    uintptr_t low = (uintptr_t)src;
    memset(src, 0xad, sizeof src);
    REQUIRE(copy_callback_args(dst, low, low, low + ARG_BYTES));
    REQUIRE(!memcmp(src, dst, sizeof src));
    REQUIRE(copy_callback_args(dst, low, low, low + 0x280));
    for (size_t i = 0; i < sizeof dst; ++i) REQUIRE(dst[i] == (i < 0x280 ? 0xad : 0));
    REQUIRE(copy_callback_args(dst, low, low, low + 32));
    REQUIRE(!copy_callback_args(dst, low, low, low + 31));
    REQUIRE(!copy_callback_args(dst, low - 1, low, low + ARG_BYTES));
    REQUIRE(!copy_callback_args(dst, low + ARG_BYTES, low, low + ARG_BYTES));
    REQUIRE(stack_words(low - 8, src, sizeof src) == 0);
    REQUIRE(stack_words(low + ARG_BYTES - 8, src, sizeof src) == 1);
    REQUIRE(stack_words(low + ARG_BYTES, src, sizeof src) == 0);
    init_thunk_pool();
    const uint64_t base = (uintptr_t)g_thunk_pool;
    REQUIRE(!thunk_guest_va(base, &result));
    for (unsigned i = 0; i < SERIAL; ++i) {
        REQUIRE(round_trip(i));
        REQUIRE(guest_thunk(key(i)) == base + (uint64_t)i * THUNK_SIZE);
    }
    REQUIRE(g_nthunks == SERIAL);
    REQUIRE(!thunk_guest_va(base + SERIAL * THUNK_SIZE, &result));

    start_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    REQUIRE(start_event != NULL);
    for (unsigned i = 0; i < WORKERS; ++i) {
        ids[i] = i;
        threads[i] = CreateThread(NULL, 0, exercise, &ids[i], 0, NULL);
        REQUIRE(threads[i] != NULL);
    }
    REQUIRE(SetEvent(start_event));
    REQUIRE(WaitForMultipleObjects(WORKERS, threads, TRUE, 20000) == WAIT_OBJECT_0);
    for (unsigned i = 0; i < WORKERS; ++i) {
        DWORD code;
        REQUIRE(GetExitCodeThread(threads[i], &code) && code == 0);
        CloseHandle(threads[i]);
    }
    CloseHandle(start_event);
    REQUIRE(g_nthunks == TOTAL);
    for (unsigned i = 0; i < TOTAL; ++i) {
        uint64_t handle = base + (uint64_t)i * THUNK_SIZE;
        REQUIRE(thunk_guest_va(handle, &result));
        REQUIRE(guest_thunk(result) == handle);
        REQUIRE(!thunk_guest_va(handle + 1, &result));
        REQUIRE(!thunk_guest_va(handle + THUNK_SIZE - 1, &result));
    }
    for (unsigned i = 0; i < TOTAL; ++i) REQUIRE(round_trip(i));
    REQUIRE(g_nthunks == TOTAL);
    REQUIRE(!thunk_guest_va(base + TOTAL * THUNK_SIZE, &result));
    REQUIRE(!thunk_guest_va(base + (THUNK_MAX - 1) * THUNK_SIZE, &result));
    REQUIRE(!thunk_guest_va(base + THUNK_MAX * THUNK_SIZE, &result));
    REQUIRE(!thunk_guest_va(base - THUNK_SIZE, &result));
    REQUIRE(!thunk_guest_va((uintptr_t)&result, &result));
    REQUIRE(!thunk_guest_va(0, &result));
    printf("pool ok (distinct=%d serial=%d workers=%d shared=%d)\n",
           TOTAL, SERIAL, WORKERS, BATCH);
    return 0;
}
