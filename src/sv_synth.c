/*
 * sv_synth.c - waveform generator (original: seg1:188A, 386 assembly).
 *
 * Cascade formant synthesizer in 16-bit fixed point:
 *
 *   glottal source : two of twelve stored pulse shapes (seg2), cross-faded
 *                    by frame byte 0F, scaled by AV, differentiated
 *   tilt resonator : "1B8", coefficients ramped from the TL tables
 *   aspiration     : noise * AH added to the cascade input
 *   cascade        : F5, F1, F3, F4, F2 (F1..F3 ramped across each frame,
 *                    F4/F5 stepped)
 *   frication      : parallel branch: noise through the K1/Q1 resonator,
 *                    minus a little raw noise, scaled by AK and AF
 *   output         : (cascade + frication) >> 5 through a soft-clipping
 *                    table to unsigned 8-bit PCM
 *
 * When AV >= 0x3C, AH drops to 1/8 and AF to 1/16 while the glottal pulse
 * is non-negative.  Resonators use the original's "difference" form
 *
 *       y = x + ((y1 - x) * B >> 14) - ((y2 - x) * C >> 15)
 *
 * with every intermediate truncated to 16 bits as the 386 code does.
 * sv_synth_run() is resumable, so the original's 4 KB wave buffers can be
 * refilled sample-exactly.
 */
#include <stdlib.h>
#include "sv_ctx.h"
#include "sv_math.h"
#include "sv_tables.h"

/* --- 16-bit fixed-point helpers (exact 386 semantics) --- */

/* imul r16 ; shld dx,ax,1  ->  bits 15..30 of the product */
static sv_s16 mul15(sv_s16 a, sv_s16 b)
{
    return SV_W16(sv_sar32((sv_s32)a * (sv_s32)b, 15));
}

/* imul r16 ; shld dx,ax,2  ->  bits 14..29 of the product */
static sv_s16 mul14(sv_s16 a, sv_s16 b)
{
    return SV_W16(sv_sar32((sv_s32)a * (sv_s32)b, 14));
}

#define HI16(u) SV_W16((sv_u32)(u) >> 16)

/* gain of a frame amplitude code: the original reads the word table at
 * DS:077A at byte offset `code`, so an odd code (AV/AH moved by tremolo)
 * gets the high byte of one entry and the low byte of the next */
static sv_u16 amp_gain(unsigned code)
{
    if (!(code & 1)) return sv_amp_lin[code >> 1];
    return (sv_u16)((sv_amp_lin[code >> 1] >> 8) | ((sv_amp_lin[(code >> 1) + 1] & 0xff) << 8));
}

/* glottal waveform sample: byte offset into seg2 */
static sv_s16 gwave(sv_u16 base, sv_u16 idx)
{
    long o = (long)base + 2L * idx;
    if (o < 0 || o + 1 >= (long)sizeof sv_glottal) return 0;
    return SV_W16(sv_glottal[o] | (sv_glottal[o + 1] << 8));
}

/* The output table (DS:0634, December 1994 DS:05E4) covers only about +-800;
 * louder signals index neighbouring DGROUP data, held in sv_clip_win, except
 * the run-time bytes mirrored in c->rt (see SV_RT_BASE in sv_ctx.h). */
#if defined(SV_DEC94)
#define CLIP_ORG 0x5E4L
#else
#define CLIP_ORG 0x634L
#endif
#ifdef SV_DEC94
/* DS:0942 holds the notification window SVOPENSPEECH creates; this is the
 * handle the reference environment gives it */
#define DEC94_HWND 0x0100
#endif

/* table entry x = -1024..1023 */
static int clip_tab(SvCtx *c, int x)
{
    long ds = CLIP_ORG + x;                 /* offset in this build's DGROUP */
    if (ds >= SV_RT_BASE && ds < SV_RT_BASE + SV_RT_SIZE)
        return c->rt[ds - SV_RT_BASE];
    return sv_clip_win[x + 1024];
}

#ifndef SV_DEC94
static void put16(sv_u8 *p, sv_u16 v) { p[0] = (sv_u8)(v & 0xff); p[1] = (sv_u8)(v >> 8); }
#endif

void sv_rt_init(sv_u8 *rt)
{
    int i;
    for (i = 0; i < SV_RT_SIZE; i++) rt[i] = sv_clip_win[SV_RT_BASE - CLIP_ORG + 1024 + i];
#ifdef SV_DEC94
    rt[2] = DEC94_HWND & 0xff;
    rt[3] = DEC94_HWND >> 8;
#endif
}

/* busy flag, set while SVNARRATE speaks (DS:0948 December 1994, DS:0A20
 * July/October 1995; outside the overread in April) */
void sv_rt_busy(SvCtx *c, int on)
{
#if defined(SV_DEC94)
    c->rt[0x948 - SV_RT_BASE] = (sv_u8)(on != 0);
#elif defined(SV_JUL95)
    c->rt[0xA20 - SV_RT_BASE] = (sv_u8)(on != 0);
#else
    (void)c; (void)on;
#endif
}

/* Index of the wave header NARRATORWNDPROC refills next (DS:0946 December
 * 1994, DS:0A24 July/October 1995; outside the overread in April).  It
 * steps 1, 2, 1, ... with every buffer the device returns and is 1 again at
 * the start of each sentence; SVNARRATE queues the first buffer of a
 * sentence (the first two in December 1994) before any comes back. */
void sv_rt_buffer(SvCtx *c, long k)
{
#if defined(SV_DEC94)
    c->rt[0x946 - SV_RT_BASE] = (sv_u8)((k >= 2 && !(k & 1)) ? 2 : 1);
    c->rt[0x947 - SV_RT_BASE] = 0;
#elif defined(SV_JUL95)
    c->rt[0xA24 - SV_RT_BASE] = (sv_u8)((k & 1) ? 2 : 1);
    c->rt[0xA25 - SV_RT_BASE] = 0;
#else
    (void)c; (void)k;
#endif
}

/* 263F: "speech started" record at DS:0A00 (DS:09E2 in the 1995 Theatrix
 * builds; the December 1994 build keeps no records) */
void sv_rt_start(SvCtx *c, sv_u16 handle, sv_u32 time, sv_u32 user)
{
#ifdef SV_DEC94
    (void)c; (void)handle; (void)time; (void)user;
#else
    put16(c->rt + 0x00, handle);
    put16(c->rt + 0x02, (sv_u16)(time & 0xffff)); put16(c->rt + 0x04, (sv_u16)(time >> 16));
    put16(c->rt + 0x0e, (sv_u16)(user & 0xffff)); put16(c->rt + 0x10, (sv_u16)(user >> 16));
#endif
}

/* WndProc 0166: "speech done" record at DS:0A1E (DS:0A00 in the Theatrix
 * builds) */
void sv_rt_done(SvCtx *c, sv_u16 handle, sv_u32 time, sv_u32 user)
{
#ifdef SV_DEC94
    (void)c; (void)handle; (void)time; (void)user;
#else
    put16(c->rt + 0x1e, handle);
    put16(c->rt + 0x20, (sv_u16)(time & 0xffff)); put16(c->rt + 0x22, (sv_u16)(time >> 16));
    put16(c->rt + 0x26, 0);
    put16(c->rt + 0x28, 0); put16(c->rt + 0x2a, 0);
    put16(c->rt + 0x2c, (sv_u16)(user & 0xffff)); put16(c->rt + 0x2e, (sv_u16)(user >> 16));
#endif
}

/* one resonator step */
static sv_s16 reson(SvReson *r, sv_s16 x)
{
    sv_s16 y1 = r->y1, y2 = r->y2;
    sv_s16 t1 = mul14(SV_W16(y1 - x), HI16(r->bacc));
    sv_s16 t2 = mul15(SV_W16(y2 - x), HI16(r->cacc));
    r->y2 = y1;
    r->y1 = SV_W16(x - t2 + t1);
    return r->y1;
}

static void ramp(SvReson *r)
{
    r->bacc += r->bstep;
    r->cacc += r->cstep;
}

/* ramp increment so that the coefficient moves to `target` over a frame */
static sv_u32 rstep(sv_u16 target, sv_u32 acc, sv_s16 inv)
{
    return (sv_u32)((sv_s32)SV_W16(target - (sv_u16)(acc >> 16)) * (sv_s32)inv);
}

/* frame `idx`; indices outside the array read as the end marker */
static const SvFrame *get_frame(SvCtx *c, long idx)
{
    static const SvFrame end_marker = {
        0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0xff, 0, 0, 0, 0, 0, 0, 0, -1, 0, {0, 0, 0, 0, 0}
    };
    if (idx < 0 || idx >= c->nframes) return &end_marker;
    return &c->frames[idx];
}

static void fire_event(SvCtx *c, int msg, int val)
{
    if (c->event) c->event(c->event_user, msg, val, c->syn.ms);
}

/* report "{user n}" markers whose phoneme starts at or before frame fi
 * (fi < 0: all remaining) at the current sample position */
static void fire_marks(SvCtx *c, long fi)
{
    while (c->nextmark < c->nmarks && (fi < 0 || c->marks[c->nextmark].frame <= fi)) {
        if (c->mark_fn)
            c->mark_fn(c->mark_user, c->marks[c->nextmark].value, c->mark_base + c->syn.pos);
        c->nextmark++;
    }
}

/* collect the frame positions of all "{user n}" commands (CMD_USER);
 * frames are counted as in the modulation stage (625E) */
int sv_collect_marks(SvCtx *c)
{
    const SvRec *r;
    long fi = 0;
    int n = 0, pass;
    c->marks = NULL;
    c->nmarks = c->nextmark = 0;
    for (pass = 0; pass < 2; pass++) {
        fi = 0; n = 0;
        for (r = c->rec + 1; r->code != PH_END; r++) {
            if (r->cmd) {
                const SvCmd *p;
                for (p = c->cmds + (r->cmd - 1); p->type != CMD_END; p++)
                    if (p->type == CMD_USER) {
                        if (pass) { c->marks[n].frame = fi; c->marks[n].value = p->val; }
                        n++;
                    }
            }
            fi += (sv_u16)(r->dur + 4) >> 3;
        }
        if (!pass) {
            if (!n) return 0;
            c->marks = (SvMarkPos *)malloc((size_t)n * sizeof *c->marks);
            if (!c->marks) return -1;
        }
    }
    c->nmarks = n;
    return 0;
}

/* 1CC5: advance to the next frame and set up the coefficient targets.
 * Returns 0 at the end marker. */
static int next_frame(SvCtx *c)
{
    SvSynth *s = &c->syn;
    const SvFrame *f, *pf;
    sv_u16 n, q;
    sv_s16 inv;
    unsigned v, b;
    sv_u16 av, ah, af;

    f = get_frame(c, s->fidx + 1);
    if (f->f1 == 0xff) return 0;
    s->fidx++;
    fire_marks(c, s->fidx);

    q = (sv_u16)(((sv_u32)(sv_u16)c->srate * sv_frame_len[0]) / sv_frame_len[1]);
    /* f->rate is the speaking rate / 2 in a byte (sv_frames.c), so it wraps:
     * {rate 512}, {rate 513}, {rate 1024}, {rate 511%} ... (any rate whose
     * half is a nonzero multiple of 256) store 0, and every original DLL
     * divides by zero here and faults (#DE).  Read 0 as 256, the value it
     * wrapped from (the frame length of {rate 512}); 1..255 are unchanged. */
    n = (sv_u16)((q / (sv_u16)((f->rate ? f->rate : 256) * 2)) >> 1);
    if (n < 3) n = 3;                     /* original would fault (#DE) */
    s->nsamp = n;
    inv = SV_W16(0x10000L / n);

    if ((c->evflags & SV_EVMASK_WORD) && (f->flags & FRF_WORD_START))
        fire_event(c, SV_EV_WORD, 0);
    if ((c->evflags & SV_EVMASK_MOUTH) && f->mouth != (sv_u8)c->last_mouth) {
        c->last_mouth = f->mouth;
        fire_event(c, SV_EV_MOUTH, f->mouth);
    }
    s->ms += (sv_s32)SV_W16((sv_u16)((1000UL * n) / (sv_u16)c->srate));

    /* spectral tilt resonator (ramped) */
    v = f->b3tl & 15;
    s->r[R_TILT].bstep = rstep(sv_tilt_b[v], s->r[R_TILT].bacc, inv);
    s->r[R_TILT].cstep = rstep(sv_tilt_c[v], s->r[R_TILT].cacc, inv);

    /* F0 phase increment */
    s->inc = (sv_u32)(sv_u16)f->f0 << 9;

    /* F1 .. F3 (ramped) */
    b = f->b1b2 >> 4;
    s->r[R_F1].cstep = rstep(sv_res_c[b], s->r[R_F1].cacc, inv);
    s->r[R_F1].bstep = rstep(sv_res_b[f->f1 * 16 + b], s->r[R_F1].bacc, inv);
    b = f->b1b2 & 15;
    s->r[R_F2].cstep = rstep(sv_res_c[b], s->r[R_F2].cacc, inv);
    s->r[R_F2].bstep = rstep(sv_res_b[f->f2 * 16 + b], s->r[R_F2].bacc, inv);
    b = f->b3tl >> 4;
    s->r[R_F3].cstep = rstep(sv_res_c[b], s->r[R_F3].cacc, inv);
    s->r[R_F3].bstep = rstep(sv_res_b[f->f3 * 16 + b], s->r[R_F3].bacc, inv);

    /* F4, F5, nasal/frication resonator (stepped) */
    b = f->b4b5 >> 4;
    s->r[R_F4].cacc = (sv_u32)sv_res45_c[b] << 16;
    s->r[R_F4].bacc = (sv_u32)sv_res45_b[f->f4 * 16 + b] << 16;
    b = f->b4b5 & 15;
    s->r[R_F5].cacc = (sv_u32)sv_res45_c[b] << 16;
    s->r[R_F5].bacc = (sv_u32)sv_res45_b[f->f5 * 16 + b] << 16;
    b = f->q1 >> 4;
    s->r[R_PAR].cacc = (sv_u32)sv_res45_c[b] << 16;
    s->r[R_PAR].bacc = (sv_u32)sv_res45_b[f->k1 * 16 + b] << 16;

    /* glottal waveform mix */
    s->m1 = SV_W16(f->gmix << 7);
    s->m2 = SV_W16(0x7f80 - (f->gmix << 7));

    /* amplitudes */
    av = amp_gain(f->av);
    s->avstep = rstep(av, s->avacc, inv);
    ah = amp_gain(f->ah);
    s->ah_neg = s->ah_pos = ah;
    af = amp_gain(f->af);
    s->af_neg = s->af_pos = af;
    s->ak = SV_W16(0x101d - amp_gain(f->ak));
    if (f->av >= 0x3c) {
        s->ah_pos = (sv_u16)(ah >> 3);
        s->af_pos = (sv_u16)(af >> 4);
    }

    /* reset the resonators during silence */
    pf = get_frame(c, s->fidx - 1);
    if (f->av <= 0x0e && f->ah <= 0x0e && pf->av <= 0x0e && pf->ah <= 0x0e) {
        static const int rr[5] = { R_F1, R_F2, R_F3, R_F4, R_TILT };
        int i;
        for (i = 0; i < 5; i++) s->r[rr[i]].y1 = s->r[rr[i]].y2 = 0;
    }

    s->w1 = sv_glot_ptr[f->gwave1];
    s->w2 = sv_glot_ptr[f->gwave2];
    s->left = n;
    return 1;
}

/* 188A[280]: start a new utterance */
void sv_synth_start(SvCtx *c)
{
    SvSynth *s = &c->syn;
    int i;
    for (i = 0; i < R_COUNT; i++) s->r[i].y1 = s->r[i].y2 = 0;
    s->gprev = 0;
    s->phase = 0;
    s->noise_n = 0x3ff;
    s->noise_p = 0;
    s->inc = 0x20000UL;
#ifdef SV_DEC94
    s->fidx = 4;            /* December 1994: 4 frames into the array */
#else
    s->fidx = 10;           /* the generator starts 10 frames into the array */
#endif
    s->pos = 0;
    s->ms = 1;
    s->started = 0;
    c->synth_reset = 1;
    c->synth_active = 1;
}

static sv_u8 sample(SvCtx *c)
{
    SvSynth *s = &c->syn;
    sv_s16 g, x, cas, n2, p, t, d;
    sv_s16 nh, nf;
    sv_s32 prod;
    sv_u16 i;

    s->phase = (s->phase + s->inc) & 0x3ffffffUL;
    i = (sv_u16)(s->phase >> 16);
    g = SV_W16(mul15(gwave(s->w1, i), s->m1) + mul15(gwave(s->w2, i), s->m2));
    g = mul15(g, HI16(s->avacc));
    s->avacc += s->avstep;
    if (g < 0) { nh = SV_W16(s->ah_neg); nf = SV_W16(s->af_neg); }
    else       { nh = SV_W16(s->ah_pos); nf = SV_W16(s->af_pos); }

    x = SV_W16((sv_s32)(g - s->gprev) * 2);
    s->gprev = g;
    x = reson(&s->r[R_TILT], x); ramp(&s->r[R_TILT]);
    x = SV_W16(x + mul15(sv_noise[s->noise_p], nh));
    x = reson(&s->r[R_F5], x);
    x = reson(&s->r[R_F1], x); ramp(&s->r[R_F1]);
    x = reson(&s->r[R_F3], x); ramp(&s->r[R_F3]);
    x = reson(&s->r[R_F4], x);
    x = reson(&s->r[R_F2], x); ramp(&s->r[R_F2]);
    cas = x;

    n2 = sv_sar16(sv_noise[s->noise_p + 1], 2);
    s->noise_p += 2;
    p = reson(&s->r[R_PAR], n2);
    t = mul15(p, s->ak);
    t = SV_W16(t - sv_sar16(n2, 5));
    prod = (sv_s32)t * (sv_s32)nf;
    d = SV_W16((sv_u16)(((sv_u32)sv_sar32(prod, 15) << 3) |
                        ((sv_u32)sv_sar32(prod, 13) & 7)));
    x = sv_sar16(SV_W16(cas + d), 5);
    return (sv_u8)(clip_tab(c, x) + 0x80);
}

/* Produce up to `n` bytes of 8-bit PCM.  Once the end of the frame array is
 * reached the rest of the buffer is filled with silence (0x80) and
 * c->synth_active is cleared.  Returns the number of bytes of real signal. */
long sv_synth_run(SvCtx *c, sv_u8 *out, long n)
{
    SvSynth *s = &c->syn;
    long k = 0;
    if (!c->synth_active) {
        for (; k < n; k++) out[k] = 0x80;
        return 0;
    }
    if (c->synth_reset) {
        c->synth_reset = 0;
        s->left = 0;
        if (!next_frame(c)) goto done;
    } else if (s->started) {
        /* resume: the counters of the last sample were not yet advanced */
        goto advance;
    }
    for (;;) {
        out[k++] = sample(c);
        s->pos++;
        if (k == n) { s->started = 1; return k; }
    advance:
        if (--s->noise_n == 0) { s->noise_n = 0x3ff; s->noise_p = 0; }
        if (--s->left == 0) {
            if (!next_frame(c)) break;
        }
    }
done:
    fire_marks(c, -1);
    {
        long real = k;
        for (; k < n; k++) out[k] = 0x80;
        c->synth_active = 0;
        s->started = 0;
        return real;
    }
}
