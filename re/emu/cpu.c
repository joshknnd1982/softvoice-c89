/* x86 real/16-bit pmode interpreter (386 subset), reference oracle only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "cpu.h"

CPU cpu;
uint8_t *mem;
uint32_t selbase[MAXSEL];
uint32_t sellimit[MAXSEL];
uint8_t selused[MAXSEL];
thunkfn thunks[1024];
const char *thunkname[1024];
int nthunks;
int trace;
uint32_t *covcount; /* per linear address */
uint16_t bp_cs; void (*bp_hook)(uint16_t ip);
static uint32_t nextlin = 0x10000;

void emu_fatal(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "EMU FATAL at %04x:%04x: ", cpu.s[CS], cpu.ip);
    vfprintf(stderr, fmt, ap); fprintf(stderr, "\n");
    va_end(ap);
    exit(2);
}

int add_thunk(const char *name, thunkfn f)
{
    thunks[nthunks] = f; thunkname[nthunks] = name;
    return nthunks++;
}

uint16_t alloc_sel(uint32_t size, int count)
{
    int i, j;
    if (count < 1) count = 1;
    for (i = 1; i + count < MAXSEL; i++) {
        for (j = 0; j < count; j++) if (selused[i + j] || i + j == (THUNK_SEL >> 3)) break;
        if (j == count) break;
    }
    if (i + count >= MAXSEL) emu_fatal("out of selectors");
    nextlin = (nextlin + 15) & ~15u;
    for (j = 0; j < count; j++) {
        selused[i + j] = 1;
        selbase[i + j] = nextlin + (uint32_t)j * 0x10000;
        sellimit[i + j] = 0xffff;
    }
    memset(mem + nextlin, 0, count > 1 ? (uint32_t)count * 0x10000 : (size ? size : 0x10000));
    nextlin += count > 1 ? (uint32_t)count * 0x10000 : 0x10000;
    if (nextlin > MEMSIZE - 0x20000) emu_fatal("out of memory");
    return (uint16_t)((i << 3) | 7);
}

uint32_t lin(uint16_t sel, uint16_t off)
{
    unsigned i = sel >> 3;
    if (!selused[i]) emu_fatal("bad selector %04x (off %04x)", sel, off);
    return selbase[i] + off;
}
uint8_t rd8(uint16_t s, uint16_t o) { return mem[lin(s, o)]; }
uint16_t rd16(uint16_t s, uint16_t o) { uint32_t a = lin(s, o); return mem[a] | (mem[a + 1] << 8); }
uint32_t rd32(uint16_t s, uint16_t o) { return rd16(s, o) | ((uint32_t)rd16(s, (uint16_t)(o + 2)) << 16); }
void wr8(uint16_t s, uint16_t o, uint8_t v) { mem[lin(s, o)] = v; }
void wr16(uint16_t s, uint16_t o, uint16_t v) { uint32_t a = lin(s, o); mem[a] = (uint8_t)v; mem[a + 1] = v >> 8; }
void wr32(uint16_t s, uint16_t o, uint32_t v) { wr16(s, o, (uint16_t)v); wr16(s, (uint16_t)(o + 2), (uint16_t)(v >> 16)); }

#define SP16 (*(uint16_t *)&cpu.r[ESP])
static uint16_t gsp(void) { return (uint16_t)cpu.r[ESP]; }
static void ssp(uint16_t v) { cpu.r[ESP] = (cpu.r[ESP] & 0xffff0000u) | v; }
void push16(uint16_t v) { ssp(gsp() - 2); wr16(cpu.s[SS], gsp(), v); }
uint16_t pop16(void) { uint16_t v = rd16(cpu.s[SS], gsp()); ssp(gsp() + 2); return v; }
static void push32(uint32_t v) { ssp(gsp() - 4); wr32(cpu.s[SS], gsp(), v); }
static uint32_t pop32(void) { uint32_t v = rd32(cpu.s[SS], gsp()); ssp(gsp() + 4); return v; }

/* ---- decoding state ---- */
static int o32, segov, rep;
static uint16_t ip0;
static int modrm_mod, modrm_reg, modrm_rm;
static uint16_t ea_seg, ea_off;

static uint8_t fetch8(void) { return rd8(cpu.s[CS], cpu.ip++); }
static uint16_t fetch16(void) { uint16_t v = rd16(cpu.s[CS], cpu.ip); cpu.ip += 2; return v; }
static uint32_t fetch32(void) { uint32_t v = rd32(cpu.s[CS], cpu.ip); cpu.ip += 4; return v; }

static uint8_t *reg8p(int r) { return r < 4 ? (uint8_t *)&cpu.r[r] : (uint8_t *)&cpu.r[r - 4] + 1; }

static void decode_modrm(void)
{
    uint8_t m = fetch8();
    int defss = 0;
    uint16_t off = 0;
    modrm_mod = m >> 6; modrm_reg = (m >> 3) & 7; modrm_rm = m & 7;
    if (modrm_mod == 3) return;
    switch (modrm_rm) {
    case 0: off = (uint16_t)(cpu.r[EBX] + cpu.r[ESI]); break;
    case 1: off = (uint16_t)(cpu.r[EBX] + cpu.r[EDI]); break;
    case 2: off = (uint16_t)(cpu.r[EBP] + cpu.r[ESI]); defss = 1; break;
    case 3: off = (uint16_t)(cpu.r[EBP] + cpu.r[EDI]); defss = 1; break;
    case 4: off = (uint16_t)cpu.r[ESI]; break;
    case 5: off = (uint16_t)cpu.r[EDI]; break;
    case 6: if (modrm_mod == 0) off = fetch16(); else { off = (uint16_t)cpu.r[EBP]; defss = 1; } break;
    case 7: off = (uint16_t)cpu.r[EBX]; break;
    }
    if (modrm_mod == 1) off += (int8_t)fetch8();
    else if (modrm_mod == 2) off += fetch16();
    ea_off = off;
    ea_seg = segov >= 0 ? cpu.s[segov] : (defss ? cpu.s[SS] : cpu.s[DS]);
}

static uint32_t rm_read(int sz)
{
    if (modrm_mod == 3) {
        if (sz == 8) return *reg8p(modrm_rm);
        if (sz == 16) return (uint16_t)cpu.r[modrm_rm];
        return cpu.r[modrm_rm];
    }
    if (sz == 8) return rd8(ea_seg, ea_off);
    if (sz == 16) return rd16(ea_seg, ea_off);
    return rd32(ea_seg, ea_off);
}
static void rm_write(int sz, uint32_t v)
{
    if (modrm_mod == 3) {
        if (sz == 8) *reg8p(modrm_rm) = (uint8_t)v;
        else if (sz == 16) cpu.r[modrm_rm] = (cpu.r[modrm_rm] & 0xffff0000u) | (v & 0xffff);
        else cpu.r[modrm_rm] = v;
        return;
    }
    if (sz == 8) wr8(ea_seg, ea_off, (uint8_t)v);
    else if (sz == 16) wr16(ea_seg, ea_off, (uint16_t)v);
    else wr32(ea_seg, ea_off, v);
}
static uint32_t reg_read(int r, int sz)
{
    if (sz == 8) return *reg8p(r);
    if (sz == 16) return (uint16_t)cpu.r[r];
    return cpu.r[r];
}
static void reg_write(int r, int sz, uint32_t v)
{
    if (sz == 8) *reg8p(r) = (uint8_t)v;
    else if (sz == 16) cpu.r[r] = (cpu.r[r] & 0xffff0000u) | (v & 0xffff);
    else cpu.r[r] = v;
}

static uint32_t mask(int sz) { return sz == 8 ? 0xff : sz == 16 ? 0xffff : 0xffffffffu; }
static uint32_t sbit(int sz) { return 1u << (sz - 1); }
static int parity(uint8_t v) { v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return !(v & 1); }
static void setszp(uint32_t r, int sz)
{
    r &= mask(sz);
    cpu.zf = r == 0; cpu.sf = (r & sbit(sz)) != 0; cpu.pf = parity((uint8_t)r);
}

static uint32_t alu(int op, uint32_t a, uint32_t b, int sz)
{
    uint32_t m = mask(sz), r = 0, c;
    uint64_t wide;
    a &= m; b &= m;
    switch (op) {
    case 0: /* add */
    case 2: /* adc */
        c = (op == 2) ? cpu.cf : 0;
        wide = (uint64_t)a + b + c; r = (uint32_t)wide & m;
        cpu.cf = (wide >> sz) & 1;
        cpu.of = ((~(a ^ b) & (a ^ r)) & sbit(sz)) != 0;
        cpu.af = ((a ^ b ^ r) & 0x10) != 0;
        setszp(r, sz); return r;
    case 3: /* sbb */
    case 5: /* sub */
    case 7: /* cmp */
        c = (op == 3) ? cpu.cf : 0;
        wide = (uint64_t)a - b - c; r = (uint32_t)wide & m;
        cpu.cf = ((uint64_t)a < (uint64_t)b + c);
        cpu.of = (((a ^ b) & (a ^ r)) & sbit(sz)) != 0;
        cpu.af = ((a ^ b ^ r) & 0x10) != 0;
        setszp(r, sz); return op == 7 ? a : r;
    case 1: r = a | b; break;
    case 4: r = a & b; break;
    case 6: r = a ^ b; break;
    }
    cpu.cf = cpu.of = 0; cpu.af = 0;
    setszp(r, sz);
    return r;
}

static uint32_t shiftop(int op, uint32_t v, unsigned cnt, int sz)
{
    uint32_t m = mask(sz);
    unsigned i;
    v &= m;
    cnt &= 31;
    if (!cnt) return v;
    switch (op) {
    case 0: /* rol */
        for (i = 0; i < cnt; i++) { uint32_t hi = (v >> (sz - 1)) & 1; v = ((v << 1) | hi) & m; }
        cpu.cf = v & 1; cpu.of = ((v >> (sz - 1)) & 1) ^ cpu.cf; return v;
    case 1: /* ror */
        for (i = 0; i < cnt; i++) { uint32_t lo = v & 1; v = (v >> 1) | (lo << (sz - 1)); }
        cpu.cf = (v >> (sz - 1)) & 1; cpu.of = ((v >> (sz - 1)) ^ (v >> (sz - 2))) & 1; return v;
    case 2: /* rcl */
        for (i = 0; i < cnt; i++) { uint32_t hi = (v >> (sz - 1)) & 1; v = ((v << 1) | cpu.cf) & m; cpu.cf = hi; }
        cpu.of = ((v >> (sz - 1)) & 1) ^ cpu.cf; return v;
    case 3: /* rcr */
        cpu.of = ((v >> (sz - 1)) & 1) ^ cpu.cf;
        for (i = 0; i < cnt; i++) { uint32_t lo = v & 1; v = (v >> 1) | (cpu.cf << (sz - 1)); cpu.cf = lo; }
        return v;
    case 4: case 6: /* shl */
        cpu.cf = cnt <= (unsigned)sz ? (uint32_t)(((uint64_t)v << (cnt - 1)) >> (sz - 1)) & 1 : 0;
        v = (uint32_t)((uint64_t)v << cnt) & m;
        cpu.of = ((v >> (sz - 1)) & 1) ^ cpu.cf; setszp(v, sz); return v;
    case 5: /* shr */
        cpu.cf = cnt <= (unsigned)sz ? (uint32_t)((uint64_t)v >> (cnt - 1)) & 1 : 0;
        cpu.of = (v >> (sz - 1)) & 1;
        v = (uint32_t)((uint64_t)v >> cnt); setszp(v, sz); return v;
    case 7: { /* sar */
        int64_t sv = (int64_t)(v & sbit(sz) ? (int64_t)v - ((int64_t)1 << sz) : (int64_t)v);
        if (cnt > (unsigned)sz) cnt = sz;
        cpu.cf = (uint32_t)((sv >> (cnt - 1)) & 1);
        v = (uint32_t)(sv >> cnt) & m; cpu.of = 0; setszp(v, sz); return v; }
    }
    return v;
}

static int cond(int c)
{
    int r;
    switch (c >> 1) {
    case 0: r = cpu.of; break;
    case 1: r = cpu.cf; break;
    case 2: r = cpu.zf; break;
    case 3: r = cpu.cf || cpu.zf; break;
    case 4: r = cpu.sf; break;
    case 5: r = cpu.pf; break;
    case 6: r = cpu.sf != cpu.of; break;
    default: r = cpu.zf || (cpu.sf != cpu.of); break;
    }
    return (c & 1) ? !r : r;
}

static uint16_t getflags(void)
{
    return (uint16_t)(cpu.cf | 2 | (cpu.pf << 2) | (cpu.af << 4) | (cpu.zf << 6) | (cpu.sf << 7) |
                      (cpu.tf << 8) | (cpu.ifl << 9) | (cpu.df << 10) | (cpu.of << 11));
}
static void setflags(uint16_t f)
{
    cpu.cf = f & 1; cpu.pf = (f >> 2) & 1; cpu.af = (f >> 4) & 1; cpu.zf = (f >> 6) & 1;
    cpu.sf = (f >> 7) & 1; cpu.tf = (f >> 8) & 1; cpu.ifl = (f >> 9) & 1; cpu.df = (f >> 10) & 1;
    cpu.of = (f >> 11) & 1;
}

static void load_seg(int s, uint16_t v)
{
    if (v != 0 && !selused[v >> 3] && v != THUNK_SEL) emu_fatal("load bad selector %04x into sreg %d", v, s);
    cpu.s[s] = v;
}

static void far_call(uint16_t sel, uint16_t off)
{
    push16(cpu.s[CS]); push16(cpu.ip);
    cpu.s[CS] = sel; cpu.ip = off;
}

/* string op helpers */
static uint16_t srcseg(void) { return segov >= 0 ? cpu.s[segov] : cpu.s[DS]; }
static void adv(int reg, int n) { uint16_t v = (uint16_t)cpu.r[reg]; v += cpu.df ? -n : n; reg_write(reg, 16, v); }

static void step(void)
{
    uint8_t op;
    int sz, vsz;
    uint32_t a, b, r;
    o32 = 0; segov = -1; rep = 0;
    ip0 = cpu.ip;
    if (cpu.s[CS] == THUNK_SEL) {
        int t = cpu.ip;
        if (t >= nthunks) emu_fatal("bad thunk %d", t);
        thunks[t]();
        return;
    }
    cpu.icount++;
    if (bp_hook && cpu.s[CS] == bp_cs) bp_hook(ip0);
    if (covcount) covcount[selbase[cpu.s[CS] >> 3] + ip0]++;
    for (;;) {
        op = fetch8();
        if (op == 0x66) { o32 = 1; continue; }
        if (op == 0x67) emu_fatal("addr32 prefix unsupported");
        if (op == 0x26) { segov = ES; continue; }
        if (op == 0x2e) { segov = CS; continue; }
        if (op == 0x36) { segov = SS; continue; }
        if (op == 0x3e) { segov = DS; continue; }
        if (op == 0x64) { segov = FS; continue; }
        if (op == 0x65) { segov = GS; continue; }
        if (op == 0xf2 || op == 0xf3) { rep = op; continue; }
        if (op == 0xf0) continue;
        break;
    }
    vsz = o32 ? 32 : 16;
    if (trace) fprintf(stderr, "%04x:%04x op %02x ax=%08x bx=%08x cx=%08x dx=%08x si=%04x di=%04x bp=%04x sp=%04x ds=%04x es=%04x\n",
                       cpu.s[CS], ip0, op, cpu.r[EAX], cpu.r[EBX], cpu.r[ECX], cpu.r[EDX], (uint16_t)cpu.r[ESI], (uint16_t)cpu.r[EDI],
                       (uint16_t)cpu.r[EBP], gsp(), cpu.s[DS], cpu.s[ES]);

    if (op < 0x40 && (op & 7) < 6) {
        int aop = op >> 3;
        switch (op & 7) {
        case 0: decode_modrm(); r = alu(aop, rm_read(8), reg_read(modrm_reg, 8), 8); if (aop != 7) rm_write(8, r); return;
        case 1: decode_modrm(); r = alu(aop, rm_read(vsz), reg_read(modrm_reg, vsz), vsz); if (aop != 7) rm_write(vsz, r); return;
        case 2: decode_modrm(); r = alu(aop, reg_read(modrm_reg, 8), rm_read(8), 8); if (aop != 7) reg_write(modrm_reg, 8, r); return;
        case 3: decode_modrm(); r = alu(aop, reg_read(modrm_reg, vsz), rm_read(vsz), vsz); if (aop != 7) reg_write(modrm_reg, vsz, r); return;
        case 4: r = alu(aop, reg_read(EAX, 8), fetch8(), 8); if (aop != 7) reg_write(EAX, 8, r); return;
        case 5: b = o32 ? fetch32() : fetch16(); r = alu(aop, reg_read(EAX, vsz), b, vsz); if (aop != 7) reg_write(EAX, vsz, r); return;
        }
    }
    switch (op) {
    case 0x06: push16(cpu.s[ES]); return;
    case 0x07: load_seg(ES, pop16()); return;
    case 0x0e: push16(cpu.s[CS]); return;
    case 0x16: push16(cpu.s[SS]); return;
    case 0x17: load_seg(SS, pop16()); return;
    case 0x1e: push16(cpu.s[DS]); return;
    case 0x1f: load_seg(DS, pop16()); return;
    case 0x0f: {
        uint8_t op2 = fetch8();
        if (op2 >= 0x80 && op2 <= 0x8f) { int16_t d = (int16_t)fetch16(); if (cond(op2 & 15)) cpu.ip += d; return; }
        if (op2 >= 0x90 && op2 <= 0x9f) { decode_modrm(); rm_write(8, cond(op2 & 15)); return; }
        switch (op2) {
        case 0xa0: push16(cpu.s[FS]); return;
        case 0xa1: load_seg(FS, pop16()); return;
        case 0xa8: push16(cpu.s[GS]); return;
        case 0xa9: load_seg(GS, pop16()); return;
        case 0xb6: decode_modrm(); reg_write(modrm_reg, vsz, rm_read(8)); return;
        case 0xb7: decode_modrm(); reg_write(modrm_reg, vsz, rm_read(16)); return;
        case 0xbe: decode_modrm(); reg_write(modrm_reg, vsz, (uint32_t)(int32_t)(int8_t)rm_read(8)); return;
        case 0xbf: decode_modrm(); reg_write(modrm_reg, vsz, (uint32_t)(int32_t)(int16_t)rm_read(16)); return;
        case 0xaf: {
            int64_t x, y, p;
            decode_modrm();
            if (vsz == 16) { x = (int16_t)reg_read(modrm_reg, 16); y = (int16_t)rm_read(16); p = x * y; reg_write(modrm_reg, 16, (uint32_t)p); cpu.cf = cpu.of = p != (int16_t)p; }
            else { x = (int32_t)reg_read(modrm_reg, 32); y = (int32_t)rm_read(32); p = x * y; reg_write(modrm_reg, 32, (uint32_t)p); cpu.cf = cpu.of = p != (int32_t)p; }
            return; }
        case 0xa4: case 0xa5: case 0xac: case 0xad: {
            unsigned cnt; uint64_t v;
            decode_modrm();
            cnt = (op2 & 1) ? (cpu.r[ECX] & 31) : (fetch8() & 31);
            a = rm_read(vsz); b = reg_read(modrm_reg, vsz);
            if (!cnt) return;
            if (op2 <= 0xa5) { /* shld */
                v = vsz == 32 ? (((uint64_t)a << 32) | b) : (((uint64_t)a << 16) | b);
                cpu.cf = (uint32_t)(v >> (2 * vsz - cnt)) & 1;
                r = (uint32_t)(v >> (vsz - cnt)) & mask(vsz);
            } else { /* shrd */
                v = vsz == 32 ? (((uint64_t)b << 32) | a) : (((uint64_t)b << 16) | a);
                cpu.cf = (uint32_t)(v >> (cnt - 1)) & 1;
                r = (uint32_t)(v >> cnt) & mask(vsz);
            }
            setszp(r, vsz); rm_write(vsz, r); return; }
        case 0xa3: case 0xab: case 0xb3: case 0xbb: {
            decode_modrm();
            if (modrm_mod != 3) emu_fatal("bt mem");
            b = reg_read(modrm_reg, vsz) & (vsz - 1);
            a = rm_read(vsz); cpu.cf = (a >> b) & 1;
            if (op2 == 0xab) rm_write(vsz, a | (1u << b));
            if (op2 == 0xb3) rm_write(vsz, a & ~(1u << b));
            if (op2 == 0xbb) rm_write(vsz, a ^ (1u << b));
            return; }
        case 0xba: {
            decode_modrm(); b = fetch8() & (vsz - 1);
            a = rm_read(vsz); cpu.cf = (a >> b) & 1;
            if (modrm_reg == 5) rm_write(vsz, a | (1u << b));
            else if (modrm_reg == 6) rm_write(vsz, a & ~(1u << b));
            else if (modrm_reg == 7) rm_write(vsz, a ^ (1u << b));
            return; }
        }
        emu_fatal("unhandled 0f %02x", op2);
    }
    case 0x27: case 0x2f: case 0x37: case 0x3f: emu_fatal("BCD op %02x", op);
    }
    if (op >= 0x40 && op <= 0x4f) {
        int rr = op & 7; uint32_t c = cpu.cf;
        r = alu(op < 0x48 ? 0 : 5, reg_read(rr, vsz), 1, vsz);
        cpu.cf = c; reg_write(rr, vsz, r); return;
    }
    if (op >= 0x50 && op <= 0x57) { if (o32) push32(cpu.r[op & 7]); else push16((uint16_t)cpu.r[op & 7]); return; }
    if (op >= 0x58 && op <= 0x5f) { if (o32) cpu.r[op & 7] = pop32(); else reg_write(op & 7, 16, pop16()); return; }
    if (op >= 0x70 && op <= 0x7f) { int8_t d = (int8_t)fetch8(); if (cond(op & 15)) cpu.ip += d; return; }
    if (op >= 0x91 && op <= 0x97) { a = reg_read(EAX, vsz); reg_write(EAX, vsz, reg_read(op & 7, vsz)); reg_write(op & 7, vsz, a); return; }
    if (op >= 0xb0 && op <= 0xb7) { reg_write(op & 7, 8, fetch8()); return; }
    if (op >= 0xb8 && op <= 0xbf) { reg_write(op & 7, vsz, o32 ? fetch32() : fetch16()); return; }

    switch (op) {
    case 0x60: {
        uint16_t t = gsp(); int i;
        for (i = 0; i < 8; i++) { if (o32) push32(i == 4 ? (cpu.r[ESP] & 0xffff0000u) | t : cpu.r[i]); else push16(i == 4 ? t : (uint16_t)cpu.r[i]); }
        return; }
    case 0x61: {
        int i;
        for (i = 7; i >= 0; i--) { if (o32) { uint32_t v = pop32(); if (i != 4) cpu.r[i] = v; } else { uint16_t v = pop16(); if (i != 4) reg_write(i, 16, v); } }
        return; }
    case 0x68: if (o32) push32(fetch32()); else push16(fetch16()); return;
    case 0x6a: { int8_t v = (int8_t)fetch8(); if (o32) push32((uint32_t)(int32_t)v); else push16((uint16_t)(int16_t)v); return; }
    case 0x69: case 0x6b: {
        int64_t x, y, p;
        decode_modrm();
        x = vsz == 16 ? (int64_t)(int16_t)rm_read(16) : (int64_t)(int32_t)rm_read(32);
        if (op == 0x6b) y = (int8_t)fetch8(); else y = vsz == 16 ? (int16_t)fetch16() : (int32_t)fetch32();
        p = x * y;
        reg_write(modrm_reg, vsz, (uint32_t)p);
        cpu.cf = cpu.of = vsz == 16 ? p != (int16_t)p : p != (int32_t)p;
        return; }
    case 0x80: case 0x81: case 0x82: case 0x83:
        sz = (op & 1) ? vsz : 8;
        decode_modrm();
        a = rm_read(sz);
        if (op == 0x81) b = o32 ? fetch32() : fetch16();
        else if (op == 0x83) b = (uint32_t)(int32_t)(int8_t)fetch8();
        else b = fetch8();
        r = alu(modrm_reg, a, b, sz);
        if (modrm_reg != 7) rm_write(sz, r);
        return;
    case 0x84: case 0x85:
        sz = (op & 1) ? vsz : 8; decode_modrm(); alu(4, rm_read(sz), reg_read(modrm_reg, sz), sz); return;
    case 0x86: case 0x87:
        sz = (op & 1) ? vsz : 8; decode_modrm(); a = rm_read(sz); rm_write(sz, reg_read(modrm_reg, sz)); reg_write(modrm_reg, sz, a); return;
    case 0x88: decode_modrm(); rm_write(8, reg_read(modrm_reg, 8)); return;
    case 0x89: decode_modrm(); rm_write(vsz, reg_read(modrm_reg, vsz)); return;
    case 0x8a: decode_modrm(); reg_write(modrm_reg, 8, rm_read(8)); return;
    case 0x8b: decode_modrm(); reg_write(modrm_reg, vsz, rm_read(vsz)); return;
    case 0x8c: decode_modrm(); rm_write(16, cpu.s[modrm_reg]); return;
    case 0x8d: decode_modrm(); if (modrm_mod == 3) emu_fatal("lea reg"); reg_write(modrm_reg, vsz, ea_off); return;
    case 0x8e: decode_modrm(); load_seg(modrm_reg, (uint16_t)rm_read(16)); return;
    case 0x8f: {
        /* pop r/m: compute EA after popping (sp-relative quirks ignored) */
        uint32_t v = o32 ? pop32() : pop16();
        decode_modrm(); rm_write(vsz, v); return; }
    case 0x90: return;
    case 0x98: if (o32) cpu.r[EAX] = (uint32_t)(int32_t)(int16_t)cpu.r[EAX]; else reg_write(EAX, 16, (uint16_t)(int16_t)(int8_t)cpu.r[EAX]); return;
    case 0x99:
        if (o32) cpu.r[EDX] = (cpu.r[EAX] & 0x80000000u) ? 0xffffffffu : 0;
        else reg_write(EDX, 16, (cpu.r[EAX] & 0x8000) ? 0xffff : 0);
        return;
    case 0x9a: { uint16_t off = fetch16(); uint16_t sel = fetch16(); far_call(sel, off); return; }
    case 0x9b: return;
    case 0x9c: if (o32) push32(getflags()); else push16(getflags()); return;
    case 0x9d: setflags(o32 ? (uint16_t)pop32() : pop16()); return;
    case 0x9e: { uint8_t ah = *reg8p(4); setflags((getflags() & 0xff00) | ah); return; }
    case 0x9f: *reg8p(4) = (uint8_t)getflags(); return;
    case 0xa0: { uint16_t o = fetch16(); reg_write(EAX, 8, rd8(srcseg(), o)); return; }
    case 0xa1: { uint16_t o = fetch16(); reg_write(EAX, vsz, o32 ? rd32(srcseg(), o) : rd16(srcseg(), o)); return; }
    case 0xa2: { uint16_t o = fetch16(); wr8(srcseg(), o, (uint8_t)cpu.r[EAX]); return; }
    case 0xa3: { uint16_t o = fetch16(); if (o32) wr32(srcseg(), o, cpu.r[EAX]); else wr16(srcseg(), o, (uint16_t)cpu.r[EAX]); return; }
    case 0xa8: alu(4, cpu.r[EAX], fetch8(), 8); return;
    case 0xa9: alu(4, cpu.r[EAX], o32 ? fetch32() : fetch16(), vsz); return;
    case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf: {
        int n = (op & 1) ? vsz / 8 : 1;
        sz = n * 8;
        for (;;) {
            if (rep && (uint16_t)cpu.r[ECX] == 0) break;
            switch (op & 0xfe) {
            case 0xa4: { uint32_t v = n == 1 ? rd8(srcseg(), (uint16_t)cpu.r[ESI]) : n == 2 ? rd16(srcseg(), (uint16_t)cpu.r[ESI]) : rd32(srcseg(), (uint16_t)cpu.r[ESI]);
                if (n == 1) wr8(cpu.s[ES], (uint16_t)cpu.r[EDI], (uint8_t)v); else if (n == 2) wr16(cpu.s[ES], (uint16_t)cpu.r[EDI], (uint16_t)v); else wr32(cpu.s[ES], (uint16_t)cpu.r[EDI], v);
                adv(ESI, n); adv(EDI, n); break; }
            case 0xa6: { uint32_t x = n == 1 ? rd8(srcseg(), (uint16_t)cpu.r[ESI]) : n == 2 ? rd16(srcseg(), (uint16_t)cpu.r[ESI]) : rd32(srcseg(), (uint16_t)cpu.r[ESI]);
                uint32_t y = n == 1 ? rd8(cpu.s[ES], (uint16_t)cpu.r[EDI]) : n == 2 ? rd16(cpu.s[ES], (uint16_t)cpu.r[EDI]) : rd32(cpu.s[ES], (uint16_t)cpu.r[EDI]);
                alu(7, x, y, sz); adv(ESI, n); adv(EDI, n); break; }
            case 0xaa: if (n == 1) wr8(cpu.s[ES], (uint16_t)cpu.r[EDI], (uint8_t)cpu.r[EAX]); else if (n == 2) wr16(cpu.s[ES], (uint16_t)cpu.r[EDI], (uint16_t)cpu.r[EAX]); else wr32(cpu.s[ES], (uint16_t)cpu.r[EDI], cpu.r[EAX]);
                adv(EDI, n); break;
            case 0xac: { uint32_t v = n == 1 ? rd8(srcseg(), (uint16_t)cpu.r[ESI]) : n == 2 ? rd16(srcseg(), (uint16_t)cpu.r[ESI]) : rd32(srcseg(), (uint16_t)cpu.r[ESI]);
                reg_write(EAX, sz, v); adv(ESI, n); break; }
            case 0xae: { uint32_t y = n == 1 ? rd8(cpu.s[ES], (uint16_t)cpu.r[EDI]) : n == 2 ? rd16(cpu.s[ES], (uint16_t)cpu.r[EDI]) : rd32(cpu.s[ES], (uint16_t)cpu.r[EDI]);
                alu(7, reg_read(EAX, sz), y, sz); adv(EDI, n); break; }
            }
            if (!rep) break;
            reg_write(ECX, 16, (uint16_t)(cpu.r[ECX] - 1));
            if ((op & 0xfe) == 0xa6 || (op & 0xfe) == 0xae) {
                if (rep == 0xf3 && !cpu.zf) break;
                if (rep == 0xf2 && cpu.zf) break;
            }
        }
        return; }
    case 0xc0: case 0xc1: case 0xd0: case 0xd1: case 0xd2: case 0xd3: {
        unsigned cnt;
        sz = (op & 1) ? vsz : 8;
        decode_modrm();
        if (op <= 0xc1) cnt = fetch8(); else if (op <= 0xd1) cnt = 1; else cnt = cpu.r[ECX] & 0xff;
        rm_write(sz, shiftop(modrm_reg, rm_read(sz), cnt, sz));
        return; }
    case 0xc2: { uint16_t n = fetch16(); cpu.ip = pop16(); ssp(gsp() + n); return; }
    case 0xc3: cpu.ip = pop16(); return;
    case 0xc4: case 0xc5: {
        uint16_t o, s;
        decode_modrm(); o = rd16(ea_seg, ea_off); s = rd16(ea_seg, (uint16_t)(ea_off + 2));
        load_seg(op == 0xc4 ? ES : DS, s); reg_write(modrm_reg, 16, o); return; }
    case 0xc6: decode_modrm(); rm_write(8, fetch8()); return;
    case 0xc7: decode_modrm(); rm_write(vsz, o32 ? fetch32() : fetch16()); return;
    case 0xc8: {
        uint16_t n = fetch16(); uint8_t lv = fetch8();
        if (lv) emu_fatal("enter nesting");
        push16((uint16_t)cpu.r[EBP]); reg_write(EBP, 16, gsp()); ssp(gsp() - n); return; }
    case 0xc9: ssp((uint16_t)cpu.r[EBP]); reg_write(EBP, 16, pop16()); return;
    case 0xca: { uint16_t n = fetch16(); cpu.ip = pop16(); load_seg(CS, pop16()); ssp(gsp() + n); return; }
    case 0xcb: cpu.ip = pop16(); load_seg(CS, pop16()); return;
    case 0xcc: emu_fatal("int3");
    case 0xcd: emu_fatal("int %02x", fetch8());
    case 0xd6: *reg8p(0) = cpu.cf ? 0xff : 0; return;
    case 0xd7: *reg8p(0) = rd8(srcseg(), (uint16_t)(cpu.r[EBX] + *reg8p(0))); return;
    case 0xe0: case 0xe1: case 0xe2: {
        int8_t d = (int8_t)fetch8(); uint16_t c = (uint16_t)(cpu.r[ECX] - 1);
        reg_write(ECX, 16, c);
        if (c && (op == 0xe2 || (op == 0xe1 && cpu.zf) || (op == 0xe0 && !cpu.zf))) cpu.ip += d;
        return; }
    case 0xe3: { int8_t d = (int8_t)fetch8(); if ((uint16_t)cpu.r[ECX] == 0) cpu.ip += d; return; }
    case 0xe8: { int16_t d = (int16_t)fetch16(); push16(cpu.ip); cpu.ip += d; return; }
    case 0xe9: { int16_t d = (int16_t)fetch16(); cpu.ip += d; return; }
    case 0xea: { uint16_t off = fetch16(); uint16_t sel = fetch16(); load_seg(CS, sel); cpu.ip = off; return; }
    case 0xeb: { int8_t d = (int8_t)fetch8(); cpu.ip += d; return; }
    case 0xf5: cpu.cf ^= 1; return;
    case 0xf6: case 0xf7: {
        sz = (op & 1) ? vsz : 8;
        decode_modrm();
        a = rm_read(sz);
        switch (modrm_reg) {
        case 0: case 1: alu(4, a, (op & 1) ? (o32 ? fetch32() : fetch16()) : fetch8(), sz); return;
        case 2: rm_write(sz, ~a); return;
        case 3: r = alu(5, 0, a, sz); cpu.cf = a != 0; rm_write(sz, r); return;
        case 4: {
            uint64_t p = (uint64_t)a * reg_read(EAX, sz);
            if (sz == 8) { reg_write(EAX, 16, (uint16_t)p); cpu.cf = cpu.of = (p >> 8) != 0; }
            else if (sz == 16) { reg_write(EAX, 16, (uint16_t)p); reg_write(EDX, 16, (uint16_t)(p >> 16)); cpu.cf = cpu.of = (p >> 16) != 0; }
            else { cpu.r[EAX] = (uint32_t)p; cpu.r[EDX] = (uint32_t)(p >> 32); cpu.cf = cpu.of = (p >> 32) != 0; }
            return; }
        case 5: {
            int64_t p;
            if (sz == 8) { p = (int64_t)(int8_t)a * (int8_t)reg_read(EAX, 8); reg_write(EAX, 16, (uint16_t)p); cpu.cf = cpu.of = p != (int8_t)p; }
            else if (sz == 16) { p = (int64_t)(int16_t)a * (int16_t)reg_read(EAX, 16); reg_write(EAX, 16, (uint16_t)p); reg_write(EDX, 16, (uint16_t)(p >> 16)); cpu.cf = cpu.of = p != (int16_t)p; }
            else { p = (int64_t)(int32_t)a * (int32_t)cpu.r[EAX]; cpu.r[EAX] = (uint32_t)p; cpu.r[EDX] = (uint32_t)((uint64_t)p >> 32); cpu.cf = cpu.of = p != (int32_t)p; }
            return; }
        case 6: {
            uint64_t num, q, rem;
            if (!a) emu_fatal("div by zero");
            if (sz == 8) { num = (uint16_t)cpu.r[EAX]; q = num / a; rem = num % a; if (q > 0xff) emu_fatal("div overflow"); reg_write(EAX, 8, (uint32_t)q); *reg8p(4) = (uint8_t)rem; }
            else if (sz == 16) { num = ((uint32_t)(uint16_t)cpu.r[EDX] << 16) | (uint16_t)cpu.r[EAX]; q = num / a; rem = num % a; if (q > 0xffff) emu_fatal("div overflow"); reg_write(EAX, 16, (uint32_t)q); reg_write(EDX, 16, (uint32_t)rem); }
            else { num = ((uint64_t)cpu.r[EDX] << 32) | cpu.r[EAX]; q = num / a; rem = num % a; if (q > 0xffffffffu) emu_fatal("div overflow"); cpu.r[EAX] = (uint32_t)q; cpu.r[EDX] = (uint32_t)rem; }
            return; }
        case 7: {
            int64_t num, d, q, rem;
            if (!a) emu_fatal("idiv by zero");
            if (sz == 8) { num = (int16_t)cpu.r[EAX]; d = (int8_t)a; q = num / d; rem = num % d; if (q != (int8_t)q) emu_fatal("idiv overflow"); reg_write(EAX, 8, (uint32_t)q); *reg8p(4) = (uint8_t)rem; }
            else if (sz == 16) { num = (int32_t)(((uint32_t)(uint16_t)cpu.r[EDX] << 16) | (uint16_t)cpu.r[EAX]); d = (int16_t)a; q = num / d; rem = num % d; if (q != (int16_t)q) emu_fatal("idiv overflow"); reg_write(EAX, 16, (uint32_t)q); reg_write(EDX, 16, (uint32_t)rem); }
            else { num = (int64_t)(((uint64_t)cpu.r[EDX] << 32) | cpu.r[EAX]); d = (int32_t)a; q = num / d; rem = num % d; if (q != (int32_t)q) emu_fatal("idiv overflow"); cpu.r[EAX] = (uint32_t)q; cpu.r[EDX] = (uint32_t)rem; }
            return; }
        }
        return; }
    case 0xf8: cpu.cf = 0; return;
    case 0xf9: cpu.cf = 1; return;
    case 0xfa: cpu.ifl = 0; return;
    case 0xfb: cpu.ifl = 1; return;
    case 0xfc: cpu.df = 0; return;
    case 0xfd: cpu.df = 1; return;
    case 0xfe: case 0xff: {
        sz = (op & 1) ? vsz : 8;
        decode_modrm();
        switch (modrm_reg) {
        case 0: case 1: { uint32_t c = cpu.cf; r = alu(modrm_reg ? 5 : 0, rm_read(sz), 1, sz); cpu.cf = c; rm_write(sz, r); return; }
        case 2: a = rm_read(16); push16(cpu.ip); cpu.ip = (uint16_t)a; return;
        case 3: { uint16_t o = rd16(ea_seg, ea_off), s = rd16(ea_seg, (uint16_t)(ea_off + 2)); far_call(s, o); return; }
        case 4: cpu.ip = (uint16_t)rm_read(16); return;
        case 5: { uint16_t o = rd16(ea_seg, ea_off), s = rd16(ea_seg, (uint16_t)(ea_off + 2)); load_seg(CS, s); cpu.ip = o; return; }
        case 6: if (o32) push32(rm_read(32)); else push16((uint16_t)rm_read(16)); return;
        }
        emu_fatal("ff /7");
    }
    }
    emu_fatal("unhandled opcode %02x", op);
}

void run_until(uint16_t cs, uint16_t ip)
{
    while (!(cpu.s[CS] == cs && cpu.ip == ip)) step();
}
