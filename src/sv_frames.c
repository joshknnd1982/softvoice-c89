/*
 * SoftVoice TTS reimplementation - frame parameter generation.
 * Original: SVTTS.DLL seg1 387C (driver), 817E (track interpolation),
 * 84B6 (burst), 54A0 (phoneme class).
 *
 * Each phoneme spans nfr = (dur+4)/8 frames.  For every one of the 17
 * tracks a target window (prev/cur/next start+end, boundaries and shape
 * parameters) is computed by sv_targets/sv_source_targets/sv_noise_targets;
 * sv_track_interp then renders the per-frame values of the current phoneme
 * into the track buffers, and the frame loop below converts them into the
 * 32-byte synthesis frames (SvFrame in sv_ctx.h).
 */
#include "sv_ctx.h"
#include "sv_tables.h"
#include "sv_math.h"

#define TR(k) (&c->tr[k])
/* seg3 word w, wrapped like the original's 16-bit byte offset 2 * w */
#define SEG3W(w) (c->seg3[(sv_u16)(2 * (w)) / 2])
#define XFADE(i) SEG3W(SEG3_XFADE + (i))
#define FWD(i) SEG3W(SEG3_FWD + (i))
#define BUF(k, i) SEG3W(SEG3_TRACK(k) + (i))
/* track value -> amplitude code (DS:0874) */
#define SV_DB_TAB(i) ((int)sv_db_tab[i])

void sv_targets(SvCtx *c);
void sv_source_targets(SvCtx *c);
void sv_noise_targets(SvCtx *c);
void sv_pitch_contour(SvCtx *c, long fstart, const SvRec *r);
void sv_pitch_style3(SvCtx *c, long fstart, const SvRec *r);
void sv_pitch_style4(SvCtx *c, long fcur, const SvRec *r);

#define ph_feat(code) SV_PH_FEAT(code)

/* embedded commands applied at a given frame (387C 40B8..4307) */
static void sv_apply_frame_cmd(SvCtx *c, const SvCmd *p)
{
    int v = p->val;
    switch (p->type) {
    case CMD_VOICE: {   /* personality */
#define PW(o) SV_PRESET(v, PRE_##o)
        if (c->f0style != 3) { c->f0style = PW(F0STYLE); c->rate = PW(RATE); }
        c->gender = PW(GENDER); c->voicing = PW(VOICING); c->pitch = PW(PITCH); c->octave = PW(OCTAVE);
        c->f0range = PW(F0RANGE); c->perturb = PW(PERTURB); c->f0up = PW(F0UP); c->f0down = PW(F0DOWN);
        c->tone = PW(TONE); c->f4 = PW(F4); c->b4 = PW(B4); c->f5 = PW(F5); c->b5 = PW(B5);
        c->f1bias = PW(F1BIAS); c->f2bias = PW(F2BIAS); c->f3bias = PW(F3BIAS);
        c->b1bias = PW(B1BIAS); c->b2bias = PW(B2BIAS); c->b3bias = PW(B3BIAS);
        c->avbias = PW(AVBIAS); c->ahbias = PW(AHBIAS); c->afbias = PW(AFBIAS);
        c->avspeed = PW(AVSPEED); c->ahspeed = PW(AHSPEED); c->afspeed = PW(AFSPEED);
        c->articeff = PW(ARTICEFF); c->articspd = PW(ARTICSPD);
#undef PW
        break; }
    case CMD_RATE: c->rate = (sv_s16)v; break;
    case CMD_TRACT: c->gender = (sv_s16)v; break;
    case CMD_VOICING: c->voicing = (sv_s16)v; break;
    case CMD_TONE: c->tone = (sv_s16)v; break;
    case CMD_F0STYLE: c->f0style = (sv_s16)v; break;
    case CMD_ARTICEFF: c->articeff = (sv_s16)v; break;
    case CMD_ARTICSPD: c->articspd = (sv_s16)v; break;
    case CMD_AVSPEED: c->avspeed = (sv_s16)v; break;
    case CMD_AHSPEED: c->ahspeed = (sv_s16)v; break;
    case CMD_AFSPEED: c->afspeed = (sv_s16)v; break;
    case CMD_AVBIAS: c->avbias = (sv_s16)v; break;
    case CMD_AHBIAS: c->ahbias = (sv_s16)v; break;
    case CMD_AFBIAS: c->afbias = (sv_s16)v; break;
    case CMD_F1BIAS: c->f1bias = (sv_s16)v; break;
    case CMD_F2BIAS: c->f2bias = (sv_s16)v; break;
    case CMD_F3BIAS: c->f3bias = (sv_s16)v; break;
    case CMD_B1BIAS: c->b1bias = (sv_s16)v; break;
    case CMD_B2BIAS: c->b2bias = (sv_s16)v; break;
    case CMD_B3BIAS: c->b3bias = (sv_s16)v; break;
    default: break;
    }
}

/* 54A0: phoneme class CLS_* (indexes sv_cls_tab) */
int sv_phoneme_class(int code)
{
    sv_u32 f;
    if (code == 0xFF) return CLS_OTHER;
    f = ph_feat(code);
    if (f & F_VOWEL) return CLS_VOWEL;
    if (f & F_APPROX) return CLS_APPROX;
    if (f & F_NASAL) return CLS_NASAL;
    if (f & F_FRICATIVE) return (f & F_VOICED) ? CLS_VFRIC : CLS_UFRIC;
    if (f & F_PLOSIVE) return (f & F_VOICED) ? CLS_VPLOS : CLS_UPLOS;
    if (f & F_ASPIRATE) return CLS_ASPIRATE;
    if (!(f & F_PAUSE) && (f & F_GLOTTAL)) return CLS_GLOTTAL;
    return CLS_OTHER;
}

/* 817E: render the current phoneme's frames of one track */
static void track_interp(SvCtx *c, SvTrack *t)
{
    int n = c->cur.nfr;
    sv_s32 a, b, step, w, cur, tgt, coef, k;
    int idx, s, i;
    a = sv_ldiv(sv_lmul(t->xfade_beg, n), 100) + 1;
    b = sv_ldiv(sv_lmul(t->xfade_end, n) + 50, 100) - a;
    if (b < 1) b = 1;
    step = sv_ldiv(0x8000L, b);
    w = 0x8000L - step;
    idx = 0;
    if (a > 0) {
        for (i = 0; i < (int)(sv_u16)a; i++) XFADE(i) = 0x100;
        idx = (int)a;
    }
    if (!(a >= n)) {
        for (k = a; k < n; k++) {
            if (w < 0) w = 0;
            XFADE(idx) = (sv_s16)sv_sar32(w, 7);
            idx++;
            w = SV_W32(w - step);
        }
    }
    XFADE(n - 1) = 0;
    s = (int)t->smooth;
    if (t->smooth > 8) s = 8;
    if (t->smooth < 0) s = 0;
    /* forward: from the left boundary towards the start target */
    cur = t->lbnd;
    coef = sv_smooth_coef[s * 16 + (int)t->on_rate];
    tgt = t->c_st;
    for (k = 0; k < n; k++) {
        cur = SV_W32(cur + sv_sar32(sv_lmul(SV_W32(tgt - cur), coef), 8));
        FWD(k) = (sv_s16)sv_sar32(sv_lmul(cur, XFADE(k)), 8);
    }
    /* backward: from the right boundary towards the end target, crossfade */
    tgt = t->c_en;
    coef = sv_smooth_coef[s * 16 + (int)t->off_rate];
    cur = t->rbnd;
    for (k = n - 1, i = 0; i < n; i++, k--) {
        sv_s32 v = sv_sar32(sv_lmul(0x100 - XFADE(k), cur), 8);
        BUF((int)(t - c->tr), k) = (sv_s16)(v + FWD(k));
        cur = SV_W32(cur + sv_sar32(sv_lmul(SV_W32(tgt - cur), coef), 8));
    }
}

/* 84B6: plosive burst on the AF track */
static void burst(SvCtx *c)
{
    int n = c->cur.nfr, i, bx;
    if (c->burst_n <= 0 || c->burst_v <= 0) return;
    bx = n;
    for (i = 0; i < c->burst_n; i++) {
        bx--;
        BUF(T_AF, bx) = (sv_s16)c->burst_v;
    }
    if (c->cur.feat & F_AFFRICATE) {
        BUF(T_AF, bx) = (sv_s16)(BUF(T_AF, bx) - 8);
        BUF(T_AF, bx + 1) = (sv_s16)(BUF(T_AF, bx + 1) - 4);
        BUF(T_AF, n - 1) = (sv_s16)(BUF(T_AF, n - 1) - 8);
        BUF(T_AF, n - 2) = (sv_s16)(BUF(T_AF, n - 2) - 4);
    }
}

static void win_load(SvWin *w, const SvRec *r)
{
    w->code = (sv_u8)r->code;
    w->feat = r->feat;
    w->stress_syl = (int)(r->flags & RF_STRESS_SYL);
    w->stress = (sv_u8)r->stress;
    w->flags = r->flags;
    w->nfr = (int)((sv_u16)(r->dur + 4) >> 3);
    w->cls = sv_phoneme_class(w->code);
}

static const sv_s16 init_val[NTRACK] = {
    100, 400, 1400, 2400, 100, 100, 200, 0, 0, 0, 0, 3000, 400, 15, 0, 0, 0
};

/* 8-bit index of a long quotient (the original indexes tables with the
 * low byte of the quotient) */
#define QIDX(x, add, div) ((sv_u8)sv_ldiv(SV_W32(SV_U32(x) + (add)), (div)))

/* 4CF3: x * 11 / 8 (32-bit, arithmetic shift) - the 8000 Hz mode reads the
 * 11025 Hz coefficient tables at 11025/8000 times the frequency */
static sv_s32 scale_8k(sv_s32 x)
{
    return sv_sar32(SV_W32(SV_U32(x) * 11UL), 3);
}

/* F4/F5/B4/B5 smoothing step: s += hi16((target - s) * 5000) */
static sv_s32 smooth45(sv_s32 s, sv_s32 target)
{
    sv_s16 d = SV_W16(SV_U32(sv_lmul(SV_W32(SV_U32(target) - SV_U32(s)), 5000)) >> 16);
    return SV_W32(SV_U32(s) + SV_U32((sv_s32)d));
}

void sv_frames(SvCtx *c)
{
    long fi = 0;                    /* frame index (bp-2A) */
    const SvRec *ri = c->rec;       /* bp-4A */
    int k;
    sv_s32 s1a, s1e, s22, s26;      /* smoothed F4, F5, B4, B5 */
    /* per-frame formant values; persist across frames (nasal overrides
     * only set some of them) */
    sv_s32 F1 = 0, F2 = 0, F3 = 0, B1 = 0, B2 = 0, B3 = 0;

    c->f0start_p = c->syl_f0start; c->f0peak_p = c->syl_f0peak; c->f0end_p = c->syl_f0end; c->emph_p = c->syl_emph;
    c->f0_start_due = 0; c->f0_final = 0;
    c->prev.feat = ph_feat(PH_QX);
    c->prev.flags = 0;
    c->prev.code = PH_QX;
    c->prev.cls = sv_phoneme_class(PH_QX);
    win_load(&c->cur, &c->rec[0]);
    win_load(&c->next, &c->rec[1]);
    win_load(&c->nn, &c->rec[2]);
    if (c->rec[2].code == PH_END) c->nn.code = 0;
    c->nn.cls = sv_phoneme_class(c->nn.code);
    c->f0_rise = 0;
    c->f0_end = 110; c->f0_peak = 110; c->f0_start = 110;
    for (k = 0; k < NTRACK; k++) {
        SvTrack *t = &c->tr[k];
        t->c_st = init_val[k];
        t->c_en = t->p_st = t->p_en = t->c_st;
        t->n_st = t->n_en = t->lbnd = t->rbnd = t->c_st;
    }
    s1a = c->f4; s1e = c->f5; s22 = c->b4; s26 = c->b5;
    c->frames[0].f0 = c->pitch;
    c->pitch0 = c->pitch;
    c->frames[c->cur.nfr].f0 = c->frames[0].f0;
    c->mouth = 1;

    for (;;) {
        int n, t, nasal, flag;
        long fstart;
        ri++;
        if (ri[1].code == PH_END) break;
        /* shift the phoneme window */
        c->pp = c->prev;
        c->prev = c->cur;
        c->cur = c->next;
        win_load(&c->next, &ri[1]);
        if (ri[2].code == PH_END) {
            win_load(&c->nn, &ri[2]);
            c->nn.code = 0;
        } else {
            win_load(&c->nn, &ri[2]);
        }
        c->nn.cls = sv_phoneme_class(c->nn.code);
        c->mouth_prev = c->mouth;
        for (k = 0; k < NTRACK; k++) {
            SvTrack *tr = &c->tr[k];
            tr->bnd_pct = 50; tr->xfade_beg = 25; tr->xfade_end = 75;
            tr->on_rate = 7; tr->off_rate = 7; tr->smooth = 3;
        }
        sv_targets(c);
        sv_source_targets(c);
        sv_noise_targets(c);
        {
            sv_s32 sm = c->articspd + 3;
            TR(T_F3)->smooth = sm; TR(T_F2)->smooth = sm; TR(T_F1)->smooth = sm;
            TR(T_B3)->smooth = sm; TR(T_B2)->smooth = sm; TR(T_B1)->smooth = sm;
            TR(T_Q1)->smooth = sm; TR(T_K1)->smooth = sm;
            TR(T_AV)->smooth = c->avspeed + 3;
            TR(T_AH)->smooth = c->ahspeed + 3;
            TR(T_AK)->smooth = c->afspeed + 3;
            TR(T_AF)->smooth = c->afspeed + 3;
        }
        for (k = 0; k < NTRACK; k++) track_interp(c, &c->tr[k]);
        n = c->cur.nfr;
        for (t = 0; t < n; t++) {
            int v;
            v = BUF(T_AV, t); if (v < 0) v = 0; BUF(T_AV, t) = SV_DB_TAB(v);
            v = BUF(T_AH, t); if (v < 0) v = 0; BUF(T_AH, t) = (sv_s16)(SV_DB_TAB(v) - 10);
            v = BUF(T_AF, t); if (v < 0) v = 0; BUF(T_AF, t) = SV_DB_TAB(v);
        }
        burst(c);
        if ((c->cur.feat & F_PLOSIVE) && (c->cur.feat & F_VOICED)) {
            /* voice bar of a voiced stop closure */
            int cx = 60;
            if ((c->prev.feat & F_VOICED) && (c->prev.feat & F_SONORANT) && c->voicing != 2) cx = 5;
            for (t = 0; t < n; t++) {
                BUF(T_AV, t) = (sv_s16)(BUF(T_AV, t) - cx);
                BUF(T_AH, t) = 0;
                BUF(T_F1, t) = 120;
                BUF(T_B1, t) = (sv_s16)(BUF(T_B1, t) + 40);
                BUF(T_B2, t) = (sv_s16)(BUF(T_B2, t) + 250);
            }
        }
        nasal = (c->cur.feat & F_NASAL) != 0;
        fstart = fi;
        for (t = 0; t < n; t++) {
            int di, tlv;
            sv_s32 tract, Q1v, K1v;
            SvFrame *fr = &c->frames[fi];
            /* embedded commands at this frame */
            if (ri->cmd) {
                const SvCmd *p = c->cmds + (ri->cmd - 1);
                for (; p->type != CMD_END; p++) {
                    if (p->x != t) continue;
                    sv_apply_frame_cmd(c, p);
                }
            }
            tlv = (sv_s8)((sv_u16)BUF(T_TL, t) >> 8);
            di = tlv;
            if (nasal) {
                switch (c->cur.code) {
                case 60: case 87: F1 = 330; F2 = 1185; F3 = 2200; B1 = 80; B3 = 60; break;
                case 61: case 88: F1 = 265; F2 = 1600; F3 = 2300; B1 = 80; B3 = 60; break;
                case 62: F1 = 250; F2 = 0x6D6; F3 = 0x8CA; B1 = 80; B3 = 60; break;
                default: break;
                }
            } else {
                F1 = BUF(T_F1, t); F2 = BUF(T_F2, t); F3 = BUF(T_F3, t);
                B1 = BUF(T_B1, t); B2 = BUF(T_B2, t); B3 = BUF(T_B3, t);
            }
            if (c->voicing == 1) {
                if (c->gender == 0) B1 += 60;
                if (SV_W16(BUF(T_AV, t) - 3) >= BUF(T_AH, t)) BUF(T_AH, t) = (sv_s16)(BUF(T_AV, t) - 3);
                if (BUF(T_AV, t) > 20) BUF(T_AV, t) = (sv_s16)(BUF(T_AV, t) + 4);
                di -= 4;
            } else if (c->voicing == 2) {
                if (SV_W16(BUF(T_AV, t) - 3) >= BUF(T_AH, t)) BUF(T_AH, t) = (sv_s16)(BUF(T_AV, t) - 3);
                BUF(T_AV, t) = 0;
                B1 = 200;
            } else if (nasal) {
                BUF(T_AH, t) = 0;
            } else {
                if (SV_W16(BUF(T_AV, t) - 20) >= BUF(T_AH, t)) BUF(T_AH, t) = (sv_s16)(BUF(T_AV, t) - 20);
            }
            if (nasal) BUF(T_AH, t) = (sv_s16)(BUF(T_AH, t) - 7);
            tract = (sv_s32)c->articeff + 10;
            if (c->gender == 1) {
                sv_s32 f1o = F1, f2o = F2;
                BUF(T_AV, t) = (sv_s16)(BUF(T_AV, t) - 10);
                BUF(T_AH, t) = (sv_s16)(BUF(T_AH, t) - 20);
                BUF(T_AF, t) = (sv_s16)(BUF(T_AF, t) - 6);
                di -= 4;
                F1 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F1 - 450), tract), 115), 1000) + 586);
                F2 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F2 - 1450), tract), 135), 1000) + 1758);
                F3 = SV_W32(F3 + 465);
                if (SV_W32(F3 - F2) < 300) F3 = SV_W32(F2 + 300);
                B2 = sv_ldiv(sv_lmul(B2, F2), f2o);
                B1 = SV_W32(sv_ldiv(sv_lmul(B1, F1), f1o) + 50);
                if (B1 > 350) B1 = 350;
                if (B1 < 70) B1 = 70;
                BUF(T_K1, t) = (sv_s16)(BUF(T_K1, t) + 150);
            } else if (c->gender == 2) {
                sv_s32 f1o = F1, f2o = F2;
                BUF(T_AV, t) = (sv_s16)(BUF(T_AV, t) - 13);
                BUF(T_AH, t) = (sv_s16)(BUF(T_AH, t) - 22);
                BUF(T_AF, t) = (sv_s16)(BUF(T_AF, t) - 7);
                di -= 1;
                F1 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F1 - 450), tract), 145), 1000) + 740);
                F2 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F2 - 1450), tract), 145), 1000) + 2100);
                F3 = SV_W32(F3 + 1065);
                if (SV_W32(F3 - F2) < 350) F3 = SV_W32(F2 + 350);
                B2 = SV_W32(sv_ldiv(sv_lmul(B2, F2), f2o) + 50);
                B1 = SV_W32(sv_ldiv(sv_lmul(B1, F1), f1o) + 150);
                if (B1 > 300) B1 = 300;
                if (B1 < 100) B1 = 100;
                BUF(T_K1, t) = (sv_s16)(BUF(T_K1, t) + 250);
            } else {
                sv_s32 f1o = F1, f2o = F2, f3o = F3, pf;
                if (c->gender == 3) {
                    F1 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F1 - 450), tract), 92), 1000) + 400);
                    F3 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F3 - 2465), tract), 92), 1000) + 0x92E);
                    F2 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F2 - 1450), tract), 92), 1000) + 0x564);
                    if (SV_W32(F3 - F2) < 250) F3 = SV_W32(F2 + 250);
                    BUF(T_K1, t) = (sv_s16)(BUF(T_K1, t) - 100);
                } else {
                    F1 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F1 - 450), tract), 100), 1000) + 450);
                    F2 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F2 - 1450), tract), 100), 1000) + 1450);
                    F3 = SV_W32(sv_ldiv(sv_lmul(sv_lmul(SV_W32(F3 - 2465), tract), 100), 1000) + 2465);
                }
                B2 = sv_ldiv(sv_lmul(B2, F2), f2o);
                B3 = sv_ldiv(sv_lmul(B3, F3), f3o);
                B1 = sv_ldiv(sv_lmul(B1, F1), f1o);
                if (B1 > 300) B1 = 300;
                if (B1 < 40) B1 = 40;
                pf = (sv_s16)(c->pitch - 110);
                if (pf < 0) pf = 0;
                pf = sv_idiv16(pf, 14);
                if (pf > 20) pf = 20;
                pf += 6;
                BUF(T_AV, t) = (sv_s16)(BUF(T_AV, t) - pf);
                BUF(T_AH, t) = (sv_s16)(BUF(T_AH, t) - 13);
                BUF(T_AF, t) = (sv_s16)(BUF(T_AF, t) - 2);
                F1 = sv_ldiv(sv_lmul(F1, 34), 33);
            }
            BUF(T_AV, t) = (sv_s16)(BUF(T_AV, t) + c->avbias);
            BUF(T_AH, t) = (sv_s16)(BUF(T_AH, t) + c->ahbias);
            BUF(T_AF, t) = (sv_s16)(BUF(T_AF, t) + c->afbias);
            F1 = sv_ldiv(sv_lmul(c->f1bias, F1), 100);
            F2 = sv_ldiv(sv_lmul(c->f2bias, F2), 100);
            if (F1 > 0xFF0) F1 = 0xFF0;
            if (F1 < 100) F1 = 100;
            if (F2 > 0xFF0) F2 = 0xFF0;
            if (F2 < 100) F2 = 100;
            F3 = sv_ldiv(sv_lmul(c->f3bias, F3), 100);
            if (F3 > 0xFF0) F3 = 0xFF0;
            if (F3 < 100) F3 = 100;
            B1 = sv_ldiv(sv_lmul(c->b1bias, B1), 100);
            B2 = sv_ldiv(sv_lmul(c->b2bias, B2), 100);
            if (B1 > 500) B1 = 500;
            if (B1 < 40) B1 = 40;
            if (B2 > 500) B2 = 500;
            if (B2 < 40) B2 = 40;
            B3 = sv_ldiv(sv_lmul(c->b3bias, B3), 100);
            if (B3 > 500) B3 = 500;
            if (B3 < 40) B3 = 40;
            s1a = smooth45(s1a, c->f4);
            s1e = smooth45(s1e, c->f5);
            s22 = smooth45(s22, c->b4);
            s26 = smooth45(s26, c->b5);
            di += c->tone;
            if (di > 15) di = 15;
            if (di < 0) di = 0;
            K1v = BUF(T_K1, t);
            Q1v = BUF(T_Q1, t);
            if (c->srate == 8000) {
                /* 4CE9: the F4/F5/B4/B5 smoothing state is scaled in place,
                 * so it grows by 11/8 every frame, as in the original */
                F1 = scale_8k(F1); B2 = scale_8k(B2); F2 = scale_8k(F2);
                B1 = scale_8k(B1); F3 = scale_8k(F3); B3 = scale_8k(B3);
                s1a = scale_8k(s1a); s22 = scale_8k(s22);
                s1e = scale_8k(s1e); s26 = scale_8k(s26);
                K1v = scale_8k(K1v); Q1v = scale_8k(Q1v);
            }
            /* mouth shape: glided and R vowels switch to the next table
             * row's shape (byte +0x2F) in the second half */
            if ((c->cur.feat & (F_YGLIDE | F_WGLIDE | F_RVOWEL)) && (unsigned)t > ((unsigned)n >> 1))
                c->mouth = (sv_u8)(SV_PHTAB(c->cur.code + 1, PHT_AV_MOUTH) >> 8);
            else
                c->mouth = (sv_u8)(SV_PHTAB(c->cur.code, PHT_AV_MOUTH) >> 8);   /* byte +0x15 */
            if (c->mouth == 0) c->mouth = c->mouth_prev;
            fr->mouth = (sv_u8)c->mouth;
            fr->f1 = sv_q_formant[QIDX(F1, 8, 16)];
            fr->f2 = sv_q_formant[QIDX(F2, 8, 16)];
            fr->f3 = sv_q_formant[QIDX(F3, 8, 16)];
            fr->f4 = sv_q_f45[QIDX(s1a, 16, 32)];
            fr->f5 = sv_q_f45[QIDX(s1e, 16, 32)];
            fr->b1b2 = (sv_u8)(sv_q_bw[QIDX(B2, 4, 8)] + (sv_q_bw[QIDX(B1, 4, 8)] << 4));
            fr->b3tl = (sv_u8)((sv_q_bw[QIDX(B3, 4, 8)] << 4) + di);
            fr->b4b5 = (sv_u8)(sv_q_bw45[QIDX(s26, 4, 8)] + (sv_q_bw45[QIDX(s22, 4, 8)] << 4));
            fr->k1 = sv_q_f45[QIDX(K1v, 16, 32)];
            fr->phon = (sv_u8)c->cur.code;
            {
                unsigned r2 = (sv_u16)c->rate >> 1;
                fr->rate = (sv_u8)(r2 == 0 ? 1 : r2);
            }
            {
                int v;
                v = BUF(T_AV, t) * 2; if (v > 128) v = 128; if (v < 0) v = 0; fr->av = (sv_u8)v;
                v = BUF(T_AH, t) * 2; if (v > 128) v = 128; if (v < 0) v = 0; fr->ah = (sv_u8)v;
                v = BUF(T_AF, t) * 2; if (v > 128) v = 128; if (v < 0) v = 0; fr->af = (sv_u8)v;
                v = SV_W16((BUF(T_AK, t) + 0x2E) * 2); if (v < 0) v = 0; fr->ak = (sv_u8)v;
            }
            fr->q1 = (sv_u8)(sv_q_bw45[QIDX(Q1v, 4, 8)] << 4);
            fr->flags = nasal ? FRF_NASAL : 0;
            if (c->f0style == 2) fr->f0 = c->pitch;
            fi++;
        }
        sv_pitch_contour(c, fstart, ri);
        if (c->f0style == 3) sv_pitch_style3(c, fstart, ri);
        else if (c->f0style == 4) sv_pitch_style4(c, fi, ri);
        flag = (ri->flags & RF_WORD_START) ? FRF_WORD_START | FRF_PHON_START : FRF_PHON_START;
        c->frames[fstart].flags |= (sv_u8)flag;
    }
    /* end marker */
    c->frames[fi].f1 = 0xFF; c->frames[fi].f2 = 0xFF; c->frames[fi].f3 = 0xFF;
    c->frames[fi].av = 0xFF;
    c->frames[fi].f0 = (sv_s16)0xFFFF;
    if (c->f0style == 3) c->frames[fi - 1].f0 = (sv_s16)c->pitch0;
    c->f4_code = sv_q_f45[QIDX((sv_s32)c->f4, 16, 32)];
    c->f5_code = sv_q_f45[QIDX((sv_s32)c->f5, 16, 32)];
    c->b4_code = sv_q_bw45[QIDX((sv_s32)c->b4, 4, 8)];
    c->b5_code = sv_q_bw45[QIDX((sv_s32)c->b5, 4, 8)];
}
