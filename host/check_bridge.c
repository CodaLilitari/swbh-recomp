/* check_bridge.c - regression for bridge.asm's Win64 native-call boundary.
 *
 * A native callee receives six arguments (two on the stack) and writes an
 * output through a pointer to a qword in the guest caller's stack locals,
 * inside the range the bridge copies to the host stack. The result must
 * survive the call: an earlier bridge copied its stale incoming snapshot
 * back over that output. Also checks the scalar return value and that the
 * fake return address is popped exactly once.
 *
 * Link with bridge.asm only; no generated code and no game data.
 *   ml64 /c bridge.asm && cl check_bridge.c bridge.obj
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>

typedef struct { uint64_t r[23]; unsigned char xmm[256]; } TestRegs;
_Static_assert(offsetof(TestRegs, xmm) == 184, "bridge layout");

extern uint64_t call_native(TestRegs *, void *);
uint64_t invoke_guest_callback(void *p) { (void)p; abort(); }

__declspec(noinline) static uint64_t native6(uint64_t *dest, uint64_t b,
                                             uint64_t c, uint64_t d,
                                             uint64_t e, uint64_t f)
{
    *dest = UINT64_C(0x1122334455667788);
    return b + 2 * c + 3 * d + 4 * e + 5 * f;
}

int main(void)
{
    TestRegs regs = { 0 };
    uint64_t stack[192] = { 0 };
    uint64_t *rsp = stack + 1;
    uint64_t *out = rsp + 19;
    uint64_t ret;
    int ok;
    regs.r[4] = (uintptr_t)rsp;
    *out = UINT64_C(0xaa55);
    regs.r[1] = (uintptr_t)out;
    regs.r[2] = 2; regs.r[8] = 3; regs.r[9] = 4;
    rsp[5] = 5; rsp[6] = 6;
    ret = call_native(&regs, (void *)native6);
    ok = *out == UINT64_C(0x1122334455667788)
         && regs.r[4] == (uintptr_t)(rsp + 1) && ret == 70 && regs.r[0] == 70;
    printf("sum=%llu expected=70 out=0x%016llx expected=0x1122334455667788"
           " stack_pop=%llu pass=%d\n",
           (unsigned long long)ret, (unsigned long long)*out,
           (unsigned long long)(regs.r[4] - (uintptr_t)rsp), ok);
    return !ok;
}
