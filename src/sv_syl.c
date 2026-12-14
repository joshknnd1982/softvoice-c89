/*
 * SoftVoice TTS reimplementation - syllable level analysis.
 * Original: SVTTS.DLL seg1 894C (allocate), 8532 (8578, 8670, 87BE, 8800, 888C).
 */
#include <stdlib.h>
#include "sv_ctx.h"
#include "sv_tables.h"


/* 894C: count syllables and allocate the eight per-syllable byte arrays */
int sv_alloc_syllables(SvCtx *c)
{
    const sv_u8 *p = c->st + 5;
    int n = 0, len, i;
    sv_u8 *base, **arr[8];
    while (*p != PH_END) { if (*p & PST_SYL_START) n++; p++; }
    len = n + 3;
    /* +1 byte: when the last phrase has no end marker (next_phrase in
     * sv_into.c) phrase_segmental reads syl_stress[n + 1], past the last
     * array.  The original reads whatever follows its block; here it is a
     * second 0xFF sentinel. */
    base = (sv_u8 *)calloc((size_t)len * 8 + 1, 1);
    c->syblk = base;
    if (!base) return -2;
    c->nsyl = n;
    arr[0] = &c->syl_f0start; arr[1] = &c->syl_f0peak; arr[2] = &c->syl_f0end; arr[3] = &c->syl_rise;
    arr[4] = &c->syl_fall; arr[5] = &c->syl_emph; arr[6] = &c->syl_type; arr[7] = &c->syl_stress;
    for (i = 0; i < 8; i++) {
        *arr[i] = base + 2 + i * len;
        (*arr[i])[n] = 0xFF;
    }
    c->syl_stress[n + 1] = 0xFF;
    c->phr_nsyl = 0; c->phr_num = 0; c->phr_breaks = 0;  /* N+B2, N+AE, N+BA */
    c->phr_pos = 0;
    c->cur_ph = c->ph + 4;
    c->cur_st = c->st + 4;
    c->cur_fl = c->fl + 4;
    return 0;
}

/* 8578: per-syllable stress level and boundaries -> syl_stress (SYLS_*;
 * SYLS_PHRASEEND marks a PC_PHRASEEND boundary) */
static void syl_levels(SvCtx *c)
{
    const sv_u8 *si = c->ph, *di = c->st;
    sv_u8 *out = c->syl_stress;
    sv_u8 *cx = out;
    int code;
    while ((code = *si++) != PH_END) {
        int s = *di++;
        if (sv_phflags[code] & PC_BOUNDARY) {
            cx[-1] |= SYLS_BOUNDARY;
            if (sv_phflags[code] & PC_PHRASEEND) cx[-1] |= SYLS_PHRASEEND;
            continue;
        }
        if (!(s & PST_SYL_START)) continue;
        if (s & PST_STRESSED) {
            int lev;
            /* level 0: take the level of a following phoneme.  Deviation:
             * the original steps over the end marker and runs on through
             * memory; we stop in front of it. */
            for (;;) {
                lev = s & PST_LEVEL;
                if (lev || *si == PH_END) break;
                s = *di++; si++;
            }
            lev = (lev * 13) / 9;
            if (s & PST_POLYSYL) lev += 2;
            if ((lev & 0xFF) > 4) *out |= SYLS_STRONG;
            *out |= (sv_u8)lev;
        }
        out++;
        cx = out;
    }
}

/* 8670: parenthesis / emphasis marks -> syl_emph */
static void syl_parens(SvCtx *c)
{
    sv_u8 *si = c->syl_emph - 1, *di = c->syl_stress - 1, *last = NULL;
    const sv_u8 *pp = c->ph, *ps = c->st, *pf = c->fl;
    int f = 0, code, v;
    long k;
    while ((code = *pp++) != PH_END) {
        int s = *ps++, fv = *pf++;
        if (f) *di |= SYLS_PAREN;
        if (s & PST_SYL_START) { si++; di++; }
        if (code == PH_DASH) *si |= SYLE_FALL_UP | SYLE_RISE_N(1);
        if (fv & PFL_LPAREN) { *si |= SYLE_OPEN; f = 1; }
        else if (fv & PFL_RPAREN) { *si |= SYLE_CLOSE; f = 0; }
    }
    f = 0; v = 0;
    si = c->syl_emph;
    di = c->syl_stress;   /* bp-0E */
    k = c->nsyl;
    while (k-- != 0) {
        int s = *si++ & SYLE_LEVEL;
        int strong = *di++ & SYLS_STRONG;
        sv_u8 *d;
        if (s == SYLE_OPEN) { si[-1] &= SYLE_HIGH; f = 1; v = 2; }
        d = last;
        if (strong) {
            d = si - 1;
            if (f) { si[-1] |= (sv_u8)v; v = 0; }
        }
        last = d;
        if (s == SYLE_CLOSE) {
            f = 0; v = 0;
            si[-1] &= SYLE_HIGH;
            if (d) *d |= 0x0E;     /* level 14 = -2 */
            last = NULL;
        }
    }
}

/* 87BE */
static void syl_init_ac(SvCtx *c)
{
    long k = c->nsyl;
    sv_u8 *p = c->syl_type;
    while (k-- != 0) *p++ |= SYLT_INIT;
}

/* 8800: mark the final phrase with the sentence type (SYLT_KIND) */
static void syl_final_type(SvCtx *c)
{
    int code = c->ph[c->count - 4];
    int v = 0;
    long k = c->nsyl;
    sv_u8 *di, *si;
    if (code == PH_PERIOD) v = SYLT_PERIOD;
    else if (code == PH_QUEST) v = SYLT_QUEST;
    di = c->syl_stress + k;
    si = c->syl_type + k - 1;
    *si |= (sv_u8)v;
    di--;
    for (;;) {
        k--;
        if (k == 0) break;
        di--;
        if (*di & SYLS_BOUNDARY) break;
        si--;
        *si |= (sv_u8)v;
    }
}

/* 888C */
static void syl_final(SvCtx *c)
{
    sv_u8 *cx = c->syl_stress, *di = c->syl_emph, *si = NULL;
    long k = c->nsyl;
    int t = c->syl_type[k - 1] & SYLT_KIND;
    int z = c->ph[c->count - 4];
    if (z == PH_DASH) c->syl_stress[k - 1] |= SYLS_PHRASEEND;
    while (k-- != 0) {
        if (*cx & SYLS_STRONG) si = di;
        if (*cx & SYLS_PHRASEEND) {
            *di |= SYLE_FALL_UP | SYLE_RISE_N(3);
            if (si) { *si = (sv_u8)((*si & SYLE_HIGH) | 4); si = NULL; }
        }
        cx++; di++;
    }
    if (t != 0) di[-1] &= SYLE_LEVEL;
    if (t == SYLT_PERIOD) di[-1] |= SYLE_FALL_UP;
    if (z == PH_PERIOD) di[-1] = 0;
}

/* 8532 */
void sv_syllable_stress(SvCtx *c)
{
    syl_levels(c);
    syl_parens(c);
    syl_init_ac(c);
    syl_final_type(c);
    syl_final(c);
}

/* 2808: copy word/syllable flags into the phoneme records */
void sv_rec_flags(SvCtx *c)
{
    const sv_u8 *si = c->ph + 5, *cx = c->st + 5, *pf = c->fl + 5;
    SvRec *r = c->rec + 5;
    for (;;) {
        unsigned v;
        si++;
        if (si[-1] == PH_END) break;
        v = (unsigned)(((*pf++ & 0xCF) >> 4) | (*cx++ & 0xF0)) & 0xFF;
        r->flags |= v;
        if (sv_phflags[si[-2]] & PC_BOUNDARY) r->flags |= RF_WORD_START;
        r++;
        if (sv_phflags[si[-1]] & PC_SENTEND) break;
    }
}
