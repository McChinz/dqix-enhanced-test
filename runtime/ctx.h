/* ucontext's three functions for systems without them (Android's C library has none), in a few instructions:
 * no system calls either, unlike swapcontext, which saves the signal mask (two switches a scanline add up).
 * Used by the direct build on ARM64 and x86-64; elsewhere the system's own. */
#pragma once
#include <stddef.h>
#if defined(DQIX_DIRECT) && !defined(_WIN32) && !defined(__APPLE__) && (defined(__aarch64__) || defined(__x86_64__))
typedef struct RtCtx { void* sp; struct { void* ss_sp; size_t ss_size; } uc_stack; struct RtCtx* uc_link; } RtCtx;
void rt_ctx_switch(void** save_sp, void* sp);
void rt_ctx_make(RtCtx* c, void (*fn)(void));
#define ucontext_t RtCtx
#define getcontext(c) ((void)(c))
#define makecontext(c, fn, argc) rt_ctx_make((c), (void (*)(void))(fn))
#define swapcontext(from, to) rt_ctx_switch(&(from)->sp, (to)->sp)
static inline void rt_ctx_set(RtCtx* c) { void* gone; rt_ctx_switch(&gone, c->sp); }
#define setcontext(c) rt_ctx_set(c)
#else
#include <ucontext.h>
#endif
