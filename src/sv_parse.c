/*
 * SoftVoice TTS reimplementation - phoneme string parser and
 * allophone rule engine.
 *
 * Original: SVTTS.DLL seg1 2A88 (parse), 7DF6 (syllable marks),
 * 5550..5BBA (allophone rules).
 */
#include <string.h>
#include "sv_ctx.h"
#include "sv_tables.h"

/* feature word F_* of a phoneme */
#define ph_feat(code) SV_PH_FEAT(code)

static void rec_set_code(SvRec *r, int code)
{
    r->code = (sv_s16)code;
    r->feat = ph_feat(code);
}

/* July 1995 and later: "@w" (word-sync marker) is phoneme 107; it is never
 * stored, it attaches a wordsync command to the next phoneme */
#ifdef SV_JUL95
#define PH_WSYNC 107
#endif

/* look up the (2nd char, code) list for a first character */
static const sv_u8 *name_list(int idx)
{
    static const sv_u8 bracket[2] = { 0, 0 };   /* DS:0009 in the original */
#ifdef SV_JUL95
    static const sv_u8 at[4] = { 'w', PH_WSYNC, 0, 255 };
    if (idx == '@' - 0x20) return at;
#endif
    if (idx == 0x3B) return bracket;
    return sv_phname_lists + (sv_phname_index[idx] - 0x0BA0);
}

/* sv_embed.c */
SvCmd *sv_parse_embedded(SvCtx *c, long *cursor, SvCmd *cmdp, int *ch, long *remaining);
#ifdef SV_JUL95
sv_s16 sv_parse_wsync(SvCtx *c, long *cursor, int *ch, long *remaining);
#endif

/* Not in the original: a pause replacing a pause drops the old one's
 * commands, which would lose "{user n}" markers.  Keep its CMD_USER entries
 * (they don't affect the audio) ahead of the new list; other commands are
 * still dropped.  The new list follows the old one in c->cmds, so it fits.
 * Returns the start of the combined list. */
static SvCmd *keep_user_marks(SvCtx *c, sv_s32 oldcmd, SvCmd *cmdstart, SvCmd **cmdp)
{
    SvCmd *start = c->cmds + (oldcmd - 1), *o, *w = start;
    for (o = start; o->type != CMD_END; o++)
        if (o->type == CMD_USER) *w++ = *o;
    if (w == start) return cmdstart;            /* no markers to keep */
    memmove(w, cmdstart, (size_t)(*cmdp - cmdstart) * sizeof *w);
    *cmdp = w + (*cmdp - cmdstart);
    return start;
}

int sv_parse(SvCtx *c)
{
    const char *t = c->text;
    long cur = c->textpos;          /* bp-2E */
    long ncmd = 10;                 /* bp-06 */
    sv_u8 *pA, *pB, *pC;            /* di / bp-24 / bp-22 */
    SvRec *r;                       /* si */
    SvCmd *cmdp, *cmdstart = NULL;  /* bp-1E / bp-1A */
    int ch;                         /* bp-0B */
    long err = 0;                   /* bp-16 */
    long remaining;                 /* bp-32 */
    int pending = 0;                /* bp-20: '*' count */
    long code = 0;                  /* bp-10 */
    int emit;
#ifdef SV_JUL95
    int wsync = 0;                  /* "@w" waiting for the next phoneme */
    sv_s16 wsync_val = 0;
#endif

    /* pass 1: size the command list */
    for (;;) {
        ch = (unsigned char)t[cur++];
        if (!ch) break;
        if (ch == ';') ncmd++;
        if (ch == '}') ncmd += 2;
#ifdef SV_JUL95
        if (ch == '@') ncmd += 2;   /* wordsync record + terminator */
#endif
        if (ch == '*') {
            ncmd += 2;
            do ch = (unsigned char)t[cur++]; while (ch == '*');
            cur--;
        }
    }
    cur = c->textpos;
    c->cmds = (SvCmd *)sv_calloc_cmds(c, ncmd);
    if (!c->cmds) return SVERR_NOMEM;
    cmdp = c->cmds;

    pA = c->ph;
    pA[0] = 0; pA[1] = 0; pA[2] = PH_QX; pA[3] = PH_QX; pA[4] = 0;
    pA += 5;
    pB = c->st + 5;
    pC = c->fl + 5;
    r = c->rec;
    r[0].code = 0; r[0].feat = ph_feat(0);
    r[1].code = 0; r[1].feat = ph_feat(0);
    rec_set_code(&r[2], PH_QX); r[2].dur = 0x50;
    rec_set_code(&r[3], PH_QX); r[3].dur = 0x50;
    r[4].code = 0; r[4].feat = ph_feat(0);
    r += 5;
    c->count = 5;

    ch = (unsigned char)t[cur++];
    remaining = c->sentlen;
    if (remaining > 0) {
        do {
            const sv_u8 *lst, *e;
            long idx;
            int c2;
            sv_s32 replaced = 0;        /* commands of a replaced pause */
            if (ch == '{') {
                if (!cmdstart) cmdstart = cmdp;
                cmdp = sv_parse_embedded(c, &cur, cmdp, &ch, &remaining);
                if (!cmdp) { err = SVERR_EMBED; goto done; }
            }
            idx = (long)(sv_s8)ch - 0x20;      /* char is signed in MS C */
            if (idx < 0 || idx > 0x3B) idx = 1;
            lst = name_list((int)idx);
            /* second character: a run of 'H' toggles (odd -> 'H', even -> none) */
            if (t[cur] == 'H') {
                long k = cur; int odd = 0;
                while (t[k] == 'H') { k++; odd = !odd; }
                c2 = odd ? 'H' : 0;
            } else {
                c2 = (unsigned char)t[cur];
            }
            e = lst;
            if (e[0] != (sv_u8)c2) {
                while (e[0] != 0) {
                    e += 2;
                    if (e[0] == (sv_u8)c2) break;
                }
            }
            code = e[1];
            if (code == 0xFF) {
                if (lst[0] != 0) cur++;
                err = SVERR_PHONEME;
                remaining = 0;
                code = 8;
            } else {
                if (e[0] != 0) { cur++; remaining--; }
                ch = (unsigned char)t[cur++];
                remaining--;
            }
            emit = 1;
            if (sv_phflags[code] & (PC_DIGIT | PC_STRESSMARK)) {
                /* stress mark */
                if (sv_phflags[pA[-1]] & PC_VOWEL) {
                    int s;
                    if (code == PH_TICK) s = 5;
                    else if (code == PH_DQUOTE) s = 2;
                    else s = (int)(code - PH_STRESS0);
                    pB[-1] = (sv_u8)(s | PST_STRESSED | PST_STRESS_SYL);
                    r[-1].stress = (sv_s16)s;
                    emit = 0;
                } else {
                    emit = 0;
                    cur--;
                    ch = 0;
                    err = SVERR_PHONEME;
                }
            }
            if (code == PH_STAR) { pending++; emit = 0; }
#ifdef SV_JUL95
            if (code == PH_WSYNC) {
                wsync_val = sv_parse_wsync(c, &cur, &ch, &remaining);
                wsync = 1;
                emit = 0;
            }
#endif
            if (sv_phflags[code] & PC_BOUNDARY) {
                /* pause class */
                if (c->count == 4) {
                    emit = 0;
                } else if (sv_phflags[pA[-1]] & PC_BOUNDARY) {
                    if (code == 0) {
                        emit = 0;
                    } else {
                        pA--; pB--; pC--; r--;
                        emit = 1;
                        c->count--;
                        replaced = r->cmd;
                    }
                }
            }
            if (code == PH_LPAREN) {
                pC[0] = PFL_LPAREN;
                emit = 0;
            } else if (code == PH_RPAREN) {
                if (sv_phflags[pA[-1]] & PC_BOUNDARY) {
                    if (pA[-1] == 0) pC[-2] = PFL_RPAREN;
                } else {
                    pC[-1] = PFL_RPAREN;
                }
                emit = 0;
            }
            if (code == PH_R && !cmdstart && pending == 0) {
                int prev = pA[-1], nc = -1;
                switch (prev) {
                case 9:  nc = PH_IXR; break;   /* IY R -> IXR */
                case 13: nc = PH_EXR; break;   /* EH R -> EXR */
                case 17: nc = PH_AXR; break;   /* AA R -> AXR */
                case 39: nc = PH_OXR; break;   /* OW R -> OXR */
                case 41: nc = PH_UXR; break;   /* UW R -> UXR */
                }
                if (prev == 9 || prev == 13 || prev == 17 || prev == 39 || prev == 41) {
                    code = nc;
                    pA--; pB--; pC--;
                    c->count--;
                    r--;
                    if (r->cmd) {
                        cmdstart = c->cmds + (r->cmd - 1);
                        cmdp--;
                    }
                }
            } else if (code == PH_OH) {
                code = 39;   /* OH -> OW */
            }
            if (emit) {
                *pA++ = (sv_u8)code;
                pB++; pC++;
                c->count++;
                rec_set_code(r, (int)code);
                if (code != 0) {
                    if (pending) {
                        if (!cmdstart) cmdstart = cmdp;
                        cmdp->type = CMD_BEATS; cmdp->val = (sv_s16)pending; cmdp->x = 0;
                        cmdp++;
                        r->flags |= RF_BEAT;
                        pending = 0;
                    }
#ifdef SV_JUL95
                    if (wsync) {
                        if (!cmdstart) cmdstart = cmdp;
                        cmdp->type = CMD_WORDSYNC; cmdp->val = wsync_val; cmdp->x = 0;
                        cmdp++;
                        wsync = 0;
                    }
#endif
                    if (cmdstart) {
                        if (replaced) cmdstart = keep_user_marks(c, replaced, cmdstart, &cmdp);
                        cmdp->type = CMD_END; cmdp->val = 0; cmdp->x = 0;
                        cmdp++;
                        r->cmd = (sv_s32)(cmdstart - c->cmds) + 1;
                        cmdstart = NULL;
                    }
                }
                r++;
            }
        } while (remaining > 0);
    }
done:
    c->endpos = cur - 1;
    if (err == 0 && c->count > 4) {
        sv_u8 *prev = pA - 1;
        if (*prev == 0) {
            *prev = PH_DASH;
            r[-1].code = PH_DASH;
        } else if (!(sv_phflags[*prev] & PC_PAUSE) || code == PH_QX) {
            *pA++ = PH_DASH;
            pC++; pB++;
            c->count++;
            rec_set_code(r, PH_DASH);
            r++;
        }
        pA[0] = PH_QX; pA[1] = PH_QX; pA[2] = PH_END;
        pB[2] = PH_END; pC[2] = PH_END;
        c->count += 3;
        rec_set_code(&r[0], PH_QX);
        rec_set_code(&r[1], PH_QX);
        r[2].code = PH_END; r[2].stress = PH_END; r[2].dur = PH_END; r[2].feat = 0;
    }
    if (c->count == 4) {
        c->count = 0;
        err = 1000;
    }
    return (int)err;
}

/* ------------------------------------------------------------------ */
/* 7DF6: propagate stress marks (PST_STRESS_SYL) onto the consonant onset */
void sv_mark_syllables(SvCtx *c)
{
    sv_u8 *p = c->ph + 4;       /* bp-04 */
    sv_u8 *di = c->st + 5;
    if (*di == PH_END) return;
    do {
        if (*di != 0 && (sv_phflags[*p] & PC_CONSONANT)) {
            sv_u8 *q = p;               /* cx */
            sv_u8 *si = di - 1;
            sv_u32 f;
            di[-1] |= PST_STRESS_SYL;
            if (sv_phflags[*q] & PC_NASAL) {
                q--;
                si--;
            } else {
                if (sv_phflags[*q] & (PC_LIQUID | PC_GLIDE)) { q--; si--; }
                if (sv_phflags[*q] & PC_STOP) { q--; *si |= PST_STRESS_SYL; si--; }
            }
            f = sv_phflags[*q];
            if (f & PC_FRICATIVE) {
                if (!(f & PC_VOICED)) *si |= PST_STRESS_SYL;
                else if (f & PC_AFFRICATE) *si |= PST_STRESS_SYL;
            } else if (f & PC_AFFRICATE) {
                *si |= PST_STRESS_SYL;
            }
        }
        p++; di++;
    } while (*di != PH_END);
}

/* ------------------------------------------------------------------ */
/* Allophone rules (5550).  Each rule is 14 bytes:                     */
/*  [0] phoneme to insert before   [1] replacement   [2] insert after  */
/*  [3] left  [4] centre  [5] right phoneme (0xFF = any)               */
/*  [6..10] context conditions, [11] flags                             */
/*  cond byte: bits 0-4 feature number, bits 5-6 test kind, bit 7      */
/*  "advance to next phoneme after this test".                         */
#define RULE_SIZE 14

/* 5694 */
static int rule_match(const sv_u8 *rule, const sv_u8 *a)
{
    if (rule[3] != 0xFF && a[-1] != rule[3]) return 0;
    if (rule[4] != 0xFF && a[0] != rule[4]) return 0;
    if (rule[5] != 0xFF && a[1] != rule[5]) return 0;
    return 1;
}

/* 56F6 */
static int rule_cond(const sv_u8 *rule, const sv_u8 *a, const sv_u8 *b, int wordmode)
{
    const sv_u8 *di = a;            /* points one past the tested phoneme */
    const sv_u8 *si = b - 1;
    int ok = 1, far = 0, i;
    long cnt = 0;
    sv_u32 feat = sv_phflags[di[-1]];
    int st = *si++;
    for (i = 0; ok && i < 5; i++) {
        int cc = rule[6 + i];
        if (cc != 0xFF) {
            switch (cc & 0x60) {
            case 0x00: if (st & PST_STRESS_SYL) ok = 0; break;                 /* unstressed */
            case 0x20: if (!(st & PST_STRESS_SYL)) ok = 0; break;              /* stressed */
            case 0x40: if (feat & sv_bit[cc & 0x1F]) ok = 0; break;  /* ~feature */
            case 0x60: if (!(feat & sv_bit[cc & 0x1F])) ok = 0; break; /* feature */
            }
        }
        if (cc & 0x80) {
            di++;
            feat = sv_phflags[di[-1]];
            st = *si++;
            cnt++;
            far = cnt >= 2;
        }
        if (far && (rule[11] & 0x80) && di[-1] == 0) {
            /* skip over a word break */
            feat = sv_phflags[di[0]];
            st = *si;
        }
    }
    if (!(rule[11] & 0x10)) return ok;
    if ((rule[11] & 0x1F) == 0x11) return wordmode ? ok : 0;
    return 0;
}

typedef struct {
    sv_u8 *a, *b, *f;
    SvRec *r;
    long remain;
} RulePos;

static void shift_insert(SvCtx *c, RulePos *p, int code)
{
    long n = p->remain;
    sv_u8 *da = p->a + n, *db = p->b + n, *df = p->f + n;
    SvRec *dr = p->r + n;
    (void)c;
    while (n-- != 0) {
        *da = da[-1]; da--;
        *db = db[-1]; db--;
        *df = df[-1]; df--;
        *dr = dr[-1]; dr--;
    }
    p->a[0] = (sv_u8)code;
    p->b[0] = 0;
    p->f[0] = 0;
    p->r->code = p->a[0];
    p->r->cmd = 0;
    p->r->stress = 0;
    p->r->feat = ph_feat(p->a[0]);
    p->r->flags = 0;
    p->remain++;
}

/* 5878 */
static int rule_ins_before(SvCtx *c, const sv_u8 *rule, RulePos *p)
{
    if (rule[0] == 0xFF) return 0;
    shift_insert(c, p, rule[0]);
    return 1;
}

/* 59E6 */
static void rule_replace(const sv_u8 *rule, sv_u8 *a, SvRec *r)
{
    if (rule[1] == 0xFF) return;
    *a = rule[1];
    r->code = *a;
    r->feat = ph_feat(*a);
}

/* 5A30 */
static int rule_ins_after(SvCtx *c, const sv_u8 *rule, RulePos *p)
{
    if (rule[2] == 0xFF) return 0;
    p->a++; p->b++; p->f++; p->r++;
    p->remain--;
    shift_insert(c, p, rule[2]);
    return 1;
}

void sv_apply_rules(SvCtx *c)
{
    RulePos p;
    int word = (int)(c->mode & 0x20);
    p.a = c->ph + 5;
    p.b = c->st + 5;
    p.f = c->fl + 5;
    p.r = c->rec + 5;
    p.remain = c->count - 5;
    if (*p.a == PH_END) return;
    do {
        const sv_u8 *rule = sv_rules;
        int stop;
        do {
            stop = rule[11] & 0x20;
            if (rule_match(rule, p.a) && rule_cond(rule, p.a, p.b, word)) {
                c->count += rule_ins_before(c, rule, &p);
                rule_replace(rule, p.a, p.r);
                c->count += rule_ins_after(c, rule, &p);
                if (!(rule[11] & 0x40)) stop = 1;
            }
            rule += RULE_SIZE;
        } while (!stop);
        p.b++; p.f++; p.r++;
        p.remain--;
        p.a++;
    } while (*p.a != PH_END);
}

/* arithmetic shift right of a 32-bit signed value (MS C 'sar') */
static long sar_l(long x, int k)
{
    if (x >= 0) return x >> k;
    return -(long)((-(x + 1)) >> k) - 1;
}

/* ------------------------------------------------------------------ */
/* 7F80: syllabification.  Marks syllable starts (PST_SYL_START) and   */
/* PST_STRESSED/PST_POLYSYL in st[], and in fl[] the last vowel of a   */
/* word (PFL_WORD_FINAL) and, before a pause or ')', the last vowel    */
/* onwards (PFL_PHRASE_FINAL).                                         */
void sv_syllabify(SvCtx *c)
{
    long a = 5, b = 5, s = 5;   /* ph index (bp-18), st index (di), fl index (si) */
    int flag = 0;               /* bp-14: a vowel has been seen in this word */
    long n = 0;                 /* bp-0A: phonemes since last boundary */
    long m = -1;                /* bp-10 */
    int acc = 0;                /* bp-0B */
    for (;;) {
        int code = c->ph[a++];
        sv_u32 cls;
        if (code == PH_END) break;
        n++;
        cls = sv_phflags[code] & (PC_BOUNDARY | PC_VOWEL);
        if (cls == PC_BOUNDARY) {
            int t = c->ph[a - n];
            long k;
            if (t == 30 || t == 29) {           /* LX / RX */
                n--; m--; s++;
                c->st[b] |= c->st[b - 1] & (PST_STRESSED | PST_POLYSYL);
                b++;
            }
            n--;
            if (m > 0) s += m;
            c->fl[s] |= PFL_WORD_FINAL;
            k = n - m;
            if (code == 0 && !(c->fl[s + k - 1] & PFL_RPAREN)) {
                s += k;
            } else {
                while (k > 0) { k--; c->fl[s] |= PFL_PHRASE_FINAL; s++; }
            }
            c->st[b] |= PST_SYL_START;
            while (n-- != 0) { c->st[b] |= (sv_u8)acc; b++; }
            flag = 0; acc = 0; n = 0;
            b++; s++;
        } else if (cls == PC_VOWEL) {
            if (code == 30 || code == 29) continue;
            if (flag) {
                long half;
                int t;
                acc |= PST_POLYSYL;
                t = c->ph[a - n];
                if (t == 30 || t == 29) {
                    n--; m--; s++;
                    c->st[b] |= c->st[b - 1] & (PST_STRESSED | PST_POLYSYL);
                    b++;
                }
                half = sar_l(m + n, 1);
                n -= half;
                c->st[b] |= PST_SYL_START;
                s += half;
                while (half-- != 0) { c->st[b] |= (sv_u8)acc; b++; }
                acc = PST_POLYSYL;
            } else {
                flag = 1;
            }
            m = n - 1;
            acc |= c->st[b + m] & PST_STRESSED;
        }
    }
}
