/* The "direct" build (-DDQIX_DIRECT): the game's code is not compiled beforehand; the interpreter runs it
 * straight from the ROM (interp.c). For systems that can't run the build tools, like Android: the program has
 * nothing of the game in it, and takes any version of the ROM, hacks included. direct.c stands in for what
 * recomp/build.py would have made: the table of functions the runtime replaces or hooks, and the overlays. */
#pragma once
#include "nds.h"
#include "dispatch.h"
#ifdef DQIX_DIRECT
typedef struct { int ovl; uint32_t addr; void (*fn)(Cpu*); const char* name; } DirectHook;
#define DIRECT_POPS_LR 2                      /* RecompFunc.size: returns to the address on the stack (OS_IrqHandler_ThreadSwitch) */
extern uint8_t g_direct_filter[2][0x2000];    /* per CPU, a bit per (address / 2) % 65536: a hook may be there */
static inline int direct_maybe(int cpu, uint32_t a) { uint32_t i = (a >> 1) & 0xFFFF; return (g_direct_filter[cpu][i >> 3] >> (i & 7)) & 1; }
void direct_init(void);
const RecompFunc* direct_find(Core* k, uint32_t addr);
int direct_call_special(uint32_t at);         /* a call the build would have changed: 0 no, -1 left out, else its 3D tag */
#endif
