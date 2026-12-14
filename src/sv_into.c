/*
 * SoftVoice TTS reimplementation - phrase intonation model.
 * Original: SVTTS.DLL seg1 A150..B4BE.
 * Works on the per-syllable byte arrays (see SvCtx.syl_* in sv_ctx.h).
 */
#include "sv_ctx.h"
#include "sv_tables.h"
#include "sv_math.h"

#define B(x) ((sv_u8)(x))

/* A242: advance to the next phrase; returns 0 when done.
 * Deviation: the original keeps scanning past the end of the syllable
 * array when the last phrase has no end marker (happens with stress
 * digit 0, or stressed RX/LX), corrupting its data segment.  We stop at
 * the 0xFF sentinel instead. */
static int next_phrase(SvCtx *c)
{
    int cx = c->phr_nsyl, first;
    const sv_u8 *p;
    c->phr_pos += cx;
    c->syl_f0start += cx; c->syl_f0peak += cx; c->syl_f0end += cx; c->syl_rise += cx;
    c->syl_fall += cx; c->syl_stress += cx; c->syl_emph += cx; c->syl_type += cx;
    c->phr_nstrong = 0; c->phr_first_strong = 0; c->phr_last_strong = 0; c->phr_breaks = 0;
    c->phr_num++;
    p = c->syl_stress;
    c->phr_nsyl = 0;
    if (c->phr_pos > c->nsyl || *p == 0xFF) return 0;
    first = 1;
    for (;;) {
        int v = *p++;
        if (v & SYLS_BOUNDARY) c->phr_breaks++;
        if (v & SYLS_STRONG) {
            c->phr_nstrong++;
            if (first) { first = 0; c->phr_first_strong = c->phr_nsyl; }
            c->phr_last_strong = c->phr_nsyl;
        }
        c->phr_nsyl++;
        if (v & SYLS_PHRASEEND) break;
    }
    c->phr_breaks = (sv_s16)(((sv_u16)c->phr_breaks + 4) / 3);
    return 1;
}

/* A310: pitch of the first strong syllable */
static void phrase_start_pitch(SvCtx *c)
{
    sv_u16 di = (sv_u16)c->phr_num;
    sv_u16 ax = (sv_u16)c->phr_breaks;
    ax = (sv_u16)(ax * (sv_u16)(6 - di));
    ax = (sv_u16)(ax - (sv_u16)(di << 2));
    ax = (sv_u16)(ax + 0x3D);
    if (ax < 0x3E) ax = 0x3E;
    if (ax >= 0x48) ax = 0x48;
    c->syl_f0peak[c->phr_first_strong] = B(ax);
}

/* A362: declination of the top line across strong syllables */
static void phrase_declination(SvCtx *c)
{
    sv_s32 base, k, step, acc, x;
    sv_u8 *di, *si;
    base = ((c->syl_type[c->phr_nsyl - 1] & SYLT_KIND) == SYLT_QUEST) ? 0x3F : 0x37;
    k = (sv_u16)c->phr_nstrong;
    if ((sv_u32)k > 1) {
        x = c->syl_f0peak[c->phr_first_strong];
        step = sv_uldiv(SV_W32((x - base) * 4), k);
        acc = x * 4;
        di = c->syl_stress + c->phr_first_strong + 1;
        si = c->syl_f0peak + c->phr_first_strong + 1;
        k--;
        if (SV_U32(k - 1) > 1) {
            sv_s32 s1, s2;
            s1 = sv_ldiv(sv_lmul(step, 0x73) + 0x32, 100);
            s2 = sv_ldiv(sv_ldiv(sv_lmul(step, -30) - 0x32, 100), k - 2) + step;
            s2 = SV_W32(s2);
            for (;;) { di++; if (di[-1] & SYLS_STRONG) break; si++; }
            acc = SV_W32(acc - s1);
            *si = B(sv_shr32(acc, 2));
            si++;
            k -= 3;
            while (k != 0) {
                di++;
                if (di[-1] & SYLS_STRONG) {
                    acc = SV_W32(acc - s2);
                    *si = B(sv_shr32(acc, 2));
                    k--;
                }
                si++;
            }
            for (;;) { di++; if (di[-1] & SYLS_STRONG) break; si++; }
            {
                sv_s32 v = SV_W32(acc - s1);
                *si = B(sv_shr32(v, 2));
                v = SV_W32(v - s2);
                c->syl_f0peak[c->phr_last_strong] = B(sv_shr32(v, 2));
            }
        } else if (k != 0) {
            do {
                di++;
                if (di[-1] & SYLS_STRONG) {
                    acc = SV_W32(acc - step);
                    *si = B(sv_shr32(acc, 2));
                    k--;
                }
                si++;
            } while (k != 0);
        }
    }
    /* apply emphasis levels */
    k = (sv_u16)c->phr_nstrong;
    di = c->syl_f0peak + c->phr_first_strong;
    si = c->syl_stress + c->phr_first_strong;
    while (k != 0) {
        if (*si & SYLS_STRONG) {
            sv_s32 lev = (sv_s32)(*si & SYLS_LEVEL) - 8;
            sv_s32 xv = *di, y, r;
            y = (xv - base) + 5;
            y = SV_W32(y * 10);
            r = sv_lmul(sv_ldiv(y, 100), lev) + xv;
            r = SV_W32(r);
            if (SV_U32(r) <= 0xFFFFUL && SV_U32(r) < 0x19) r = 0x19;
            if (SV_U32(r) > 0xFFFFUL || SV_U32(r) > 0xC8) r = 0xC8;
            *di = B(r);
            k--;
        }
        di++; si++;
    }
}

/* A638: accent rise/fall sizes */
static void phrase_accents(SvCtx *c)
{
    int b6 = c->phr_first_strong;
    sv_s32 k = (sv_u16)c->phr_nstrong;
    sv_u8 *p0 = c->syl_f0peak + b6, *p4 = c->syl_rise + b6, *p6 = c->syl_fall + b6;
    sv_u8 *p7 = c->syl_stress + b6, *p5 = c->syl_emph + b6;
    if (k != 0) {
        do {
            if (*p7 & SYLS_STRONG) {
                sv_s32 x = SV_W16(*p0 - 0x37);
                sv_s32 e = *p5 & SYLE_LEVEL, r;
                if (e >= 7) e -= 16;
                *p4 = B(sv_ldiv(sv_lmul(sv_lmul(sv_ldiv(sv_lmul(e, 20) + 50, 100) + 1, x), 40) + 50, 100));
                r = sv_ldiv(sv_lmul(sv_lmul(1 - e, x), 20) - 50, 100);
                if (r < 0) r = 0;
                *p6 = B(r);
                if ((*p7 & SYLS_PAREN) && e == 0) {
                    *p4 = B(*p4 + sv_ldiv((sv_s32)*p4 * -30 - 50, 100));
                    *p6 = B(*p6 + sv_ldiv((sv_s32)*p6 * -30 - 50, 100));
                }
                k--;
            }
            p7++; p4++; p6++; p0++; p5++;
        } while (k != 0);
    }
    c->syl_rise[b6] = B(c->syl_f0peak[b6] - 0x37);
}

/* A7D8: adjust accents by the distance between strong syllables, and
 * shape the phrase-final contour */
static void phrase_contour(SvCtx *c)
{
    sv_s32 k = (sv_u16)c->phr_nstrong;
    if ((sv_u32)k > 1) {
        int b6 = c->phr_first_strong;
        sv_u8 *q0 = c->syl_f0peak + b6, *q4 = c->syl_rise + b6, *q6 = c->syl_fall + b6;
        sv_u8 *q7 = c->syl_stress + b6 + 1;
        sv_u8 *di = c->syl_f0peak + b6 + 1, *si = c->syl_rise + b6 + 1, *p6n = c->syl_fall + b6 + 1;
        sv_s32 gap = 0;
        k--;
        while (k != 0) {
            int t = *q7++;
            if (t & SYLS_STRONG) {
                sv_s32 a, b, cc;
                switch (gap) {
                case 0: a = -40; b = -20; cc = 20; break;
                case 1: a = 0; b = 0; cc = 0; break;
                case 2: a = 15; b = 10; cc = -15; break;
                case 3: a = 25; b = 15; cc = -25; break;
                default: a = 30; b = 15; cc = -25; break;
                }
                *q4 = B(*q4 + sv_ldiv(sv_lmul(*q4, a) + 50, 100));
                *si = B(*si + sv_ldiv(sv_lmul(a, *si) + 50, 100));
                *q0 = B(*q0 + sv_ldiv(sv_lmul(SV_W16(*q0 - 0x37), b) + 50, 100));
                *di = B(*di + sv_ldiv(sv_lmul(SV_W16(*di - 0x37), cc) + 50, 100));
                if (gap >= 3 && !(q7[-1] & SYLS_PAREN)) *si = B(*di - 0x34);
                if (gap == 0) {
                    sv_s32 d = SV_W16((int)*q0 - *q6 - *di + *si);
                    if (d > 0) *q6 = B(*q6 + d);
                    else *si = B(*si - d);
                    if (q7[-3] & SYLS_STRONG) { sv_u8 t2 = *q4; *q4 = *q6; *q6 = t2; }
                }
                q0 = di; q4 = si; q6 = p6n;
                k--;
                gap = 0;
            } else {
                gap++;
            }
            di++; si++; p6n++;
        }
    }
    if (c->phr_nstrong != 0) {
        sv_u8 *di = c->syl_stress + c->phr_first_strong, *si = c->syl_f0peak + c->phr_first_strong;
        sv_u8 *pa, *p0, *p4;
        sv_s32 mx = 0;
        k = (sv_u16)c->phr_nstrong;
        while (k != 0) {
            di++;
            if (di[-1] & SYLS_STRONG) {
                if (mx < (sv_s32)*si) mx = *si;
                k--;
            }
            si++;
        }
        pa = c->syl_type + c->phr_last_strong;
        di = c->syl_stress + c->phr_last_strong;
        p0 = c->syl_f0peak + c->phr_last_strong;
        p4 = c->syl_rise + c->phr_last_strong;
        si = c->syl_fall + c->phr_last_strong;
        for (;;) {
            int t = *pa & SYLT_KIND;
            if (t == 0) break;
            if (*di & SYLS_STRONG) {
                if (t == SYLT_QUEST) {
                    sv_u8 d = B(sv_ldiv((sv_s32)((sv_u32)*si * 80UL) + 50, 100));
                    *p4 = B(*p4 + d);
                    *si = B(*si - d);
                }
                if (*di & SYLS_BOUNDARY) {
                    int base = (c->gender == 1 || c->gender == 2) ? 0x2A : 0x25;
                    if (t == SYLT_PERIOD) *si = B(*p0 - base);
                    else *si = B(sv_ldiv(sv_lmul(mx, -120) - 50, 100) + *p0);
                }
            }
            pa--; di--; p0--; p4--; si--;
        }
    }
}

/* ABB4: emphasis on falls */
static void phrase_emphasis(SvCtx *c)
{
    sv_u8 *di = c->syl_stress, *si = c->syl_fall, *pa = c->syl_emph, *last = NULL;
    sv_s32 k = (sv_u16)c->phr_nsyl;
    while (k-- != 0) {
        int e;
        if (*di & SYLS_STRONG) last = si;
        e = *pa & SYLE_HIGH;
        if (e && last) {
            sv_s32 d;
            if (e & SYLE_FALL_UP) d = sv_ldiv((sv_s32)((sv_u32)*si * 30UL) + 50, 100);
            else d = sv_ldiv((sv_s32)*si * -80 - 50, 100);
            *si = B(*si + d);
        }
        if (*di & SYLS_BOUNDARY) last = NULL;
        di++; si++; pa++;
    }
}

/* AC6A: build the three pitch points per syllable (syl_f0start start, syl_f0peak peak,
 * syl_f0end end) from targets and accents, interpolating weak syllables */
static void phrase_points(SvCtx *c)
{
    const sv_u8 *si = c->syl_stress;
    sv_u8 *p9, *p0, *p2;
    sv_s32 n, k, gap;
    sv_u8 *q7, *q9, *q0p, *prev2, *p7, *pp9, *pp0, *pp2, *pp4, *pp6;
    int b6 = c->phr_first_strong;
    n = (c->phr_nstrong == 0) ? (sv_u16)c->phr_nsyl : (sv_u16)c->phr_first_strong;
    p9 = c->syl_f0start; p0 = c->syl_f0peak; p2 = c->syl_f0end;
    while (n-- != 0) {
        *p9++ = 0x37;
        *p0++ = B((*si++ & SYLS_LEVEL) * 2 + 0x37);
        *p2++ = 0x37;
    }
    q7 = c->syl_stress + b6;
    q9 = c->syl_f0start + b6;
    q0p = c->syl_f0peak + b6;
    prev2 = c->syl_f0end + b6;
    *q9 = B(*q0p - c->syl_rise[b6]);
    *prev2 = B(*q0p - c->syl_fall[b6]);
    p7 = q7 + 1; pp9 = q9 + 1; pp0 = q0p + 1; pp2 = prev2 + 1;
    pp4 = c->syl_rise + b6 + 1; pp6 = c->syl_fall + b6 + 1;
    gap = 0;
    k = (sv_s32)(sv_u16)c->phr_nstrong - 1;
    if (k < 0) k = 0;
    while (k != 0) {
        if (*p7 & SYLS_STRONG) {
            *pp9 = B(*pp0 - *pp4);
            *pp2 = B(*pp0 - *pp6);
            if (gap != 0) {
                sv_s32 d = SV_W16((int)*prev2 - (int)*pp9);
                sv_u8 *s = q9, *di = prev2;
                if (d < 0) {
                    sv_s32 h = sv_ldiv(d, 2);
                    *prev2 = B(*prev2 - h);
                    *pp9 = B(*pp9 + h);
                    d = 0;
                }
                if (*p7 & SYLS_PAREN) {
                    d = sv_ldiv(d, gap);
                    while (gap-- != 0) {
                        sv_s32 h = sv_ldiv(d, 2);
                        sv_u8 cl;
                        s++;
                        cl = *di;
                        *s = cl;
                        cl = B(cl - h);
                        q0p++;
                        *q0p = cl;
                        di++;
                        *di = B(*s - d);
                    }
                } else if (SV_U32(gap) == 1) {
                    sv_s32 h = sv_ldiv(d, 2);
                    sv_u8 cl = *di;
                    s[1] = cl;
                    q0p[1] = B(cl - h);
                    di[1] = B(s[1] - d);
                } else if (SV_U32(gap) == 2) {
                    sv_u8 cl;
                    s++; cl = *di; *s = cl;
                    q0p++; *q0p = B(sv_ldiv(sv_lmul(d, -30) - 50, 100) + cl);
                    di++; *di = B(sv_ldiv(sv_lmul(d, -60) - 50, 100) + *s);
                    s++; *s = *di;
                    q0p++; *q0p = B(sv_ldiv(sv_lmul(d, -20) - 50, 100) + *s);
                    di++; *di = B(sv_ldiv(sv_lmul(d, -40) - 50, 100) + *s);
                } else {
                    sv_s32 x = SV_W16((int)*di - 0x34);
                    const sv_u8 *cx;
                    sv_u8 cl;
                    s++; cl = *di; *s = cl;
                    q0p++; *q0p = B(sv_ldiv(sv_lmul(x, -22) - 50, 100) + cl);
                    di++; *di = B(sv_ldiv(sv_lmul(x, -45) - 50, 100) + *s);
                    s++; *s = *di;
                    q0p++; *q0p = B(sv_ldiv(sv_lmul(x, -18) - 50, 100) + *s);
                    di++; *di = B(sv_ldiv(sv_lmul(x, -35) - 50, 100) + *s);
                    s++; *s = *di;
                    q0p++; *q0p = B(*s - sv_ldiv(SV_W32((x + 5) * 10), 100));
                    di++; *di = B(*s - sv_ldiv(sv_lmul(x, 20) + 50, 100));
                    gap -= 3;
                    q7 += 3;
                    cx = q7;
                    while (gap-- != 0) {
                        s++;
                        *s = *di; di++; *di = *s;
                        cx++;
                        q0p++;
                        *q0p = B((*cx & SYLS_LEVEL) * 2 + *di);
                    }
                }
            }
            q7 = p7; q9 = pp9; q0p = pp0; prev2 = pp2;
            gap = 0;
            k--;
        } else {
            gap++;
        }
        p7++; pp9++; pp0++; pp2++; pp4++; pp6++;
    }
    /* tail after the last strong syllable */
    if (!(c->syl_stress[c->phr_nsyl - 1] & SYLS_STRONG)) {
        sv_s32 cnt, slope, m = (sv_u16)c->phr_last_strong;
        int t;
        sv_u8 *s9, *di, *cxp;
        cnt = (c->phr_nstrong == 0) ? (sv_u16)c->phr_nsyl : (sv_s32)(sv_u16)c->phr_nsyl - m - 1;
        s9 = c->syl_f0start + m; cxp = c->syl_f0peak + m; di = c->syl_f0end + m;
        t = c->syl_type[c->phr_nsyl - 1] & SYLT_KIND;
        slope = sv_ldiv(SV_W16((int)*di - (t == SYLT_PERIOD ? 0x25 : 0x37)), cnt);
        while (cnt-- != 0) {
            s9++;
            *s9 = *di;
            di++;
            *di = B(*s9 - slope);
            cxp++;
            *cxp = B(*di + 2);
        }
        if (t == SYLT_QUEST) {
            sv_s32 mx = 0, nn = (sv_u16)c->phr_nsyl;
            const sv_u8 *q = c->syl_f0peak;
            while (nn-- != 0) {
                sv_s32 v = *q++;
                if (mx < v) mx = v;
            }
            c->syl_f0end[c->phr_nsyl - 1] = B(sv_ldiv(sv_lmul(mx, 120) + 50, 100));
        }
    }
}

/* B244: segmental influence on the pitch points */
static void phrase_segmental(SvCtx *c)
{
    sv_u8 *pph = c->cur_ph, *pst = c->cur_st, *pfl = c->cur_fl;
    sv_u8 *p7 = c->syl_stress, *p9 = c->syl_f0start, *p0 = c->syl_f0peak, *p2 = c->syl_f0end;
    sv_s32 k = (sv_u16)c->phr_nsyl;
    while (k-- != 0) {
        sv_u32 f;
        int a, b;
        if (!(*pst & PST_SYL_START)) {
            do { pph++; pfl++; pst++; } while (!(*pst & PST_SYL_START));
        }
        f = sv_phflags[*pph];
        a = (f & PC_CONSONANT) && (f & PC_VOICED);
        b = (f & PC_CONSONANT) && !(f & PC_VOICED);
        if (!(*p7 & SYLS_STRONG)) {
            *p2 = B(*p2 + sv_ldiv(sv_lmul(SV_W16((int)*p0 - *p2) + 1, 50), 100));
        } else {
            sv_s32 w, w2;
            int c1 = 0, c2 = 1;
            if (b) *p0 = B(*p0 + sv_ldiv((sv_s32)SV_W16(*p0 - 0x37) * 20 + 50, 100));
            w = a ? 20 : 0;
            if (b) w = 80;
            *p9 = B(*p9 + sv_ldiv(sv_lmul(SV_W16((int)*p0 - *p9), w) + 50, 100));
            if (!(p7[1] & SYLS_STRONG)) {
                const sv_u8 *si = pph + 1, *cx = pst + 1, *di = pfl + 1;
                for (;;) {
                    sv_u32 g;
                    si++;
                    g = sv_phflags[si[-1]];
                    c1 = c1 || ((g & PC_CONSONANT) && !(g & PC_VOICED));
                    c2 = c2 && (g & PC_CONSONANT) && (g & PC_VOICED);
                    di++;
                    if (di[-1] & PFL_WORD_FINAL) break;
                    if (*cx++ & PST_SYL_START) break;
                }
            }
            w2 = 50;
            if (c1) w2 = 0x42;
            else if (c2) w2 = 20;
            *p2 = B(*p2 + sv_ldiv(sv_lmul(SV_W16((int)*p0 - *p2), w2) + 50, 100));
        }
        p7++; p9++; p0++; p2++;
    }
}

/* A150 */
void sv_intonation(SvCtx *c)
{
    if (next_phrase(c)) {
        do {
            int di = 1, overrun = 0;
            const sv_u8 *si;
            if (c->phr_nstrong != 0) {
                phrase_start_pitch(c);
                phrase_declination(c);
                phrase_accents(c);
                phrase_contour(c);
            }
            phrase_emphasis(c);
            phrase_points(c);
            phrase_segmental(c);
            si = c->cur_ph;
            for (;;) {
                si++;
                if (sv_phflags[si[-1]] & PC_PHRASEEND) break;
                /* the original runs on past the phoneme block (into the
                 * stress/flag arrays and beyond) when the last phrase has
                 * no terminator; stop at the end of the block */
                if (si >= c->blk + 3L * c->cap) { overrun = 1; break; }
                di++;
            }
            if (overrun) break;
            c->cur_ph += di; c->cur_st += di; c->cur_fl += di;
        } while (next_phrase(c));
    }
    {
        /* rewind (the original subtracts nsyl, which equals the distance
         * advanced for well-formed input) */
        int back = c->phr_pos;
        c->syl_f0start -= back; c->syl_f0peak -= back; c->syl_f0end -= back; c->syl_rise -= back;
        c->syl_fall -= back; c->syl_stress -= back; c->syl_emph -= back; c->syl_type -= back;
    }
}
