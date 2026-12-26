/*
 * host_todo.h - forced-include (cl /FI) ahead of cpu64.h in generated C, so
 * a RECOMP_TODO reports the guest address and CPU state before it stops the
 * program. `c` is the CPU pointer every lifted body has in scope.
 */
#ifndef SWBH_HOST_TODO_H
#define SWBH_HOST_TODO_H
#define RECOMP_TODO(va, text) host_todo(c, va, text)

/* The lifted stack probe uses the limit of the active guest stack.
 * The regular CPU helper still supplies TLS and all other GS fields. */
#include "cpu64.h"
uint64_t swbh_stack_limit(uint64_t sp);
static inline uint64_t swbh_read_gs(const CPU *cpu, uint64_t off)
{
    return off == 0x10 ? swbh_stack_limit(cpu->rsp) : rd_gs64(off);
}
#define rd_gs64(off) swbh_read_gs(c, (off))
#endif
