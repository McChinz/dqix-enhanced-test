/* A tiny DS program for testing the direct build (Android) without the game: it uses the hardware and the SDK's thread
 * switches the way DQIX does, at the addresses the runtime replaces them (the European ROM's). Nothing of the game is in it. */
typedef unsigned int u32; typedef unsigned short u16; typedef unsigned char u8; typedef volatile u32 vu32; typedef volatile u16 vu16;
#define R32(a) (*(vu32*)(a))
#define R16(a) (*(vu16*)(a))
#define OUT ((vu32*)0x02300000)          /* results: the test reads them from a memory dump */

typedef struct { u32 ctx[25], pad[(0x64 - 100) / 4 + 0]; u32 state, next, id, prio, r[24]; } Thread;   /* +0x64 state, +0x68 next */
#define THREADINFO 0x02111304            /* +0 u16 reschedule, +4 current, +8 list, +0xC callback */
extern void irq_entry(void);
#define SaveContext ((int (*)(Thread*))0x020C7D44)
#define LoadContext ((void (*)(Thread*))0x020C7D90)

static vu32 vblanks, spins, a_runs, b_runs;
static Thread tmain, tb;
static u32 stack_b[1024];

u32 fib(u32 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
/* a function whose caller calls it again from the same place, deeper down (interp.c: exit_sp) */
static u32 nest(u32 n, u32 (*f)(u32, void*), void* g) { return n ? f(n - 1, g) + 1 : 0; }
static u32 bounce(u32 n, void* g) { return nest(n, bounce, g); }

void vblank_irq(void) {
    vblanks++;
    R32(0x04000214) = 1;                 /* IF */
    R32(0x027E3FF8) |= 1;                /* the BIOS's flags */
    if (tb.state == 0 && tb.id == 2 && vblanks >= 4) {   /* wake thread B from the interrupt, as OS_WakeupThread does */
        tb.state = 1; R16(THREADINFO) = 1;
    }
}
static void switch_to(Thread* me, Thread* to) {
    R32(THREADINFO + 4) = (u32)to;
    if (SaveContext(me)) return;
    LoadContext(to);
}
static void thread_b(void* arg) {
    OUT[8] = (u32)arg;
    for (;;) {
        b_runs++;
        tb.state = 0;                    /* sleep: back to the main thread; the interrupt wakes us */
        switch_to(&tb, &tmain);
    }
}
static void gx(int x, int y, int z) { R32(0x0400048C) = (u32)(x & 0xFFFF) | (u32)y << 16; R32(0x0400048C) = (u32)(z & 0xFFFF); }
#ifdef MODELS
#include "models.h"                       /* made by run.py: { port, value } pairs */
static void draw(u32 f) {
    if (f < 3) {                                                /* the textures (bank A), and a two-tone toon table */
        *(volatile u8*)0x04000240 = 0x80;
        for (u32 i = 0; i < sizeof TEXELS / 2; i++) R16(0x06800000 + i * 2) = TEXELS[i];
        *(volatile u8*)0x04000240 = 0x83;
        for (u32 i = 0; i < 32; i++) R16(0x04000380 + i * 2) = i < 14 ? 0x4210 : 0x7FFF;
        R16(0x04000060) = 0x0001;
    }
    for (u32 i = 0; i < sizeof MODEL / sizeof MODEL[0]; i++) R32(0x04000400 + (MODEL[i][0] & 0xFFF)) = MODEL[i][1] + (MODEL[i][0] >> 12 ? (f & 0x3FFF) : 0);   /* (0x1000: a texture that runs along) */
    R32(0x04000540) = 2;
}
#else
static void draw(u32 f) {
    R32(0x04000580) = 0 | 0 << 8 | 255 << 16 | 191u << 24;   /* viewport */
    for (int m = 0; m < 3; m++) { R32(0x04000440) = (u32)m; R32(0x04000454) = 0; }
    R32(0x040004A4) = 31 << 16 | 0xC0 | 5 << 24;             /* polygon: both sides, solid */
    R32(0x04000500) = 0;                                      /* triangles */
    int s = (int)(f & 63) * 8;
    R32(0x04000480) = 31;        gx(-0xC00, -0xC00 + s, 0);
    R32(0x04000480) = 31 << 5;   gx(0xC00, -0xC00, 0);
    R32(0x04000480) = 31 << 10;  gx(0, 0xC00 - s, 0);
    R32(0x04000504) = 0;
    R32(0x04000540) = 0;                                      /* swap */
}
#endif
void main9(void) {
    OUT[0] = 0x39515144;
    OUT[1] = fib(15);
    OUT[2] = bounce(20, 0);
    /* memory: is 0x027B0000 its own, or a mirror of 0x023B0000? and the block the start-up code put there */
    OUT[3] = R32(0x027B0000);
    R32(0x027B1000) = 0x11111111; R32(0x023B1000) = 0x22222222; OUT[4] = R32(0x027B1000);
    /* the divider */
    R16(0x04000280) = 0; R32(0x04000290) = 1000000; R32(0x04000298) = 7; OUT[5] = R32(0x040002A0);
    /* video: the 3D on the top screen, a colour bar of sprites' backdrop on the other */
    R16(0x04000304) = 0x820F; R32(0x04000000) = 0x00010108; R32(0x04001000) = 0x00010000;
    R32(0x04000060) = 0; R32(0x04000350) = 0x1F0000 | 0x2108; R16(0x04000354) = 0x7FFF;
    R16(0x05000400) = 0x7C1F;
#ifdef NAMING
    /* the touch screen like the game's naming screen (boxes only): frontend_sdl.c, name_kb_update */
    R16(0x04000304) = 0x820F; *(volatile u8*)0x04000242 = 0x84;
    R32(0x04001000) = 0x00010805; R16(0x0400100E) = 0x4084; R16(0x04001030) = 0x100; R16(0x04001032) = 0; R16(0x04001034) = 0; R16(0x04001036) = 0x100;
    R32(0x04001038) = 0; R32(0x0400103C) = 0;
    for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++) {
        int dark = (y >= 8 && y < 25 && ((x >= 12 && x < 98) || x >= 118)) || (y >= 31 && y < 51 && x >= 78 && x < 178) || (y >= 52 && y < 156 && x >= 12 && x < 244);
        int key = y >= 56 && y < 152 && x >= 16 && x < 240 && (x & 15) > 2 && (x & 15) < 13 && (y & 15) > 2 && (y & 15) < 13;
        R16(0x06200000 + (u32)(y * 256 + x) * 2) = (u16)(0x8000 | (key ? 0x7FFF : dark ? 0x1084 : 10 << 10 | 19 << 5 | 25));
    }
#endif
    /* interrupts */
    R32(0x027E3FFC) = (u32)irq_entry;
    tmain.id = 1; tmain.state = 1; tmain.next = 0;
    tb.id = 2; tb.state = 0; tb.next = (u32)&tmain;
    R32(THREADINFO + 4) = (u32)&tmain; R32(THREADINFO + 8) = (u32)&tb;   /* B first: the more urgent */
    tb.ctx[0] = 0x1F; tb.ctx[1] = 0xB0B; tb.ctx[14] = (u32)(stack_b + 1020); tb.ctx[15] = 0xFFFF1000; tb.ctx[16] = (u32)thread_b + 4;
    R16(0x04000004) = 8; R32(0x04000210) = 1; R32(0x04000208) = 1;
    __asm__ volatile("mrs r0, cpsr\n bic r0, r0, #0x80\n msr cpsr_c, r0" ::: "r0");
    switch_to(&tmain, &tb);                                   /* a switch asked for; B sleeps at once and comes back here */
    OUT[9] = b_runs;
    for (u32 f = 0;; f++) {
        draw(f);
        u32 t = vblanks;
        while (vblanks == t) { spins++; a_runs++; }           /* a loop only an interrupt ends; B runs from it */
        OUT[6] = vblanks; OUT[7] = b_runs; OUT[10] = spins;
        if (f == 20) { u32 s = 0; for (u32 k = 0; k < 4; k++) s += fib(16); OUT[11] = s; }
    }
}
