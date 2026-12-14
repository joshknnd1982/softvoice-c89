/*
 * SoftVoice TTS reimplementation - segment duration model.
 * Original: SVTTS.DLL seg1 73E6.
 *
 * A multiplicative rule chain in percent (Klatt style) applied between the
 * minimum and maximum duration of each phoneme from the phoneme table.
 * Result: rec[i].dur = duration (ms, 25..4000), fl[i] low 6 bits =
 * duration/8 (max 60).
 */
#include <stdlib.h>
#include "sv_ctx.h"
#include "sv_tables.h"
#include "sv_math.h"


/* percentage scaling with rounding: f*p/100 */
static sv_s32 pct(sv_s32 f, sv_s32 p)
{
    return sv_ldiv(sv_lmul(f, p) + 50, 100);
}

static sv_s32 stress_factor(sv_u16 stress)
{
    static const sv_s16 tab[9] = { 90, 93, 96, 100, 100, 110, 120, 130, 140 };
    sv_u16 i = (sv_u16)(stress - 1);
    return i > 8 ? 100 : tab[i];
}

void sv_durations(SvCtx *c)
{
    sv_u8 *pA = c->ph, *pC = c->fl, *pB = c->st;
    SvRec *r = c->rec;
    int cur, prev = 0, pprev, next, next2;
    sv_u32 curPF = sv_phflags[0], prevPF, nextPF;
    int done = 0;
    int has = 0, nhas = 0;            /* bp-3E / bp-30 */
    int sflags = 0, nsflags = 0;      /* bp-16 / bp-36: RF_* bits 0x04..0x80 */
    sv_u16 stress = 0, nstress = 0;   /* bp-12 / bp-3C */
    cur = PH_QX; next = PH_QX;
    nextPF = sv_phflags[PH_QX];
    do {
        sv_s32 override = 0, speed = 100, f = 0, dur;
        int phr_final, vowel = 0;
        pA++; pC++; pB++;
        prevPF = curPF;
        curPF = nextPF;
        sflags = nsflags;
        has = nhas;
        stress = nstress;
        pprev = prev;
        prev = cur;
        cur = next;
        r++;
        next = (sv_u8)r[1].code;
        next2 = (sv_u8)r[2].code;
        if (next == 0xFF) {
            done = 1;
            next = 0;
            nsflags = 0;
            nhas = 0;
        } else {
            nsflags = (((pC[1] & 0xCF) >> 4) | (pB[1] & 0xF0)) & 0xFF;
            nhas = r[1].stress != 0;
            nstress = (sv_u16)r[1].stress;
        }
        nextPF = sv_phflags[next];

        /* embedded commands on this phoneme */
        if (r->cmd != 0) {
            const SvCmd *p = c->cmds + (r->cmd - 1);
            while (p->type != CMD_END) {
                switch (p->type) {
                case CMD_PAUSE:
                case CMD_PAUSE_MS:
                    if (p->val < 0) speed = sv_ldiv(sv_lmul(p->val, speed), -100);
                    else override += p->val;
                    break;
                case CMD_VOICE: c->vfactor = SV_PRESET(p->val, PRE_VFACTOR); break;
                case CMD_COMMA: c->comma_pause = p->val; break;
                case CMD_DASH: c->dash_pause = p->val; break;
                case CMD_PERIOD: c->period_pause = p->val; break;
                case CMD_VFACTOR: c->vfactor = p->val; break;
                default: break;
                }
                p++;
            }
        }

        if (curPF & PC_DELETED) continue;

        if ((curPF & PC_PAUSE) && cur != PH_QX) {
            /* pause */
            if (cur == PH_DASH) dur = c->dash_pause;
            else if (curPF & PC_SENTEND) dur = c->period_pause;
            else dur = c->comma_pause;
            goto final;
        }

        f = 100;
        phr_final = (sflags & RF_PHRASE_FINAL) != 0;
        if (phr_final) f = 130;
        if ((curPF & (PC_LIQUID | PC_NASAL)) && phr_final) f = pct(f, 140);
        vowel = (curPF & PC_VOWEL) != 0;
        if (vowel) {
            sv_s32 g;
            if (!phr_final) f = pct(f, 60);
            if (!(sflags & RF_WORD_FINAL)) f = pct(f, 85);
            if (sflags & RF_POLYSYL) f = pct(f, 80);
            if (!has || stress < 3) f = pct(f, 60);
            if (has) f = sv_ldiv(sv_lmul(stress_factor(stress), f) + 50, 100);
            if (cur == 41 && prev == 57) f = pct(f, 65);      /* Y UW */
            /* effect of the following consonant */
            g = 100;
            if (has) {
                if (nextPF & PC_SILENCE) g = 130;
                else if (next == 0) g = 130;
                else if ((nextPF & PC_FRICATIVE) && !(nextPF & PC_AFFRICATE) && (nextPF & PC_VOICED)) g = 150;
                else if (nextPF & PC_VSTOP) g = 120;
                else if ((nextPF & PC_NASAL) && !nhas) g = (sv_phflags[next2] & PC_USTOP) ? 60 : 85;
                else if ((nextPF & PC_USTOP) || next == 63) g = (next == 84 || next == 85) ? 55 : 70;
            }
            if (!phr_final) g = sv_ldiv(sv_lmul(g, 30) + 15, 40) + 25;
            f = sv_ldiv(sv_lmul(g, f) + 50, 100);
        }
        if (curPF & PC_CONSONANT) {
            if (prev > 8) f = pct(f, 85);
            if ((curPF & PC_STOP) && prev == 65) f = pct(f, 60);                     /* after S */
#ifndef SV_OCT95    /* dropped in October 1995: L/W/Y after a consonant */
            if ((prevPF & (PC_STOP | PC_LABIAL)) && (curPF & (PC_LIQUID | PC_GLIDE))) f = pct(f, 30);
#endif
            if (pprev == 65 && (prevPF & PC_STOP) && (curPF & (PC_LIQUID | PC_GLIDE)))
                f = sv_ldiv(sv_lmul(f + 1, 50), 100);
            if (prev == 65 && (curPF & PC_NASAL)) f = pct(f, 60);
            if ((curPF & PC_FRICATIVE) && !(curPF & PC_VOICED) && phr_final) f = pct(f, 150);
            if (!has || stress < 3) {
                if ((curPF & (PC_LIQUID | PC_GLIDE)) && (nextPF & PC_VOWEL)) f = pct(f, 20);
                else f = pct(f, 70);
            }
            if (cur == 57 && next == 41) f = pct(f, 70);      /* Y UW */
        }
        {
            sv_u32 sPrev = prevPF, sNext = nextPF;
            sv_s32 mx, mn;
            if (prev == 0) prevPF = sv_phflags[pA[-2]];
            if (next == 0) nextPF = sv_phflags[pA[2]];
            if (vowel) {
                if (nextPF & PC_VOWEL) f = pct(f, 120);
                if (prevPF & PC_VOWEL) f = pct(f, 70);
            } else if (curPF & PC_CONSONANT) {
                /* consonant clusters */
                if ((prevPF & PC_CONSONANT) && (nextPF & PC_CONSONANT)) f = sv_ldiv(sv_lmul(f + 1, 50), 100);
                else if ((prevPF & PC_CONSONANT) || (nextPF & PC_CONSONANT)) f = pct(f, 70);
            }
            prevPF = sPrev; nextPF = sNext;
            mx = (sv_s16)SV_PHTAB(cur, PHT_DURMAX);
            mn = (sv_s16)SV_PHTAB(cur, PHT_DURMIN);
            if (!has) mn = sv_sar32(mn + 1, 1);
            if (f > 170) f = 170;
            dur = sv_ldiv(sv_lmul(f, mx - mn) + 50, 100) + mn;
            if (has && (curPF & PC_SONORANT) && (prevPF & PC_USTOP)) dur += 25;
            if (vowel && cur != 23 && cur != 24) dur = sv_uldiv(sv_lmul(c->vfactor, dur), 100);
        }
    final:
        if (override != 0) dur = override;
        dur = sv_ldiv(sv_lmul(speed, dur), 100);
        if (dur > 4000) dur = 4000;
        if (dur < 25) dur = 25;
        r->dur = (sv_s16)dur;
        dur = sv_sar32(dur + 4, 3);
        if (dur > 60) dur = 60;
        *pC = (sv_u8)((*pC & (PFL_WORD_FINAL | PFL_PHRASE_FINAL)) + dur);
    } while (!done);
}

/* CEEA: tempo ('*' beat groups) and embedded-command sync offsets */
void sv_tempo(SvCtx *c)
{
    sv_s32 cnt = 0, sum = 0, beats = 0;
    SvRec *di = c->rec, *gstart = c->rec;
    if (di->code == PH_END) return;
    do {
        SvRec *cur = di;
        if (cur->cmd) {
            SvCmd *p = c->cmds + (cur->cmd - 1);
            while (p->type != CMD_END) {
                if (p->type == CMD_TEMPO) {
                    sv_s16 v = p->val < 20 ? 20 : p->val;
                    c->tempo = v;
                    c->beat_ms = (sv_s16)sv_uldiv(60000L, (sv_u16)v);
                    break;
                } else if (p->x != 0) {
                    sv_s32 x = p->x, ax;
                    if (x < 0) {
                        ax = sv_sar32(sv_ldiv(sv_lmul((sv_u16)(cur->dur - 8), -x), 100), 3);
                    } else {
                        ax = SV_W16(cur->dur - 8);
                        if (ax > x) ax = x;
                        ax = sv_sar16(ax, 3);
                    }
                    p->x = SV_W16(ax);
                }
                p++;
            }
        }
        if (cur->flags & RF_BEAT) {
            sv_s32 tot = sv_lmul((sv_u16)c->beat_ms, beats);
            if (tot != 0 && cnt != 0) {
                sv_s32 k = cnt;
                SvRec *e = gstart;
                while (k-- > 0) {
                    sv_u32 d = SV_U32(sv_uldiv(sv_lmul((sv_u16)e->dur, tot), sum));
                    if (d > 4000) d = 4000;
                    if (d < 25) d = 25;
                    e->dur = (sv_s16)d;
                    if (e->cmd) {
                        SvCmd *p = c->cmds + (e->cmd - 1);
                        while (p->type != CMD_END) {
                            if (p->x != 0) {
                                sv_u32 v = SV_U32(sv_uldiv(sv_lmul(p->x, tot), sum));
                                sv_u32 lim = (sv_u16)(cur->dur - 1);
                                if (v > lim) v = lim;
                                p->x = (sv_s16)SV_W16(v);
                            }
                            p++;
                        }
                    }
                    e++;
                }
            }
            /* start a new group at this phoneme */
            gstart = cur;
            cnt = 0; sum = 0; beats = 0;
            {
                const SvCmd *p = c->cmds + (cur->cmd - 1);
                while (p->type != CMD_END) {
                    if (p->type == CMD_BEATS) { beats = p->val; break; }
                    p++;
                }
            }
        }
        sum += (sv_u16)cur->dur;
        cnt++;
        di++;
    } while (di->code != PH_END);
}

/* C06C: drop deleted phonemes (PC_DELETED), count frames and allocate
 * the frame array (one 32-byte frame per 8 ms) */
int sv_alloc_frames(SvCtx *c)
{
    sv_u8 *rp = c->ph, *rs = c->st, *rf = c->fl;
    sv_u8 *wp = c->ph, *ws = c->st, *wf = c->fl;
    SvRec *rr = c->rec, *wr = c->rec;
    sv_s32 nfr = 1;
    if (*rf != PH_END) {
        do {
            if (!(sv_phflags[*rp] & PC_DELETED)) {
                *wp++ = *rp;
                *ws++ = *rs;
                *wf++ = *rf;
                *wr++ = *rr;
                nfr += (sv_u16)((sv_u16)(rr->dur + 4) >> 3);
            }
            rp++; rs++; rr++; rf++;
        } while (*rf != PH_END);
    }
    *wp = PH_END; *ws = PH_END; *wf = PH_END;
    wr->code = PH_END;
    c->nframes = nfr;
    c->frames = (SvFrame *)calloc((size_t)nfr, sizeof(SvFrame));
    if (!c->frames) return 0x1B5B;
    return 0;
}
