/*
 * SoftVoice TTS reimplementation - F0 contour points.
 * Original: SVTTS.DLL seg1 6888 (pitch point placement), 7150/71C6/726C/
 * 7316 (pitch writers), 6D98/6F96 (f0 styles 4/3).
 *
 * Per syllable the intonation model provides a start (syl_f0start), peak
 * (syl_f0peak) and end (syl_f0end) value in units where 110 = the voice's
 * base pitch, plus a final rise (syl_emph).  These are written as F0 anchor
 * points into the frame array (SvFrame.f0); sv_pitch_interp() and
 * sv_pitch_smooth() later interpolate between them.
 */
#include "sv_ctx.h"
#include "sv_tables.h"
#include "sv_math.h"

#define PITCH(fi) (c->frames[fi].f0)

static void put_pitch(SvCtx *c, long fi, sv_s32 v)
{
    if (v > 110) v = sv_ldiv(sv_lmul(SV_W32(v - 110), (sv_u16)c->f0range), 100) + 110;
    PITCH(fi) = (sv_s16)sv_ldiv(sv_lmul((sv_u16)c->pitch, v), 110);
}
/* 7150 / 71C6 / 726C / 7316: anchor at the start, middle or end of the
 * current phoneme (first frame fs), or the middle of the next one */
static void p_start(SvCtx *c, long fs, sv_s32 v) { put_pitch(c, fs, v); }
static void p_mid(SvCtx *c, long fs, sv_s32 v) { put_pitch(c, fs + ((unsigned)c->cur.nfr >> 1), v); }
static void p_end(SvCtx *c, long fs, sv_s32 v) { put_pitch(c, fs + (long)c->cur.nfr - 1, v); }
static void p_nextmid(SvCtx *c, long fs, sv_s32 v)
{
    put_pitch(c, fs + (long)((unsigned)c->next.nfr >> 1) + c->cur.nfr, v);
}

/* 6888: place the F0 anchors of the current phoneme (first frame fs) */
void sv_pitch_contour(SvCtx *c, long fs, const SvRec *r)
{
    int final_syl, voicing_ends;
    sv_u32 cf = c->cur.feat, nf = c->next.feat, pf = c->prev.feat;
    if (r->cmd) {
        const SvCmd *p = c->cmds + (r->cmd - 1);
        for (; p->type != CMD_END; p++) {
            switch (p->type) {
            case CMD_VOICE: break;                     /* 73C2: no-op */
            case CMD_TRANSPOSE: c->transpose = p->val; break;
            case CMD_PITCH:
                if (p->val > 0) {
                    int v = p->val;
                    if (v > 2000) v = 2000;
                    if (v < 10) v = 10;
                    c->pitch = (sv_s16)v;
                }
                break;
            case CMD_F0STYLE: c->f0style = p->val; break;
            case CMD_F0RANGE: c->f0range = p->val; break;
            default: break;
            }
        }
    }
    final_syl = (c->cur.flags & RF_PHRASE_FINAL) != 0;
    /* voicing does not continue into the next phoneme (it is not a voiced
     * continuant or nasal) */
    voicing_ends = !(!(nf & F_PAUSE) && (nf & F_VOICED) && (!(nf & F_CLOSURE) || (nf & F_NASAL)));
    if (c->cur.flags & RF_SYL_START) {
        /* new syllable: fetch its targets */
        int vowel;
        sv_u32 f;
        if ((pf & F_GLOTTAL) && (cf & F_VOICED)) c->f0_start = 100;
        else c->f0_start = (sv_s32)*c->f0start_p * 2;
        c->f0start_p++;
        c->f0_peak = (sv_s32)*c->f0peak_p++ * 2;
        c->f0_end = (sv_s32)*c->f0end_p++ * 2;
        c->f0_rise = (*c->emph_p++ & SYLE_RISE) >> 1;
        c->f0_start_due = 1;
        c->f0_final = 0;
        /* intrinsic pitch of the nucleus: high vowels higher, low lower */
        if (cf & F_SYLLABIC) vowel = c->cur.code;
        else if (nf & F_SYLLABIC) vowel = c->next.code;
        else if (c->nn.feat & F_SYLLABIC) vowel = c->nn.code;
        else vowel = 0;
        f = SV_PH_FEAT(vowel);
        if (!(f & F_REDUCED)) {
            if (f & F_HIGH) { c->f0_start += 4; c->f0_peak += 7; c->f0_end += 4; }
            else if (f & F_LOW) { c->f0_start -= 4; c->f0_peak -= 7; c->f0_end -= 4; }
        }
    }
    if (c->f0style != 0) return;
    if ((cf & F_APPROX) && (pf & F_SONORANT) && (nf & F_VOWEL) && c->next.stress_syl)
        p_mid(c, fs, c->f0_start - 10);
    if (c->f0_final) {
        if (c->f0_rise) p_end(c, fs, c->f0_rise + c->f0_end);
        else p_end(c, fs, c->f0_end);
        return;
    }
    if (c->f0_start_due) {
        c->f0_final = 0;
        if (cf & F_VOICED) {
            c->f0_start_due = 0;
            if (cf & F_SYLLABIC) {
                p_start(c, fs, c->f0_start);
            } else if (pf & F_GLOTTAL) {
                p_start(c, fs, c->f0_start);
                p_mid(c, fs, sv_sar32(c->f0_peak + c->f0_start, 1));
            } else if (final_syl && (nf & F_SYLLABIC)) {
                p_mid(c, fs, c->f0_start);
            } else {
                p_end(c, fs, c->f0_start);
            }
        }
    }
    if (cf & F_SYLLABIC) {
        if ((pf & F_PLOSIVE) && !(pf & F_VOICED)) {
            p_start(c, fs, c->f0_peak + 8);
        } else if (final_syl) {
            p_start(c, fs, c->f0_peak);
        } else if (!c->cur.stress_syl) {
            p_mid(c, fs, c->f0_peak);
        } else if (c->next.flags & RF_SYL_START) {
            p_mid(c, fs, c->f0_peak);
        } else if (nf & (F_VOWEL | F_APPROX)) {
            p_nextmid(c, fs, c->f0_peak);
        } else {
            p_end(c, fs, c->f0_peak);
        }
        if (!final_syl && c->f0_rise == 0) {
            if (c->next.flags & RF_SYL_START) p_end(c, fs, c->f0_end);
            else p_nextmid(c, fs, c->f0_end);
        }
    }
    if (final_syl && voicing_ends && c->f0_rise == 0) {
        p_end(c, fs, c->f0_end);
        c->f0_final = 1;
        return;
    }
    if (final_syl && c->f0_rise != 0) {
        if (cf & F_SYLLABIC) p_mid(c, fs, c->f0_end);
        if (voicing_ends) {
            p_end(c, fs, c->f0_rise + c->f0_end);
            c->f0_final = 1;
        }
    }
}

/* note number (embedded "pitch" command with value <= 0) -> F0 via the
 * equal-tempered table sv_note_f0 (DS:2502, 85 entries); positive values
 * are Hz */
static sv_s16 note_pitch(SvCtx *c, sv_s16 v)
{
    sv_s16 bx;
    if (v > 0) {
        if (v > 2000) v = 2000;
        if (v < 10) v = 10;
        return v;
    }
    bx = SV_W16(c->octave * 12 + c->transpose - v);
    if (bx >= 0x55) bx = SV_W16(bx - (sv_u16)((sv_u16)(bx - 0x49) / 12) * 12);
    if (bx < 0) bx = SV_W16(bx + (sv_u16)((sv_u16)(0xb - bx) / 12) * 12);
    return (sv_s16)sv_note_f0[bx];
}

static void set_pitch_range(SvCtx *c, long from, long to, sv_s16 v)
{
    for (; from < to; from++)
        if (from >= 0 && from < c->nframes) PITCH(from) = v;
}

/* command list of a phoneme for F0 styles 3 and 4; CMD_PITCH offsets are
 * relative to frame base.  Returns 1 if a note was set (the last in *last). */
static int style_cmds(SvCtx *c, long base, const SvRec *r, sv_s16 *last)
{
    const SvCmd *p;
    int any = 0;
    if (!r->cmd) return 0;
    for (p = c->cmds + (r->cmd - 1); p->type != CMD_END; p++) {
        switch (p->type) {
        case CMD_VOICE: break;                  /* 73C2: no-op */
        case CMD_TRANSPOSE: c->transpose = p->val; break;
        case CMD_PITCH: {
            sv_s16 v = note_pitch(c, p->val);
            long x = (sv_s16)p->x;
            if ((sv_u16)x < (sv_u16)c->cur.nfr)
                set_pitch_range(c, base + x, base + c->cur.nfr, v);
            *last = v; any = 1;
            break;
        }
        case CMD_F0STYLE: c->f0style = p->val; break;
        case CMD_F0RANGE: c->f0range = p->val; break;
        default: break;
        }
    }
    return any;
}

/* 6F96: F0 style 3 ("sing"): hold the last note over the phoneme, apply
 * embedded note commands */
void sv_pitch_style3(SvCtx *c, long fstart, const SvRec *r)
{
    sv_s16 v = (sv_s16)c->pitch0;
    set_pitch_range(c, fstart, fstart + c->cur.nfr, v);
    if (style_cmds(c, fstart, r, &v)) c->pitch0 = (sv_u16)v;
}

/* 6D98: F0 style 4 ("random"): notes from embedded commands, plus a
 * pseudo-random step (sv_f0_steps, DS:0E28) at each syllable start */
void sv_pitch_style4(SvCtx *c, long fcur, const SvRec *r)
{
    sv_s16 v = 0, dummy;
    style_cmds(c, fcur, r, &dummy);
    if ((c->cur.flags & RF_SYL_START) || (c->cur.feat & F_PAUSE)) {
        if (!(c->cur.feat & F_PAUSE) && c->cur.code != 0x1C) {
            sv_s16 t = sv_f0_steps[(c->pitch + c->cur.code) & 7];
            v = SV_W16(sv_ldiv(sv_lmul(t, c->pitch), 0x6E));
        } else
            v = (sv_s16)c->pitch0;
        if (fcur - 1 >= 0 && fcur - 1 < c->nframes) PITCH(fcur - 1) = (sv_s16)c->pitch0;
        if (fcur < c->nframes) PITCH(fcur) = v;
        c->pitch0 = (sv_u16)v;
    }
}

#define IS_END(fi) (c->frames[fi].f1 == 0xFF)

/* A038: linear interpolation between F0 anchor points (8.8 fixed point) */
void sv_pitch_interp(SvCtx *c)
{
    long p = 0, q;
    for (;;) {
        sv_s32 acc, cnt = 0;
        q = p;
        acc = (sv_s32)((sv_u32)(sv_u16)PITCH(q) << 8);
        for (;;) {
            p++;
            if (PITCH(p) != 0) break;
            cnt++;
        }
        if (IS_END(p)) return;
        if (cnt > 0) {
            sv_s32 step = sv_ldiv(SV_W32((sv_s32)((sv_u32)(sv_u16)PITCH(p) << 8) - acc), cnt + 1);
            sv_s32 k;
            for (k = 0; k < cnt; k++) {
                q++;
                acc = SV_W32(acc + step);
                PITCH(q) = SV_W16(sv_sar32(acc, 8));
            }
        }
    }
}

/* B4BE: forward/backward one-pole smoothing of F0 (rise/fall rates) */
void sv_pitch_smooth(SvCtx *c)
{
    sv_s32 rise = (sv_u16)c->f0up, fall = (sv_u16)c->f0down, acc, cnt = 0;
    long p = 0;
    acc = (sv_s32)((sv_u32)(sv_u16)PITCH(0) << 8);
    if (!IS_END(0)) {
        do {
            sv_s32 v = (sv_s32)((sv_u32)(sv_u16)PITCH(p) << 8);
            sv_s32 coef = v > acc ? rise : fall;
            acc = SV_W32(acc + sv_lmul(SV_W32((sv_s32)(sv_u16)PITCH(p) - sv_sar32(acc, 8)), coef));
            PITCH(p) = SV_W16(sv_sar32(acc, 8));
            cnt++;
            p++;
        } while (!IS_END(p));
    }
    for (;;) {
        sv_s32 v, coef;
        cnt--;
        if (cnt <= 0) break;
        p--;
        v = (sv_s32)((sv_u32)(sv_u16)PITCH(p) << 8);
        coef = v < acc ? rise : fall;
        acc = SV_W32(acc + sv_lmul(SV_W32((sv_s32)(sv_u16)PITCH(p) - sv_sar32(acc, 8)), coef));
        PITCH(p) = SV_W16(sv_sar32(acc, 8));
    }
}

static sv_s32 clamp_s32(sv_s32 v, sv_s32 lo, sv_s32 hi) { return v > hi ? hi : v < lo ? lo : v; }

/* {modramp n}: n frames to ramp the modulation depth up, step 0x10000 / n.
 * {modramp 0} (or 0%) makes every original DLL divide by zero and fault
 * (#DE): at the command, and because the value is kept for the rest of the
 * narration, again at the start of each later sentence.  Read 0 as "no
 * ramp": a step larger than any depth target (at most 652 << 8), so the depth
 * jumps to the target in one frame.  Every other n is unchanged. */
static sv_s32 mod_ramp_step(sv_s32 n)
{
    if (n == 0) return 0x1000000L;
    return sv_ldiv(0x10000L, n);
}

/* 625E: F0 -> oscillator increment, vibrato/tremolo/tilt modulation,
 * jitter, and glottal waveform selection */
void sv_modulation(SvCtx *c)
{
    long fi = 0;
    const SvRec *r;
    sv_u16 phase = 0;
    int rnd_n = 0;
    int rnd = 0;
    sv_s32 vstep, target, ramp;
    vstep = sv_uldiv((sv_s32)0x340 * c->modrate, 0x7F);
    target = SV_W32((sv_u32)(sv_s32)c->mod << 8);
    ramp = mod_ramp_step(c->modramp);
    for (r = c->rec + 1; r->code != PH_END; r++) {
        unsigned n;
        if (r->cmd) {
            const SvCmd *p = c->cmds + (r->cmd - 1);
            for (; p->type != CMD_END; p++) {
                switch (p->type) {
                case CMD_VOICE:
                    c->perturb = SV_PRESET(p->val, PRE_PERTURB);
                    c->glottal = SV_PRESET(p->val, PRE_GLOTTAL);
                    break;
                case CMD_VIBRATO: c->vibrato = p->val; break;
                case CMD_TREMOLO: c->tremolo = p->val; break;
                case CMD_TONELO: c->tonelo = p->val; break;
                case CMD_MODRATE:
                    c->modrate = p->val;
                    vstep = sv_uldiv((sv_s32)0x340 * p->val, 0x7F);
                    break;
                case CMD_MOD:
                    c->mod = sv_idiv16((sv_s32)((p->val & 0xFF) << 8), 100);
                    target = SV_W32((sv_u32)(sv_s32)c->mod << 8);
                    c->mod_rising = c->mod > c->mod_last ? 1 : 0;
                    c->mod_last = c->mod;
                    break;
                case CMD_MODRAMP:
                    c->modramp = p->val;
                    ramp = mod_ramp_step(p->val);
                    break;
                case CMD_GLOT: c->glottal = p->val; break;
                case CMD_PERTURB: c->perturb = p->val; break;
                default: break;
                }
            }
        }
        n = (sv_u16)(r->dur + 4) >> 3;
        for (; n != 0; n--, fi++) {
            SvFrame *fr = &c->frames[fi];
            sv_s32 f0 = (sv_u16)fr->f0, sn, dep;
            int active = 0;
            fr->f0 = (sv_s16)sv_uldiv((sv_s32)((sv_u32)(sv_u16)(f0 * 2) << 16), (sv_u16)c->srate);
            phase = (sv_u16)((phase + vstep) & 0x1FFF);
            sn = sv_sine[(phase & 0xFFDF) >> 6];   /* the original drops bit 5 */
            if (c->mod_rising == 1) {
                c->mod_depth = SV_W32(c->mod_depth + ramp);
                if (c->mod_depth > target) c->mod_depth = target;
            } else {
                c->mod_depth = SV_W32(c->mod_depth - 0x1999);
                if (c->mod_depth < target) c->mod_depth = target;
            }
            dep = sv_sar32(c->mod_depth, 8);
            if (c->vibrato != 0 && dep != 0) {
                sv_s32 x;
                active = 1;
                x = sv_sar32(sv_sar32(sv_lmul((sv_u16)fr->f0, sn), 8), 7);
                x = sv_sar32(sv_lmul(x, dep), 8);
                x = sv_sar32(sv_sar32(sv_lmul(x, c->vibrato), 8), 2);
                fr->f0 = (sv_s16)(fr->f0 + x);
            }
            if (c->tremolo != 0 && dep != 0) {
                sv_s32 x, ah;
                active = 1;
                x = SV_W16(SV_U32(sv_lmul(SV_W32(sn - 0x7FF8), c->tremolo)) >> 16);
                x = sv_lmul(x, dep);
                x = sv_sar32(SV_W32(SV_U32(x) & 0xFFFFFF7FUL), 7);
                ah = SV_W32(x + fr->ah);
                fr->av = (sv_u8)clamp_s32(SV_W32(x + fr->av), 0, 0x80);
                fr->ah = (sv_u8)clamp_s32(ah, 0, 0x80);
            }
            if (c->tonelo != 0 && dep != 0) {
                sv_s32 x;
                int b7 = fr->b3tl;
                active = 1;
                x = sv_sar32(sv_sar32(sv_lmul(sn, c->tonelo), 8), 7);
                x = sv_sar32(sv_lmul(x, dep), 8);
                x = clamp_s32(SV_W32(x + (b7 & 0x0F)), 0, 15);
                fr->b3tl = (sv_u8)((b7 & 0xF0) + (int)x);
            }
            if (!active) phase = 0;
            if (c->perturb != 0) {
                sv_s32 x = sv_jitter[rnd];
                x = sv_lmul(sv_lmul(x, (sv_u16)c->perturb), f0);
                x = sv_sar32(sv_sar32(x, 8), 5);
                fr->f0 = (sv_s16)(fr->f0 + x);
            }
            if (++rnd_n >= 0x100) { rnd_n = 0; rnd = 0; }
            rnd++;
            /* glottal waveform selection */
            fr->gmix = 0xFF;
            {
                int src = (sv_u16)c->glottal > 8 ? -1 : c->glottal, a = -1;
                switch (src) {
                case 0: if (c->gender != 0) break;  /* fall through */
                case 1:
                    if (f0 >= 0x10E) a = 4;
                    else {
                        int si = 0, v = 0;
                        for (si = 0; si < 5; si++) { v = sv_glot_mix[f0 * 5 + si]; if (v) break; }
                        fr->gwave1 = (sv_u8)si;
                        fr->gwave2 = (sv_u8)(si == 4 ? 4 : si + 1);
                        fr->gmix = (sv_u8)v;
                    }
                    break;
                case 2: a = 5; break;
                case 3: a = 6; break;
                case 4: a = 7; break;
                case 5: a = 10; break;
                case 6: a = 8; break;
                case 7: a = 9; break;
                case 8: a = 11; break;
                default: a = 0; break;
                }
                if (a >= 0) { fr->gwave2 = (sv_u8)a; fr->gwave1 = (sv_u8)a; }
            }
        }
    }
}
