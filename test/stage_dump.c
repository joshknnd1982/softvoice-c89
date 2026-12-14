/* run the pipeline stages up to `stage` and dump the state in snapdump.py's format
 * usage: stage_dump "PHONEMES" stage [mode [personality [ord=value ...]]]
 * RAW=file: stage 15 writes the PCM there; SRATE=8000; NOPITCH */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/sv_ctx.h"

void *sv_calloc_cmds(SvCtx *c, long n) { (void)c; return calloc((size_t)n, sizeof(SvCmd)); }


static void dump(SvCtx *c, const char *tag)
{
    int i;
    printf("== %s count=%d\n", tag, c->count);
    for (i = 0; i <= c->count && i < c->cap; i++) {
        SvRec *r = &c->rec[i];
        /* the zero is the unused long at record offset +04 */
        printf("%3d %3d %02x %02x | %ld %08lx %d %d %d %08lx %08lx\n", i, c->ph[i], c->st[i], c->fl[i],
               (long)r->cmd, 0UL, r->code, r->dur, r->stress,
               (unsigned long)r->feat, (unsigned long)r->flags);
    }
}

static void dumpsyl(SvCtx *c, const char *tag)
{
    sv_u8 *a[8]; int i, k;
    a[0] = c->syl_f0start; a[1] = c->syl_f0peak; a[2] = c->syl_f0end; a[3] = c->syl_rise; a[4] = c->syl_fall; a[5] = c->syl_emph; a[6] = c->syl_type; a[7] = c->syl_stress;
    printf("== syl %s nsyl=%d\n", tag, c->nsyl);
    for (k = 0; k < 8; k++) { printf("s%d:", k); for (i = -1; i <= c->nsyl; i++) printf(" %02x", a[k][i]); printf("\n"); }
}

/* a frame as the original's 32-byte record */
static void frame_bytes(const SvFrame *f, unsigned char b[32])
{
    memset(b, 0, 32);
    b[0x00] = f->f1; b[0x01] = f->f2; b[0x02] = f->f3; b[0x03] = f->f4; b[0x04] = f->f5;
    b[0x05] = f->pad05; b[0x06] = f->b1b2; b[0x07] = f->b3tl; b[0x08] = f->b4b5;
    b[0x09] = f->k1; b[0x0A] = f->rate; b[0x0B] = f->phon; b[0x0C] = f->pad0c;
    b[0x0D] = f->gwave1; b[0x0E] = f->gwave2; b[0x0F] = f->gmix;
    b[0x10] = f->av; b[0x11] = f->ah; b[0x12] = f->af; b[0x13] = f->ak; b[0x14] = f->q1;
    b[0x15] = f->pad15; b[0x16] = f->pad16; b[0x17] = f->flags;
    b[0x18] = (unsigned char)((unsigned short)f->f0 & 0xff);
    b[0x19] = (unsigned char)((unsigned short)f->f0 >> 8);
    b[0x1A] = f->mouth;
    memcpy(b + 0x1B, f->pad1b, 5);
}

static void dumpfr(SvCtx *c, const char *tag)
{
    long i; int k;
    unsigned char b[32];
    printf("== frames %s n=%ld\n", tag, (long)c->nframes);
    for (i = 0; i < c->nframes; i++) {
        frame_bytes(&c->frames[i], b);
        printf("%4ld:", i);
        for (k = 0; k < 16; k++)
            if (getenv("NOPITCH") && k == 12) printf(" ----");
            else printf(" %04x", (unsigned)(b[2 * k] | (b[2 * k + 1] << 8)));
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    SvCtx c;
    int stage = atoi(argv[2]);
    int sent = 0, rc;
    FILE *rawf = getenv("RAW") ? fopen(getenv("RAW"), "wb") : 0;
    memset(&c, 0, sizeof c);
    c.mode = argc > 3 ? strtoul(argv[3], 0, 0) : 0;
    {
        SvSettings s; int i;
        memset(&s, 0, sizeof s);
        sv_load_preset(&s, argc > 4 ? atoi(argv[4]) : 0, 1);
        for (i = 5; i < argc; i++) {   /* oracle-style "ord=value" setter calls */
            int ord; long v;
            if (sscanf(argv[i], "%d=%ld", &ord, &v) != 2) continue;
            switch (ord) {
            case 6: if (v >= 20 && v <= 500) s.rate = (sv_s16)v; break;
            case 7: if (v >= 10 && v <= 2000) s.pitch = (sv_s16)v; break;
            case 8: if (v >= 0 && v <= 3) s.gender = (sv_s16)v; break;
            case 9: if (v >= 0 && v <= 8) s.glottal = (sv_s16)v; break;
            case 10: if (v >= 0 && v <= 500) s.perturb = (sv_s16)v; break;
            case 11: if (v >= 0 && v <= 500) s.f0range = (sv_s16)v; break;
            case 12: if (v >= 0 && v <= 4) s.f0style = (sv_s16)v; break;
            case 13: s.vfactor = (sv_s16)v; break;
            case 14: if (v >= 0 && v <= 2) s.voicing = (sv_s16)v; break;
            case 15: if (v >= 0 && v <= 19) sv_load_preset(&s, (int)v, 1); break;
            case 16: if (v >= 0 && v <= 3) c.mode = v == 1 ? 0x20 : 0; break;
            case 18: s.avbias = (sv_s16)v; break;
            case 19: s.ahbias = (sv_s16)v; break;
            case 20: s.afbias = (sv_s16)v; break;
            }
        }
        sv_narr_init(&c, &s, c.mode);
        /* SRATE=8000: the 8000 Hz mode (the oracle needs the DLL patched,
         * see test/regress_8k.sh) */
        if (getenv("SRATE") && *getenv("SRATE")) c.srate = (sv_s16)atoi(getenv("SRATE"));
    }
    c.text = argv[1];
    sv_rt_init(c.rt);
    sv_rt_busy(&c, 1);
    for (;;) {
        long n = 0;
        c.textpos += c.sentlen;
        while (c.text[c.textpos + n]) { char ch = c.text[c.textpos + n]; n++; if (ch == '.' || ch == '?') break; }
        c.sentlen = n;
        if (!n) break;
        sent++;
        c.cap = (int)((c.sentlen + 5) * 2);
        c.blk = calloc((size_t)c.cap * 3, 1);
        c.ph = c.blk; c.st = c.ph + c.cap; c.fl = c.st + c.cap;
        c.rec = calloc((size_t)c.cap, sizeof(SvRec));
        rc = sv_parse(&c);
        printf("#sent %d rc=?\n", sent); (void)rc;
        dump(&c, "2312");
        if (rc) { printf("#rc %d\n", rc); break; }
        if (stage >= 1) { sv_mark_syllables(&c); dump(&c, "232b"); }
        if (stage >= 2) { sv_apply_rules(&c); dump(&c, "2334"); }
        if (stage >= 3) { sv_syllabify(&c); dump(&c, "233d"); }
        if (stage >= 4) { sv_alloc_syllables(&c); dumpsyl(&c, "2356"); }
        if (stage >= 5) { sv_syllable_stress(&c); dumpsyl(&c, "237f"); }
        if (stage >= 6) { sv_intonation(&c); dumpsyl(&c, "2388"); }
        if (stage >= 7) { sv_rec_flags(&c); dump(&c, "2391"); }
        if (stage >= 8) { sv_durations(&c); dump(&c, "239a"); }
        if (stage >= 9) { sv_tempo(&c); dump(&c, "23a0"); c.fl[2] |= 0x0a; }
        if (stage >= 10) { sv_alloc_frames(&c); dump(&c, "23c4"); dumpfr(&c, "23c4"); }
        if (stage >= 11) { sv_frames(&c); dumpfr(&c, "23db"); }
        if (stage >= 12) { sv_pitch_interp(&c); dumpfr(&c, "23e4"); }
        if (stage >= 13) { sv_pitch_smooth(&c); dumpfr(&c, "23ed"); sv_pitch_smooth(&c); dumpfr(&c, "23f6"); }
        if (stage >= 14) { sv_modulation(&c); dumpfr(&c, "23ff"); }
        if (stage >= 15 && rawf) {
#ifdef SV_DEC94
            static sv_u8 buf[3000];     /* December 1994: 3000-byte buffers */
            long len = 3000;
#else
            static sv_u8 buf[0x2000];
            long len = 0x2000;
#endif
            long k = 0;          /* wave buffer of this sentence */
            /* "speech started" records, values of the oracle's emulated Windows
             * (see sv_narrate() in sv_api.c) */
#if defined(SV_JUL95)
#ifdef SV_OCT95
            const sv_u16 rth = 0x6BF8;
#else
            const sv_u16 rth = 0x67C8;
#endif
#endif
            sv_synth_start(&c);
#ifdef SV_DEC94
            while (c.synth_active || k < 2) {   /* two buffers per sentence */
#else
            while (c.synth_active) {
#endif
                sv_rt_buffer(&c, k++);
                sv_synth_run(&c, buf, len);
                fwrite(buf, 1, (size_t)len, rawf);
#if defined(SV_JUL95)
                if (k == 1) sv_rt_start(&c, rth, 1030UL + 20UL * (sv_u32)(sent - 1), 0x004F0000UL);
#elif !defined(SV_DEC94)
                if (len == 0x2000 && sent == 1) sv_rt_start(&c, 0x6918, 1020, 0x004F0000UL);
#endif
#ifndef SV_DEC94
                len = 0x1000;
#endif
            }
        }
        free(c.blk); free(c.rec); free(c.cmds); free(c.frames); c.frames = 0; c.nframes = 0;
    }
    if (rawf) fclose(rawf);
    return 0;
}
