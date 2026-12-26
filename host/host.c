/*
 * host.c - run Star Wars: Bounty Hunter (2024) from lifted code.
 *
 * Maps the player's own TangoPC.exe as data at 0x140000000 (not executable:
 * the original bytes cannot run, so anything that runs is the lift), fills
 * the IAT with the real export addresses, and starts the lifted entry
 * point. Real addresses matter: guest code also reads slots as data (a
 * WNDCLASS initialized with the imported DefWindowProcW is the win04
 * example), and a sentinel there would be executed by USER32. Calls made
 * by lifted code still arrive here, because dispatch recognises those
 * addresses and routes them through the HLE layer in this file. Imports
 * cross to the real DLLs through bridge.asm; callbacks and guest threads
 * cross back through generated thunks. Steam is the real Steam: the game
 * calls SteamAPI_RestartAppIfNecessary/SteamAPI_Init itself, with
 * steam_appid.txt beside the host, exactly as Valve documents for
 * development. Nothing here patches or stubs an ownership check.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifdef SWBH_STANDALONE_SHA256
#include <bcrypt.h>
#endif
#include <knownfolders.h>
#include <combaseapi.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uuid.lib")
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "eh64.h"

_Static_assert(offsetof(CPU, rsp) == 32, "CPU rsp offset (bridge.asm)");
_Static_assert(offsetof(CPU, r15) == 120, "CPU r15 offset (bridge.asm)");
_Static_assert(offsetof(CPU, xmm) == 184, "CPU xmm offset (bridge.asm)");
_Static_assert(sizeof(callback_regs_t) == 160, "callback_regs_t size (bridge.asm)");

int64_t  g_image_delta = 0;
uint64_t g_guest_base, g_guest_size, g_guest_entry, g_text_lo, g_text_hi;
FILE    *g_log;
int      g_trace_hle;
wchar_t  g_exe_path[520];
static wchar_t g_exe_dir[520];
static wchar_t g_test_docs[MAX_PATH];
static uint64_t g_import_addr[HLE_COUNT];   /* resolved native addresses */
typedef struct { uint64_t addr; uint32_t idx; } import_by_addr_t;
static import_by_addr_t g_imports_by_addr[HLE_COUNT];
static uint32_t g_imports_by_addr_n;
static uint8_t *g_image;                    /* == g_guest_base */

extern uint64_t es3_eh_image_base;
extern int      g_eh_trace;

void host_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    if (g_log) { va_end(ap); va_start(ap, fmt); vfprintf(g_log, fmt, ap); fflush(g_log); }
    va_end(ap);
    fflush(stderr);
}

void host_fail(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    host_log("[host] FATAL: %s\n", buf);
    ExitProcess(2);
}

void host_todo(CPU *c, uint64_t va, const char *text)
{
    host_log("[todo] at %#llx: %s\n", (unsigned long long)va, text);
    host_log("[todo] rip=%#llx rsp=%#llx rax=%#llx rcx=%#llx rdx=%#llx r8=%#llx r9=%#llx\n",
             (unsigned long long)c->rip, (unsigned long long)c->rsp,
             (unsigned long long)c->rax, (unsigned long long)c->rcx,
             (unsigned long long)c->rdx, (unsigned long long)c->r8,
             (unsigned long long)c->r9);
    ExitProcess(3);
}

/* ---- per-thread guest state --------------------------------------------- */
/* Match bridge.asm COPY_BYTES. Reserve this outgoing area even for
 * a top-level guest with no caller above its return address. */
enum { ARG_BYTES = 0x400 };
#define GUEST_STACK_BYTES (8u << 20)
#define CALLBACK_STACK_BYTES (8u << 20)
static __declspec(thread) CPU *t_cpu;
static __declspec(thread) uint8_t *t_stack;
static __declspec(thread) uint8_t *t_cbstack;
static __declspec(thread) int t_depth;
void host_tls_thread_init(CPU *c);

int  es3_cs_depth_get(void) { return t_depth; }
void es3_cs_depth_set(int d) { t_depth = d; }

/* Win64 __chkstk reads GS:[0x10]. The native stack and the two lifted
 * stacks are independent. Each lifted stack is committed up front, with
 * a reserved page immediately below it for over-limit page probes. */
static uint8_t *alloc_guest_stack(size_t bytes)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uint8_t *p = VirtualAlloc(NULL, bytes + si.dwPageSize, MEM_RESERVE, PAGE_NOACCESS);
    if (!p) return NULL;
    uint8_t *stack = VirtualAlloc(p + si.dwPageSize, bytes, MEM_COMMIT, PAGE_READWRITE);
    if (!stack) VirtualFree(p, 0, MEM_RELEASE);
    return stack;
}

static uint64_t active_limit(uint64_t sp)
{
    uint64_t main_base = (uintptr_t)t_stack;
    uint64_t cb_base = (uintptr_t)t_cbstack;
    if (main_base && sp - main_base < GUEST_STACK_BYTES) return main_base;
    if (cb_base && sp - cb_base < CALLBACK_STACK_BYTES) return cb_base;
    return 0;
}

uint64_t swbh_stack_limit(uint64_t sp)
{
    uint64_t lo = active_limit(sp);
    if (!lo) host_fail("stack probe outside guest stacks at %#llx", sp);
    return lo;
}

CPU *thread_cpu(void)
{
    if (!t_cpu) {
        t_cpu = (CPU *)calloc(1, sizeof(CPU));
        t_stack = alloc_guest_stack(GUEST_STACK_BYTES);
        t_cbstack = alloc_guest_stack(CALLBACK_STACK_BYTES);
        if (!t_cpu || !t_stack || !t_cbstack) host_fail("out of memory (guest cpu/stack)");
        t_cpu->mxcsr = 0x1F80;
        t_cpu->rsp = thread_guest_stack_top() - ARG_BYTES - 8;
        *(uint64_t *)(uintptr_t)t_cpu->rsp = 0;
        host_tls_thread_init(t_cpu);
    }
    return t_cpu;
}

uint64_t thread_guest_stack_top(void)
{
    if (!t_stack) (void)thread_cpu();
    return (uint64_t)(uintptr_t)(t_stack + GUEST_STACK_BYTES) & ~(uint64_t)15;
}

/* ---- dispatch ------------------------------------------------------------ */
/* Build once before any guest thread starts. Each bucket stores a one-based
 * row number, never a function pointer. An empty bucket ends the search.
 * The generated table stays authoritative for the entire 64-bit address. */
#define SWBH_INDEXED_LOOKUP 1
static uint32_t *dispatch_rows;
static uint32_t dispatch_mask;

static uint32_t dispatch_bucket(uint64_t va, uint32_t mask)
{
    /* Most entries are aligned. Fold high bits down before masking. */
    uint32_t x = (uint32_t)(va ^ (va >> 32));
    x *= UINT32_C(2654435761);
    return (x ^ (x >> 16)) & mask;
}

static int init_dispatch_index(void)
{
    const uint32_t n = recomp_dispatch_count;
    uint32_t capacity = 2;
    if (dispatch_rows) return 1;
    if (!n || n > (UINT32_C(1) << 30)) return 0;
    while (capacity < 2u * n) capacity <<= 1;
    const uint32_t mask = capacity - 1;
    uint32_t *rows = calloc(capacity, sizeof *rows);
    if (!rows) return 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint64_t va = recomp_dispatch_table[i].va;
        if (i && recomp_dispatch_table[i - 1].va >= va) {
            free(rows);
            return 0;
        }
        uint32_t slot = dispatch_bucket(va, mask);
        while (rows[slot]) slot = (slot + 1) & mask;
        rows[slot] = i + 1;
    }
    dispatch_mask = mask;
    dispatch_rows = rows;
    return 1;
}

static void (*find_fn(uint64_t va))(CPU *)
{
    if (dispatch_rows) {
        uint32_t slot = dispatch_bucket(va, dispatch_mask);
        for (;;) {
            uint32_t row = dispatch_rows[slot];
            if (!row) return NULL;
            const recomp_entry_t *entry = &recomp_dispatch_table[row - 1];
            if (entry->va == va) return entry->fn;
            slot = (slot + 1) & dispatch_mask;
        }
    }
    /* The original binary search still works if the allocation failed. */
    uint32_t lo = 0, hi = recomp_dispatch_count;
    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;
        if (recomp_dispatch_table[m].va < va) lo = m + 1;
        else if (recomp_dispatch_table[m].va > va) hi = m;
        else return recomp_dispatch_table[m].fn;
    }
    return NULL;
}

static int is_guest_code(uint64_t va) { return va >= g_text_lo && va < g_text_hi; }

static int import_index_by_addr(uint64_t target, uint32_t *out)
{
    uint32_t lo = 0, hi = g_imports_by_addr_n;
    if (!target || !hi || target < g_imports_by_addr[0].addr ||
        target > g_imports_by_addr[hi - 1].addr) return 0;
    while (lo < hi) {
        uint32_t m = lo + (hi - lo) / 2;
        if (g_imports_by_addr[m].addr < target) lo = m + 1;
        else if (g_imports_by_addr[m].addr > target) hi = m;
        else { *out = g_imports_by_addr[m].idx; return 1; }
    }
    return 0;
}

static void dispatch_impl(CPU *c, uint64_t target);

void run_guest(CPU *c, uint64_t va)
{
    void (*fn)(CPU *) = find_fn(va);
    if (!fn) host_fail("run_guest: no lifted function at %#llx", (unsigned long long)va);
    t_depth++;
    fn(c);
    t_depth--;
}

void dispatch(CPU *c, uint64_t target) { dispatch_impl(c, target); }
void dispatch_jmp(CPU *c, uint64_t target) { dispatch_impl(c, target); }

/* ---- callback thunks (native -> lifted) ---------------------------------- */
/* win12 registered more than 1024 distinct methods during startup.
 * Keep addresses stable and reject unrelated targets in constant time. */
#define THUNK_MAX 8192
#define THUNK_SIZE 32
static uint8_t *g_thunk_pool;
static struct { uint64_t va, addr; } g_thunks[THUNK_MAX];
static int g_nthunks;
static CRITICAL_SECTION g_thunk_lock;
/* Called once on the main thread before resolving imports or running the lift. */
static void init_thunk_pool(void)
{
    InitializeCriticalSection(&g_thunk_lock);
    g_thunk_pool = (uint8_t *)VirtualAlloc(NULL, THUNK_MAX * THUNK_SIZE,
                                           MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_thunk_pool) host_fail("cannot allocate callback thunk pool");
}

uint64_t guest_thunk(uint64_t va)
{
    uint64_t result;
    int i;
    EnterCriticalSection(&g_thunk_lock);
    for (i = 0; i < g_nthunks; i++)
        if (g_thunks[i].va == va) { LeaveCriticalSection(&g_thunk_lock); return g_thunks[i].addr; }
    if (g_nthunks >= THUNK_MAX) host_fail("callback thunk pool exhausted (%d)", THUNK_MAX);
    {
        uint8_t *s = g_thunk_pool + g_nthunks * THUNK_SIZE;
        uint64_t bridge = (uint64_t)(uintptr_t)callback_bridge;
        s[0] = 0x49; s[1] = 0xBA; memcpy(s + 2, &va, 8);        /* mov r10, va */
        s[10] = 0x48; s[11] = 0xB8; memcpy(s + 12, &bridge, 8); /* mov rax, bridge */
        s[20] = 0xFF; s[21] = 0xE0;                             /* jmp rax */
        g_thunks[g_nthunks].va = va;
        g_thunks[g_nthunks].addr = (uint64_t)(uintptr_t)s;
        result = g_thunks[g_nthunks].addr;
        g_nthunks++;
        if (g_nthunks % 1024 == 0)
            host_log("[host] %d distinct callbacks registered\n", g_nthunks);
    }
    LeaveCriticalSection(&g_thunk_lock);
    return result;
}

int thunk_guest_va(uint64_t addr, uint64_t *out)
{
    uint64_t offset = addr - (uint64_t)(uintptr_t)g_thunk_pool;
    int i, found;
    if (offset >= THUNK_MAX * THUNK_SIZE || offset % THUNK_SIZE != 0) return 0;
    i = (int)(offset / THUNK_SIZE);
    EnterCriticalSection(&g_thunk_lock);
    found = i < g_nthunks;
    if (found) *out = g_thunks[i].va;
    LeaveCriticalSection(&g_thunk_lock);
    return found;
}

/* A native callback near the base of a new thread can have less than
 * the usual 1 KiB available above its return address. The excess is
 * unused by that caller. Never fetch it from a neighbouring page. */

static int copy_callback_args(void *dst, uintptr_t src, uintptr_t low, uintptr_t high)
{
    if (src < low || src >= high || high - src < 32) return 0;
    size_t bytes = high - src;
    if (bytes > ARG_BYTES) bytes = ARG_BYTES;
    memcpy(dst, (const void *)src, bytes);
    if (bytes < ARG_BYTES) memset((uint8_t *)dst + bytes, 0, ARG_BYTES - bytes);
    return 1;
}

uint64_t invoke_guest_callback(callback_regs_t *r)
{
    CPU *c = thread_cpu();
    CPU save = *c;
    uint64_t result;
    memcpy(c, r->gpr, 16 * 8);
    memcpy(&c->xmm[0], r->xmm0, 16);
    /* Allocate this callback below any callback already active on this
     * thread. Resetting to the same top for every callback would copy the
     * new argument area over the earlier callback's live guest frames when
     * a native callee (Steam, USER32, a CRT helper, ...) calls back again.
     * The saved rsp marks that earlier stack's current low-water point;
     * reserve the new argument area below it, like an ordinary stack. */
    {
        uintptr_t base = (uintptr_t)t_cbstack;
        uintptr_t limit = base + CALLBACK_STACK_BYTES;
        uintptr_t top = limit & ~(uintptr_t)15;
        if (save.rsp > (uint64_t)base && save.rsp < (uint64_t)limit) {
            if (save.rsp <= (uint64_t)base + 0x400)
                host_fail("guest callback stack exhausted at rsp %#llx",
                          (unsigned long long)save.rsp);
            top = (uintptr_t)(save.rsp - 0x400) & ~(uintptr_t)15;
        }
        if (top < base + 0x10400)
            host_fail("guest callback stack exhausted below %#llx",
                      (unsigned long long)save.rsp);
        ULONG_PTR low, high;
        GetCurrentThreadStackLimits(&low, &high);
        if (!copy_callback_args((void *)(top - ARG_BYTES), (uintptr_t)r->orig_rsp + 8, low, high))
            host_fail("callback arguments outside the current stack");
        c->rsp = (uint64_t)(top - ARG_BYTES) - 8;
        *(uint64_t *)(uintptr_t)c->rsp = 0;
    }
    run_guest(c, r->guest_va);
    memcpy(r->xmm0, &c->xmm[0], 16);
    result = c->rax;
    *c = save;
    return result;
}

/* ---- guest threads -------------------------------------------------------- */
typedef struct { uint64_t va, param; } thread_ctx_t;

static DWORD WINAPI guest_thread_entry(void *p)
{
    thread_ctx_t ctx = *(thread_ctx_t *)p;
    CPU *c;
    free(p);
    c = thread_cpu();
    c->rcx = ctx.param;
    run_guest(c, ctx.va);
    return (DWORD)c->rax;
}

static uint64_t spawn_guest_thread(CPU *c, uint64_t va, uint64_t param,
                                   uint32_t stack_sz, uint32_t flags, uint64_t tid_ptr)
{
    thread_ctx_t *ctx = (thread_ctx_t *)malloc(sizeof *ctx);
    HANDLE h;
    DWORD tid = 0;
    if (!ctx) return 0;
    ctx->va = va; ctx->param = param;
    h = CreateThread(NULL, stack_sz, guest_thread_entry, ctx, flags, &tid);
    if (h && tid_ptr) *(uint32_t *)(uintptr_t)tid_ptr = tid;
    (void)c;
    return (uint64_t)(uintptr_t)h;
}

/* ---- HLE: the import boundary -------------------------------------------- */
static uint64_t stack_arg(CPU *c, int i)   /* i-th argument (4 = fifth) */
{
    return *(uint64_t *)(uintptr_t)(c->rsp + 8 + 8 * i);
}

static void hle_ret(CPU *c, uint64_t v) { c->rax = v; c->rsp += 8; }

/* A guest-implemented COM/WinRT object is just a pointer to a vtable of
 * guest addresses. When such an object is handed to native code, the
 * native side calls those entries directly and faults on the first one
 * (win05: a Windows Runtime activation factory AddRef-ing the static event
 * handler objects SDL registers). Rewriting the vtable entries in place
 * with the ordinary callback thunks fixes both directions at once: native
 * callers reach the thunks, and lifted callers through the same vtable are
 * routed back to the original guest functions by dispatch, because it
 * recognises thunk addresses. The object pointer itself never changes, so
 * identity and layout (including the refcount beside the vtable pointer)
 * stay exactly as the guest made them.
 *
 * Detection is deliberately conservative: the candidate qword must be
 * safely readable, its vtable must sit in the guest image outside the
 * text, and at least three leading entries must be guest code (or thunks
 * we already installed, which is how an already bridged vtable reads).
 * Only whole leading runs of code pointers are rewritten. The object
 * itself may sit anywhere readable - win06 added the heap case, where SDL
 * allocates its text-services sink objects with calloc and hands them to
 * AdviseSink - because requiring the vtable to be a guest-image table of
 * guest code pointers is what keeps arbitrary argument values out. */
static int in_guest_image(uint64_t va)
{
    return va >= g_guest_base && va < g_guest_base + g_guest_size;
}

static int read_candidate_qword(uint64_t addr, uint64_t *out)
{
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t end;
    if (addr < 0x10000ull || addr > 0x7FFFFFFFFFFFull) return 0;
    if (in_guest_image(addr) ||
        (t_stack && addr >= (uint64_t)(uintptr_t)t_stack &&
         addr + 8 <= (uint64_t)(uintptr_t)(t_stack + GUEST_STACK_BYTES)) ||
        (t_cbstack && addr >= (uint64_t)(uintptr_t)t_cbstack &&
         addr + 8 <= (uint64_t)(uintptr_t)(t_cbstack + CALLBACK_STACK_BYTES))) {
        *out = *(uint64_t *)(uintptr_t)addr;
        return 1;
    }
    if (!VirtualQuery((const void *)(uintptr_t)addr, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
    if (!(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                         PAGE_EXECUTE_WRITECOPY))) return 0;
    end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    if ((uintptr_t)addr + 8 < (uintptr_t)addr || (uintptr_t)addr + 8 > end) return 0;
    *out = *(uint64_t *)(uintptr_t)addr;
    return 1;
}

static int maybe_bridge_guest_vtable(uint64_t obj)
{
    uint64_t vtbl, dummy;
    uint32_t n = 0, i;
    int needs = 0;
    if (!obj || is_guest_code(obj)) return 0;
    if (!read_candidate_qword(obj, &vtbl)) return 0;
    if (!in_guest_image(vtbl) || is_guest_code(vtbl)) return 0;
    while (n < 128) {
        uint64_t e = *(uint64_t *)(uintptr_t)(vtbl + 8 * n);
        if (is_guest_code(e)) { needs = 1; n++; }
        else if (thunk_guest_va(e, &dummy)) n++;
        else break;
    }
    if (n < 3 || !needs) return 0;
    for (i = 0; i < n; i++) {
        uint64_t *slot = (uint64_t *)(uintptr_t)(vtbl + 8 * i);
        if (is_guest_code(*slot)) *slot = guest_thunk(*slot);
    }
    host_log("[com] bridged guest vtable at %#llx (%lu entries) for object %#llx\n",
             (unsigned long long)vtbl, (unsigned long)n,
             (unsigned long long)obj);
    return 1;
}

static void bridge_guest_vtable_args(CPU *c)
{
    int i;
    maybe_bridge_guest_vtable(c->rcx);
    maybe_bridge_guest_vtable(c->rdx);
    maybe_bridge_guest_vtable(c->r8);
    maybe_bridge_guest_vtable(c->r9);
    for (i = 4; i < 12; i++)
        maybe_bridge_guest_vtable(stack_arg(c, i));
}

static int name_is(const hle_import_t *im, const char *dll, const char *fn)
{
    return _stricmp(im->dll, dll) == 0 && strcmp(im->name, fn) == 0;
}

static uint64_t guest_export(const char *name, uint64_t ordinal, int by_ord);
static uint32_t g_pdata_rva, g_pdata_n;
static CRITICAL_SECTION g_steam_context_lock;

/* Count entries into the three message APIs actually imported by the
 * Windows build. No message data, keyboard input or window handles. */
enum { PUMP_NONE, PUMP_PEEK, PUMP_GET, PUMP_DISPATCH };
static uint8_t pump_kind[HLE_COUNT];
static uint8_t game_msg[HLE_COUNT];
/* Optional compatibility for keyboards that supply a virtual key but no
 * scan code. Fill only the scan field of a game control already delivered
 * to this guest. Leave extended keys, text, repeats and key-up flags intact.
 * No event is created or sent. */
static int game_scan(MSG *m)
{
    if (!m || (m->message != WM_KEYDOWN && m->message != WM_KEYUP) ||
        (m->lParam & 0x01ff0000)) return 0;
    switch (m->wParam) {
    case VK_RETURN: case VK_ESCAPE: case VK_SPACE: case VK_TAB:
    case 'W': case 'A': case 'S': case 'D': case 'E': case 'Q':
    case 'F': case 'R': case 'C': case 'X': case 'Z': break;
    default: return 0;
    }
    UINT sc = MapVirtualKeyW((UINT)m->wParam, MAPVK_VK_TO_VSC);
    if (!sc || sc >= 0x80) return 0;
    m->lParam |= (LPARAM)sc << 16;
    return 1;
}

/* These imports take bytes, allocation pointers or scalar arguments, never
 * guest COM objects or callback descriptors. Avoid probing twelve unrelated
 * register/stack values and querying their pages for every copy or free.
 * Classify once, by both DLL and exact export. Unknown signatures still go
 * through the full bridge, as do native methods obtained at runtime. */
static uint8_t plain_crt[HLE_COUNT];
static int is_plain_crt(const hle_import_t *im)
{
    const char *fn = im->name;
    if (!_stricmp(im->dll, "VCRUNTIME140.dll"))
        return !strcmp(fn, "memcpy") || !strcmp(fn, "memmove") ||
               !strcmp(fn, "memset") || !strcmp(fn, "memcmp");
    if (!_stricmp(im->dll, "api-ms-win-crt-string-l1-1-0.dll"))
        return !strcmp(fn, "_stricmp") || !strcmp(fn, "_strnicmp") ||
               !strcmp(fn, "strcmp") || !strcmp(fn, "strncmp");
    if (!_stricmp(im->dll, "api-ms-win-crt-heap-l1-1-0.dll"))
        return !strcmp(fn, "free") || !strcmp(fn, "malloc") ||
               !strcmp(fn, "calloc") || !strcmp(fn, "realloc") ||
               !strcmp(fn, "_aligned_malloc") || !strcmp(fn, "_aligned_free");
    return 0;
}
static ULONGLONG pump_start;
static __declspec(thread) struct {
    uint64_t count[4];
    ULONGLONG previous, reported;
} pump;

static void trace_pump(unsigned kind, const char *name)
{
    DWORD saved_error = GetLastError();
    ULONGLONG now = GetTickCount64();
    ULONGLONG gap = pump.previous ? now - pump.previous : 0;
    pump.previous = now;
    ++pump.count[kind];
    if (pump.count[kind] == 1 || now - pump.reported >= 5000 || gap >= 2000) {
        pump.reported = now;
        host_log("[pump] ms=%llu tid=%lu entering=%s gap_ms=%llu peek=%llu get=%llu dispatch=%llu\n",
                 now - pump_start, GetCurrentThreadId(), name, gap,
                 pump.count[PUMP_PEEK], pump.count[PUMP_GET], pump.count[PUMP_DISPATCH]);
    }
    SetLastError(saved_error);
}

static void hle_call(CPU *c, uint32_t idx)
{
    const hle_import_t *im = &recomp_imports[idx];
    uint64_t target = g_import_addr[idx];
    MSG *key_msg = game_msg[idx] ? (MSG *)(uintptr_t)c->rcx : NULL;
    uint8_t wndclass_buf[80];
    uint64_t sound_info[28];  /* FMOD 2.02 Win64, call-local descriptor */
    if (pump_kind[idx]) trace_pump(pump_kind[idx], im->name);
    if (g_trace_hle)
        host_log("[hle] %s!%s rcx=%#llx rdx=%#llx r8=%#llx r9=%#llx ret=%#llx\n",
                 im->dll, im->name, (unsigned long long)c->rcx,
                 (unsigned long long)c->rdx, (unsigned long long)c->r8,
                 (unsigned long long)c->r9,
                 (unsigned long long)*(uint64_t *)(uintptr_t)c->rsp);
    if (plain_crt[idx] && target) goto native_call;
    /* Opt-in local test profile. Only the translated program's request for
     * the current user's Documents folder is redirected. The caller owns
     * this string and releases it with CoTaskMemFree. */
    if (g_test_docs[0] && name_is(im, "SHELL32.dll", "SHGetKnownFolderPath")
        && c->rcx && !c->r8 && c->r9 &&
        !memcmp((const void *)(uintptr_t)c->rcx, &FOLDERID_Documents, sizeof(GUID))) {
        size_t bytes = (wcslen(g_test_docs) + 1) * sizeof(wchar_t);
        wchar_t **path = (wchar_t **)(uintptr_t)c->r9;
        *path = CoTaskMemAlloc(bytes);
        if (!*path) host_fail("no memory for test profile");
        memcpy(*path, g_test_docs, bytes);
        host_log("[host] Documents resolved to test profile\n");
        hle_ret(c, S_OK);
        return;
    }
    if (strcmp(im->name, "exit") == 0 || strcmp(im->name, "_exit") == 0 ||
        strcmp(im->name, "_Exit") == 0 || strcmp(im->name, "_cexit") == 0 ||
        strcmp(im->name, "quick_exit") == 0 || strcmp(im->name, "abort") == 0) {
        /* the native exit runs the guest's atexit table as machine code;
         * at process exit those destructors buy nothing, and our stopping
         * point is termination anyway */
        int code = strcmp(im->name, "abort") == 0 ? 3 : (int)c->rcx;
        host_log("[hle] %s(%d) intercepted - host exiting"
                 " (guest atexit destructors skipped)\n", im->name, code);
        ExitProcess((UINT)code);
    } else if (strcmp(im->name, "_initterm") == 0 || strcmp(im->name, "_initterm_e") == 0) {
        /* the native one would CALL the guest VA table entries as machine code */
        uint64_t *p = (uint64_t *)(uintptr_t)c->rcx, *e = (uint64_t *)(uintptr_t)c->rdx;
        int ret_e = strcmp(im->name, "_initterm_e") == 0;
        uint64_t result = 0;
        for (; p < e; p++) {
            if (!*p) continue;
            c->rsp -= 8; *(uint64_t *)(uintptr_t)c->rsp = 0;
            run_guest(c, *p);
            if (ret_e && c->rax) { result = c->rax; break; }
        }
        hle_ret(c, result); return;
    } else if (strcmp(im->name, "_crt_atexit") == 0 || strcmp(im->name, "atexit") == 0 ||
               strcmp(im->name, "_register_thread_local_exe_atexit_callback") == 0) {
        host_log("[hle] %s(%#llx) recorded (not run until exit handling)\n",
                 im->name, (unsigned long long)c->rcx);
        hle_ret(c, 0); return;
    } else if (strcmp(im->name, "_execute_onexit_table") == 0) {
        uint64_t *tbl = (uint64_t *)(uintptr_t)c->rcx;
        uint64_t *first = (uint64_t *)(uintptr_t)tbl[0], *last = (uint64_t *)(uintptr_t)tbl[1];
        host_log("[hle] _execute_onexit_table: %lld callbacks via lift\n",
                 (long long)(last - first));
        while (first && first < last) {
            uint64_t va = *--last;
            if (va) { c->rsp -= 8; *(uint64_t *)(uintptr_t)c->rsp = 0; run_guest(c, va); }
        }
        hle_ret(c, 0); return;
    } else if (name_is(im, "VCRUNTIME140.dll", "_CxxThrowException")) {
        uint64_t ret_pc = *(uint64_t *)(uintptr_t)c->rsp;
        uint64_t obj = c->rcx, ti = c->rdx;
        c->rsp += 8;                       /* eh64 wants it already consumed */
        if (es3_eh_throw(c, ret_pc, obj, ti)) return;  /* not reached: longjmp */
        c->rsp -= 8;                       /* uncaught: the real throw below */
        host_log("[eh] uncaught guest throw (obj %#llx) -> native _CxxThrowException\n",
                 (unsigned long long)obj);
    } else if (name_is(im, "KERNEL32.dll", "RaiseException") &&
               (uint32_t)c->rcx == 0xE06D7363u && c->r8 >= 3 && c->r9) {
        uint64_t *info = (uint64_t *)(uintptr_t)c->r9;
        uint64_t ret_pc = *(uint64_t *)(uintptr_t)c->rsp;
        c->rsp += 8;
        if (es3_eh_throw(c, ret_pc, info[1], info[2])) return;
        c->rsp -= 8;
    } else if (name_is(im, "KERNEL32.dll", "CreateThread")) {
        uint64_t h = spawn_guest_thread(c, c->r8, c->r9, (uint32_t)c->rdx,
                                        (uint32_t)stack_arg(c, 4), stack_arg(c, 5));
        hle_ret(c, h); return;
    } else if (strstr(im->dll, "crt-runtime") && strcmp(im->name, "_beginthreadex") == 0) {
        uint64_t h = spawn_guest_thread(c, c->r8, c->r9, (uint32_t)c->rdx,
                                        (uint32_t)stack_arg(c, 4), stack_arg(c, 5));
        hle_ret(c, h); return;
    } else if (name_is(im, "KERNEL32.dll", "GetModuleHandleW") ||
               name_is(im, "KERNEL32.dll", "GetModuleHandleA")) {
        if (!c->rcx) { hle_ret(c, g_guest_base); return; }
    } else if (name_is(im, "KERNEL32.dll", "GetModuleFileNameW")) {
        if (!c->rcx || c->rcx == g_guest_base) {
            wchar_t *dst = (wchar_t *)(uintptr_t)c->rdx;
            uint32_t n = (uint32_t)c->r8, len = (uint32_t)wcslen(g_exe_path);
            if (n) { wcsncpy(dst, g_exe_path, n - 1); dst[n - 1] = 0; }
            hle_ret(c, len < n ? len : n); return;
        }
    } else if (name_is(im, "KERNEL32.dll", "GetModuleFileNameA")) {
        if (!c->rcx || c->rcx == g_guest_base) {
            char tmp[520]; uint32_t n = (uint32_t)c->r8;
            int len = WideCharToMultiByte(CP_ACP, 0, g_exe_path, -1, tmp, sizeof tmp, NULL, NULL) - 1;
            if (n) { strncpy((char *)(uintptr_t)c->rdx, tmp, n - 1); ((char *)(uintptr_t)c->rdx)[n - 1] = 0; }
            hle_ret(c, (uint32_t)len < n ? (uint32_t)len : n); return;
        }
    } else if (name_is(im, "KERNEL32.dll", "GetProcAddress") && c->rcx == g_guest_base) {
        int by_ord = (c->rdx >> 16) == 0;
        hle_ret(c, guest_export(by_ord ? NULL : (const char *)(uintptr_t)c->rdx,
                                c->rdx & 0xFFFF, by_ord));
        return;
    } else if (name_is(im, "KERNEL32.dll", "RtlLookupFunctionEntry") &&
               c->rcx >= g_guest_base && c->rcx < g_guest_base + g_guest_size) {
        uint32_t rva = (uint32_t)(c->rcx - g_guest_base), i;
        uint64_t found = 0;
        for (i = 0; i < g_pdata_n; i++) {
            uint32_t *e = (uint32_t *)(g_image + g_pdata_rva + 12 * i);
            if (rva >= e[0] && rva < e[1]) { found = g_guest_base + g_pdata_rva + 12 * i; break; }
        }
        if (c->rdx) *(uint64_t *)(uintptr_t)c->rdx = g_guest_base;
        hle_ret(c, found); return;
    } else if (name_is(im, "steam_api64.dll", "SteamInternal_ContextInit") && c->rcx) {
        /* The real export calls descriptor[0] with descriptor+0x10 under its
         * own lock, stamps descriptor[1], and returns descriptor+0x10
         * (verified in the installed steam_api64.dll). Point that one field
         * at the ordinary callback thunk for the duration of the native
         * call, then put the guest value back. Steam still performs all of
         * the context bookkeeping and its return value is unchanged. A host
         * critical section makes the temporary field swap atomic with
         * respect to other guest threads. */
        uint64_t *desc = (uint64_t *)(uintptr_t)c->rcx;
        uint64_t orig_fn = desc[0];
        if (is_guest_code(orig_fn)) {
            uint64_t thunk = guest_thunk(orig_fn);
            int swapped = 0;
            if (!target)
                host_fail("unresolved import %s!%s", im->dll, im->name);
            EnterCriticalSection(&g_steam_context_lock);
            if (desc[0] == orig_fn) { desc[0] = thunk; swapped = 1; }
            host_log("[steam] ContextInit desc %#llx fn %#llx -> thunk %#llx\n",
                     (unsigned long long)c->rcx, (unsigned long long)orig_fn,
                     (unsigned long long)desc[0]);
            call_native(c, target);
            if (swapped && desc[0] == thunk) desc[0] = orig_fn;
            host_log("[steam] ContextInit -> rax %#llx context %#llx restored %d\n",
                     (unsigned long long)c->rax,
                     (unsigned long long)(c->rax ? *(uint64_t *)(uintptr_t)c->rax : 0),
                     swapped);
            LeaveCriticalSection(&g_steam_context_lock);
            if (g_trace_hle)
                host_log("[hle] -> rax=%#llx (%s!%s)\n",
                         (unsigned long long)c->rax, im->dll, im->name);
            return;
        }
    } else if ((name_is(im, "USER32.dll", "RegisterClassW") ||
                name_is(im, "USER32.dll", "RegisterClassA") ||
                name_is(im, "USER32.dll", "RegisterClassExW") ||
                name_is(im, "USER32.dll", "RegisterClassExA")) && c->rcx) {
        uint64_t *wndproc = (uint64_t *)(uintptr_t)(c->rcx + 8);
        if (is_guest_code(*wndproc)) {
            /* Win64 sizes: WNDCLASS is 72 bytes and WNDCLASSEX is 80; the
             * class name, menu name, and small icon all live past byte 48. */
            int is_ex = strstr(im->name, "Ex") != NULL;
            size_t bytes = is_ex ? 80u : 72u;
            if (is_ex) {
                uint32_t cb_size = *(uint32_t *)(uintptr_t)c->rcx;
                if (cb_size >= 16 && cb_size < bytes) bytes = cb_size;
            }
            memset(wndclass_buf, 0, sizeof wndclass_buf);
            memcpy(wndclass_buf, (void *)(uintptr_t)c->rcx, bytes);
            *(uint64_t *)(wndclass_buf + 8) = guest_thunk(*wndproc);
            c->rcx = (uint64_t)(uintptr_t)wndclass_buf;
        }
    } else if (name_is(im, "USER32.dll", "EnumDisplayMonitors") && is_guest_code(c->r8)) {
        c->r8 = guest_thunk(c->r8);     /* MONITORENUMPROC, called by USER32 */
    } else if (name_is(im, "USER32.dll", "SetWindowsHookExW") && is_guest_code(c->rdx)) {
        c->rdx = guest_thunk(c->rdx);   /* HOOKPROC, dispatched on this thread */
    } else if (name_is(im, "USER32.dll", "SetWindowLongPtrW") && (int32_t)c->rdx == -4 /*GWLP_WNDPROC*/) {
        if (is_guest_code(c->r8)) c->r8 = guest_thunk(c->r8);
    } else if (name_is(im, "USER32.dll", "CallWindowProcW") ||
               name_is(im, "USER32.dll", "CallWindowProcA")) {
        uint64_t va = 0, lparam = stack_arg(c, 4);
        if (thunk_guest_va(c->rcx, &va) || is_guest_code(c->rcx)) {
            if (!va) va = c->rcx;
            c->rsp += 8;
            c->rcx = c->rdx; c->rdx = c->r8; c->r8 = c->r9; c->r9 = lparam;
            c->rsp -= 8; *(uint64_t *)(uintptr_t)c->rsp = 0;
            run_guest(c, va);
            return;                        /* guest ret already rebalanced */
        }
    } else if (strcmp(im->name, "FlsAlloc") == 0 && is_guest_code(c->rcx)) {
        c->rcx = guest_thunk(c->rcx);   /* the OS calls it at thread/process exit */
    } else if (name_is(im, "KERNEL32.dll", "InitOnceExecuteOnce") && is_guest_code(c->rdx)) {
        c->rdx = guest_thunk(c->rdx);   /* PINIT_ONCE_FN, called synchronously by KERNEL32 */
    } else if (name_is(im, "fmod.dll",
            "?createSound@System@FMOD@@QEAA?AW4FMOD_RESULT@@PEBDIPEAUFMOD_CREATESOUNDEXINFO@@PEAPEAVSound@2@@Z")
            && c->r9) {
        /* Only the Win64 FMOD 2.02 layout in the supported game build.
         * PCM and nonblocking callbacks occupy offsets 56..72, file
         * callbacks 120..160. Do not rewrite the caller's data pointers
         * or the descriptor it may reuse for another sound. */
        const void *info = (const void *)(uintptr_t)c->r9;
        uint32_t size;
        memcpy(&size, info, sizeof size);
        if (size == sizeof sound_info) {
            static const unsigned slots[] = {7, 8, 9, 15, 16, 17, 18, 19, 20};
            unsigned mask = 0;
            memcpy(sound_info, info, sizeof sound_info);
            for (unsigned j = 0; j < sizeof slots / sizeof slots[0]; ++j) {
                uint64_t *cb = sound_info + slots[j];
                if (is_guest_code(*cb)) {
                    *cb = guest_thunk(*cb);
                    mask |= 1u << j;
                }
            }
            if (mask) {
                c->r9 = (uintptr_t)sound_info;
                if (g_trace_hle) host_log("[audio] createSound callback mask %#x\n", mask);
            }
        } else {
            host_log("[audio] unfamiliar createSound descriptor (%u bytes)\n", size);
        }
    } else if (name_is(im, "bink2w64.dll", "BinkSetOSFileCallbacks")) {
        /* Bink retains these file callbacks and first invokes one at BinkOpen.
         * Pass nulls and native callbacks through unchanged. */
        if (is_guest_code(c->rcx)) c->rcx = guest_thunk(c->rcx);
        if (is_guest_code(c->rdx)) c->rdx = guest_thunk(c->rdx);
        if (is_guest_code(c->r8))  c->r8  = guest_thunk(c->r8);
        if (is_guest_code(c->r9))  c->r9  = guest_thunk(c->r9);
    } else if (name_is(im, "USER32.dll", "SetTimer") && is_guest_code(c->r9)) {
        c->r9 = guest_thunk(c->r9);
    } else if (strcmp(im->name, "qsort") == 0 && is_guest_code(c->r9)) {
        c->r9 = guest_thunk(c->r9);
    } else if (strcmp(im->name, "bsearch") == 0 && is_guest_code(stack_arg(c, 4))) {
        *(uint64_t *)(uintptr_t)(c->rsp + 8 + 32) = guest_thunk(stack_arg(c, 4));
    } else if (name_is(im, "steam_api64.dll", "SteamAPI_RegisterCallback")) {
        host_log("[hle] SteamAPI_RegisterCallback(obj %#llx, id %lld): passed to the"
                 " real Steam; its vtable is bridged below if it matches\n",
                 (unsigned long long)c->rcx, (long long)(int32_t)c->rdx);
    }
    if (!target)
        host_fail("unresolved import %s!%s", im->dll, im->name);
    bridge_guest_vtable_args(c);
native_call:
    call_native(c, target);
    if (key_msg && (int32_t)c->rax > 0) {
        DWORD saved_error = GetLastError();
        if (game_scan(key_msg) && pump_kind[idx])
            host_log("[input] filled missing game scan field\n");
        SetLastError(saved_error);
    }
    if (g_trace_hle)
        host_log("[hle] -> rax=%#llx (%s!%s)\n", (unsigned long long)c->rax, im->dll, im->name);
}

static void dispatch_impl(CPU *c, uint64_t target)
{
    uint64_t va = 0;
    uint32_t import_idx;
    if (target >= HLE_BASE && target < HLE_BASE + (uint64_t)HLE_COUNT * HLE_STRIDE) {
        /* only unresolved slots still carry a sentinel (see resolve_imports) */
        hle_call(c, (uint32_t)((target - HLE_BASE) / HLE_STRIDE));
        return;
    }
    if (import_index_by_addr(target, &import_idx)) {
        hle_call(c, import_idx);
        return;
    }
    if (thunk_guest_va(target, &va)) target = va;
    {
        void (*fn)(CPU *) = find_fn(target);
        if (fn) { t_depth++; fn(c); t_depth--; return; }
    }
    if (is_guest_code(target))
        host_todo(c, target, "dispatch to guest address with no lifted function");
    /* a real native address (GetProcAddress result, a native COM method,
     * ...): bridge any guest COM object among the arguments first, then
     * call it */
    bridge_guest_vtable_args(c);
    call_native(c, target);
}

/* ---- TLS ------------------------------------------------------------------- */
static int cmp_import_by_addr(const void *a, const void *b)
{
    uint64_t x = ((const import_by_addr_t *)a)->addr;
    uint64_t y = ((const import_by_addr_t *)b)->addr;
    return (x > y) - (x < y);
}

static uint64_t g_tls_start, g_tls_end, g_tls_index_va;
static uint32_t g_tls_zero;
#define GUEST_TLS_SLOT 1u
static __declspec(thread) uint64_t t_tlsvec[64];

uint64_t es3_guest_tls_vector(void) { return (uint64_t)(uintptr_t)t_tlsvec; }

void host_tls_thread_init(CPU *c)
{
    uint8_t *buf;
    size_t tmpl;
    (void)c;
    if (!g_tls_start) return;
    tmpl = (size_t)(g_tls_end - g_tls_start);
    buf = (uint8_t *)calloc(1, tmpl + g_tls_zero + 16);
    if (!buf) host_fail("oom (tls)");
    memcpy(buf, (void *)(uintptr_t)g_tls_start, tmpl);
    t_tlsvec[GUEST_TLS_SLOT] = (uint64_t)(uintptr_t)buf;
}

/* ---- guest exports (for GetProcAddress on the guest module) ---------------- */
static uint32_t g_exp_rva, g_exp_size;

static uint64_t guest_export(const char *name, uint64_t ordinal, int by_ord)
{
    uint32_t *dir, nfunc, nname, *funcs, *names, i;
    uint16_t *ords;
    if (!g_exp_rva) return 0;
    dir = (uint32_t *)(g_image + g_exp_rva);
    nfunc = dir[5]; nname = dir[6];
    funcs = (uint32_t *)(g_image + dir[7]);
    names = (uint32_t *)(g_image + dir[8]);
    ords = (uint16_t *)(g_image + dir[9]);
    if (by_ord) {
        uint64_t idx = ordinal - dir[4];
        return idx < nfunc ? g_guest_base + funcs[idx] : 0;
    }
    for (i = 0; i < nname; i++)
        if (strcmp((const char *)g_image + names[i], name) == 0)
            return g_guest_base + funcs[ords[i]];
    return 0;
}

/* ---- loader ------------------------------------------------------------------ */
static uint32_t rd32f(const uint8_t *f, size_t o) { uint32_t v; memcpy(&v, f + o, 4); return v; }
static uint16_t rd16f(const uint8_t *f, size_t o) { uint16_t v; memcpy(&v, f + o, 2); return v; }

static void load_image(const wchar_t *path)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER sz;
    uint8_t *file;
    DWORD got = 0;
    uint32_t pe, opt, soi, i, nsec, optsz, dd;
    if (hf == INVALID_HANDLE_VALUE) host_fail("cannot open the game exe");
    if (!GetFileSizeEx(hf, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (1ll << 31))
        host_fail("bad exe size");
    file = (uint8_t *)malloc((size_t)sz.QuadPart);
    if (!file || !ReadFile(hf, file, (DWORD)sz.QuadPart, &got, NULL) ||
        got != (DWORD)sz.QuadPart)
        host_fail("cannot read the game exe");
    CloseHandle(hf);
#ifdef SWBH_STANDALONE_SHA256
    /* Verify the same buffer used below before interpreting any fields. */
    {
        BCRYPT_ALG_HANDLE alg = NULL;
        UCHAR digest[32];
        char hex[65];
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
            host_fail("cannot open SHA-256 provider");
        NTSTATUS status = BCryptHash(alg, NULL, 0, file, got, digest, sizeof digest);
        BCryptCloseAlgorithmProvider(alg, 0);
        if (status < 0) host_fail("cannot hash standalone input");
        for (unsigned j = 0; j < sizeof digest; ++j)
            snprintf(hex + 2*j, 3, "%02x", (unsigned)digest[j]);
        if (strcmp(hex, SWBH_STANDALONE_SHA256) != 0)
            host_fail("standalone input differs from the translated executable");
        host_log("[host] standalone input verified\n");
    }
#endif
    if (sz.QuadPart < 0x100 || file[0] != 'M' || file[1] != 'Z')
        host_fail("not an MZ image");
    pe = rd32f(file, 0x3c); opt = pe + 24;
    if (rd16f(file, opt) != 0x20b) host_fail("not a PE32+ image");
    g_guest_base = *(uint64_t *)(file + opt + 24);
    soi = rd32f(file, opt + 56);
    g_guest_size = soi;
    g_guest_entry = g_guest_base + rd32f(file, opt + 16);
    nsec = rd16f(file, pe + 6); optsz = rd16f(file, pe + 20);
    g_image = (uint8_t *)VirtualAlloc((void *)(uintptr_t)g_guest_base, soi,
                                      MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!g_image)
        host_fail("cannot reserve the guest image at %#llx (err %lu) - the host"
                  " must not occupy the guest base (link /BASE:0x180000000)",
                  (unsigned long long)g_guest_base, GetLastError());
    memcpy(g_image, file, rd32f(file, opt + 60));
    for (i = 0; i < nsec; i++) {
        const uint8_t *s = file + opt + optsz + 40 * i;
        uint32_t vs = rd32f(s, 8), va = rd32f(s, 12), rs = rd32f(s, 16), ra = rd32f(s, 20);
        char nm[9] = {0};
        memcpy(nm, s, 8);
        if (rs) memcpy(g_image + va, file + ra, rs < vs ? rs : (vs ? vs : rs));
        if (strcmp(nm, ".text") == 0) { g_text_lo = g_guest_base + va; g_text_hi = g_text_lo + vs; }
    }
    dd = opt + 112;
    g_pdata_rva = rd32f(file, dd + 3 * 8);
    g_pdata_n = rd32f(file, dd + 3 * 8 + 4) / 12;
    g_exp_rva = rd32f(file, dd); g_exp_size = rd32f(file, dd + 4);
    {
        uint32_t tls_rva = rd32f(file, dd + 9 * 8);
        if (tls_rva) {
            uint64_t *tls = (uint64_t *)(g_image + tls_rva);
            g_tls_start = tls[0]; g_tls_end = tls[1]; g_tls_index_va = tls[2];
            g_tls_zero = *(uint32_t *)(g_image + tls_rva + 32);
            *(uint32_t *)(uintptr_t)g_tls_index_va = GUEST_TLS_SLOT;
            host_log("[host] tls slot %lu (guest vector) template %#llx bytes, dword@638=%08x indexva %#llx\n",
                     (unsigned long)GUEST_TLS_SLOT,
                     (unsigned long long)(g_tls_end - g_tls_start),
                     g_tls_end - g_tls_start > 0x63c
                         ? *(uint32_t *)(uintptr_t)(g_tls_start + 0x638) : 0,
                     (unsigned long long)g_tls_index_va);
            if (tls[3] && *(uint64_t *)(uintptr_t)tls[3])
                host_log("[host] note: image has TLS callbacks (not run by this loader)\n");
        }
    }
    free(file);
    es3_eh_image_base = g_guest_base;
    host_log("[host] image at %#llx size %#llx entry %#llx text %#llx-%#llx pdata %u entries\n",
             (unsigned long long)g_guest_base, (unsigned long long)g_guest_size,
             (unsigned long long)g_guest_entry, (unsigned long long)g_text_lo,
             (unsigned long long)g_text_hi, g_pdata_n);
}

static void resolve_imports(void)
{
    uint32_t i;
    int trace_messages = GetEnvironmentVariableA("SWBH_TRACE_PUMP", NULL, 0) != 0;
    char sc[2];
    int normalize_keys = g_test_docs[0] &&
        GetEnvironmentVariableA("SWBH_GAME_SCANCODES", sc, sizeof sc) == 1 && sc[0] == '1';
    if (trace_messages) pump_start = GetTickCount64();
    SetDllDirectoryW(g_exe_dir);
    for (i = 0; i < HLE_COUNT; i++) {
        const hle_import_t *im = &recomp_imports[i];
        plain_crt[i] = (uint8_t)is_plain_crt(im);
        game_msg[i] = normalize_keys && !_stricmp(im->dll, "USER32.dll") &&
            (!strcmp(im->name, "PeekMessageW") || !strcmp(im->name, "GetMessageW"));
        if (trace_messages && !_stricmp(im->dll, "USER32.dll")) {
            if (!strcmp(im->name, "PeekMessageW")) pump_kind[i] = PUMP_PEEK;
            else if (!strcmp(im->name, "GetMessageW")) pump_kind[i] = PUMP_GET;
            else if (!strcmp(im->name, "DispatchMessageW")) pump_kind[i] = PUMP_DISPATCH;
        }
        HMODULE m = LoadLibraryA(im->dll);
        FARPROC p = NULL;
        if (m) {
            if (im->name[0] == '#') p = GetProcAddress(m, MAKEINTRESOURCEA(atoi(im->name + 1)));
            else p = GetProcAddress(m, im->name);
        }
        if (!p) host_log("[host] WARN unresolved %s!%s\n", im->dll, im->name);
        g_import_addr[i] = (uint64_t)(uintptr_t)p;
        /* A resolved slot holds the real export address, exactly as the OS
         * loader would leave it: code that reads the slot as a value (the
         * second window class in win04 took DefWindowProcW this way, and
         * USER32 then called what it read) must get a callable native
         * pointer, not a boundary marker. Lifted calls to that address are
         * still intercepted, by address, in dispatch_impl. An unresolved
         * slot keeps its sentinel so the failure names the import. */
        *(uint64_t *)(uintptr_t)im->slot =
            p ? (uint64_t)(uintptr_t)p : HLE_SENTINEL(i);
        if (p) {
            g_imports_by_addr[g_imports_by_addr_n].addr = (uint64_t)(uintptr_t)p;
            g_imports_by_addr[g_imports_by_addr_n].idx = i;
            g_imports_by_addr_n++;
        }
    }
    qsort(g_imports_by_addr, g_imports_by_addr_n, sizeof g_imports_by_addr[0],
          cmp_import_by_addr);
    host_log("[host] imports resolved (%d slots, real-address boundary)\n", HLE_COUNT);
}

/* ---- diagnostics -------------------------------------------------------------- */
/* Only walk the two guest stacks. In particular, during callback setup
 * the saved register may still point to a native stack near its end. */
static size_t stack_words(uintptr_t sp, const uint8_t *base, size_t bytes)
{
    if (!base || sp < (uintptr_t)base || sp - (uintptr_t)base >= bytes) return 0;
    return (bytes - (sp - (uintptr_t)base)) / sizeof(uint64_t);
}

static void log_fault(const char *kind, EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    host_log("[fault] %s code %#lx at host addr %p", kind,
             (unsigned long)er->ExceptionCode, er->ExceptionAddress);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        host_log(" access %s at %#llx",
                 er->ExceptionInformation[0] == 8 ? "execute"
                 : er->ExceptionInformation[0] ? "write" : "read",
                 (unsigned long long)er->ExceptionInformation[1]);
    host_log("\n");
    if (t_cpu)
        host_log("[fault] guest rip=%#llx rsp=%#llx rax=%#llx rbx=%#llx rcx=%#llx rdx=%#llx"
                 " rsi=%#llx rdi=%#llx rbp=%#llx r8=%#llx r9=%#llx r10=%#llx r11=%#llx\n",
                 (unsigned long long)t_cpu->rip, (unsigned long long)t_cpu->rsp,
                 (unsigned long long)t_cpu->rax, (unsigned long long)t_cpu->rbx,
                 (unsigned long long)t_cpu->rcx, (unsigned long long)t_cpu->rdx,
                 (unsigned long long)t_cpu->rsi, (unsigned long long)t_cpu->rdi,
                 (unsigned long long)t_cpu->rbp, (unsigned long long)t_cpu->r8,
                 (unsigned long long)t_cpu->r9, (unsigned long long)t_cpu->r10,
                 (unsigned long long)t_cpu->r11);
    if (t_cpu && t_cpu->rsp) {
        uint64_t *sp = (uint64_t *)(uintptr_t)t_cpu->rsp;
        size_t words = stack_words(t_cpu->rsp, t_stack, GUEST_STACK_BYTES);
        if (!words) words = stack_words(t_cpu->rsp, t_cbstack, CALLBACK_STACK_BYTES);
        int n = 0;
        host_log("[fault] guest stack return-address candidates:");
        for (size_t i = 0; i < words && i < 256 && n < 24; i++) {
            uint64_t v = sp[i];
            if (v >= g_text_lo && v < g_text_hi) { host_log(" %#llx", (unsigned long long)v); n++; }
        }
        host_log("\n");
    }
}

static LONG WINAPI unhandled(EXCEPTION_POINTERS *ep)
{
    log_fault("UNHANDLED", ep);
    ExitProcess(4);
    return EXCEPTION_EXECUTE_HANDLER;
}

static LONG WINAPI veh(EXCEPTION_POINTERS *ep)
{
    log_fault("veh", ep);
    return EXCEPTION_CONTINUE_SEARCH;
}

#ifdef SWBH_STANDALONE_SHA256
int wmain(int argc, wchar_t **argv)
{
    if (argc != 2 || wcslen(argv[1]) < 3 || argv[1][1] != L':' ||
        (argv[1][2] != L'\\' && argv[1][2] != L'/') || wcslen(argv[1]) >= 520)
        host_fail("standalone host requires an explicit absolute executable path");
    wcscpy_s(g_exe_path, 520, argv[1]);
    for (uint32_t i = 0; i < HLE_COUNT; ++i) {
        const char *dll = recomp_imports[i].dll;
        if (!_stricmp(dll, "steam_api64.dll") || !_stricmp(dll, "steam_api.dll") ||
            !_stricmp(dll, "steamclient64.dll") || !_stricmp(dll, "steamclient.dll"))
            host_fail("standalone host will not load a Steam-dependent translation");
    }
#else
int main(int argc, char **argv)
{
    const wchar_t *defpath =
        L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\STAR WARS Bounty Hunter\\TangoPC.exe";
    wcscpy_s(g_exe_path, 520, defpath);
    if (argc > 1 && !MultiByteToWideChar(CP_ACP, 0, argv[1], -1, g_exe_path, 520))
        host_fail("invalid executable path");
#endif
    wchar_t hostdir[520], *slash;
    CPU *c;
    if (GetEnvironmentVariableA("SWBH_TRACE_HLE", NULL, 0)) g_trace_hle = 1;
    DWORD nch = GetEnvironmentVariableW(L"SWBH_TEST_DOCUMENTS", g_test_docs, MAX_PATH);
    if (nch) {
        DWORD attrs = nch < MAX_PATH ? GetFileAttributesW(g_test_docs) : INVALID_FILE_ATTRIBUTES;
        if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) ||
            nch < 3 || g_test_docs[1] != L':' || g_test_docs[2] != L'\\')
            host_fail("SWBH_TEST_DOCUMENTS must name an existing absolute local directory");
    }
    if (GetEnvironmentVariableA("SWBH_TRACE_EH", NULL, 0)) g_eh_trace = 1;
    GetModuleFileNameW(NULL, hostdir, 520);
    slash = wcsrchr(hostdir, L'\\');
    if (slash) *slash = 0;
    {
        wchar_t logpath[560];
        _snwprintf(logpath, 560, L"%s\\host.log", hostdir);
        g_log = _wfopen(logpath, L"w");
    }
    wcscpy_s(g_exe_dir, 520, g_exe_path);
    slash = wcsrchr(g_exe_dir, L'\\');
    if (slash) *slash = 0;
    AddVectoredExceptionHandler(1, veh);
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    SetUnhandledExceptionFilter(unhandled);
    host_log("[host] swbh-recomp host starting\n");
    if (!init_dispatch_index())
        host_log("[host] using binary search for lifted functions\n");
    init_thunk_pool();
    InitializeCriticalSection(&g_steam_context_lock);
    load_image(g_exe_path);
    resolve_imports();
    /* cwd stays where the host was launched: steam_appid.txt lives there,
     * and the install folder is read-only for us. */
    c = thread_cpu();
    c->rip = g_guest_entry;
    host_log("[host] entering lifted entry %#llx rsp %#llx\n",
             (unsigned long long)g_guest_entry, (unsigned long long)c->rsp);
    run_guest(c, g_guest_entry);
    host_log("[host] lifted entry returned rax=%#llx\n", (unsigned long long)c->rax);
    return (int)c->rax;
}
