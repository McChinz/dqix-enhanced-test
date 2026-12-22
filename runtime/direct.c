/* See direct.h. */
#include "direct.h"
#ifdef DQIX_DIRECT
#include "direct_tab.h"

const RecompFunc g_recomp_funcs[1] = { { -1, 0, 0, NULL, "" } };
const unsigned g_recomp_func_count = 0;
const RecompFunc g_recomp7_funcs[1] = { { -1, 0, 0, NULL, "" } };
const unsigned g_recomp7_func_count = 0;

#define NWRAP (int)(sizeof DIRECT_WRAP / sizeof DIRECT_WRAP[0])
#define NHLE  (int)(sizeof DIRECT_HLE / sizeof DIRECT_HLE[0])
#define NOVL  (int)(sizeof DIRECT_OVL / sizeof DIRECT_OVL[0])
uint8_t g_direct_filter[2][0x2000];
static RecompFunc g_hook[2][NWRAP + NHLE + 4];
static int g_nhook[2];

void interp_call(Core* k, uint32_t target);
void overlay_code_range(int id, uint32_t start, uint32_t end);   /* dispatch.c */
int overlay_has(int id, uint32_t addr);

static uint32_t here(int ovl, uint32_t a) { return ovl < 0 ? usa_main(a) : a; }
static void add(int cpu, int ovl, uint32_t addr, uint32_t size, void (*fn)(Cpu*), const char* name) {
    RecompFunc* f = &g_hook[cpu][g_nhook[cpu]++];
    f->ovl_id = ovl; f->addr = addr; f->size = size; f->fn = fn; f->name = name;
    uint32_t i = (addr >> 1) & 0xFFFF; g_direct_filter[cpu][i >> 3] |= (uint8_t)(1 << (i & 7));
}
void fn_a7w_037fca58(Cpu* c); void fn_a7w_037fca8c(Cpu* c); void fn_a7w_037fb528(Cpu* c);

void direct_init(void) {
    for (int i = 0; i < NHLE; i++) {
        const DirectHook* h = &DIRECT_HLE[i];
        add(0, h->ovl, here(h->ovl, h->addr), h->fn == hle_OS_IrqHandler_ThreadSwitch ? DIRECT_POPS_LR : 1, h->fn, h->name);
    }
    /* A hack changes the game's own tables and functions (six in the party, say): of the hooks, which know the
     * original's, only the ones for the letters stay. */
    for (int i = 0; i < NWRAP; i++) {
        const DirectHook* h = &DIRECT_WRAP[i];
        if (rom_is_hack() && i > 2) break;
        add(0, h->ovl, here(h->ovl, h->addr), 1, h->fn, h->name);
    }
    add(1, -1, 0x037fca58, 1, fn_a7w_037fca58, "OS_SaveContext");
    add(1, -1, 0x037fca8c, 1, fn_a7w_037fca8c, "OS_LoadContext");
    add(1, -1, 0x037fb528, DIRECT_POPS_LR, fn_a7w_037fb528, "OS_IrqHandler_ThreadSwitch");
    for (int i = 0; i < NOVL; i++) overlay_code_range((int)DIRECT_OVL[i][0], DIRECT_OVL[i][1], DIRECT_OVL[i][2]);
}

const RecompFunc* direct_find(Core* k, uint32_t addr) {
    addr &= ~1u;
    for (int i = 0; i < g_nhook[k->id]; i++) {
        const RecompFunc* f = &g_hook[k->id][i];
        if ((f->addr & ~1u) == addr && (f->ovl_id < 0 || overlay_has(f->ovl_id, addr))) return f;
    }
    return NULL;
}

/* the game's own code of the function under hook i (its first instruction isn't looked up again) */
static void direct_original(Cpu* c, int i) {
    (void)c;
    interp_call(&g_c9, here(DIRECT_WRAP[i].ovl, DIRECT_WRAP[i].addr));
}

int direct_call_special(uint32_t at) {
    for (size_t i = 0; i < sizeof DIRECT_PATCH / sizeof DIRECT_PATCH[0]; i++)      /* (each a call taken out: a NOP) */
        if (at == DIRECT_PATCH[i][1] && overlay_has((int)DIRECT_PATCH[i][0], at)) return -1;
    for (size_t i = 0; i < sizeof DIRECT_TAGS / sizeof DIRECT_TAGS[0]; i++)
        if (at == usa_main(DIRECT_TAGS[i][0])) return (int)DIRECT_TAGS[i][1];
    return 0;
}
#endif
