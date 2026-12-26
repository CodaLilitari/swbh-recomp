; bridge.asm - the lifted <-> native boundary, Win64 (ml64).
;
; CPU struct offsets (runtime/recomp64_cpu/cpu64.h; host.c static-asserts):
;   rax 0 rcx 8 rdx 16 rbx 24 rsp 32 rbp 40 rsi 48 rdi 56
;   r8 64 r9 72 r10 80 r11 88 r12 96 r13 104 r14 112 r15 120
;   rip 128, flags 136..176, xmm 184 (16 x 16 bytes)
EXTERN invoke_guest_callback : PROC

COPY_BYTES EQU 400h

.code

; uint64_t call_native(CPU *c /*rcx*/, uint64_t target /*rdx*/)
; Runs native code with the guest registers on the HOST stack: 0x400 bytes
; of the guest outgoing area (shadow space first) are copied down, so no
; stack switch is ever live across a native call (HYBRID.md rule 2) and a
; native callee that calls back into lifted code simply re-enters.
;
; The outgoing area is deliberately NOT copied back after the call. Win64
; callers may pass a pointer to one of their own stack locals, which live
; just above that outgoing area and therefore inside the copied range; the
; callee writes the output through the pointer to the real guest address,
; and a blind copy-back would restore the stale pre-call bytes over it.
; Values that belong to the callee's argument slots are copy-in by ABI, so
; no copy-back is needed for them. check_bridge.c is the regression.
call_native PROC FRAME
    push rbx
    .pushreg rbx
    push rbp
    .pushreg rbp
    push rsi
    .pushreg rsi
    push rdi
    .pushreg rdi
    push r12
    .pushreg r12
    push r13
    .pushreg r13
    push r14
    .pushreg r14
    push r15
    .pushreg r15
    sub rsp, 4B8h
    .allocstack 4B8h
    .endprolog
    mov [rsp+400h], rcx            ; CPU *
    mov [rsp+408h], rdx            ; target (later: result stash)
    movdqu [rsp+410h], xmm6
    movdqu [rsp+420h], xmm7
    movdqu [rsp+430h], xmm8
    movdqu [rsp+440h], xmm9
    movdqu [rsp+450h], xmm10
    movdqu [rsp+460h], xmm11
    movdqu [rsp+470h], xmm12
    movdqu [rsp+480h], xmm13
    movdqu [rsp+490h], xmm14
    movdqu [rsp+4A0h], xmm15
    ; copy guest outgoing area [guest_rsp+8, +0x408) to [rsp, rsp+0x400)
    mov rax, [rcx+32]
    lea rax, [rax+8]
    xor edx, edx
copy1:
    mov rcx, [rax+rdx]
    mov [rsp+rdx], rcx
    add rdx, 8
    cmp rdx, COPY_BYTES
    jb copy1
    mov rax, [rsp+400h]
    movdqu xmm0, [rax+184]
    movdqu xmm1, [rax+200]
    movdqu xmm2, [rax+216]
    movdqu xmm3, [rax+232]
    movdqu xmm4, [rax+248]
    movdqu xmm5, [rax+264]
    movdqu xmm6, [rax+280]
    movdqu xmm7, [rax+296]
    movdqu xmm8, [rax+312]
    movdqu xmm9, [rax+328]
    movdqu xmm10, [rax+344]
    movdqu xmm11, [rax+360]
    movdqu xmm12, [rax+376]
    movdqu xmm13, [rax+392]
    movdqu xmm14, [rax+408]
    movdqu xmm15, [rax+424]
    mov rcx, [rax+8]
    mov rdx, [rax+16]
    mov rbx, [rax+24]
    mov rbp, [rax+40]
    mov rsi, [rax+48]
    mov rdi, [rax+56]
    mov r8,  [rax+64]
    mov r9,  [rax+72]
    mov r10, [rax+80]
    mov r11, [rax+88]
    mov r12, [rax+96]
    mov r13, [rax+104]
    mov r14, [rax+112]
    mov r15, [rax+120]
    mov rax, [rax]
    call qword ptr [rsp+408h]
    mov [rsp+408h], rax            ; stash result where target was
    mov rax, [rsp+400h]
    mov [rax+8], rcx
    mov [rax+16], rdx
    mov [rax+24], rbx
    mov [rax+40], rbp
    mov [rax+48], rsi
    mov [rax+56], rdi
    mov [rax+64], r8
    mov [rax+72], r9
    mov [rax+80], r10
    mov [rax+88], r11
    mov [rax+96], r12
    mov [rax+104], r13
    mov [rax+112], r14
    mov [rax+120], r15
    mov rcx, [rsp+408h]
    mov [rax], rcx
    movdqu [rax+184], xmm0
    movdqu [rax+200], xmm1
    movdqu [rax+216], xmm2
    movdqu [rax+232], xmm3
    movdqu [rax+248], xmm4
    movdqu [rax+264], xmm5
    movdqu [rax+280], xmm6
    movdqu [rax+296], xmm7
    movdqu [rax+312], xmm8
    movdqu [rax+328], xmm9
    movdqu [rax+344], xmm10
    movdqu [rax+360], xmm11
    movdqu [rax+376], xmm12
    movdqu [rax+392], xmm13
    movdqu [rax+408], xmm14
    movdqu [rax+424], xmm15
    ; no outgoing-area copy-back (see the header): just consume the fake
    ; return address the lifted call pushed
    add qword ptr [rax+32], 8
    mov rax, [rax]                 ; return guest rax to the C caller
    movdqu xmm6, [rsp+410h]
    movdqu xmm7, [rsp+420h]
    movdqu xmm8, [rsp+430h]
    movdqu xmm9, [rsp+440h]
    movdqu xmm10, [rsp+450h]
    movdqu xmm11, [rsp+460h]
    movdqu xmm12, [rsp+470h]
    movdqu xmm13, [rsp+480h]
    movdqu xmm14, [rsp+490h]
    movdqu xmm15, [rsp+4A0h]
    add rsp, 4B8h
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
call_native ENDP

; callback_bridge - every runtime-generated callback stub jumps here with
; the guest VA in r10. Captures the argument registers into a
; callback_regs_t at [rsp+20h] and calls invoke_guest_callback.
callback_bridge PROC FRAME
    push rbx
    .pushreg rbx
    push rbp
    .pushreg rbp
    push rsi
    .pushreg rsi
    push rdi
    .pushreg rdi
    push r12
    .pushreg r12
    push r13
    .pushreg r13
    push r14
    .pushreg r14
    push r15
    .pushreg r15
    sub rsp, 0C8h
    .allocstack 0C8h
    .endprolog
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], rbx
    lea rax, [rsp+0C8h+40h]         ; caller rsp (at the return address)
    mov [rsp+40h], rax
    mov [rsp+0B8h], rax             ; orig_rsp (struct offset 0x98 from +20h)
    mov [rsp+48h], rbp
    mov [rsp+50h], rsi
    mov [rsp+58h], rdi
    mov [rsp+60h], r8
    mov [rsp+68h], r9
    mov [rsp+70h], r10
    mov [rsp+78h], r11
    mov [rsp+80h], r12
    mov [rsp+88h], r13
    mov [rsp+90h], r14
    mov [rsp+98h], r15
    movdqu [rsp+0A0h], xmm0
    mov [rsp+0B0h], r10             ; guest_va (struct offset 0x90 from +20h)
    lea rcx, [rsp+20h]
    call invoke_guest_callback
    movdqu xmm0, [rsp+0A0h]
    add rsp, 0C8h
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
callback_bridge ENDP

END
