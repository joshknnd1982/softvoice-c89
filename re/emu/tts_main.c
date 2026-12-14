/* oracle: run original SVTTS.DLL on a phoneme string, write 8-bit PCM */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "win.h"

static uint32_t queue[64]; static int qh, qt;
static FILE *out;
static unsigned long total;
static void on_write(uint32_t hdr, const uint8_t *data, uint32_t len)
{
    fwrite(data, 1, len, out); total += len;
    queue[qt++ & 63] = hdr;
}
static void on_post(uint16_t hwnd, uint16_t msg, uint16_t w, uint32_t l)
{
    if (getenv("SHOWPOST")) fprintf(stderr, "post %04x %04x %04x %08x @%lu\n", hwnd, msg, w, l, total);
}

static NEMod *gm;
static const uint16_t bps[] = {0x2312,0x232b,0x2334,0x233d,0x2356,0x237f,0x2388,0x2391,0x239a,0x23a0,0x23c4,0x23db,0x23e4,0x23ed,0x23f6,0x23ff,0x2408,0x2481,0};
static int sentno;
static void snap(uint16_t ip)
{
    int i; char fn[256]; FILE *f; uint16_t n, rs;
    const char *dir = getenv("SNAP");
    for (i = 0; bps[i]; i++) if (bps[i] == ip) break;
    if (!bps[i]) return;
    if (ip == 0x2312) sentno++;
    n = rd16(gm->dgroup, 0x64aa);
    rs = rd16(gm->dgroup, n + 0x1c);
    sprintf(fn, "%s/%d_%04x.bin", dir, sentno, ip);
    f = fopen(fn, "wb");
    fwrite(mem + lin(gm->dgroup, 0), 1, 0x10000, f);
    if (rs) fwrite(mem + lin(rs, 0), 1, 0x10000, f); else { static uint8_t z[0x10000]; fwrite(z, 1, 0x10000, f); }
    {
        uint16_t fs = rd16(gm->dgroup, n + 0xc4);
        uint32_t fsz = rd32(gm->dgroup, n + 0xce);
        if (fs && fsz && fsz < 0x400000) fwrite(mem + lin(fs, 0), 1, fsz, f);
    }
    fclose(f);
}
/* usage: tts_oracle Svtts.dll out.raw "PHONEMES" [ord=value ...]
   WPORD=n: ordinal of NarratorWndProc (Dec 1994: 27, Apr/Jul 1995: 28 = default, Oct 1995: 30)
   SNAP=dir: DGROUP/record snapshots at the stage addresses bps[]; also APILOG, COV, SHOWRET,
   SHOWPOST, DGDUMP */
int main(int argc, char **argv)
{
    NEMod *m;
    uint32_t hp, ph;
    uint16_t a[16], hv;
    int i, wpord = getenv("WPORD") ? atoi(getenv("WPORD")) : 28;
    uint32_t r;
    if (getenv("APILOG")) api_log = 1;
    if (getenv("COV")) covcount = calloc(MEMSIZE, 4);
    m = ne_load(argv[1]); gm = m;
    if (getenv("SNAP")) { bp_cs = m->segsel[1]; bp_hook = snap; }
    out = fopen(argv[2], "wb");
    wave_write_hook = on_write; post_hook = on_post;
    emu_setup_stack();
    emu_libinit(m);
    hp = emu_farbuf(16);
    a[0] = hp >> 16; a[1] = (uint16_t)hp; a[2] = 0x200; a[3] = 0xffff; a[4] = a[5] = a[6] = a[7] = 0;
    emu_setup_stack();
    r = emu_call_ord(m, 4, a, 8);
    hv = *(uint16_t *)farptr(hp);
    if (r) { fprintf(stderr, "open failed %x\n", r); return 1; }
    /* parameter calls: ord=value (pascal (hVoice, value)) */
    for (i = 4; i < argc; i++) {
        int ord; long v;
        if (sscanf(argv[i], "%d=%ld", &ord, &v) == 2) {
            a[0] = hv; a[1] = (uint16_t)v;
            emu_setup_stack();
            r = emu_call_ord(m, ord, a, 2);
            if (getenv("SHOWRET")) fprintf(stderr, "ord %d(%ld) -> %x\n", ord, v, r);
        }
    }
    ph = emu_farbuf(0x10000);
    strcpy((char *)farptr(ph), argv[3]);
    a[0] = hv; a[1] = ph >> 16; a[2] = (uint16_t)ph; a[3] = 0; a[4] = 0; a[5] = 0; a[6] = 0; a[7] = 0;
    emu_setup_stack();
    r = emu_call_ord(m, 2, a, 8);
    if (getenv("SHOWRET")) fprintf(stderr, "narrate -> %x\n", r);
    while (qh != qt) {
        uint32_t h = queue[qh++ & 63];
        a[0] = 0x100; a[1] = 0x3bd; a[2] = 0x42; a[3] = h >> 16; a[4] = (uint16_t)h;
        emu_setup_stack();
        emu_call_ord(m, wpord, a, 5);
    }
    fclose(out);
    if (getenv("DGDUMP")) { FILE *df = fopen(getenv("DGDUMP"), "wb"); fwrite(mem + lin(gm->dgroup, 0), 1, 0x10000, df); fclose(df); }
    if (covcount) { FILE *cf = fopen(getenv("COV"), "ab"); uint32_t base = selbase[m->segsel[1] >> 3]; uint32_t k; for (k = 0; k < m->seglen[1]; k++) if (covcount[base + k]) fprintf(cf, "%04x %u\n", k, covcount[base + k]); fclose(cf); }
    fprintf(stderr, "%lu samples, %llu instructions\n", total, (unsigned long long)cpu.icount);
    return 0;
}
