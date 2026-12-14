/* NE loader + Win16 API stubs for the reference oracle. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "win.h"

static uint16_t U16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t U32(const uint8_t *p) { return U16(p) | ((uint32_t)U16(p + 2) << 16); }

/* ---------- API stubs ---------- */
static uint16_t arg16(int i) { return rd16(cpu.s[SS], (uint16_t)((uint16_t)cpu.r[ESP] + 4 + i)); }
static uint32_t arg32(int i) { return rd32(cpu.s[SS], (uint16_t)((uint16_t)cpu.r[ESP] + 4 + i)); }
static void ret_pascal(int nbytes, uint32_t v)
{
    uint16_t ip, cs;
    cpu.r[EAX] = (cpu.r[EAX] & 0xffff0000u) | (v & 0xffff);
    cpu.r[EDX] = (cpu.r[EDX] & 0xffff0000u) | (v >> 16);
    ip = pop16(); cs = pop16();
    cpu.r[ESP] = (cpu.r[ESP] & 0xffff0000u) | (uint16_t)((uint16_t)cpu.r[ESP] + nbytes);
    cpu.s[CS] = cs; cpu.ip = ip;
}

int api_log;
#define LOG(...) do { if (api_log) fprintf(stderr, __VA_ARGS__); } while (0)

/* local heap: simple bump allocator in DGROUP */
uint16_t dgroup_sel;
static uint32_t lheap_ptr = 0, lheap_end = 0xfff0;
static uint16_t lsize[65536];

static void k_LocalInit(void) { /* (seg, start, end) */
    uint16_t start = arg16(2), end = arg16(0);
    LOG("LocalInit %04x %04x %04x\n", arg16(4), start, end);
    if (!lheap_ptr) lheap_ptr = start ? start : lheap_ptr;
    ret_pascal(6, 1);
}
static uint16_t fblk_p[4096], fblk_n[4096];
static int nfblk = 0;
static uint16_t local_alloc(uint16_t flags, uint16_t size)
{
    uint16_t p;
    int i;
    if (!lheap_ptr) emu_fatal("LocalAlloc before LocalInit");
    for (i = 0; i < nfblk; i++)          /* first fit among freed blocks */
        if (fblk_n[i] >= size && fblk_n[i] > 0) {
            p = fblk_p[i];
            fblk_p[i] = fblk_p[nfblk - 1]; fblk_n[i] = fblk_n[nfblk - 1]; nfblk--;
            memset(mem + lin(dgroup_sel, p), 0, size);
            (void)flags;
            return p;
        }
    lheap_ptr = (lheap_ptr + 3) & ~3u;
    if (lheap_ptr + size + 4 > lheap_end) emu_fatal("local heap exhausted");
    p = (uint16_t)lheap_ptr; lheap_ptr += size ? size : 2;
    memset(mem + lin(dgroup_sel, p), 0, size);
    (void)flags;
    lsize[p] = size;
    return p;
}
static void k_LocalAlloc(void) { uint16_t f = arg16(2), sz = arg16(0); uint16_t p = local_alloc(f, sz); LOG("LocalAlloc(%x,%x)=%04x\n", f, sz, p); ret_pascal(4, p); }
static void k_LocalReAlloc(void) {
    uint16_t h = arg16(4), sz = arg16(2), f = arg16(0), p = local_alloc(f, sz);
    uint16_t n = lsize[h] < sz ? lsize[h] : sz;
    memmove(mem + lin(dgroup_sel, p), mem + lin(dgroup_sel, h), n);
    LOG("LocalReAlloc(%04x,%x)=%04x\n", h, sz, p);
    ret_pascal(6, p);
}
static void k_LocalFree(void) {
    uint16_t h = arg16(0);
    LOG("LocalFree %04x\n", h);
    if (h && nfblk < 4096) { fblk_p[nfblk] = h; fblk_n[nfblk] = lsize[h]; nfblk++; }
    ret_pascal(2, 0);
}
static void k_LocalUnlock(void) { ret_pascal(2, 0); }
static void k_LocalSize(void) { ret_pascal(2, lsize[arg16(0)]); }

static uint32_t gsize[MAXSEL];
static void k_GlobalAlloc(void) {
    uint16_t f = arg16(4); uint32_t sz = arg32(0);
    int cnt = sz > 0x10000 ? (int)((sz + 0xffff) >> 16) : 1;
    uint16_t s = alloc_sel(sz, cnt);
    gsize[s >> 3] = sz;
    LOG("GlobalAlloc(%x,%x)=%04x\n", f, sz, s);
    ret_pascal(6, s);
}
static void k_GlobalReAlloc(void) {
    uint16_t h = arg16(6); uint32_t sz = arg32(2);
    int cnt = sz > 0x10000 ? (int)((sz + 0xffff) >> 16) : 1;
    uint16_t s = alloc_sel(sz, cnt);
    uint32_t n = gsize[h >> 3] < sz ? gsize[h >> 3] : sz;
    memmove(mem + lin(s, 0), mem + lin(h, 0), n);
    gsize[s >> 3] = sz;
    LOG("GlobalReAlloc(%04x,%x)=%04x\n", h, sz, s);
    ret_pascal(8, s);
}
static void k_GlobalFree(void) { ret_pascal(2, 0); }
static void k_GlobalLock(void) { uint16_t h = arg16(0); ret_pascal(2, (uint32_t)h << 16); }
static void k_GlobalUnlock(void) { ret_pascal(2, 0); }
static void k_GlobalSize(void) { ret_pascal(2, gsize[arg16(0) >> 3]); }
static void k_LockSegment(void) { ret_pascal(2, arg16(0)); }
static void k_UnlockSegment(void) { ret_pascal(2, arg16(0)); }
static void k_GetVersion(void) { ret_pascal(0, 0x0a03); }
static void k_GetModuleUsage(void) { ret_pascal(2, 1); }
static void k_FatalExit(void) { emu_fatal("FatalExit(%d)", arg16(0)); }
static void k_FatalAppExit(void) { emu_fatal("FatalAppExit"); }
static void k_GetDOSEnvironment(void) { uint16_t s = alloc_sel(16, 1); ret_pascal(0, (uint32_t)s << 16); }
static void k_DOS3Call(void) {
    uint8_t ah = (uint8_t)(cpu.r[EAX] >> 8);
    LOG("DOS3Call ah=%02x\n", ah);
    if (ah == 0x30) { cpu.r[EAX] = (cpu.r[EAX] & 0xffff0000u) | 0x0005; }
    cpu.cf = 0;
    { uint16_t ip = pop16(), cs = pop16(); cpu.s[CS] = cs; cpu.ip = ip; }
}
static void k_InitTask(void) { emu_fatal("InitTask called"); }
/* SVTTS.27 (Oct 1995 SVWARP, called by SVTRAN for a nonzero hSpeech): the speech block */
uint32_t svwarp_block;
static void s_SVWARP(void) { LOG("SVWARP %04x\n", arg16(0)); ret_pascal(2, svwarp_block); }

/* USER */
static void u_CreateWindow(void) { LOG("CreateWindow\n"); ret_pascal(30, 0x0100); }
static void u_DestroyWindow(void) { ret_pascal(2, 1); }
static void u_RegisterClass(void) { ret_pascal(4, 1); }
static void u_UnregisterClass(void) { ret_pascal(6, 1); }
static void u_DefWindowProc(void) { ret_pascal(10, 0); }
static void u_PostMessage(void) {
    LOG("PostMessage(hwnd=%04x msg=%04x w=%04x l=%08x)\n", arg16(8), arg16(6), arg16(4), arg32(0));
    if (post_hook) post_hook(arg16(8), arg16(6), arg16(4), arg32(0));
    ret_pascal(10, 1);
}
static void u_PeekMessage(void) { ret_pascal(14, 0); }
static void u_TranslateMessage(void) { ret_pascal(4, 0); }
static void u_DispatchMessage(void) { ret_pascal(4, 0); }

/* MMSYSTEM */
wave_write_fn wave_write_hook;
post_fn post_hook;
static void m_waveOutGetNumDevs(void) { ret_pascal(0, 1); }
static void m_waveOutOpen(void) {
    uint32_t lph = arg32(18);
    LOG("waveOutOpen lph=%08x dev=%d fmt=%08x cb=%08x inst=%08x flags=%08x\n", lph, (int16_t)arg16(16), arg32(12), arg32(8), arg32(4), arg32(0));
    if (lph) wr16((uint16_t)(lph >> 16), (uint16_t)lph, 0x0042);
    ret_pascal(22, 0);
}
static void m_waveOutClose(void) { LOG("waveOutClose\n"); ret_pascal(2, 0); }
static void m_waveOutPrepareHeader(void) {
    uint32_t h = arg32(2);
    wr32((uint16_t)(h >> 16), (uint16_t)h + 16, rd32((uint16_t)(h >> 16), (uint16_t)h + 16) | 2);
    ret_pascal(8, 0);
}
static void m_waveOutUnprepareHeader(void) {
    uint32_t h = arg32(2);
    wr32((uint16_t)(h >> 16), (uint16_t)h + 16, rd32((uint16_t)(h >> 16), (uint16_t)h + 16) & ~2u);
    ret_pascal(8, 0);
}
static void m_waveOutWrite(void) {
    uint32_t h = arg32(2);
    uint32_t data = rd32((uint16_t)(h >> 16), (uint16_t)h);
    uint32_t len = rd32((uint16_t)(h >> 16), (uint16_t)h + 4);
    LOG("waveOutWrite hdr=%08x data=%08x len=%u\n", h, data, len);
    if (wave_write_hook) wave_write_hook(h, mem + lin((uint16_t)(data >> 16), (uint16_t)data), len);
    ret_pascal(8, 0);
}
static void m_waveOutPause(void) { ret_pascal(2, 0); }
static void m_waveOutRestart(void) { ret_pascal(2, 0); }
static void m_waveOutReset(void) { ret_pascal(2, 0); }
static void m_timeSetEvent(void) { LOG("timeSetEvent\n"); ret_pascal(14, 7); }
static void m_timeKillEvent(void) { ret_pascal(2, 0); }
static void m_timeBeginPeriod(void) { ret_pascal(2, 0); }
static void m_timeEndPeriod(void) { ret_pascal(2, 0); }
static uint32_t fake_time = 1000;
static void m_timeGetTime(void) { ret_pascal(0, fake_time += 10); }
static void m_timeGetDevCaps(void) { uint32_t p = arg32(2); wr16(p >> 16, (uint16_t)p, 1); wr16(p >> 16, (uint16_t)p + 2, 1000); ret_pascal(6, 0); }

static void halt_thunk(void) { emu_fatal("halt reached unexpectedly"); }

typedef struct { const char *mod; int ord; const char *name; thunkfn f; } Api;
static Api apis[] = {
    {"KERNEL", 1, "FatalExit", k_FatalExit},
    {"KERNEL", 3, "GetVersion", k_GetVersion},
    {"KERNEL", 4, "LocalInit", k_LocalInit},
    {"KERNEL", 5, "LocalAlloc", k_LocalAlloc},
    {"KERNEL", 6, "LocalReAlloc", k_LocalReAlloc},
    {"KERNEL", 7, "LocalFree", k_LocalFree},
    {"KERNEL", 9, "LocalUnlock", k_LocalUnlock},
    {"KERNEL", 10, "LocalSize", k_LocalSize},
    {"KERNEL", 15, "GlobalAlloc", k_GlobalAlloc},
    {"KERNEL", 16, "GlobalReAlloc", k_GlobalReAlloc},
    {"KERNEL", 17, "GlobalFree", k_GlobalFree},
    {"KERNEL", 18, "GlobalLock", k_GlobalLock},
    {"KERNEL", 19, "GlobalUnlock", k_GlobalUnlock},
    {"KERNEL", 20, "GlobalSize", k_GlobalSize},
    {"KERNEL", 23, "LockSegment", k_LockSegment},
    {"KERNEL", 24, "UnlockSegment", k_UnlockSegment},
    {"KERNEL", 48, "GetModuleUsage", k_GetModuleUsage},
    {"KERNEL", 91, "InitTask", k_InitTask},
    {"KERNEL", 102, "DOS3Call", k_DOS3Call},
    {"SVTTS", 27, "SVWARP", s_SVWARP},
    {"KERNEL", 131, "GetDOSEnvironment", k_GetDOSEnvironment},
    {"KERNEL", 137, "FatalAppExit", k_FatalAppExit},
    {"USER", 41, "CreateWindow", u_CreateWindow},
    {"USER", 53, "DestroyWindow", u_DestroyWindow},
    {"USER", 57, "RegisterClass", u_RegisterClass},
    {"USER", 118, "UnregisterClass", u_UnregisterClass},
    {"USER", 107, "DefWindowProc", u_DefWindowProc},
    {"USER", 109, "PeekMessage", u_PeekMessage},
    {"USER", 110, "PostMessage", u_PostMessage},
    {"USER", 113, "TranslateMessage", u_TranslateMessage},
    {"USER", 114, "DispatchMessage", u_DispatchMessage},
    {"MMSYSTEM", 401, "waveOutGetNumDevs", m_waveOutGetNumDevs},
    {"MMSYSTEM", 404, "waveOutOpen", m_waveOutOpen},
    {"MMSYSTEM", 405, "waveOutClose", m_waveOutClose},
    {"MMSYSTEM", 406, "waveOutPrepareHeader", m_waveOutPrepareHeader},
    {"MMSYSTEM", 407, "waveOutUnprepareHeader", m_waveOutUnprepareHeader},
    {"MMSYSTEM", 408, "waveOutWrite", m_waveOutWrite},
    {"MMSYSTEM", 409, "waveOutPause", m_waveOutPause},
    {"MMSYSTEM", 410, "waveOutRestart", m_waveOutRestart},
    {"MMSYSTEM", 411, "waveOutReset", m_waveOutReset},
    {"MMSYSTEM", 602, "timeSetEvent", m_timeSetEvent},
    {"MMSYSTEM", 603, "timeKillEvent", m_timeKillEvent},
    {"MMSYSTEM", 604, "timeGetDevCaps", m_timeGetDevCaps},
    {"MMSYSTEM", 605, "timeBeginPeriod", m_timeBeginPeriod},
    {"MMSYSTEM", 606, "timeEndPeriod", m_timeEndPeriod},
    {"MMSYSTEM", 607, "timeGetTime", m_timeGetTime},
    {0, 0, 0, 0}
};

static int halt_ip = -1;

void emu_init(void)
{
    int i;
    if (!mem) mem = calloc(MEMSIZE, 1);
    selused[THUNK_SEL >> 3] = 1;
    selbase[THUNK_SEL >> 3] = MEMSIZE - 0x10000;
    if (halt_ip < 0) {
        halt_ip = add_thunk("HALT", halt_thunk);
        for (i = 0; apis[i].mod; i++) add_thunk(apis[i].name, apis[i].f);
    }
}

static int find_api(const char *mod, int ord)
{
    int i;
    for (i = 0; apis[i].mod; i++)
        if (!strcmp(apis[i].mod, mod) && apis[i].ord == ord) return i + 1 + halt_ip;
    return -1;
}

static void apply_fix(uint16_t sel, uint16_t off, int stype, uint16_t vsel, uint16_t voff, int additive)
{
    uint32_t a = lin(sel, off);
    switch (stype) {
    case 0: mem[a] = (uint8_t)(additive ? mem[a] + voff : voff); break;
    case 2: if (additive) vsel += U16(mem + a); mem[a] = (uint8_t)vsel; mem[a + 1] = vsel >> 8; break;
    case 3: if (additive) voff += U16(mem + a);
        mem[a] = (uint8_t)voff; mem[a + 1] = voff >> 8; mem[a + 2] = (uint8_t)vsel; mem[a + 3] = vsel >> 8; break;
    case 5: if (additive) voff += U16(mem + a); mem[a] = (uint8_t)voff; mem[a + 1] = voff >> 8; break;
    default: emu_fatal("fixup src type %d", stype);
    }
}

NEMod *ne_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *d, *ne;
    NEMod *m;
    int i, nseg, nmod, align;
    char mods[8][16];
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    d = malloc(sz); if (fread(d, 1, sz, f) != (size_t)sz) exit(1); fclose(f);
    emu_init();
    m = calloc(1, sizeof *m);
    ne = d + U32(d + 0x3c);
    nseg = U16(ne + 0x1c); nmod = U16(ne + 0x1e);
    align = U16(ne + 0x32);
    m->autodata = U16(ne + 0x0e);
    m->nseg = nseg;
    m->cs = U16(ne + 0x16); m->ip = U16(ne + 0x14);
    m->heap = U16(ne + 0x10);
    for (i = 0; i < nmod; i++) {
        uint16_t o = U16(ne + U16(ne + 0x28) + 2 * i);
        uint8_t *p = ne + U16(ne + 0x2a) + o;
        memcpy(mods[i], p + 1, p[0]); mods[i][p[0]] = 0;
    }
    for (i = 0; i < nseg; i++) {
        uint8_t *st = ne + U16(ne + 0x22) + 8 * i;
        uint32_t foff = (uint32_t)U16(st) << align;
        uint32_t len = U16(st + 2) ? U16(st + 2) : 0x10000;
        m->segsel[i + 1] = alloc_sel(0x10000, 1);
        m->seglen[i + 1] = len;
        m->segmin[i + 1] = U16(st + 6) ? U16(st + 6) : 0x10000;
        if (U16(st)) memcpy(mem + lin(m->segsel[i + 1], 0), d + foff, len);
    }
    /* relocations */
    for (i = 0; i < nseg; i++) {
        uint8_t *st = ne + U16(ne + 0x22) + 8 * i;
        uint32_t foff = (uint32_t)U16(st) << align;
        uint32_t len = U16(st + 2) ? U16(st + 2) : 0x10000;
        uint16_t fl = U16(st + 4), sel = m->segsel[i + 1];
        uint8_t *rp; int nrel, k;
        if (!(fl & 0x100) || !U16(st)) continue;
        rp = d + foff + len;
        nrel = U16(rp); rp += 2;
        for (k = 0; k < nrel; k++, rp += 8) {
            int stype = rp[0], rtype = rp[1] & 3, add = rp[1] & 4;
            uint16_t off = U16(rp + 2), a = U16(rp + 4), b = U16(rp + 6);
            uint16_t vsel = 0, voff = 0;
            if (rtype == 0) {
                if (a == 0xff) emu_fatal("movable entry fixup");
                vsel = m->segsel[a]; voff = b;
            } else if (rtype == 1) {
                const char *mn = mods[a - 1];
                if (!strcmp(mn, "KERNEL") && (b == 178 || b == 113 || b == 114)) {
                    uint16_t v = b == 178 ? 0x0025 : b == 113 ? 3 : 8;
                    vsel = v; voff = v;
                } else {
                    int t = find_api(mn, b);
                    if (t < 0) { fprintf(stderr, "unresolved import %s.%d (fixup %d:%04x)\n", mn, b, i + 1, off); t = halt_ip; }
                    vsel = THUNK_SEL; voff = (uint16_t)t;
                }
            } else emu_fatal("reloc type %d", rtype);
            if (add) apply_fix(sel, off, stype, vsel, voff, 1);
            else {
                uint16_t p = off; int guard = 0;
                for (;;) {
                    uint16_t nxt = U16(mem + lin(sel, p));
                    apply_fix(sel, p, stype, vsel, voff, 0);
                    if (nxt == 0xffff || ++guard > 10000) break;
                    if (stype == 0) break;
                    p = nxt;
                }
            }
        }
    }
    /* entries */
    {
        uint8_t *p = ne + U16(ne + 0x04);
        int ord = 1;
        for (;;) {
            int cnt = *p++, ind, k;
            if (!cnt) break;
            ind = *p++;
            for (k = 0; k < cnt; k++, ord++) {
                if (ind == 0) continue;
                if (ind == 0xff) { m->entseg[ord] = p[3]; m->entoff[ord] = U16(p + 4); p += 6; }
                else { m->entseg[ord] = ind; m->entoff[ord] = U16(p + 1); p += 3; }
            }
        }
    }
    m->dgroup = m->segsel[m->autodata];
    dgroup_sel = m->dgroup;
    free(d);
    return m;
}

/* stack for host->DLL calls */
static uint16_t stack_sel;
void emu_setup_stack(void)
{
    if (!stack_sel) stack_sel = alloc_sel(0x10000, 1);
    cpu.s[SS] = stack_sel;
    cpu.r[ESP] = 0xfff0;
}

uint32_t emu_call(NEMod *m, uint16_t seg, uint16_t off, const uint16_t *args, int nargs)
{
    int i;
    uint16_t savesp = (uint16_t)cpu.r[ESP];
    for (i = 0; i < nargs; i++) push16(args[i]);
    push16(THUNK_SEL); push16((uint16_t)halt_ip);
    cpu.s[DS] = m->dgroup; cpu.s[ES] = m->dgroup;
    cpu.r[EAX] = m->dgroup;
    cpu.s[CS] = m->segsel[seg]; cpu.ip = off;
    run_until(THUNK_SEL, (uint16_t)halt_ip);
    (void)savesp;
    return ((uint32_t)(uint16_t)cpu.r[EDX] << 16) | (uint16_t)cpu.r[EAX];
}

uint32_t emu_call_ord(NEMod *m, int ord, const uint16_t *args, int nargs)
{
    return emu_call(m, m->entseg[ord], m->entoff[ord], args, nargs);
}

void emu_libinit(NEMod *m)
{
    /* LibEntry: DI=hInstance, DS=DGROUP, CX=heap size, ES:SI=cmdline */
    uint16_t cmd = alloc_sel(16, 1);
    dgroup_sel = m->dgroup;
    lheap_ptr = (m->segmin[m->autodata] + 15) & ~15u;
    lheap_end = 0xfff0;
    cpu.r[EDI] = m->dgroup; cpu.r[ECX] = m->heap;
    cpu.s[ES] = cmd; cpu.r[ESI] = 0;
    push16(THUNK_SEL); push16((uint16_t)halt_ip);
    cpu.s[DS] = m->dgroup;
    cpu.s[CS] = m->segsel[m->cs]; cpu.ip = m->ip;
    run_until(THUNK_SEL, (uint16_t)halt_ip);
    /* LibEntry returns with retf (no args) */
}

/* allocate a far buffer for passing data in */
uint32_t emu_farbuf(uint32_t size)
{
    uint16_t s = alloc_sel(size, size > 0x10000 ? (int)((size + 0xffff) >> 16) : 1);
    return (uint32_t)s << 16;
}
uint8_t *farptr(uint32_t fp) { return mem + lin((uint16_t)(fp >> 16), (uint16_t)fp); }
