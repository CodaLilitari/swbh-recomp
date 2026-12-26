/*
 * host.h - shared declarations for the 64-bit recomp host (Step 6).
 *
 * The host maps the player's own exe as data at its preferred base, fills
 * its IAT with the real export addresses, and runs the lifted entry point.
 * Real addresses because guest code also reads slots as values (a
 * WNDCLASS initialized with the imported DefWindowProcW); calls from
 * lifted code are recognised by address in dispatch and routed through
 * the HLE layer. Only unresolved slots keep HLE sentinels. Guest code
 * never executes natively: the image pages are not executable, so anything
 * that runs is the lift - which is also how a run proves itself.
 */
#ifndef SWBH_HOST_H
#define SWBH_HOST_H

#include <stdint.h>
#include <stdio.h>

#include "cpu64.h"
#include "recomp_dispatch.h"

extern uint64_t g_guest_base;        /* where the exe is mapped (its ImageBase) */
extern uint64_t g_guest_size;        /* SizeOfImage */
extern uint64_t g_guest_entry;       /* VA of the entry point */
extern uint64_t g_text_lo, g_text_hi;
extern FILE    *g_log;
extern int      g_trace_hle;         /* SWBH_TRACE_HLE=1: log every import call */
extern wchar_t  g_exe_path[520];

/* bridge.asm: run native code at `target` with c's registers, on the host
 * stack (guest stack arguments are copied in only - see bridge.asm for why
 * there is no copy-back). Consumes the fake return address the lifted call
 * pushed (c->rsp += 8). Returns rax. */
uint64_t call_native(CPU *c, uint64_t target);

/* bridge.asm: entry point every generated callback stub jumps to, with the
 * guest VA in r10. Captures the native argument registers for host.c. */
void callback_bridge(void);
typedef struct {
    uint64_t gpr[16];                /* rax rcx rdx rbx rsp rbp rsi rdi r8-r15 */
    uint64_t xmm0[2];
    uint64_t guest_va;
    uint64_t orig_rsp;               /* native rsp at callback entry (ret addr) */
} callback_regs_t;
uint64_t invoke_guest_callback(callback_regs_t *r);

/* A callable native address that enters the lifted function at guest VA. */
uint64_t guest_thunk(uint64_t guest_va);
int      thunk_guest_va(uint64_t thunk_addr, uint64_t *out_va);

/* The CPU running guest code on this host thread (created on demand), and a
 * fresh guest stack for it. */
CPU     *thread_cpu(void);
uint64_t thread_guest_stack_top(void);

/* Run a lifted function to its `ret` on this thread's CPU. */
void     run_guest(CPU *c, uint64_t va);

void     host_fail(const char *fmt, ...);
void     host_log(const char *fmt, ...);

/* RECOMP_TODO back end (see host_todo.h). Never returns. */
void     host_todo(CPU *c, uint64_t va, const char *text);

#endif
