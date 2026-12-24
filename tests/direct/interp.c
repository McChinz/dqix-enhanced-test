/* Random programs through the interpreter (interp.c), which picks each instruction's code from a table; built a second time
 * with -DINTERP_PLAIN it asks for one kind after another. run.py compares what the two print: registers, flags, memory, cycles
 * and everything they asked of the rest, for each program. -DARM7: the other CPU's. */
#include <setjmp.h>
#include <stdarg.h>
#include "direct.h"
uint8_t g_main_ram[MAIN_RAM_MAX], g_itcm[ITCM_SIZE], g_dtcm[DTCM_SIZE], g_wram7[WRAM7_SIZE], g_direct_filter[2][0x2000];
uint32_t g_main_ram_size = 0x1000, g_dtcm_base = 0x027E0000, g_overlay_area_start = 0x02000F00, g_overlay_area_end = 0x02001000, g_cyc, g_cyc7;
int g_dtcm_enabled = 1, g_itcm_enabled = 1, g_tx_any; uint8_t* g_rom; size_t g_rom_size;
void RUN_IT(Core* k, uint32_t target, uint32_t exit_lr, uint32_t exit_sp);
static jmp_buf out; static uint64_t H; static int left; static Cpu C; static Core K;
static uint32_t rs = 1; static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static void note(uint32_t a, uint32_t b) { H = (H ^ a) * 0x100000001B3ull; H = (H ^ b) * 0x100000001B3ull; if (--left <= 0) longjmp(out, 1); }
#define RD(n, t) t n(uint32_t a) { note(a, sizeof(t)); return (t)(a * 0x9E3779B1u >> 7); }
#define WR(n, t) void n(uint32_t a, t v) { note(a, (uint32_t)v ^ 0x80000000u); if ((a >> 24) == 2) memcpy(&g_main_ram[a & (g_main_ram_size - sizeof v)], &v, sizeof v); }
RD(mem_read8, uint8_t) RD(mem_read16, uint16_t) RD(mem_read32, uint32_t) WR(mem_write8, uint8_t) WR(mem_write16, uint16_t) WR(mem_write32, uint32_t)
RD(mem7_read8, uint8_t) RD(mem7_read16, uint16_t) RD(mem7_read32, uint32_t) WR(mem7_write8, uint8_t) WR(mem7_write16, uint16_t) WR(mem7_write32, uint32_t)
void recomp_budget_expired(Cpu* c) { if (left < (1 << 29)) left -= 300; note(1, g_cyc); note(2, g_cyc7); g_cyc = g_cyc7 = 0; }
void rt_fatal(const char* f, ...) { va_list v; va_start(v, f); (void)va_arg(v, uint32_t); uint32_t a = va_arg(v, uint32_t); H = (H ^ a) * 0x100000001B3ull; longjmp(out, 2); }
void bios_swi(Cpu* c, uint32_t n) { note(3, n ^ c->at); } void bios7_swi(Cpu* c, uint32_t n) { note(4, n ^ c->at); }
uint32_t cp15_read(Cpu* c, uint32_t a, uint32_t b, uint32_t d, uint32_t e) { note(a << 16 | b << 8 | d, e); return a + b * 3 + d * 5 + e; }
void cp15_write(Cpu* c, uint32_t a, uint32_t b, uint32_t d, uint32_t e, uint32_t v) { note(a << 16 | b << 8 | d | e << 24, v); }
void cpu_breakpoint(Cpu* c, uint32_t a, uint32_t n) { note(a, n); }
void cpu_exception_return(Cpu* c, uint32_t a) { note(5, a); }
uint32_t cpu_read_spsr(Cpu* c) { return 0x6000001Fu; }
void cpu_write_cpsr_ctl(Cpu* c, uint32_t v, uint32_t m) { note(v & m, m); } void cpu_write_spsr(Cpu* c, uint32_t v, uint32_t m) { note(v & m, ~m); }
int direct_call_special(uint32_t a) { return 0; } const RecompFunc* direct_find(Core* k, uint32_t a) { return NULL; } const RecompFunc* dispatch_find(Core* k, uint32_t a) { return NULL; }
void dispatch_call(Cpu* c, uint32_t a, uint32_t b) {} int gx_tag_begin(int a) { return 0; } void gx_tag_end(int a) {}
#ifdef ARM7
void interp9_run(Core* k, uint32_t a, uint32_t b, uint32_t c) {}
#else
void interp7_run(Core* k, uint32_t a, uint32_t b, uint32_t c) {}
#endif
static int fits(uint32_t w) {                                   /* an instruction there is (the others end the program) */
    uint32_t op = w >> 25 & 7, lo = w >> 4 & 15;
    if (w >> 28 == 15) return op == 5;
    if (op == 3) return !(lo & 1);
    if (op == 6) return 0;
    if (op == 7) return w >> 24 & 1 || (lo & 1 && (w >> 8 & 15) == 15);
    if (op == 0 && (w & 0x90) == 0x90) return lo == 9 ? (w >> 24 & 1 ? (w >> 20 & 0xB) == 0 : (w >> 21 & 7) != 2 && (w >> 21 & 7) != 3) : 1;
    if ((op == 0 || op == 1) && (w >> 23 & 3) == 2 && !(w >> 20 & 1) && op == 0 && lo) { uint32_t m = w >> 21 & 3; return (lo == 1 && (m & 1)) || (lo == 3 && m == 1) || lo == 5 || (lo & 9) == 8; }
    return 1;
}
static uint32_t arm(void) {
    for (;;) {
        uint32_t w = rnd(); w ^= rnd() << 7;
        if (rnd() % 4) w = (w & 0x0FFFFFFFu) | 0xE0000000u;
        if (rnd() % 3) w = (w & 0xF1FFFFFFu) | (rnd() % 5) << 25;
        if ((w >> 25 & 7) == 5 && rnd() % 4) continue;
        if ((w >> 12 & 15) == 15 && rnd() % 8) continue;
        if (fits(w)) return w;
    }
}
static uint32_t thumb(void) { for (;;) { uint32_t w = rnd() >> 9 & 0xFFFF; if ((w >> 12 == 0xB && (w >> 8 & 15) != 0 && (w >> 9 & 3) != 2) || w >> 11 == 0x1D || (w >> 11 == 0x1F) || (w >> 8) == 0xDE || (w >> 12 == 0xB && rnd() % 4)) continue; return w; } }
int main(int argc, char** argv) {
    long n = argc > 1 ? atol(argv[1]) : 200000; long ends[3] = { 0, 0, 0 };
    K.cpu = &C; K.name = "test"; K.id = 0;
#ifdef ARM7
    K.id = 1;
#endif
    for (volatile long i = 0; i < n; i++) {
        rs = (uint32_t)i * 2654435761u + 12345u;
        int t = rnd() & 1; H = 0xCBF29CE484222325ull; left = 3000; g_cyc = g_cyc7 = 0; g_tx_any = rnd() % 16 == 0;
        for (uint32_t k = 0; k < 0x1000; k += t ? 2 : 4) { uint32_t w = t ? thumb() : arm(); memcpy(g_main_ram + k, &w, t ? 2 : 4); }
        { uint32_t back = t ? 0xE400u : 0xEAFFFC00u; memcpy(g_main_ram + (t ? 0xFFE : 0xFFC), &back, t ? 2 : 4); }   /* round and round */
        for (uint32_t k = 0; k < ITCM_SIZE; k += 0x1000) memcpy(g_itcm + k, g_main_ram, 0x1000);   /* (its other memories the same) */
        for (uint32_t k = 0; k < DTCM_SIZE; k += 0x1000) memcpy(g_dtcm + k, g_main_ram, 0x1000);
        for (uint32_t k = 0; k < WRAM7_SIZE; k += 0x1000) memcpy(g_wram7 + k, g_main_ram, 0x1000);
        memset(&C, 0, sizeof C);
        for (int k = 0; k < 15; k++) C.r[k] = rnd() % 4 ? 0x02000000u + (rnd() & 0xFFF) : rnd() % 2 ? rnd() % 64 : rnd() % 2 ? 0x027E0000u + (rnd() & 0x3FFF) : rnd();
        C.n = rnd() & 1; C.z = rnd() & 1; C.cf = rnd() & 1; C.v = rnd() & 1;
        volatile int how = setjmp(out);
        if (!how) { RUN_IT(&K, 0x02000000u + (rnd() & 0xFFC) + t, 0xFFFFFFE0u, 0); }
        ends[how]++;
        for (int k = 0; k < 15; k++) H = (H ^ C.r[k]) * 0x100000001B3ull;
        H = (H ^ (C.n | C.z << 1 | C.cf << 2 | C.v << 3 | C.q << 4)) * 0x100000001B3ull; H = (H ^ (uint64_t)(g_cyc + g_cyc7) << 32) * 0x100000001B3ull;
        for (uint32_t k = 0; k < 0x1000; k += 8) { uint64_t v; memcpy(&v, g_main_ram + k, 8); H = (H ^ v) * 0x100000001B3ull; }
        printf("%016llx\n", (unsigned long long)H);
    }
    fprintf(stderr, "programs %ld, ended by a return %ld, their length %ld, no such instruction %ld\n", n, ends[0], ends[1], ends[2]);
    return 0;
}
