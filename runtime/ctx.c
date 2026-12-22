/* See ctx.h: the registers a function call must keep go on the old stack, and come from the new one. */
#include <stdint.h>
#include <string.h>
#include "ctx.h"
#ifdef setcontext
#if defined(__aarch64__)
__asm__(".text\n.p2align 4\n.globl rt_ctx_switch\n.hidden rt_ctx_switch\n.type rt_ctx_switch, %function\nrt_ctx_switch:\n"
        "  sub sp, sp, #176\n"
        "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n  stp x25, x26, [sp, #48]\n"
        "  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
        "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
        "  mov x9, sp\n  str x9, [x0]\n  mov sp, x1\n"
        "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n  ldp x25, x26, [sp, #48]\n"
        "  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
        "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
        "  add sp, sp, #176\n  ret\n.size rt_ctx_switch, .-rt_ctx_switch\n");
#define FRAME 176
#define RETURN_AT 88                      /* x30 */
#else
__asm__(".text\n.p2align 4\n.globl rt_ctx_switch\n.hidden rt_ctx_switch\n.type rt_ctx_switch, @function\nrt_ctx_switch:\n"
        "  push %rbp\n  push %rbx\n  push %r12\n  push %r13\n  push %r14\n  push %r15\n"
        "  mov %rsp, (%rdi)\n  mov %rsi, %rsp\n"
        "  pop %r15\n  pop %r14\n  pop %r13\n  pop %r12\n  pop %rbx\n  pop %rbp\n  ret\n.size rt_ctx_switch, .-rt_ctx_switch\n");
#define FRAME 64                          /* six registers, the return address, and one word so a call's alignment holds */
#define RETURN_AT 48
#endif
void rt_ctx_make(RtCtx* c, void (*fn)(void)) {
    uintptr_t top = ((uintptr_t)c->uc_stack.ss_sp + c->uc_stack.ss_size) & ~(uintptr_t)15;
    char* sp = (char*)top - FRAME;
    memset(sp, 0, FRAME);
    memcpy(sp + RETURN_AT, &fn, sizeof fn);
    c->sp = sp;
}
#endif
