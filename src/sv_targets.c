/*
 * SoftVoice TTS reimplementation - formant target selection and
 * coarticulation rules.  Original: SVTTS.DLL seg1 5450, 8A50, 297A.
 */
#include "sv_ctx.h"
#include "sv_tables.h"
#include "sv_math.h"

#define PH(code, w) ((sv_s32)(sv_s16)SV_PHTAB(code, w))
#define TR(k) (&c->tr[k])
/* target dB -> amplitude (DS:0824 and DS:082E, ten bytes apart in one
 * table; sv_av_tab starts 3 bytes early for AV targets down to -3) */
#define SV_AV_TAB(i) ((sv_s32)sv_av_tab[(i) + 3])
#define SV_AH_TAB(i) ((sv_s32)sv_av_tab[(i) + 13])

/* 5450: shift the target window of a track */
static void track_shift(SvTrack *t)
{
    t->p_st = t->c_st;
    t->c_st = t->n_st;
    t->p_en = t->c_en;
    t->c_en = t->n_en;
    t->lbnd = t->rbnd;
}

void sv_diph_timing(SvCtx *c);    /* 297A */
static void sv_targets2(SvCtx *c);

/* 8A50 */
void sv_targets(SvCtx *c)
{
    int k = (c->next.code == 75 || c->next.code == 76) ? c->nn.code : c->next.code;
    static const int fb[6] = { T_F1, T_B1, T_F2, T_B2, T_F3, T_B3 };
    static const int fw[6] = { PHT_F1, PHT_B1, PHT_F2, PHT_B2, PHT_F3, PHT_B3 };
    sv_u32 cf = c->cur.feat, nf = c->next.feat, pf = c->prev.feat, nnf = c->nn.feat;
    int i;
    k &= 0xFF;
    track_shift(TR(T_F1)); track_shift(TR(T_B1)); track_shift(TR(T_F2));
    track_shift(TR(T_B2)); track_shift(TR(T_F3)); track_shift(TR(T_B3));
    for (i = 0; i < 6; i++) TR(fb[i])->n_st = PH(k, fw[i]);
    if (nf & F_DIPH) {
        for (i = 0; i < 6; i++) TR(fb[i])->n_en = PH(k + 1, fw[i]);
    } else {
        for (i = 0; i < 6; i++) TR(fb[i])->n_en = TR(fb[i])->n_st;
    }
    if (c->next.code == 75 || c->next.code == 76) {
        /* /H takes the formants of the following vowel */
        sv_s32 v;
        v = PH(k, PHT_B1) + 200;
        TR(T_B1)->n_en = v; TR(T_B1)->n_st = v;
        v = SV_W16(PH(k, PHT_B2) + 40); if (v < 200) v = 200;
        TR(T_B2)->n_en = v; TR(T_B2)->n_st = v;
        v = SV_W16(PH(k, PHT_B3) + 60); if (v < 300) v = 300;
        TR(T_B3)->n_en = v; TR(T_B3)->n_st = v;
        if (!(cf & F_PAUSE)) {
            TR(T_F1)->n_st = sv_sar32(TR(T_F1)->c_en + TR(T_F1)->n_en, 1);
            TR(T_F2)->n_st = sv_sar32(TR(T_F2)->c_en + TR(T_F2)->n_en, 1);
            TR(T_F3)->n_st = sv_sar32(TR(T_F3)->c_en + TR(T_F3)->n_en, 1);
        }
    }
    if (nf & F_PAUSE) {
        for (i = 0; i < 6; i++) TR(fb[i])->n_st = TR(fb[i])->c_en;
    }
    if (cf & F_PAUSE) {
        TR(T_F1)->c_en = TR(T_F1)->n_st; TR(T_B1)->c_en = TR(T_B1)->n_en;
        TR(T_F2)->c_en = TR(T_F2)->n_st; TR(T_B2)->c_en = TR(T_B2)->n_en;
        TR(T_F3)->c_en = TR(T_F3)->n_st; TR(T_B3)->c_en = TR(T_B3)->n_en;
    }
    if (nf & F_VOWEL) {
        if (c->next.code == 28 && (pf & F_SONORANT) && !(pf & F_NASAL)) {
            sv_s32 v = sv_sar32(TR(T_F2)->p_st + TR(T_F2)->n_st, 1);
            TR(T_F2)->n_en = v; TR(T_F2)->n_st = v;
        }
        if ((nf & F_FRONT) && (nf & F_LAX) && (nnf & F_VELAR))
            TR(T_F2)->n_en = TR(T_F2)->n_st;
        if (((nf & F_FRONT) || (nf & F_YGLIDE)) && (nnf & F_LATERAL))
            TR(T_F2)->n_en = SV_W32(TR(T_F2)->n_en - 300);
        if ((nf & F_YGLIDE) && (nnf & F_ALVEOLAR))
            TR(T_F2)->n_en = SV_W32(TR(T_F2)->n_en - 150);
        if (nf & F_REDUCED) {
            TR(T_F3)->n_st = sv_ldiv(PH(c->nn.code, PHT_F3) + TR(T_F3)->c_st + TR(T_F3)->n_st, 3);
            TR(T_F3)->n_en = TR(T_F3)->n_st;
        }
    } else if ((nf & F_FRICATIVE) && (nf & F_POSTALV) && (nnf & F_VOWEL) &&
               (nnf & F_ROUND)) {
        TR(T_F2)->n_st = SV_W32(TR(T_F2)->n_st - 50);
        TR(T_F2)->n_en = TR(T_F2)->n_st;
        TR(T_F3)->n_st = SV_W32(TR(T_F3)->n_st - 200);
        TR(T_F3)->n_en = TR(T_F3)->n_st;
    }
    if ((nf & F_ALVEOLAR) && (cf & (F_RHOTIC | F_RVOWEL))) {
        TR(T_F2)->n_en = TR(T_F2)->n_st = 0x73A;
        TR(T_F3)->n_en = TR(T_F3)->n_st = 0x898;
    }
    if ((nf & F_VELAR) && (cf & (F_RHOTIC | F_RVOWEL))) {
        TR(T_F2)->n_en = TR(T_F2)->n_st = 0x6A4;
        TR(T_F3)->n_en = TR(T_F3)->n_st = 0x76C;
    }
    if ((nf & F_VELAR) && (cf & F_WGLIDE)) {
        TR(T_F2)->n_en = TR(T_F2)->n_st = 0x384;
        TR(T_F3)->n_en = TR(T_F3)->n_st = 0x9C4;
    }
    if (c->next.code == 55 && (nnf & F_SONORANT) && !(nnf & F_NASAL)) {        /* L */
        sv_s32 v = sv_ldiv(PH(c->nn.code, PHT_F2) + SV_W32(TR(T_F2)->n_st * 9), 10);
        TR(T_F2)->n_en = v; TR(T_F2)->n_st = v;
    }
    if (c->next.code == 55 && (!(nnf & F_SONORANT) || (nnf & F_NASAL))) {
        sv_s32 v = sv_ldiv(SV_W32(TR(T_F2)->n_st * 9) + 0x91, 10);
        TR(T_F2)->n_en = v; TR(T_F2)->n_st = v;
    }
    if (c->next.code == PH_R) {
        sv_s32 f2nn = PH(c->nn.code, PHT_F2), f3nn = PH(c->nn.code, PHT_F3), v;
        v = sv_ldiv(sv_lmul(SV_W32(TR(T_F2)->n_st * 3 + f2nn), 25), 100);
        TR(T_F2)->n_st = v;
        TR(T_F2)->n_en = sv_ldiv(SV_W32(v * 2 + f2nn), 3);
        TR(T_F3)->n_st = SV_W32(TR(T_F2)->n_st + 0xFA);
        TR(T_F3)->n_en = sv_ldiv(SV_W32(TR(T_F3)->n_st * 2 + f3nn), 3);
    }
    if ((nf & F_LATERAL) && c->nn.code == 41)                                    /* UW */
        TR(T_F1)->n_en = SV_W32(TR(T_F1)->n_en - 0x50);
    if (c->next.code == 63) {                                                    /* DX */
        sv_s32 v;
        v = sv_sar32(PH(c->nn.code, PHT_F1) + SV_W32(TR(T_F1)->c_st * 2) + TR(T_F1)->n_st, 2);
        TR(T_F1)->n_en = v; TR(T_F1)->n_st = v;
        v = sv_ldiv(PH(c->nn.code, PHT_F2) + TR(T_F2)->c_st + TR(T_F2)->n_st, 3);
        TR(T_F2)->n_en = v; TR(T_F2)->n_st = v;
        v = sv_ldiv(PH(c->nn.code, PHT_F3) + TR(T_F3)->c_st + TR(T_F3)->n_st, 3);
        TR(T_F3)->n_en = v; TR(T_F3)->n_st = v;
    }
    if (c->next.code == 64) {                                                    /* Q */
        sv_s32 v;
        v = sv_sar32(PH(c->nn.code, PHT_F1) + TR(T_F1)->c_en, 1);
        TR(T_F1)->n_en = v; TR(T_F1)->n_st = v;
        v = sv_sar32(PH(c->nn.code, PHT_F2) + TR(T_F2)->c_en, 1);
        TR(T_F2)->n_en = v; TR(T_F2)->n_st = v;
        v = sv_sar32(PH(c->nn.code, PHT_F3) + TR(T_F3)->c_en, 1);
        TR(T_F3)->n_en = v; TR(T_F3)->n_st = v;
    }
    if (c->next.code == 62 && (cf & (F_YGLIDE | F_FRONT))) {                     /* NX */
        TR(T_F1)->n_st = SV_W32(TR(T_F1)->n_st - 100); TR(T_F1)->n_en = TR(T_F1)->n_st;
        TR(T_F2)->n_st = SV_W32(TR(T_F2)->n_st + 0x28A); TR(T_F2)->n_en = TR(T_F2)->n_st;
        TR(T_F3)->n_st = SV_W32(TR(T_F3)->n_st + 0x2EE); TR(T_F3)->n_en = TR(T_F3)->n_st;
    }
    if ((cf & F_DENTAL) && c->next.code == PH_R) {
        for (i = 0; i < 6; i += 2) TR(fb[i])->n_en = TR(fb[i])->n_st;
        for (i = 0; i < 6; i++) TR(fb[i])->n_st = PH(24, fw[i]);   /* IX */
    }
    if (c->next.code == 41 && (nnf & F_LATERAL)) {                               /* UW */
        for (i = 0; i < 6; i++) TR(fb[i])->n_en = sv_sar32(PH(30, fw[i]) + TR(fb[i])->n_en, 1);  /* LX */
    }
    /* keep F2 at least 250 Hz below F3, and F1 at least 200 Hz below F2 */
    if (SV_W32(TR(T_F3)->n_st - TR(T_F2)->n_st) < 250) TR(T_F2)->n_st = SV_W32(TR(T_F3)->n_st - 250);
    if (SV_W32(TR(T_F3)->n_en - TR(T_F2)->n_en) < 250) TR(T_F2)->n_en = SV_W32(TR(T_F3)->n_en - 250);
    if (SV_W32(TR(T_F2)->n_st - TR(T_F1)->n_st) < 200) TR(T_F1)->n_st = SV_W32(TR(T_F2)->n_st - 200);
    if (SV_W32(TR(T_F2)->n_en - TR(T_F1)->n_en) < 200) TR(T_F1)->n_en = SV_W32(TR(T_F2)->n_en - 200);
    sv_diph_timing(c);
    if (nf & (F_VOWEL | F_APPROX)) {
        /* nasalised vowel or approximant next to a nasal */
        if (nnf & F_NASAL) {
            TR(T_F1)->n_en = sv_ldiv(SV_W32((TR(T_F1)->n_en + 250) * 2), 3);
            TR(T_B1)->n_en = SV_W32(TR(T_B1)->n_en + 100);
            TR(T_B2)->n_en = SV_W32(TR(T_B2)->n_en + 50);
            TR(T_B3)->n_en = SV_W32(TR(T_B3)->n_en + 50);
        }
        if (cf & F_NASAL) {
            TR(T_F1)->n_st = sv_ldiv(SV_W32((TR(T_F1)->n_st + 250) * 2), 3);
            TR(T_B1)->n_st = SV_W32(TR(T_B1)->n_st + 100);
            TR(T_B2)->n_st = SV_W32(TR(T_B2)->n_st + 50);
            TR(T_B3)->n_st = SV_W32(TR(T_B3)->n_st + 50);
        }
    }
    c->trans_cur = c->trans_next;
    if (nf & F_VOWEL) c->trans_next = 0;
    else if (nf & F_CLOSURE) c->trans_next = 1;
    else c->trans_next = (nf & F_FRICATIVE) ? 2 : 3;
    {
        sv_s32 v = sv_trans_pct[c->trans_cur * 4 + c->trans_next];
        for (i = 0; i < 6; i++) TR(fb[i])->bnd_pct = v;
        if (c->cur.code == 55) for (i = 0; i < 6; i++) TR(fb[i])->bnd_pct = 20;  /* L */
    }
    sv_targets2(c);
}

#define SIX(field, v) do { int i_; for (i_ = 0; i_ < 6; i_++) TR(fb6[i_])->field = (v); } while (0)
static const int fb6[6] = { T_F1, T_B1, T_F2, T_B2, T_F3, T_B3 };

/* consonant -> vowel loci: next vowel code -> F2, F3 right boundary */
static const sv_s16 vowel_locus[][3] = {
    {9, 0x8DE, 0xC1C}, {11, 0x866, 0xB54}, {13, 0x834, 0xA14}, {15, 0x898, 0xA00},
    {17, 0x7D0, 0x9C4}, {18, 0x7D0, 0x8CA}, {19, 0x5DC, 0x898}, {21, 0x5DC, 0x7D0},
    {25, 0x6A4, 0x802}, {31, 0x866, 0xA41}, {33, 0x7E4, 0x92E}, {35, 0x5DC, 0x7D0},
    {37, 0x80C, 0x8D4}, {39, 0x73A, 0x834}, {41, 0x7D0, 0x8FC}, {43, 0x898, 0xAF0},
    {45, 0x7F8, 0x9D8}, {49, 0x500, 0x7D0}, {51, 0x5DC, 0x7D0}, {54, 0x47E, 0x776},
    {55, 0x410, 0x8CA},
#ifdef SV_OCT95
    /* October 1995: AX as AH, IX as IH, UL as L */
    {23, 0x7D0, 0x8CA}, {24, 0x866, 0xB54}, {86, 0x410, 0x8CA},
#endif
    {0, 0, 0}
};

/* second half of 8A50: boundary values and transition shapes */
static void sv_targets2(SvCtx *c)
{
    sv_u32 cf = c->cur.feat, nf = c->next.feat, pf = c->prev.feat;
    int c_son = (cf & F_SONORANT) != 0, n_vowel = (nf & F_VOWEL) != 0;
    int c_vowel = (cf & F_VOWEL) != 0, c_velar = (cf & F_VELAR) != 0;
    int i;
    /* boundary positions (bnd_pct) */
    if (c_son && (nf & F_FRICATIVE)) { TR(T_B1)->bnd_pct = 90; TR(T_F1)->bnd_pct = 90; }
    else if ((cf & F_FRICATIVE) && (nf & F_SONORANT)) { TR(T_B1)->bnd_pct = 10; TR(T_F1)->bnd_pct = 10; }
    if ((cf & F_CLOSURE) && (nf & F_SONORANT)) {
        TR(T_F1)->bnd_pct = (cf & F_VELAR) ? 20 : 40;
        TR(T_B2)->bnd_pct = 70; TR(T_B1)->bnd_pct = 70;
    } else if (c_son && (nf & F_CLOSURE)) {
        TR(T_F1)->bnd_pct = 60;
        TR(T_B2)->bnd_pct = 30; TR(T_B1)->bnd_pct = 30;
    } else if (nf & F_PAUSE) {
        TR(T_F3)->bnd_pct = 0; TR(T_F2)->bnd_pct = 0; TR(T_F1)->bnd_pct = 0;
        TR(T_B3)->bnd_pct = 50; TR(T_B2)->bnd_pct = 50; TR(T_B1)->bnd_pct = 50;
    }
    if (cf & F_PAUSE) { TR(T_F3)->bnd_pct = 100; TR(T_F2)->bnd_pct = 100; TR(T_F1)->bnd_pct = 100; }
    if (c_vowel && (nf & F_VELAR)) TR(T_F2)->bnd_pct = 80;
    else if ((cf & F_VELAR) && n_vowel) TR(T_F2)->bnd_pct = 30;
    if (c_son && (nf & F_LATERAL)) SIX(bnd_pct, 90);
    if ((cf & F_RHOTIC) && (nf & F_NASAL)) {
        TR(T_F3)->bnd_pct = 10; TR(T_F2)->bnd_pct = 10; TR(T_B3)->bnd_pct = 10; TR(T_B2)->bnd_pct = 10;
    } else if ((cf & F_NASAL) && (nf & F_RHOTIC)) {
        TR(T_F3)->bnd_pct = 90; TR(T_F2)->bnd_pct = 90; TR(T_B3)->bnd_pct = 90; TR(T_B2)->bnd_pct = 90;
    }
    if ((cf & (F_YGLIDE | F_WGLIDE | F_RVOWEL)) && (nf & F_APPROX)) SIX(bnd_pct, 20);
    for (i = 0; i < 6; i++) {
        SvTrack *t = TR(fb6[i]);
        t->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(t->n_st - t->c_en), t->bnd_pct), 100) + t->c_en);
    }
    /* consonant loci */
    if ((pf & F_ALVEOLAR) && c->prev.code != 63 && c_son) {
        TR(T_F2)->lbnd = 1600;
        TR(T_F3)->lbnd = (cf & F_RHOTIC) ? 0x8FC : 0xA28;
    }
    if ((cf & F_ALVEOLAR) && c->cur.code != 63 && (nf & F_SONORANT))
        TR(T_F3)->rbnd = (nf & F_RHOTIC) ? 0x8FC : 0xA3C;
    if ((pf & F_ALVEOLAR) && c->cur.code == 41) TR(T_F2)->lbnd = SV_W32(TR(T_F2)->lbnd + 300);
    if ((cf & (F_VOWEL | F_APPROX)) && (nf & F_VELAR)) {
        TR(T_F2)->rbnd = SV_W32(sv_ldiv(SV_W32(TR(T_F3)->c_en + TR(T_F2)->c_en + TR(T_F2)->n_st), 3) - 400);
        TR(T_B1)->rbnd = SV_W32(TR(T_B1)->rbnd + 100);
    }
    if ((nf & F_VELAR) && (cf & (F_YGLIDE | F_FRONT))) TR(T_F2)->rbnd = SV_W32(TR(T_F2)->rbnd + 100);
    if (c_velar && (nf & (F_YGLIDE | F_FRONT))) TR(T_F2)->rbnd = SV_W32(TR(T_F2)->rbnd + 100);
    if (c_velar) TR(T_F3)->rbnd = SV_W32(TR(T_F2)->rbnd + ((nf & F_LABIAL) ? 800 : 400));
    if (nf & F_VELAR) TR(T_F3)->rbnd = SV_W32(TR(T_F2)->rbnd + ((cf & F_LABIAL) ? 800 : 600));
    if ((cf & F_LATERAL) && n_vowel) {
        TR(T_F1)->rbnd = SV_W32(TR(T_F1)->rbnd - 60);
        TR(T_F2)->rbnd = SV_W32(TR(T_F2)->rbnd - 50);
    } else if (c_vowel && (pf & F_LATERAL)) {
        TR(T_F1)->lbnd = SV_W32(TR(T_F1)->lbnd + 100);
        TR(T_F2)->lbnd = SV_W32(TR(T_F2)->lbnd + 100);
    }
    if ((cf & (F_PAUSE | F_GLOTTAL)) && c->cur.code != 64) {
        TR(T_F1)->lbnd = TR(T_F1)->c_st;
        TR(T_F2)->lbnd = TR(T_F2)->c_st;
        TR(T_F3)->lbnd = TR(T_F3)->c_st;
    }
    if (c_velar && (nf & (F_VOWEL | F_APPROX))) {
        for (i = 0; vowel_locus[i][0]; i++) {
            if (vowel_locus[i][0] == c->next.code) {
                TR(T_F2)->rbnd = vowel_locus[i][1];
                TR(T_F3)->rbnd = vowel_locus[i][2];
                break;
            }
        }
    }
    /* transition curve shapes */
    SIX(on_rate, 10);
    SIX(off_rate, 10);
    if (c_son && (nf & F_CLOSURE)) {
        TR(T_B1)->off_rate = 7; TR(T_F1)->off_rate = 7;
        TR(T_B2)->off_rate = 9; TR(T_F2)->off_rate = 9; TR(T_B3)->off_rate = 9; TR(T_F3)->off_rate = 9;
    }
    if (c->cur.code == 57) {                                                     /* Y */
        sv_s32 v = (nf & F_CLOSURE) ? 3 : 5;
        TR(T_B2)->off_rate = v; TR(T_F2)->off_rate = v; TR(T_B3)->off_rate = v; TR(T_F3)->off_rate = v;
    }
    if (c->cur.code == PH_R) { SIX(off_rate, 6); SIX(on_rate, 6); }
    if ((pf & F_APPROX) && c->prev.code != PH_R && c_vowel) SIX(on_rate, 7);
    if (c_vowel && c->cur.stress_syl && c->pp.stress_syl && (pf & F_APPROX) && (c->pp.feat & F_PLOSIVE))
        SIX(on_rate, 5);
    if ((pf & F_CLOSURE) && c_son) { TR(T_B1)->on_rate = 7; TR(T_F1)->on_rate = 7; }
    if (c->prev.cls == CLS_VFRIC && c_son) {
        TR(T_B1)->on_rate = 5; TR(T_F1)->on_rate = 5;
        TR(T_B2)->on_rate = 7; TR(T_F2)->on_rate = 7; TR(T_B3)->on_rate = 7; TR(T_F3)->on_rate = 7;
    } else if (c_son && c->next.cls == CLS_VFRIC) {
        TR(T_B1)->off_rate = 5; TR(T_F1)->off_rate = 5;
        TR(T_B2)->off_rate = 7; TR(T_F2)->off_rate = 7; TR(T_B3)->off_rate = 7; TR(T_F3)->off_rate = 7;
    } else if (c->cur.cls == CLS_VFRIC) {
        TR(T_B1)->off_rate = 2; TR(T_B1)->on_rate = 2; TR(T_F1)->off_rate = 2; TR(T_F1)->on_rate = 2;
        TR(T_B2)->off_rate = 3; TR(T_B2)->on_rate = 3; TR(T_F2)->off_rate = 3; TR(T_F2)->on_rate = 3;
        TR(T_B3)->off_rate = 3; TR(T_B3)->on_rate = 3; TR(T_F3)->off_rate = 3; TR(T_F3)->on_rate = 3;
    }
    /* DX */
    if (c->next.code == 63) { TR(T_F1)->bnd_pct = 75; TR(T_B1)->off_rate = 6; TR(T_F1)->off_rate = 6; }
    if (c->cur.code == 63) { TR(T_F1)->bnd_pct = 25; TR(T_F1)->off_rate = 1; TR(T_F1)->on_rate = 1; }
    if (c->prev.code == 63) { TR(T_B1)->on_rate = 4; TR(T_F1)->on_rate = 4; }
    if (c->next.code == 29) SIX(off_rate, 14);                                   /* RX */
    if (c->cur.code == 55) SIX(off_rate, 3);                                     /* L */
    if (cf & (F_VOWEL | F_APPROX)) {
        if (pf & (F_CLOSURE | F_FRICATIVE)) { TR(T_B3)->on_rate = 5; TR(T_B2)->on_rate = 5; TR(T_B1)->on_rate = 5; }
        if (nf & (F_CLOSURE | F_FRICATIVE)) { TR(T_B3)->off_rate = 5; TR(T_B2)->off_rate = 5; TR(T_B1)->off_rate = 5; }
    }
}

/* 297A: cross-fade start/end (percent of the phoneme) for diphthongs */
void sv_diph_timing(SvCtx *c)
{
    int i, lo, hi, v;
    if (!(c->cur.feat & F_DIPH)) return;
    for (i = 0; i < 21; i++) if (sv_diph_tab[i * 3] == (sv_u8)c->cur.code) break;
    lo = sv_diph_tab[i * 3 + 1];
    hi = sv_diph_tab[i * 3 + 2];
    if ((c->cur.feat & (F_YGLIDE | F_WGLIDE)) && (c->next.feat & F_APPROX)) { lo -= 10; hi -= 15; }
    if (lo > 0x5F) lo = 0x5F;
    if (lo < 0) lo = 0;
    v = hi > 100 ? 100 : hi;
    if (lo + 5 > v) v = lo + 5;
    SIX(xfade_beg, lo);
    SIX(xfade_end, v);
    if (c->cur.code == 35) {                                                     /* OY */
        TR(T_B1)->xfade_beg = 50; TR(T_F1)->xfade_beg = 50;
        TR(T_B1)->xfade_end = 95; TR(T_F1)->xfade_end = 95;
    }
}

/* 5BBA: voicing / aspiration amplitude targets, voice onset time, tilt */
void sv_source_targets(SvCtx *c)
{
    const sv_u8 *t1 = sv_cls_tab + (c->cur.cls * 10 + c->next.cls) * 10;
    const sv_u8 *t0 = sv_cls_tab + (c->prev.cls * 10 + c->cur.cls) * 10;
    sv_u32 cf = c->cur.feat, nf = c->next.feat, pf = c->prev.feat, nnf = c->nn.feat;
    int c_vowel = (cf & F_VOWEL) != 0;
    SvTrack *av = TR(T_AV), *ah = TR(T_AH), *tl = TR(T_TL), *di = TR(T_DI);
    track_shift(av);
    track_shift(ah);
    av->bnd_pct = t1[0]; av->on_rate = t0[3]; av->off_rate = t1[6];
    if (c->prev.code == 63) av->on_rate = 1;
    if (c->cur.code == 63) { av->off_rate = 1; av->on_rate = 1; }
    if (c->next.code == 63) av->off_rate = 1;
    av->xfade_beg = 0; av->xfade_end = 75;
    ah->bnd_pct = t1[1]; ah->on_rate = t0[4]; ah->off_rate = t1[7];
    av->n_st = SV_PHTAB(c->next.code, PHT_AV_MOUTH) & 0xFF;
    if ((c->next.code == 28 || c->next.code == PH_QX) && !(cf & F_VOICED)) av->n_st = 0;
    if (c_vowel && (nf & F_VOICED) && (nf & F_FRICATIVE) && (nnf & F_VOWEL)) av->n_st += 6;
    av->n_en = av->n_st;
    if ((nf & F_VOICED) && !(nnf & F_VOICED)) av->n_en -= 3;
    av->n_st = SV_AV_TAB(av->n_st);
    av->n_en = SV_AV_TAB(av->n_en);
    ah->n_st = 0;
    if (nf & (F_FRICATIVE | F_ASPIRATE)) {
        switch (c->next.code) {
        case 53: ah->n_st = 0x2F; break;                  /* WH */
        case 65: case 68: ah->n_st = 0x21; break;         /* S TH */
        case 66: ah->n_st = 0x20; break;                  /* SH */
        case 67: ah->n_st = 0x24; break;                  /* F */
        case 75: case 76: ah->n_st = 0x2B; break;         /* /H */
        }
    }
    ah->n_st = SV_AH_TAB(ah->n_st);
    ah->n_en = ah->n_st;
    /* aspiration after a voiceless plosive or fricative (voice onset time) */
    if (!(pf & F_VOICED) && (pf & (F_PLOSIVE | F_FRICATIVE)) && ((cf & (F_VOWEL | F_APPROX)) || c->cur.code == 28)) {
        int n = 5, v = 0x2E;
        if (!c->prev.stress_syl) { n = 2; v = 0x28; }
        if (!c_vowel) n = ((cf & F_LATERAL) || (pf & F_LABIAL)) ? 6 : 7;
        if ((c->pp.feat & F_VOICED) && !c->cur.stress_syl) n--;
        if (pf & F_AFFRICATE) n -= 3;
        if (c->cur.code == 28 || c->cur.code == PH_QX) { n = 8; v -= 3; }
        if ((pf & F_PLOSIVE) && c->pp.code == 65 && !(c->prev.flags & RF_SYL_START)) n = 0;  /* after S */
        else if (pf & F_FRICATIVE) n = c_vowel ? 1 : (int)((unsigned)c->cur.nfr >> 1);
        if (n > c->cur.nfr) n = c->cur.nfr;
        if ((cf & F_RHOTIC) && (pf & F_ALVEOLAR)) v += (c->cur.code == PH_R) ? 6 : 1;
        if (!(pf & F_LABIAL) && (cf & (F_VOWEL | F_APPROX))) {
            n += 2;
            if (c->cur.stress_syl || (c->cur.flags & RF_PHRASE_FINAL)) n += 2;
        }
        if (c->f0style == 3) n = sv_sar16(n, 1);
        c->asp_n = n; c->asp_v = v;
        if (n > 0) {
            sv_u32 p;
            ah->c_st = SV_AH_TAB(v);
            if (pf & F_FRICATIVE) ah->c_st = ah->p_en;
            ah->c_en = 0;
            ah->on_rate = 2;
            ah->xfade_beg = 0;
            p = SV_U32(sv_uldiv((sv_s32)n * 100 + 50, (sv_u16)c->cur.nfr));
            if (p > 100) p = 100;
            ah->xfade_end = (sv_s32)p;
            TR(T_B2)->c_st = SV_W32(TR(T_B2)->c_st + 100);
            if (pf & F_PLOSIVE) {
                sv_s32 d;
                if (pf & F_VELAR) TR(T_B3)->lbnd = SV_W32(TR(T_B3)->lbnd + 150);
                ah->on_rate = 0; av->c_st = 0;
                TR(T_B2)->on_rate = 0; TR(T_B1)->on_rate = 0; av->on_rate = 0;
                d = ah->xfade_end - sv_idiv16(400, c->cur.nfr);
                if (d < 0) d = 0;
                TR(T_B2)->xfade_beg = d; TR(T_B1)->xfade_beg = d; av->xfade_beg = d;
                TR(T_B2)->xfade_end = ah->xfade_end; TR(T_B1)->xfade_end = ah->xfade_end; av->xfade_end = ah->xfade_end;
            }
        }
    }
    av->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(av->n_st - av->c_en), av->bnd_pct), 100) + av->c_en);
    ah->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(ah->n_st - ah->c_en), ah->bnd_pct), 100) + ah->c_en);
    if (av->n_st < 0) av->n_st = 0;
    if (av->n_en < 0) av->n_en = 0;
    if (av->rbnd < 0) av->rbnd = 0;
    track_shift(di);
    track_shift(tl);
    /* spectral tilt */
    tl->n_st = (nf & F_VOICED) ? 12 : 8;
    if (c->next.stress_syl) tl->n_st += 2;
    if ((c->next.flags & RF_PHRASE_FINAL) && !c->next.stress_syl) tl->n_st -= 2;
    if (nf & F_CLOSURE) tl->n_st -= 5;
    if (c->next.code == PH_PERIOD) TR(T_B1)->c_en = SV_W32(TR(T_B1)->c_en + 50);
    tl->n_en = tl->n_st;
    tl->off_rate = 3; tl->on_rate = 3;
    tl->bnd_pct = 50;
    tl->n_en = SV_W32(SV_U32(tl->n_en) << 8);
    di->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(di->n_st - di->c_en), di->bnd_pct), 100) + di->c_en);
    tl->n_st = SV_W32(SV_U32(tl->n_st) << 8);
    tl->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(tl->n_st - tl->c_en), 50), 100) + tl->c_en);
}

/* B63E: frication / burst targets (AF, AK, K1, Q1) and plosive bursts */
void sv_noise_targets(SvCtx *c)
{
    static const sv_s16 fric_af[8] = { 0x30, 0x3D, 0x37, 0x31, 0x2E, 0x3C, 0x38, 0x35 }; /* S SH F TH Z ZH V DH */
    sv_u32 cf = c->cur.feat, nf = c->next.feat, pf = c->prev.feat, nnf = c->nn.feat;
    SvTrack *af = TR(T_AF), *ak = TR(T_AK), *k1 = TR(T_K1), *q1 = TR(T_Q1);
    int n_fric = (nf & F_FRICATIVE) != 0, c_velar, c_plos, c_affr, c_postalv, back = 0;
    const sv_u8 *t1, *t0;
    track_shift(k1); track_shift(q1); track_shift(af); track_shift(ak);
    af->n_en = 0; af->n_st = 0;
    if (n_fric) {
        unsigned i = (unsigned)(c->next.code - 0x41);
        af->n_st = i <= 7 ? fric_af[i] : 0;
        if ((cf & F_POSTALV) && !(nf & F_FRONT)) af->n_st += 3;
        if (!c->next.stress_syl) {
            af->n_st -= 2;
            if (c->next.flags & RF_PHRASE_FINAL) af->n_st -= 2;
        }
        af->n_en = af->n_st;
    }
    af->xfade_beg = 0; af->xfade_end = 75;
    af->n_st = SV_AV_TAB(af->n_st);
    af->n_en = SV_AV_TAB(af->n_en);
    ak->n_st = -10; k1->n_st = 3000; q1->n_st = 400;
    if ((nf & (F_PLOSIVE | F_FRICATIVE)) || c->next.code == 63) {
        /* frication resonator by place of articulation */
        sv_s16 si, di, cx;
        back = c->nn.code == 41 || c->nn.code == 56 || c->nn.code == 21;    /* UW W UH */
        if (nf & F_ALVEOLAR) {
            if ((nf & F_PLOSIVE) && c->nn.code == PH_R) { si = 0xA28; di = 0x190; }
            else { si = 0x1194; di = 0x1F4; }
            cx = -18;
        } else if (nf & F_POSTALV) {
            si = back ? 0x8FC : 0x9C4; di = 0x12C; cx = -18;
        } else if (nf & F_VELAR) {
            if (nnf & F_SONORANT) si = sv_sar16(PH(c->nn.code, PHT_F2) + PH(c->nn.code, PHT_F3), 1);
            else si = 0x834;
            di = (nnf & F_SONORANT) ? 0xFA : 0xDC;
            cx = -18;
        } else if (nf & F_DENTAL) {
            si = 0xE10; di = 0x3E8; cx = -6;
        } else {
            /* The original reads three uninitialised locals here; they hold
             * values left on the stack by the immediately preceding calls:
             * 54A0(nn.code) [feature high word], 8A50 [next & 0x1000] and
             * 5BBA [cur & 0x1000]. */
            si = (sv_s16)(SV_PH_FEAT(c->nn.code) >> 16);
            di = (sv_s16)((nf & F_VOWEL) >> 16);
            cx = (sv_s16)((cf & F_VOWEL) >> 16);
            if (nf & F_LABIAL) { si = 0xE10; di = 0x3E8; cx = -3; }
        }
        k1->n_en = si; k1->n_st = si;
        q1->n_en = di; q1->n_st = di;
        ak->n_en = cx; ak->n_st = cx;
        if (nf & F_ALVEOLAR) {
            if (back) k1->n_en = SV_W32(k1->n_en - 300);
            if (cf & F_ROUND) k1->n_st = SV_W32(k1->n_st - 150);
        }
        if (nf & F_POSTALV) {
            if (cf & (F_VOWEL | F_APPROX)) {
                k1->n_st = SV_W32(sv_sar32(SV_W32(TR(T_F3)->c_en + TR(T_F2)->c_en), 1) + 100);
                q1->n_st = sv_ldiv(k1->n_st, 6);
            }
            if (nnf & (F_VOWEL | F_APPROX)) {
                k1->n_en = (sv_s16)(sv_sar16(PH(c->nn.code, PHT_F2) + PH(c->nn.code, PHT_F3), 1) + 100);
                q1->n_en = sv_ldiv(k1->n_en, 6);
            }
        }
    }
    if (!n_fric && (cf & F_FRICATIVE)) {
        k1->n_st = k1->c_en; q1->n_st = q1->c_en; ak->n_st = ak->c_en;
    }
    if (!(cf & F_FRICATIVE) && !(cf & F_PLOSIVE)) {
        if (pf & F_FRICATIVE) { k1->c_st = k1->p_en; q1->c_st = q1->p_en; ak->c_st = ak->p_en; }
        if (n_fric) { k1->c_en = k1->n_st; q1->c_en = q1->n_st; ak->c_en = ak->n_st; }
    }
    c_velar = (cf & F_VELAR) != 0;
    if (c_velar && (nf & (F_VOWEL | F_APPROX))) k1->c_en = SV_W32(TR(T_F2)->rbnd + 0x82);
    t1 = sv_cls_tab + (c->cur.cls * 10 + c->next.cls) * 10;
    t0 = sv_cls_tab + (c->prev.cls * 10 + c->cur.cls) * 10;
    af->bnd_pct = t1[2];
    k1->bnd_pct = 50; q1->bnd_pct = 50; ak->bnd_pct = 50;
    af->on_rate = t0[5];
    af->off_rate = t1[8];
    { sv_s32 v = (pf & F_FRICATIVE) ? 2 : 5; ak->on_rate = v; q1->on_rate = v; k1->on_rate = v; }
    { sv_s32 v = n_fric ? 2 : 5; ak->off_rate = v; q1->off_rate = v; k1->off_rate = v; }
    c_plos = (cf & F_PLOSIVE) != 0;
    if (c_plos) {
        ak->bnd_pct = 0; q1->bnd_pct = 0; k1->bnd_pct = 0;
        ak->off_rate = 0; q1->off_rate = 0; k1->off_rate = 0;
    }
    if ((cf & F_FRICATIVE) && (pf & F_PLOSIVE)) { ak->on_rate = 0; q1->on_rate = 0; k1->on_rate = 0; }
    af->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(af->n_st - af->c_en), af->bnd_pct), 100) + af->c_en);
    k1->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(k1->n_st - k1->c_en), k1->bnd_pct), 100) + k1->c_en);
    q1->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(q1->n_st - q1->c_en), q1->bnd_pct), 100) + q1->c_en);
    ak->rbnd = SV_W32(sv_ldiv(sv_lmul(SV_W32(ak->n_st - ak->c_en), ak->bnd_pct), 100) + ak->c_en);

    /* plosive burst */
    c->burst_n = 0; c->burst_v = 0;
    c_affr = (cf & F_AFFRICATE) != 0;
    if (!c_affr && c->cur.code != 63) {
        if (!c_plos) return;
        if ((nf & F_PAUSE) && !(nf & F_NASAL)) return;
    }
    {
        int i;
        for (i = 0; i < 15; i++) if (sv_burst_tab[i * 2] == (sv_u8)c->cur.code) break;
        c->burst_n = sv_burst_tab[i * 2 + 1];
    }
    if (c->prev.code != 65 && c->cur.code == 82 && c->next.code == PH_R) c->burst_n += 3;  /* T R not after S */
    if (c_affr && c->cur.stress_syl && c->next.code != PH_R) c->burst_n += 2;
    if (c->prev.code == 65 && (c->prev.flags & RF_SYL_START)) c->burst_n = 2;
    if (c->burst_n > c->cur.nfr) c->burst_n = c->cur.nfr;
    if (c_plos || c->cur.code == 63) {
        switch (c->cur.code) {
        case 63: c->burst_v = 0x2A; break;                /* DX */
        case 73: c->burst_v = 0x3C; break;                /* CH */
        case 74: c->burst_v = 0x3E; break;                /* J */
        case 77: c->burst_v = 0x32; break;                /* B */
        case 78: c->burst_v = 0x2C; break;                /* D */
        case 79: c->burst_v = 0x3A; break;                /* G */
        case 80: case 81: c->burst_v = 0x38; break;       /* fronted G, P */
        case 82:                                          /* T */
            c->burst_v = 0x2E;
            if (c->prev.code != 65 && c->next.code == PH_R) c->burst_v = 0x34;
            break;
        case 84: case 85: c->burst_v = 0x3B; break;       /* K, fronted K */
        default: c->burst_v = 0; break;
        }
    }
    c_postalv = (cf & F_POSTALV) != 0;
    if (c_postalv && !(nf & F_FRONT)) c->burst_v += 4;
    if ((pf & F_NASAL) && !c->cur.stress_syl) c->burst_v -= 6;
    else if (!(pf & F_NASAL) && !c->cur.stress_syl) c->burst_v -= 3;
    if (nf & (F_PLOSIVE | F_FRICATIVE)) c->burst_v -= 3;
    else if (c->next.code == 28) c->burst_v -= 5;
    if (c->prev.code == 65 && (c->prev.flags & RF_SYL_START)) c->burst_v -= 3;
    if (c_velar && c->next.code == PH_R) c->burst_v += 6;
    if (!c_affr && c->next.code == 64) c->burst_v = 0;
    if (c_affr) return;
    if (nf & F_AFFRICATE) return;
    {
        /* no release before a homorganic stop */
        sv_u32 g;
        if (nf & F_PLOSIVE) g = nf;
        else if (c->next.code == 64 && (nnf & F_PLOSIVE)) g = nnf;
        else return;
        if ((cf & F_LABIAL) && (g & F_LABIAL)) c->burst_v = 0;
        else if ((cf & F_ALVEOLAR) && (g & F_ALVEOLAR)) c->burst_v = 0;
        else if (c_velar && (g & F_VELAR)) c->burst_v = 0;
        else if (c_postalv && (g & F_POSTALV)) c->burst_v = 0;
    }
}
