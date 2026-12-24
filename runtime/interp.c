/* ARMv5TE interpreter (ARM + Thumb) for code that isn't recompiled: code the
 * game decrypts or writes at run time (DQIX's anti-piracy in overlay 29 is
 * encrypted in the ROM and decrypted in place before it runs).
 *
 * interp_call() runs from `target` until control comes back to the return
 * address that was in lr on entry. Whenever interpreted code reaches the
 * entry of a recompiled function it calls the native version instead. */
#include <string.h>
#include "nds.h"
#include "dispatch.h"

#ifdef DQIX_DIRECT
/* The direct build (direct.h) runs the whole game here: this file is compiled twice, once per CPU (interp7.c), with
 * memory reached directly where that is safe, and each instruction's cycles counted like the recompiler does
 * (recomp/build.py: insn_cycles), so the game takes as long as on the DS. */
#include "direct.h"
#include "text_hd.h"
#ifndef INTERP7
#define ID 0
#define CYCLES g_cyc
#define SYNC_AT 512u
static inline uint8_t* fast_mem(uint32_t a) {
    if ((a >> 24) == 2) return g_dtcm_enabled && (a & ~(DTCM_SIZE - 1)) == g_dtcm_base ? &g_dtcm[a & (DTCM_SIZE - 1)] : &g_main_ram[a & (g_main_ram_size - 1)];
    if (a - 0x01000000u < 0x01000000u && g_itcm_enabled) return &g_itcm[a & (ITCM_SIZE - 1)];
    return NULL;
}
/* (writes to main memory: the overlays and the letters' tags are told, as in mem.c) */
static inline uint8_t* fast_wmem(uint32_t a) {
    if ((a >> 24) != 2) return NULL;
    if (g_dtcm_enabled && (a & ~(DTCM_SIZE - 1)) == g_dtcm_base) return &g_dtcm[a & (DTCM_SIZE - 1)];
    if (g_tx_any || (a >= g_overlay_area_start && a < g_overlay_area_end)) return NULL;
    return &g_main_ram[a & (g_main_ram_size - 1)];
}
#else
#define ID 1
#define CYCLES g_cyc7
#define SYNC_AT 2048u
static inline uint8_t* fast_mem(uint32_t a) {
    if ((a >> 24) == 2) return &g_main_ram[a & (g_main_ram_size - 1)];
    if (a - 0x03800000u < 0x00800000u) return &g_wram7[a & (WRAM7_SIZE - 1)];
    return NULL;
}
static inline uint8_t* fast_wmem(uint32_t a) { return fast_mem(a); }
#endif
extern uint32_t CYCLES;
/* The time is kept in a register while instructions follow each other (cy points to it, and falls away): whatever else is
 * called is told it before, and it is taken back after. */
#define TOLD(x) do { CYCLES = *cy; x; *cy = CYCLES; } while (0)
static __attribute__((noinline)) uint32_t rd8_far(uint32_t a, uint32_t t)  { CYCLES = t; return ID ? mem7_read8(a) : mem_read8(a); }
static __attribute__((noinline)) uint32_t rd16_far(uint32_t a, uint32_t t) { CYCLES = t; return ID ? mem7_read16(a) : mem_read16(a); }
static __attribute__((noinline)) uint32_t rd32_far(uint32_t a, uint32_t t) { CYCLES = t; return ID ? mem7_read32(a) : mem_read32(a); }
static __attribute__((noinline)) void wr8_far(uint32_t a, uint32_t v, uint32_t t)  { CYCLES = t; if (ID) mem7_write8(a, (uint8_t)v); else mem_write8(a, (uint8_t)v); }
static __attribute__((noinline)) void wr16_far(uint32_t a, uint32_t v, uint32_t t) { CYCLES = t; if (ID) mem7_write16(a, (uint16_t)v); else mem_write16(a, (uint16_t)v); }
static __attribute__((noinline)) void wr32_far(uint32_t a, uint32_t v, uint32_t t) { CYCLES = t; if (ID) mem7_write32(a, v); else mem_write32(a, v); }
#define FAR static inline __attribute__((always_inline))
FAR uint32_t rd8(uint32_t* cy, uint32_t a)  { uint8_t* p = fast_mem(a); if (__builtin_expect(p != NULL, 1)) return *p; uint32_t v = rd8_far(a, *cy); *cy = CYCLES; return v; }
FAR uint32_t rd16(uint32_t* cy, uint32_t a) { a &= ~1u; uint8_t* p = fast_mem(a); if (__builtin_expect(p != NULL, 1)) { uint16_t v; memcpy(&v, p, 2); return v; } uint32_t v = rd16_far(a, *cy); *cy = CYCLES; return v; }
FAR uint32_t rd32(uint32_t* cy, uint32_t a) { a &= ~3u; uint8_t* p = fast_mem(a); if (__builtin_expect(p != NULL, 1)) { uint32_t v; memcpy(&v, p, 4); return v; } uint32_t v = rd32_far(a, *cy); *cy = CYCLES; return v; }
FAR void wr8(uint32_t* cy, uint32_t a, uint8_t v)   { uint8_t* p = fast_wmem(a); if (__builtin_expect(p != NULL, 1)) *p = v; else { wr8_far(a, v, *cy); *cy = CYCLES; } }
FAR void wr16(uint32_t* cy, uint32_t a, uint16_t v) { a &= ~1u; uint8_t* p = fast_wmem(a); if (__builtin_expect(p != NULL, 1)) memcpy(p, &v, 2); else { wr16_far(a, v, *cy); *cy = CYCLES; } }
FAR void wr32(uint32_t* cy, uint32_t a, uint32_t v) { a &= ~3u; uint8_t* p = fast_wmem(a); if (__builtin_expect(p != NULL, 1)) memcpy(p, &v, 4); else { wr32_far(a, v, *cy); *cy = CYCLES; } }
/* An instruction: from main memory, even where the data memory lies over it (the DS can't run code from that one). */
FAR uint32_t code32(uint32_t* cy, uint32_t a) { if (__builtin_expect((a >> 24) == 2, 1)) { uint32_t v; memcpy(&v, &g_main_ram[a & (g_main_ram_size - 4)], 4); return v; } return rd32(cy, a); }
FAR uint32_t code16(uint32_t* cy, uint32_t a) { if (__builtin_expect((a >> 24) == 2, 1)) { uint16_t v; memcpy(&v, &g_main_ram[a & (g_main_ram_size - 2)], 2); return v; } return rd16(cy, a); }
#define RD8(a)  rd8(cy, a)
#define RD16(a) rd16(cy, a)
#define RD32(a) rd32(cy, a)
#define WR8(a, v)  wr8(cy, a, v)
#define WR16(a, v) wr16(cy, a, v)
#define WR32(a, v) wr32(cy, a, v)
#define CYC(n) (*cy += (n))
/* time passes and interrupts are taken at calls and loops, as in recompiled code */
#define SYNC(s) do { if (__builtin_expect(CYCLES >= SYNC_AT, 0)) recomp_budget_expired((s)->c); } while (0)
#else
#define RD8  s->b->r8
#define RD16 s->b->r16
#define RD32 s->b->r32
#define WR8  s->b->w8
#define WR16 s->b->w16
#define WR32 s->b->w32
#define TOLD(x) do { x; } while (0)
#define CYC(n) ((void)0)
#define SYNC(s) ((void)0)
#endif

/* from dispatch.c */
const RecompFunc* dispatch_find(Core* k, uint32_t addr);

/* (into every one of the small functions at the end: there most of it is known beforehand and falls away) */
#ifdef DQIX_DIRECT
#define INTO static inline __attribute__((always_inline))
#define APART static __attribute__((noinline))
#else
#define INTO static
#define APART static
#endif

typedef struct { Core* k; Cpu* c; const Bus* b; uint32_t pc; int thumb; uint32_t cur; uint32_t exit_sp, exit_lr; } St;   /* pc, thumb: where a jump went; cur: from where */
enum { NEXT, DONE, JUMPED };              /* what an instruction leads to: the one after it, the end (returned), s->pc */

INTO uint32_t sx(uint32_t v, int bits) { uint32_t m = 1u << (bits - 1); return (v ^ m) - m; }
#define R(s, n_, extra) ((n_) == 15 ? a + 8 + (extra) : (s)->c->r[n_])     /* a = this instruction (ARM: Thumb has its own) */

INTO int cond_ok(Cpu* c, uint32_t cond) {
    switch (cond) {
    case 0: return c->z; case 1: return !c->z; case 2: return c->cf; case 3: return !c->cf;
    case 4: return c->n; case 5: return !c->n; case 6: return c->v; case 7: return !c->v;
    case 8: return c->cf && !c->z; case 9: return !c->cf || c->z;
    case 10: return c->n == c->v; case 11: return c->n != c->v;
    case 12: return !c->z && c->n == c->v; case 13: return c->z || c->n != c->v;
    default: return 1;
    }
}

/* Control transfer. Returns 1 when the interpreted function has returned. */
APART int jump(St* s, uint32_t target);

APART void do_call(St* s, uint32_t target, uint32_t ret) {
    /* bl/blx: lr = return address; native callee runs to completion */
    s->c->r[14] = ret;
#ifdef DQIX_DIRECT
    SYNC(s);
    if (!direct_maybe(ID, target)) { s->pc = target & ~1u; s->thumb = target & 1; return; }
#endif
    const RecompFunc* f = dispatch_find(s->k, target & ~1u);
    if (f) {
        f->fn(s->c);
        s->pc = ret & ~1u; s->thumb = ret & 1;
        return;
    }
    s->pc = target & ~1u; s->thumb = target & 1;
}

APART int jump(St* s, uint32_t target) {
    for (;;) {
#ifdef DQIX_DIRECT
        /* back at the return address, on the caller's stack: a function that calls its caller again passes that
         * address deeper down the stack, and isn't done */
        if ((target & ~1u) == s->exit_lr && s->c->r[13] >= s->exit_sp) return DONE;
        if ((target & ~1u) <= s->cur) SYNC(s);
        const RecompFunc* f = direct_maybe(ID, target) ? direct_find(s->k, target) : NULL;
        if (f && f->size == DIRECT_POPS_LR) { { uint32_t t_ = CYCLES, *cy = &t_; target = RD32(s->c->r[13]); } f->fn(s->c); continue; }
#else
        if ((target & ~1u) == s->exit_lr) return DONE;
        const RecompFunc* f = dispatch_find(s->k, target & ~1u);
#endif
        if (!f) { s->pc = target & ~1u; s->thumb = target & 1; return JUMPED; }
        /* tail call into recompiled code: it returns to the current lr */
        uint32_t tl = s->c->r[14];
        f->fn(s->c);
        target = tl;
    }
}

/* from an instruction, at a */
#define JUMP(target) do { uint32_t to_ = (target); int r_; s->cur = a; TOLD(r_ = jump(s, to_)); return r_; } while (0)
#define CALL(target, ret) do { uint32_t to_ = (target); s->cur = a; TOLD(do_call(s, to_, ret)); return JUMPED; } while (0)

INTO uint32_t shift_imm(St* s, uint32_t a, uint32_t w, uint32_t* carry) {
    uint32_t rm = w & 15, st = (w >> 5) & 3, amt = (w >> 7) & 31, v = R(s, rm, 0);
    Cpu* c = s->c;
    switch (st) {
    case 0: if (!amt) { *carry = c->cf; return v; } *carry = (v >> (32 - amt)) & 1; return v << amt;
    case 1: if (!amt) { *carry = v >> 31; return 0; } *carry = (v >> (amt - 1)) & 1; return v >> amt;
    case 2: if (!amt) { *carry = v >> 31; return (uint32_t)((int32_t)v >> 31); } *carry = (v >> (amt - 1)) & 1; return (uint32_t)((int32_t)v >> amt);
    default: if (!amt) { *carry = v & 1; return (c->cf << 31) | (v >> 1); } *carry = (v >> (amt - 1)) & 1; return ror32(v, amt);
    }
}

INTO uint32_t operand2(St* s, uint32_t a, uint32_t w, uint32_t* carry, int* regshift) {
    Cpu* c = s->c;
    *regshift = 0;
    if ((w >> 25) & 1) {
        uint32_t rot = ((w >> 8) & 15) * 2, v = ror32(w & 0xFF, rot);
        *carry = rot ? v >> 31 : c->cf;
        return v;
    }
    if (!((w >> 4) & 1)) return shift_imm(s, a, w, carry);
    *regshift = 1;
    uint32_t v = R(s, w & 15, 4), sh = R(s, (w >> 8) & 15, 4);
    switch ((w >> 5) & 3) {
    case 0: return lsl_rc(v, sh, c->cf, carry);
    case 1: return lsr_rc(v, sh, c->cf, carry);
    case 2: return asr_rc(v, sh, c->cf, carry);
    default: return ror_rc(v, sh, c->cf, carry);
    }
}

INTO uint32_t load(St* s, uint32_t* cy, uint32_t a, int kind) {
    switch (kind) {
    case 0: return ror32(RD32(a & ~3u), (a & 3) * 8);       /* word */
    case 1: return RD8(a);
    case 2: return RD16(a);
    case 3: return sx(RD8(a), 8);
    default: return sx(RD16(a), 16);
    }
}

/* Write to pc from a data-processing / load instruction. */
#define WRITE_PC(value, interwork) do { uint32_t v_ = (value); CYC(2); if (!(interwork)) v_ &= ~1u; JUMP(v_); } while (0)

/* ---------------------------------------------------------------- ARM */
/* instruction w, at a; its one cycle is counted */
INTO int do_arm(St* s, uint32_t a, uint32_t w, uint32_t* cy) {
    Cpu* c = s->c;
    uint32_t cond = w >> 28;
    if (cond == 0xF) {
        if (((w >> 25) & 7) == 5) {                                   /* blx imm */
            uint32_t t = a + 8 + (sx(w & 0xFFFFFF, 24) << 2) + (((w >> 24) & 1) << 1);
            CYC(2); CALL(t | 1, a + 4);
        }
        return 0;                                                     /* pld etc. */
    }
    if (cond != 14 && !cond_ok(c, cond)) { CYC(((w >> 25) & 7) == 5 ? 2 : 0); return 0; }
    uint32_t op = (w >> 25) & 7;
    uint32_t rn = (w >> 16) & 15, rd = (w >> 12) & 15, rs = (w >> 8) & 15, rm = w & 15;

    if (op == 0 && (w & 0x90) == 0x90 && ((w >> 5) & 3) == 0) {       /* multiply / swap */
        if ((w >> 24) & 1) {                                          /* swp */
            uint32_t addr = c->r[rn];
            if ((w >> 22) & 1) { uint32_t t = RD8(addr); WR8(addr, (uint8_t)c->r[rm]); c->r[rd] = t; }
            else { uint32_t t = load(s, cy, addr, 0); WR32(addr & ~3u, c->r[rm]); c->r[rd] = t; }
            return 0;
        }
        CYC(2);
        uint32_t mop = (w >> 21) & 7, S = (w >> 20) & 1;
        uint32_t m = c->r[rm], sv = c->r[rs];
        if (mop <= 1) {                                               /* mul / mla: Rd = bits 16-19, Rn = bits 12-15 */
            uint32_t r = m * sv + (mop ? c->r[rd] : 0);
            c->r[rn] = r;
            if (S) nz(c, r);
            return 0;
        }
        uint32_t hi = rn, lo = rd;
        uint64_t p = mop >= 6 ? (uint64_t)((int64_t)(int32_t)m * (int32_t)sv) : (uint64_t)m * sv;
        if (mop == 5 || mop == 7) p += ((uint64_t)c->r[hi] << 32) | c->r[lo];
        c->r[lo] = (uint32_t)p; c->r[hi] = (uint32_t)(p >> 32);
        if (S) { c->n = (uint32_t)(p >> 63); c->z = p == 0; }
        return 0;
    }
    if (op == 0 && (w & 0x90) == 0x90) {                              /* halfword / signed / doubleword */
        uint32_t P = (w >> 24) & 1, U = (w >> 23) & 1, I = (w >> 22) & 1, W = (w >> 21) & 1, L = (w >> 20) & 1;
        uint32_t sh = (w >> 5) & 3;
        uint32_t off = I ? (((w >> 4) & 0xF0) | (w & 15)) : R(s, rm, 0);
        uint32_t base = R(s, rn, 0);
        uint32_t ea = P ? (U ? base + off : base - off) : base;
        uint32_t nb = U ? base + off : base - off;
        int wb = (!P || W) && rn != 15;
        if (sh == 1 || L) {
            if (L) {
                CYC(1);
                uint32_t v = load(s, cy, ea, sh == 1 ? 2 : sh == 2 ? 3 : 4);
                if (wb) c->r[rn] = nb;
                if (rd == 15) WRITE_PC(v, 1);
                c->r[rd] = v;
            } else {
                WR16(ea, (uint16_t)R(s, rd, 4));
                if (wb) c->r[rn] = nb;
            }
            return 0;
        }
        if (sh == 2) { CYC(1); uint32_t v0 = RD32(ea), v1 = RD32(ea + 4); if (wb) c->r[rn] = nb; c->r[rd] = v0; c->r[rd + 1] = v1; }
        else { WR32(ea, c->r[rd]); WR32(ea + 4, c->r[rd + 1]); if (wb) c->r[rn] = nb; }
        return 0;
    }
    if ((op == 0 || op == 1) && ((w >> 23) & 3) == 2 && !((w >> 20) & 1)) {   /* misc */
        uint32_t lo4 = (w >> 4) & 15, mop = (w >> 21) & 3;
        if (op == 1 || lo4 == 0) {
            if (op == 0 && !(mop & 1)) { c->r[rd] = (w >> 22) & 1 ? cpu_read_spsr(c) : CPSR_GET(c); return 0; }  /* mrs */
            uint32_t v = op == 1 ? ror32(w & 0xFF, ((w >> 8) & 15) * 2) : c->r[rm];  /* msr */
            uint32_t mask = 0;
            for (int f = 0; f < 4; f++) if ((w >> (16 + f)) & 1) mask |= 0xFFu << (8 * f);
            if ((w >> 22) & 1) { TOLD(cpu_write_spsr(c, v, mask)); return 0; }
            if (mask & 0xF8000000) { c->n = v >> 31; c->z = (v >> 30) & 1; c->cf = (v >> 29) & 1; c->v = (v >> 28) & 1; c->q = (v >> 27) & 1; }
            if (mask & 0x07FFFFFF) TOLD(cpu_write_cpsr_ctl(c, v, mask & 0x07FFFFFF));
            return 0;
        }
        if (lo4 == 1 && mop == 1) { CYC(2); JUMP(R(s, rm, 0)); }                 /* bx */
        if (lo4 == 1 && mop == 3) { c->r[rd] = clz32(c->r[rm]); return 0; }             /* clz */
        if (lo4 == 3 && mop == 1) { CYC(2); CALL(R(s, rm, 0), a + 4); }         /* blx reg */
        if (lo4 == 5) {
            uint32_t m = c->r[rm], n = c->r[rn];
            c->r[rd] = mop == 0 ? sat_add(c, m, n) : mop == 1 ? sat_sub(c, m, n)
                     : mop == 2 ? sat_add(c, m, sat_add(c, n, n)) : sat_sub(c, m, sat_add(c, n, n));
            return 0;
        }
        if (lo4 == 7) { TOLD(cpu_breakpoint(c, a, 0)); return 0; }
        if ((lo4 & 9) == 8) {                                         /* DSP multiplies */
            CYC(2);
            int x = (w >> 5) & 1, y = (w >> 6) & 1;
            int32_t mh = half(c->r[rm], x), sh = half(c->r[rs], y);
            switch (mop) {
            case 0: c->r[rn] = add_q(c, (uint32_t)(mh * sh), c->r[rd]); break;
            case 1: {
                uint32_t p = (uint32_t)(((int64_t)(int32_t)c->r[rm] * sh) >> 16);
                c->r[rn] = x ? p : add_q(c, p, c->r[rd]);
                break;
            }
            case 2: {
                uint64_t acc = ((uint64_t)c->r[rn] << 32) | c->r[rd];
                acc += (uint64_t)(int64_t)(mh * sh);
                c->r[rd] = (uint32_t)acc; c->r[rn] = (uint32_t)(acc >> 32);
                break;
            }
            default: c->r[rn] = (uint32_t)(mh * sh);
            }
            return 0;
        }
        TOLD(rt_fatal("interp: unknown misc instruction %08x at %08x\n", w, a));
    }
    if (op == 0 || op == 1) {                                         /* data processing */
        uint32_t opc = (w >> 21) & 15, S = (w >> 20) & 1, carry; int regshift;
        uint32_t o2 = operand2(s, a, w, &carry, &regshift);
        uint32_t n = R(s, rn, regshift ? 4 : 0), r = 0, cin = c->cf;
        int logical = opc <= 1 || opc == 8 || opc == 9 || opc >= 12;
        switch (opc) {
        case 0: case 8: r = n & o2; break;
        case 1: case 9: r = n ^ o2; break;
        case 2: case 10: r = S ? sub_s(c, n, o2) : n - o2; break;
        case 3: r = S ? sub_s(c, o2, n) : o2 - n; break;
        case 4: case 11: r = S ? add_s(c, n, o2) : n + o2; break;
        case 5: r = S ? adc_s(c, n, o2, cin) : n + o2 + cin; break;
        case 6: r = S ? sbc_s(c, n, o2, cin) : n - o2 - !cin; break;
        case 7: r = S ? sbc_s(c, o2, n, cin) : o2 - n - !cin; break;
        case 12: r = n | o2; break;
        case 13: r = o2; break;
        case 14: r = n & ~o2; break;
        default: r = ~o2; break;
        }
        if (S && logical) { nz(c, r); c->cf = carry; }
        if (opc >= 8 && opc <= 11) return 0;
        if (rd == 15) {
            if (S) { TOLD(cpu_exception_return(c, r)); JUMP(r); }
            WRITE_PC(r, 0);
        }
        c->r[rd] = r;
        return 0;
    }
    if (op == 2 || op == 3) {                                         /* ldr / str */
        uint32_t P = (w >> 24) & 1, U = (w >> 23) & 1, B = (w >> 22) & 1, W = (w >> 21) & 1, L = (w >> 20) & 1, carry;
        uint32_t off = op == 2 ? (w & 0xFFF) : shift_imm(s, a, w, &carry);
        uint32_t base = R(s, rn, 0);
        uint32_t ea = P ? (U ? base + off : base - off) : base;
        uint32_t nb = U ? base + off : base - off;
        int wb = (!P || W) && rn != 15;
        if (L) {
            CYC(1);
            uint32_t v = load(s, cy, ea, B ? 1 : 0);
            if (wb) c->r[rn] = nb;
            if (rd == 15) WRITE_PC(v, 1);
            c->r[rd] = v;
        } else {
            uint32_t v = R(s, rd, 4);
            if (B) WR8(ea, (uint8_t)v); else WR32(ea & ~3u, v);
            if (wb) c->r[rn] = nb;
        }
        return 0;
    }
    if (op == 4) {                                                    /* ldm / stm */
        uint32_t P = (w >> 24) & 1, U = (w >> 23) & 1, S = (w >> 22) & 1, W = (w >> 21) & 1, L = (w >> 20) & 1;
        uint32_t list = w & 0xFFFF, n = (uint32_t)__builtin_popcount(list);
        CYC(n);
        uint32_t base = c->r[rn];
        uint32_t addr = U ? base + (P ? 4 : 0) : base - 4 * n + (P ? 0 : 4);
        uint32_t nb = U ? base + 4 * n : base - 4 * n;
        if (L) {
            uint32_t vals[16]; uint32_t k = 0;
            for (int r = 0; r < 16; r++) if (list >> r & 1) vals[r] = RD32(addr + 4 * k++);
            if (W && !(list >> rn & 1)) c->r[rn] = nb;
            for (int r = 0; r < 15; r++) if (list >> r & 1) c->r[r] = vals[r];
            if (list >> 15 & 1) {
                if (S) TOLD(cpu_exception_return(c, vals[15]));
                WRITE_PC(vals[15], 1);
            }
        } else {
            uint32_t k = 0;
            for (int r = 0; r < 16; r++) if (list >> r & 1) {
                uint32_t v = r == 15 ? a + 12 : c->r[r];
                if (r == (int)rn && k != 0 && W) v = nb;
                WR32(addr + 4 * k++, v);
            }
            if (W) c->r[rn] = nb;
        }
        return 0;
    }
    if (op == 5) {                                                    /* b / bl */
        uint32_t t = a + 8 + (sx(w & 0xFFFFFF, 24) << 2);
        CYC(2);
#if defined(DQIX_DIRECT) && !defined(INTERP7)
        if (((w >> 24) & 1) && (a == 0x022a2878u || (a >> 12) == 0x02096u)) {   /* calls the recompiler's lists change (direct_tab.h) */
            int gx = direct_call_special(a);
            if (gx < 0 && t == usa_main(0x02012d88u)) return 0;
            if (gx > 0) {
                int was = gx_tag_begin(gx);
                c->r[14] = a + 4;
                TOLD(dispatch_call(c, t, a));
                gx_tag_end(was);
                return 0;
            }
        }
#endif
        if ((w >> 24) & 1) CALL(t, a + 4);
        JUMP(t);
    }
    if (op == 7 && (w >> 24) & 1) { c->at = a; s->cur = a; TOLD((s->k->id ? bios7_swi : bios_swi)(c, (w >> 16) & 0xFF)); return 0; }
    if (op == 7 && (w & 0x10) && ((w >> 8) & 15) == 15) {             /* mrc / mcr p15 */
        uint32_t op1 = (w >> 21) & 7, crn = (w >> 16) & 15, op2 = (w >> 5) & 7, crm = w & 15;
        if ((w >> 20) & 1) TOLD(c->r[rd] = cp15_read(c, op1, crn, crm, op2));
        else { c->at = a; TOLD(cp15_write(c, op1, crn, crm, op2, R(s, rd, 4))); }
        return 0;
    }
    TOLD(rt_fatal("interp: unknown instruction %08x at %08x\n", w, a));
}

/* ---------------------------------------------------------------- Thumb */
INTO int do_thumb(St* s, uint32_t a, uint32_t w, uint32_t* cy) {
    Cpu* c = s->c;
    uint32_t pc = a + 4;
    uint32_t top5 = w >> 11;
    if (top5 < 3) {
        uint32_t amt = (w >> 6) & 31, rsv = c->r[(w >> 3) & 7], rd = w & 7, cc;
        if (top5 == 0) { if (!amt) { c->r[rd] = nz(c, rsv); return 0; } cc = (rsv >> (32 - amt)) & 1; c->r[rd] = nz(c, rsv << amt); }
        else if (top5 == 1) { uint32_t n = amt ? amt : 32; cc = (rsv >> (n - 1)) & 1; c->r[rd] = nz(c, n == 32 ? 0 : rsv >> n); }
        else { uint32_t n = amt ? amt : 32; cc = (rsv >> (n - 1)) & 1; c->r[rd] = nz(c, (uint32_t)((int32_t)rsv >> (n > 31 ? 31 : n))); }
        c->cf = cc;
        return 0;
    }
    if (top5 == 3) {
        uint32_t o = (w >> 10) & 1 ? (w >> 6) & 7 : c->r[(w >> 6) & 7], sv = c->r[(w >> 3) & 7];
        c->r[w & 7] = (w >> 9) & 1 ? sub_s(c, sv, o) : add_s(c, sv, o);
        return 0;
    }
    if (top5 < 8) {
        uint32_t rd = (w >> 8) & 7, imm = w & 0xFF;
        switch ((w >> 11) & 3) {
        case 0: c->r[rd] = nz(c, imm); break;
        case 1: (void)sub_s(c, c->r[rd], imm); break;
        case 2: c->r[rd] = add_s(c, c->r[rd], imm); break;
        default: c->r[rd] = sub_s(c, c->r[rd], imm); break;
        }
        return 0;
    }
    if ((w >> 10) == 0x10) {
        uint32_t op = (w >> 6) & 15, rd = w & 7, d = c->r[rd], sv = c->r[(w >> 3) & 7], cc;
        switch (op) {
        case 0: c->r[rd] = nz(c, d & sv); break;
        case 1: c->r[rd] = nz(c, d ^ sv); break;
        case 2: c->r[rd] = nz(c, lsl_rc(d, sv, c->cf, &cc)); c->cf = cc; break;
        case 3: c->r[rd] = nz(c, lsr_rc(d, sv, c->cf, &cc)); c->cf = cc; break;
        case 4: c->r[rd] = nz(c, asr_rc(d, sv, c->cf, &cc)); c->cf = cc; break;
        case 5: c->r[rd] = adc_s(c, d, sv, c->cf); break;
        case 6: c->r[rd] = sbc_s(c, d, sv, c->cf); break;
        case 7: c->r[rd] = nz(c, ror_rc(d, sv, c->cf, &cc)); c->cf = cc; break;
        case 8: (void)nz(c, d & sv); break;
        case 9: c->r[rd] = sub_s(c, 0, sv); break;
        case 10: (void)sub_s(c, d, sv); break;
        case 11: (void)add_s(c, d, sv); break;
        case 12: c->r[rd] = nz(c, d | sv); break;
        case 13: CYC(2); c->r[rd] = nz(c, d * sv); break;
        case 14: c->r[rd] = nz(c, d & ~sv); break;
        default: c->r[rd] = nz(c, ~sv); break;
        }
        return 0;
    }
    if ((w >> 10) == 0x11) {
        uint32_t op = (w >> 8) & 3, rsn = (w >> 3) & 15, rd = (w & 7) | ((w >> 4) & 8);
        uint32_t sv = rsn == 15 ? pc : c->r[rsn];
        if (op == 3) {
            CYC(2);
            if ((w >> 7) & 1) CALL(sv, (a + 2) | 1);
            JUMP(sv);
        }
        uint32_t d = rd == 15 ? pc : c->r[rd];
        if (op == 1) { (void)sub_s(c, d, sv); return 0; }
        uint32_t r = op == 0 ? d + sv : sv;
        if (rd == 15) { CYC(2); JUMP(r | 1); }
        c->r[rd] = r;
        return 0;
    }
    if ((w >> 11) == 9) { CYC(1); c->r[(w >> 8) & 7] = RD32((pc & ~3u) + (w & 0xFF) * 4); return 0; }
    if ((w >> 12) == 5) {
        uint32_t ea = c->r[(w >> 3) & 7] + c->r[(w >> 6) & 7], rd = w & 7;
        if (((w >> 9) & 7) >= 3) CYC(1);
        switch ((w >> 9) & 7) {
        case 0: WR32(ea & ~3u, c->r[rd]); break;
        case 1: WR16(ea, (uint16_t)c->r[rd]); break;
        case 2: WR8(ea, (uint8_t)c->r[rd]); break;
        case 3: c->r[rd] = load(s, cy, ea, 3); break;
        case 4: c->r[rd] = load(s, cy, ea, 0); break;
        case 5: c->r[rd] = load(s, cy, ea, 2); break;
        case 6: c->r[rd] = load(s, cy, ea, 1); break;
        default: c->r[rd] = load(s, cy, ea, 4); break;
        }
        return 0;
    }
    if ((w >> 13) == 3) {
        uint32_t B = (w >> 12) & 1, L = (w >> 11) & 1, off = (w >> 6) & 31, rd = w & 7;
        uint32_t ea = c->r[(w >> 3) & 7] + (B ? off : off * 4);
        if (L) { CYC(1); c->r[rd] = load(s, cy, ea, B ? 1 : 0); }
        else if (B) WR8(ea, (uint8_t)c->r[rd]); else WR32(ea & ~3u, c->r[rd]);
        return 0;
    }
    if ((w >> 12) == 8) {
        uint32_t ea = c->r[(w >> 3) & 7] + ((w >> 6) & 31) * 2, rd = w & 7;
        if ((w >> 11) & 1) { CYC(1); c->r[rd] = RD16(ea); } else WR16(ea, (uint16_t)c->r[rd]);
        return 0;
    }
    if ((w >> 12) == 9) {
        uint32_t ea = c->r[13] + (w & 0xFF) * 4, rd = (w >> 8) & 7;
        if ((w >> 11) & 1) { CYC(1); c->r[rd] = load(s, cy, ea, 0); } else WR32(ea & ~3u, c->r[rd]);
        return 0;
    }
    if ((w >> 12) == 10) { c->r[(w >> 8) & 7] = ((w >> 11) & 1 ? c->r[13] : (pc & ~3u)) + (w & 0xFF) * 4; return 0; }
    if ((w >> 8) == 0xB0) { uint32_t imm = (w & 0x7F) * 4; c->r[13] += (w & 0x80) ? -imm : imm; return 0; }
    if ((w >> 12) == 0xB && ((w >> 9) & 3) == 2) {
        uint32_t list = w & 0xFF;
        CYC((uint32_t)__builtin_popcount(list) + ((w >> 8) & 1));
        if ((w >> 11) & 1) {                                          /* pop */
            uint32_t sp = c->r[13];
            for (int r = 0; r < 8; r++) if (list >> r & 1) { c->r[r] = RD32(sp); sp += 4; }
            if ((w >> 8) & 1) { uint32_t v = RD32(sp); sp += 4; c->r[13] = sp; CYC(2); JUMP(v); }
            c->r[13] = sp;
        } else {                                                      /* push */
            uint32_t n = (uint32_t)__builtin_popcount(list) + ((w >> 8) & 1);
            uint32_t sp = c->r[13] - 4 * n, p = sp;
            for (int r = 0; r < 8; r++) if (list >> r & 1) { WR32(p, c->r[r]); p += 4; }
            if ((w >> 8) & 1) WR32(p, c->r[14]);
            c->r[13] = sp;
        }
        return 0;
    }
    if ((w >> 8) == 0xBE) { TOLD(cpu_breakpoint(c, a, w & 0xFF)); return 0; }
    if ((w >> 12) == 0xC) {
        uint32_t rb = (w >> 8) & 7, list = w & 0xFF, p = c->r[rb];
        CYC((uint32_t)__builtin_popcount(list));
        if ((w >> 11) & 1) {
            for (int r = 0; r < 8; r++) if (list >> r & 1) { c->r[r] = RD32(p); p += 4; }
            if (!(list >> rb & 1)) c->r[rb] = p;
        } else {
            for (int r = 0; r < 8; r++) if (list >> r & 1) { WR32(p, c->r[r]); p += 4; }
            c->r[rb] = p;
        }
        return 0;
    }
    if ((w >> 12) == 0xD) {
        uint32_t cond = (w >> 8) & 15;
        if (cond == 15) { c->at = a | 1; s->cur = a; TOLD((s->k->id ? bios7_swi : bios_swi)(c, w & 0xFF)); return 0; }
        CYC(2);
        if (cond_ok(c, cond)) JUMP((pc + (sx(w & 0xFF, 8) << 1)) | 1);
        return 0;
    }
    if (top5 == 0x1C) { CYC(2); JUMP((pc + (sx(w & 0x7FF, 11) << 1)) | 1); }
    if (top5 == 0x1E) {
        CYC(2);
        uint32_t nxt = RD16(a + 2);
        uint32_t off = (sx(w & 0x7FF, 11) << 12) + ((nxt & 0x7FF) << 1);
        CALL((nxt >> 11) == 0x1F ? (pc + off) | 1 : (pc + off) & ~3u, (a + 4) | 1);
    }
    TOLD(rt_fatal("interp: unknown Thumb instruction %04x at %08x\n", w, a));
}

#ifdef DQIX_DIRECT
#define TIME CYCLES
#define FETCH16(a) code16(&t, a)
#define FETCH32(a) code32(&t, a)
#else
static uint32_t g_no_time;
#define TIME g_no_time
#define FETCH16(a) s->b->r16(a)
#define FETCH32(a) s->b->r32(a)
#endif
#if !defined(DQIX_DIRECT) || defined(INTERP_PLAIN)              /* (INTERP_PLAIN: the tests compare the two) */
/* one instruction; 1 when the function has returned */
static int step(St* s) {
    uint32_t a = s->pc, t = TIME, w; int r;
    if (s->thumb) { w = FETCH16(a); t++; r = do_thumb(s, a, w, &t); if (r == NEXT) s->pc = a + 2; }
    else {
        w = FETCH32(a); t++;
        if (w >> 28 < 14 && !cond_ok(s->c, w >> 28)) { t += ((w >> 25) & 7) == 5 ? 2 : 0; r = NEXT; } else r = do_arm(s, a, w, &t);
        if (r == NEXT) s->pc = a + 4;
    }
    TIME = t;
    return r == DONE;
}
#else
/* What kind of instruction it is, looked up instead of asked for one kind after another: do_arm and do_thumb once for each
 * kind, with the bits that tell the kind already known. ARM: bits 27-20 and 7-4 (4096 places, fewer kinds: bits 7-4 mean
 * something only in some); Thumb: the upper byte, and bits 7-6 of the arithmetic ones. */
#if defined(__has_attribute)
#if __has_attribute(musttail)
#define THREADED
#endif
#endif
#ifdef THREADED
/* Each ends by going straight on to the next one: where the game is (a), and the time (t), never leave their registers. */
typedef void (*Kind)(St*, uint32_t, uint32_t, uint32_t);
static Kind g_arm[4096], g_thumb[1024];
static void a_cond(St* s, uint32_t a, uint32_t w, uint32_t t);
#define ARM_AT(w) (((w) >> 16 & 0xFF0) | ((w) >> 4 & 15))
#define GO_ARM(at, now) do { uint32_t t_ = (now), a_ = (at), w_ = code32(&t_, a_); \
    if (__builtin_expect(w_ >> 28 != 14, 0)) __attribute__((musttail)) return a_cond(s, a_, w_, t_ + 1); \
    __attribute__((musttail)) return g_arm[ARM_AT(w_)](s, a_, w_, t_ + 1); } while (0)
#define GO_THUMB(at, now) do { uint32_t t_ = (now), a_ = (at), w_ = code16(&t_, a_); __attribute__((musttail)) return g_thumb[w_ >> 6](s, a_, w_, t_ + 1); } while (0)
#define KIND(name, what, on) static void name(St* s, uint32_t a, uint32_t w, uint32_t t) { \
    uint32_t now = t; int r = what; \
    if (r == NEXT) on(a + (sizeof #on == sizeof "GO_ARM" ? 4 : 2), now); \
    if (r == DONE) { CYCLES = now; return; } \
    if (s->thumb) GO_THUMB(s->pc, now); else GO_ARM(s->pc, now); }
#else
typedef int (*Kind)(St*, uint32_t, uint32_t);
static Kind g_arm[4096], g_thumb[1024];
#define ARM_AT(w) (((w) >> 16 & 0xFF0) | ((w) >> 4 & 15))
#define GO_ARM 4
#define GO_THUMB 2
#define KIND(name, what, on) static int name(St* s, uint32_t a, uint32_t w) { uint32_t now = CYCLES; int r = what; CYCLES = now; if (r == NEXT) s->pc = a + on; return r; }
#endif
#define ARM_KIND(name, known, bits) KIND(name, do_arm(s, a, (w & ~(0xF0000000u | (known))) | 0xE0000000u | (bits), &now), GO_ARM)
#define THUMB_KIND(name, known, bits) KIND(name, do_thumb(s, a, (w & 0xFFFFu & ~(uint32_t)(known)) | (bits), &now), GO_THUMB)
#define X8(M, p, o)  M(p##0, (o) * 8 + 0) M(p##1, (o) * 8 + 1) M(p##2, (o) * 8 + 2) M(p##3, (o) * 8 + 3) M(p##4, (o) * 8 + 4) M(p##5, (o) * 8 + 5) M(p##6, (o) * 8 + 6) M(p##7, (o) * 8 + 7)
#define X32(M, p) X8(M, p##0, 0) X8(M, p##1, 1) X8(M, p##2, 2) X8(M, p##3, 3)
#define X256(M, p) X8(M, p##00, 0) X8(M, p##01, 1) X8(M, p##02, 2) X8(M, p##03, 3) X8(M, p##04, 4) X8(M, p##05, 5) X8(M, p##06, 6) X8(M, p##07, 7) \
    X8(M, p##10, 8) X8(M, p##11, 9) X8(M, p##12, 10) X8(M, p##13, 11) X8(M, p##14, 12) X8(M, p##15, 13) X8(M, p##16, 14) X8(M, p##17, 15) \
    X8(M, p##20, 16) X8(M, p##21, 17) X8(M, p##22, 18) X8(M, p##23, 19) X8(M, p##24, 20) X8(M, p##25, 21) X8(M, p##26, 22) X8(M, p##27, 23) \
    X8(M, p##30, 24) X8(M, p##31, 25) X8(M, p##32, 26) X8(M, p##33, 27) X8(M, p##34, 28) X8(M, p##35, 29) X8(M, p##36, 30) X8(M, p##37, 31)
#define NAME(n, i) n,
/* op 0, bit 4 clear: the type of shift (bits 6-5) known, bit 7 is part of its amount; bit 4 set: bits 7-5 known */
#define A_S(n, i, t)  ARM_KIND(n, 0x0FF00070u, (uint32_t)(i) << 20 | (t) << 5)
#define A_R(n, i, t)  ARM_KIND(n, 0x0FF000F0u, (uint32_t)(i) << 20 | (t) << 5 | 0x10u)
#define A_S0(n, i) A_S(n, i, 0u)
#define A_S1(n, i) A_S(n, i, 1u)
#define A_S2(n, i) A_S(n, i, 2u)
#define A_S3(n, i) A_S(n, i, 3u)
#define A_R0(n, i) A_R(n, i, 0u)
#define A_R1(n, i) A_R(n, i, 1u)
#define A_R2(n, i) A_R(n, i, 2u)
#define A_R3(n, i) A_R(n, i, 3u)
#define A_R4(n, i) A_R(n, i, 4u)
#define A_R5(n, i) A_R(n, i, 5u)
#define A_R6(n, i) A_R(n, i, 6u)
#define A_R7(n, i) A_R(n, i, 7u)
X32(A_S0, as0_) X32(A_S1, as1_) X32(A_S2, as2_) X32(A_S3, as3_)
X32(A_R0, ar0_) X32(A_R1, ar1_) X32(A_R2, ar2_) X32(A_R3, ar3_) X32(A_R4, ar4_) X32(A_R5, ar5_) X32(A_R6, ar6_) X32(A_R7, ar7_)
#define A_I(n, i)  ARM_KIND(n, 0x0FF00000u, (uint32_t)(32 + (i)) << 20)       /* op 1: a number */
#define A_L(n, i)  ARM_KIND(n, 0x0FF00000u, (uint32_t)(64 + (i)) << 20)       /* op 2: loads and stores */
#define A_X0(n, i) ARM_KIND(n, 0x0FF00070u, (uint32_t)(96 + (i)) << 20)       /* op 3: ...with a register, shifted */
#define A_X1(n, i) ARM_KIND(n, 0x0FF00070u, (uint32_t)(96 + (i)) << 20 | 0x20u)
#define A_X2(n, i) ARM_KIND(n, 0x0FF00070u, (uint32_t)(96 + (i)) << 20 | 0x40u)
#define A_X3(n, i) ARM_KIND(n, 0x0FF00070u, (uint32_t)(96 + (i)) << 20 | 0x60u)
#define A_M(n, i)  ARM_KIND(n, 0x0FF00000u, (uint32_t)(128 + (i)) << 20)      /* op 4: several registers */
X32(A_I, ai_) X32(A_L, al_) X32(A_X0, ax0_) X32(A_X1, ax1_) X32(A_X2, ax2_) X32(A_X3, ax3_) X32(A_M, am_)
ARM_KIND(a_b, 0x0F000000u, 0x0A000000u) ARM_KIND(a_bl, 0x0F000000u, 0x0B000000u)
KIND(a_any, do_arm(s, a, w, &now), GO_ARM)
#define T_K(n, i) THUMB_KIND(n, 0xFF00u, (uint32_t)(i) << 8)
#define T_A(n, i) THUMB_KIND(n, 0xFFC0u, 0x4000u | (uint32_t)(i) << 6)
X256(T_K, t_) X8(T_A, ta_0, 0) X8(T_A, ta_1, 1)
static __attribute__((constructor)) void kinds(void) {
    static const Kind S[4][32] = { { X32(NAME, as0_) }, { X32(NAME, as1_) }, { X32(NAME, as2_) }, { X32(NAME, as3_) } };
    static const Kind G[8][32] = { { X32(NAME, ar0_) }, { X32(NAME, ar1_) }, { X32(NAME, ar2_) }, { X32(NAME, ar3_) }, { X32(NAME, ar4_) }, { X32(NAME, ar5_) }, { X32(NAME, ar6_) }, { X32(NAME, ar7_) } };
    static const Kind X[4][32] = { { X32(NAME, ax0_) }, { X32(NAME, ax1_) }, { X32(NAME, ax2_) }, { X32(NAME, ax3_) } };
    static const Kind I[32] = { X32(NAME, ai_) }, L[32] = { X32(NAME, al_) }, M[32] = { X32(NAME, am_) };
    static const Kind T[256] = { X256(NAME, t_) }, A[16] = { X8(NAME, ta_0, 0) X8(NAME, ta_1, 1) };
    for (int i = 0; i < 4096; i++) {
        int hi = i >> 4, op = hi >> 5, h = hi & 31, lo = i & 15;
        g_arm[i] = op == 0 ? lo & 1 ? G[lo >> 1][h] : S[lo >> 1 & 3][h] : op == 1 ? I[h] : op == 2 ? L[h] : op == 3 ? lo & 1 ? a_any : X[lo >> 1 & 3][h]
                 : op == 4 ? M[h] : op == 5 ? h & 16 ? a_bl : a_b : a_any;
    }
    for (int i = 0; i < 1024; i++) g_thumb[i] = i >> 4 == 16 ? A[i & 15] : T[i >> 2];
}
#ifdef THREADED
static void a_cond(St* s, uint32_t a, uint32_t w, uint32_t t) {
    if (w >> 28 == 15) __attribute__((musttail)) return a_any(s, a, w, t);
    if (cond_ok(s->c, w >> 28)) __attribute__((musttail)) return g_arm[ARM_AT(w)](s, a, w, t);
    GO_ARM(a + 4, t + (((w >> 25) & 7) == 5 ? 2 : 0));
}
static void run_from(St* s, uint32_t a, uint32_t w, uint32_t t) { if (s->thumb) GO_THUMB(a, t); else GO_ARM(a, t); }
static void run(St* s) { run_from(s, s->pc, 0, CYCLES); }
#else
static int step(St* s) {
    uint32_t a = s->pc, t = CYCLES, w;
    if (s->thumb) { w = FETCH16(a); CYCLES = t + 1; return g_thumb[w >> 6](s, a, w) == DONE; }
    w = FETCH32(a); CYCLES = ++t;
    if (w >> 28 != 14) {
        if (w >> 28 == 15) return a_any(s, a, w) == DONE;
        if (!cond_ok(s->c, w >> 28)) { CYCLES = t + (((w >> 25) & 7) == 5 ? 2 : 0); s->pc = a + 4; return 0; }
    }
    return g_arm[ARM_AT(w)](s, a, w) == DONE;
}
#endif
#endif
#ifndef THREADED
static void run(St* s) { while (!step(s)) {} }
#endif

#ifdef DQIX_DIRECT
#ifndef INTERP7
#define RUN interp9_run
void interp7_run(Core* k, uint32_t target, uint32_t exit_lr, uint32_t exit_sp);
unsigned long long g_interp_steps;
#else
#define RUN interp7_run
#endif
void RUN(Core* k, uint32_t target, uint32_t exit_lr, uint32_t exit_sp) {
    St s = { k, k->cpu, k->bus, target & ~1u, (int)(target & 1), 0, exit_sp, exit_lr };
    SYNC(&s);
    run(&s);
}
#ifndef INTERP7
void interp_call(Core* k, uint32_t target) {
    (k->id ? interp7_run : interp9_run)(k, target, k->cpu->r[14] & ~1u, k->cpu->r[13]);
}
/* Runs from `target` on and never ends: a CPU that goes on from where a snapshot was taken (threads.c) has no caller to return to. */
void interp_resume(Core* k, uint32_t target) {
    (k->id ? interp7_run : interp9_run)(k, target, 0xFFFFFFE0u, 0);
    rt_fatal("%s interp: ran into the end of a resumed thread\n", k->name);
}
#endif
#else
unsigned long long g_interp_steps;

void interp_call(Core* k, uint32_t target) {
    uint32_t exit_lr = k->cpu->r[14] & ~1u;
    St s = { k, k->cpu, k->bus, target & ~1u, (int)(target & 1), 0, 0, exit_lr };
    LOG_DEBUG("%s interp: enter %08x (returns to %08x)\n", k->name, target, exit_lr);
    for (;;) {
        g_interp_steps++;
        if (step(&s)) return;
        if (s.pc == exit_lr) return;
    }
}

/* Runs from `target` on and never ends: a CPU that goes on from where a snapshot was taken (threads.c) has no caller to return to. */
void interp_resume(Core* k, uint32_t target) {
    const uint32_t never = 0xFFFFFFE0u;
    St s = { k, k->cpu, k->bus, target & ~1u, (int)(target & 1), 0, 0, never };
    LOG_INFO("%s interp: continues at %08x\n", k->name, target);
    for (;;) {
        g_interp_steps++;
        if (step(&s)) rt_fatal("%s interp: ran into the end of a resumed thread\n", k->name);
    }
}
#endif
