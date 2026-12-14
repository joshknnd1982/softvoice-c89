/*
 * synth.cpp - one ISpTTSEngine::Speak call: SAPI text fragments -> SVTTS
 * -> audio and events on the ISpTTSEngineSite.
 *
 * The fragments become segments, split wherever rate, pitch, range,
 * emphasis, spelling or <pron> changes.  Events (sentence, word, bookmark,
 * silence, volume; phonemes and visemes if the application wants them)
 * become "{user n}" markers in the phonemes, and the audio is split at
 * each marker's sample position so every event lands exactly in place.
 * Sentences are narrated one at a time so ISpVoice::SetRate takes effect
 * at the next sentence; ISpVoice::Skip restarts the pass over the segments,
 * dropping output up to the target sentence.
 */
#include "svsapi5.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MARK_MOD 30000          /* "{user n}" values are 16-bit: 1..30000 */

static int ClampInt(long v, long lo, long hi)
{
    return (int)(v < lo ? lo : v > hi ? hi : v);
}

/* ---------------------------------------------------------------- */
/* growable string and event list                                    */

typedef struct { char *p; long n, cap; } Str;

static int StrAdd(Str *s, const char *t, long n)
{
    if (n < 0) n = (long)strlen(t);
    if (s->n + n + 1 > s->cap) {
        long cap = s->cap ? s->cap * 2 : 256;
        char *p;
        while (cap < s->n + n + 1) cap *= 2;
        p = (char *)realloc(s->p, (size_t)cap);
        if (!p) return 0;
        s->p = p;
        s->cap = cap;
    }
    memcpy(s->p + s->n, t, (size_t)n);
    s->n += n;
    s->p[s->n] = 0;
    return 1;
}

static int StrAddC(Str *s, char c) { return StrAdd(s, &c, 1); }

enum { EV_WORD = 1, EV_SENT, EV_MARK, EV_PAUSE, EV_VOLUME, EV_PHONE };

typedef struct {
    int   kind;
    long  off;          /* position in the segment's translator input */
    DWORD a, b;         /* WORD, SENT: source offset and length; MARK: number;
                           PAUSE: ms; VOLUME: 0..100; PHONE: SAPI phone, viseme */
    int   c;            /* SENT: sentence number; PHONE: SPVFEATURE bits */
    WCHAR *str;         /* MARK: the bookmark string */
} Event;

typedef struct { Event *ev; int n, cap; } EvList;

static Event *EvAdd(EvList *l, int kind, long off)
{
    Event *e;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        Event *p = (Event *)realloc(l->ev, (size_t)cap * sizeof *p);
        if (!p) return NULL;
        l->ev = p;
        l->cap = cap;
    }
    e = &l->ev[l->n++];
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->off = off;
    return e;
}

typedef struct Seg {
    long rate, mid, range;      /* SPVSTATE adjustments */
    int  emph, spell, phon;     /* <emph>, <spell>, <pron> */
    Str  tin;                   /* translator input (phonemes if phon) */
    EvList ev;
    struct Seg *next;
} Seg;

typedef struct {
    Seg *head, *cur;
    int  nsent;
    int  speakPunc;             /* SPF_NLP_SPEAK_PUNC */
    /* while parsing */
    int  keyed;                 /* cur has its state set */
    int  sentPending;           /* the next word starts a sentence */
    Seg *sentSeg;               /* the open sentence's event */
    int  sentEv;
    DWORD volume;
} Doc;

static void FreeDoc(Doc *d)
{
    Seg *s = d->head;
    while (s) {
        Seg *n = s->next;
        int i;
        for (i = 0; i < s->ev.n; i++) free(s->ev.ev[i].str);
        free(s->ev.ev);
        free(s->tin.p);
        free(s);
        s = n;
    }
    d->head = d->cur = NULL;
}

/* ---------------------------------------------------------------- */
/* characters                                                        */

/* Latin-1 letters 0xC0..0xFF without their accents; NULL = keep the
 * character (the translator reads x and / signs) */
static const char *const kLatin[64] = {
    "A","A","A","A","A","A","AE","C","E","E","E","E","I","I","I","I",
    "D","N","O","O","O","O","O",NULL,"O","U","U","U","U","Y","TH","ss",
    "a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i",
    "d","n","o","o","o","o","o",NULL,"o","u","u","u","u","y","th","y"
};

/* one character of text -> the Latin-1 the translator reads (o: 8 bytes) */
static int MapChar(WCHAR c, char *o)
{
    if (c < 0x20 || c == 0x7F) { o[0] = ' '; return 1; }
    if (c == '{') { o[0] = '('; return 1; }          /* no embedded commands */
    if (c == '}') { o[0] = ')'; return 1; }          /* from the text        */
    if (c < 0x80) { o[0] = (char)c; return 1; }
    switch (c) {
    case 0x00A0: case 0x2002: case 0x2003: case 0x2009: case 0x200B:
    case 0x2022: case 0x2028: case 0x2029: case 0x3000:
        o[0] = ' '; return 1;
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032:
        o[0] = '\''; return 1;
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: case 0x00AB: case 0x00BB:
        o[0] = '"'; return 1;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014:
    case 0x2015: case 0x2212: case 0x00AD:
        o[0] = '-'; return 1;
    case 0x2026:
        o[0] = o[1] = o[2] = '.'; return 3;
    case 0x20AC:
        memcpy(o, " euro ", 6); return 6;
    }
    if (c >= 0xC0 && c <= 0xFF) {
        const char *t = kLatin[c - 0xC0];
        if (!t) { o[0] = (char)c; return 1; }
        o[0] = t[0];
        if (t[1]) { o[1] = t[1]; return 2; }
        return 1;
    }
    switch (c) {   /* signs the translator knows */
    case 0xA2: case 0xA3: case 0xA5: case 0xA9: case 0xAE: case 0xB0:
    case 0xB1: case 0xBC: case 0xBD: case 0xBE:
        o[0] = (char)c; return 1;
    }
    {
        char b[4];
        BOOL bad = FALSE;
        int n = WideCharToMultiByte(1252, 0, &c, 1, b, sizeof b, NULL, &bad);
        if (n == 1 && !bad && ((b[0] >= 'A' && b[0] <= 'Z') || (b[0] >= 'a' && b[0] <= 'z'))) {
            o[0] = b[0];
            return 1;
        }
    }
    o[0] = ' ';
    return 1;
}

static int IsWSpace(WCHAR c)
{
    return c == ' ' || (c >= 9 && c <= 13) || c == 0xA0 || c == 0x3000 ||
           (c >= 0x2000 && c <= 0x200B) || c == 0x2028 || c == 0x2029;
}

static int IsAlnum(WCHAR c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7);
}

/* punctuation left out of the extent of a word reported to SAPI */
static int IsPunct(WCHAR c)
{
    switch (c) {
    case '"': case '\'': case '(': case ')': case '[': case ']': case '{': case '}':
    case '.': case ',': case ';': case ':': case '!': case '?': case '-':
    case 0x2013: case 0x2014: case 0x2018: case 0x2019: case 0x201C: case 0x201D:
    case 0x00AB: case 0x00BB: case 0x2026:
        return 1;
    }
    return 0;
}

/* SPF_NLP_SPEAK_PUNC: the name of a punctuation mark, or NULL.  Periods,
 * hyphens and apostrophes inside words and numbers are left alone. */
static const char *PuncName(const WCHAR *t, ULONG i, ULONG len)
{
    WCHAR c = t[i];
    int inner = i > 0 && i + 1 < len && IsAlnum(t[i - 1]) && IsAlnum(t[i + 1]);
    switch (c) {
    case '.':  return inner ? NULL : "period";
    case ',':  return "comma";
    case ';':  return "semicolon";
    case ':':  return "colon";
    case '?':  return "question mark";
    case '!':  return "exclamation point";
    case '"': case 0x201C: case 0x201D: return "quote";
    case '\'': case 0x2019: return inner ? NULL : "apostrophe";
    case '(':  return "open paren";
    case ')':  return "close paren";
    case '[':  return "open bracket";
    case ']':  return "close bracket";
    case '{':  return "open brace";
    case '}':  return "close brace";
    case '-':  return inner ? NULL : "dash";
    case 0x2013: case 0x2014: return "dash";
    case 0x2026: return "ellipsis";
    case '/':  return "slash";
    case '\\': return "backslash";
    case '*':  return "star";
    case '_':  return "underscore";
    case '|':  return "vertical bar";
    case '~':  return "tilde";
    case '^':  return "caret";
    case '`':  return "grave";
    case '<':  return "less than";
    case '>':  return "greater than";
    case '=':  return "equals";
    }
    return NULL;
}

/* ---------------------------------------------------------------- */
/* fragments -> segments                                             */

static Seg *NewSeg(Doc *d)
{
    Seg *s = (Seg *)calloc(1, sizeof *s);
    if (!s) return NULL;
    if (d->cur) d->cur->next = s; else d->head = s;
    d->cur = s;
    d->keyed = 0;
    return s;
}

/* make cur a segment with this state (a new one if cur has another) */
static Seg *UseSeg(Doc *d, const SPVSTATE *st, int spell, int phon)
{
    Seg *s = d->cur;
    int emph = st->EmphAdj > 0;
    if (d->keyed && (s->rate != st->RateAdj || s->mid != st->PitchAdj.MiddleAdj ||
                     s->range != st->PitchAdj.RangeAdj || s->emph != emph ||
                     s->spell != spell || s->phon != phon)) {
        if (s->tin.n || s->ev.n) s = NewSeg(d);
        if (!s) return NULL;
    }
    s->rate = st->RateAdj;
    s->mid = st->PitchAdj.MiddleAdj;
    s->range = st->PitchAdj.RangeAdj;
    s->emph = emph;
    s->spell = spell;
    s->phon = phon;
    d->keyed = 1;
    return s;
}

/* a word at source offset src, len characters */
static void AddWord(Doc *d, Seg *s, ULONG src, ULONG len)
{
    Event *e;
    if (d->sentPending) {
        e = EvAdd(&s->ev, EV_SENT, s->tin.n);
        if (e) {
            e->a = src;
            e->c = d->nsent++;
            d->sentSeg = s;
            d->sentEv = s->ev.n - 1;
        }
        d->sentPending = 0;
    }
    e = EvAdd(&s->ev, EV_WORD, s->tin.n);
    if (e) { e->a = src; e->b = len; }
    if (d->sentSeg) {             /* the sentence now ends with this word */
        Event *se = &d->sentSeg->ev.ev[d->sentEv];
        se->b = src + len - se->a;
    }
}

static void AddText(Doc *d, Seg *s, const SPVTEXTFRAG *f)
{
    const WCHAR *t = f->pTextStart;
    ULONG len = f->ulTextLen, i;
    int inWord = 0;
    WCHAR last = 0;
    StrAddC(&s->tin, ' ');
    for (i = 0; i < len; i++) {
        WCHAR c = t[i];
        const char *pn;
        char o[8];
        int n;
        if (IsWSpace(c)) {
            if (inWord) {
                inWord = 0;
                if (last == '.' || last == '!' || last == '?') d->sentPending = 1;
            }
            StrAddC(&s->tin, ' ');
            continue;
        }
        if (!inWord) {
            /* the word without the punctuation around it; punctuation on
             * its own is not a word (unless it is spoken) */
            ULONG j = i, b = i, e;
            while (j < len && !IsWSpace(t[j])) j++;
            e = j;
            while (b < e && IsPunct(t[b])) b++;
            while (e > b && IsPunct(t[e - 1])) e--;
            if (b < e) AddWord(d, s, f->ulTextSrcOffset + b, e - b);
            else if (d->speakPunc) AddWord(d, s, f->ulTextSrcOffset + i, j - i);
            inWord = 1;
            last = 0;
        }
        /* closing quotes and brackets after the end of a sentence */
        if (!(c == '"' || c == '\'' || c == ')' || c == ']' || c == 0x201D || c == 0x2019) ||
            !(last == '.' || last == '!' || last == '?'))
            last = c;
        if (d->speakPunc && (pn = PuncName(t, i, len)) != NULL) {
            StrAddC(&s->tin, ' ');
            StrAdd(&s->tin, pn, -1);
            StrAddC(&s->tin, ' ');
            continue;
        }
        n = MapChar(c, o);
        StrAdd(&s->tin, o, n);
    }
    if (inWord && (last == '.' || last == '!' || last == '?')) d->sentPending = 1;
    StrAddC(&s->tin, ' ');
}

static int ParseFrags(Doc *d, const SPVTEXTFRAG *f)
{
    d->sentPending = 1;
    d->volume = 100;
    if (!NewSeg(d)) return 0;
    for (; f; f = f->pNext) {
        const SPVSTATE *st = &f->State;
        Seg *s;
        Event *e;
        int phon;
        switch (st->eAction) {
        case SPVA_Bookmark: {
            WCHAR *b = (WCHAR *)malloc((f->ulTextLen + 1) * sizeof(WCHAR));
            if (!b) break;
            if (f->ulTextLen) memcpy(b, f->pTextStart, f->ulTextLen * sizeof(WCHAR));
            b[f->ulTextLen] = 0;
            e = EvAdd(&d->cur->ev, EV_MARK, d->cur->tin.n);
            if (!e) { free(b); break; }
            e->str = b;
            e->a = (DWORD)wcstol(b, NULL, 10);
            break;
        }
        case SPVA_Silence:
            if (st->SilenceMSecs) {
                e = EvAdd(&d->cur->ev, EV_PAUSE, d->cur->tin.n);
                if (e) e->a = st->SilenceMSecs;
            }
            break;
        case SPVA_Speak:
        case SPVA_Section:
        case SPVA_SpellOut:
        case SPVA_Pronounce:
            phon = st->eAction == SPVA_Pronounce && st->pPhoneIds && st->pPhoneIds[0];
            if (!phon && (!f->pTextStart || !f->ulTextLen)) break;
            s = UseSeg(d, st, st->eAction == SPVA_SpellOut, phon);
            if (!s) return 0;
            if (st->Volume != d->volume) {
                e = EvAdd(&s->ev, EV_VOLUME, s->tin.n);
                if (e) e->a = st->Volume > 100 ? 100 : st->Volume;
                d->volume = st->Volume;
            }
            if (phon) {
                char *p = PhonesToSv(st->pPhoneIds);
                StrAddC(&s->tin, ' ');
                if (f->ulTextLen) AddWord(d, s, f->ulTextSrcOffset, f->ulTextLen);
                if (p) StrAdd(&s->tin, p, -1);
                StrAddC(&s->tin, ' ');
                free(p);
            } else {
                AddText(d, s, f);
            }
            break;
        default:        /* SPVA_ParseUnknownTag */
            break;
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- */
/* translation                                                       */

/* English text -> phonemes, with markers */
static char *Translate(const char *tin, const long *offs, const int *vals, int n, int spell)
{
    return sv_translate(NULL, tin, SV_TR_ROBUST | (spell ? SV_TR_SPELL : 0), offs, vals, n, NULL);
}

/* phonemes of a <pron> segment: insert the markers ourselves */
static char *PhonemesWithMarks(const Seg *seg, const int *vals)
{
    Str out = { NULL, 0, 0 };
    long i;
    int e = 0;
    StrAdd(&out, "", 0);
    for (i = 0; i <= seg->tin.n; i++) {
        while (e < seg->ev.n && seg->ev.ev[e].off <= i) {
            char t[24];
            wsprintfA(t, " {user %d} ", vals[e++]);
            StrAdd(&out, t, -1);
        }
        if (i < seg->tin.n) StrAddC(&out, seg->tin.p[i]);
    }
    return out.p;
}

/* add a marker and EV_PHONE event before every phoneme; all events are
 * renumbered in marker order (copies share `in`'s bookmark strings) */
static char *AddPhoneMarks(const char *ph, EvList *in, const int *vals, int emph,
                           EvList *out, int **outVals)
{
    Str o = { NULL, 0, 0 };
    int oi = 0, i;
    int merge = 0;              /* the last phoneme merges with a following R */
    const char *p = ph;
    char t[24];
    StrAdd(&o, "", 0);
    while (*p) {
        if (*p == '{') {
            const char *q = strchr(p, '}');
            if (!q) { StrAdd(&o, p, -1); break; }
            if (!strncmp(p + 1, "user ", 5)) {
                int v = atoi(p + 6);
                while (oi < in->n) {
                    int k = oi++;
                    Event *e = EvAdd(out, 0, 0);
                    if (e) {
                        *e = in->ev[k];
                        wsprintfA(t, "{user %d}", (out->n - 1) % MARK_MOD + 1);
                        StrAdd(&o, t, -1);
                    }
                    if (vals[k] == v) break;
                }
            } else {
                StrAdd(&o, p, (long)(q - p + 1));
            }
            p = q + 1;
            continue;
        }
        if ((*p >= 'A' && *p <= 'Z') || *p == '/') {
            int sapi, vis, vowel, n = SvPhonemeAt(p, &sapi, &vis, &vowel);
            if (n) {
                if (sapi && !(merge && n == 1 && *p == 'R')) {
                    /* (the parser turns IY, EH, AA, OW, UW or OH + R into one
                     * r-coloured vowel unless a command group is between them) */
                    Event *e = EvAdd(out, EV_PHONE, 0);
                    if (e) {
                        e->a = (DWORD)sapi;
                        e->b = (DWORD)vis;
                        e->c = (vowel && p[n] >= '3' && p[n] <= '9' ? SPVFEATURE_STRESSED : 0) |
                               (emph ? SPVFEATURE_EMPHASIS : 0);
                        wsprintfA(t, "{user %d}", (out->n - 1) % MARK_MOD + 1);
                        StrAdd(&o, t, -1);
                    }
                }
                merge = n == 2 && (!strncmp(p, "IY", 2) || !strncmp(p, "EH", 2) ||
                                    !strncmp(p, "AA", 2) || !strncmp(p, "OW", 2) ||
                                    !strncmp(p, "UW", 2) || !strncmp(p, "OH", 2));
                StrAdd(&o, p, n);
                p += n;
                continue;
            }
        }
        if (*p < '1' || *p > '9') merge = 0;     /* not a stress digit */
        StrAddC(&o, *p++);
    }
    while (oi < in->n) {        /* events after the last marker */
        Event *e = EvAdd(out, 0, 0);
        if (e) *e = in->ev[oi];
        oi++;
    }
    *outVals = (int *)malloc((out->n ? out->n : 1) * sizeof(int));
    if (*outVals)
        for (i = 0; i < out->n; i++) (*outVals)[i] = i % MARK_MOD + 1;
    return o.p;
}

/* ---------------------------------------------------------------- */
/* output                                                            */

typedef struct {
    ISpTTSEngineSite *site;
    SvVoice *v;
    SvDlgSettings set;          /* the voice's base settings (settings.cpp) */
    ULONGLONG off;              /* bytes written in this Speak call */
    long rate;                  /* ISpVoice::SetRate, -10..10 */
    USHORT vol;                 /* ISpVoice::SetVolume, 0..100 */
    DWORD fragVol;              /* <volume>, 0..100 */
    int wantPhone, wantViseme;
    int stop;                   /* leave the current pass (abort or skip) */
    int aborted;
    int skipTo, skipping, curSent, nsent;
    HRESULT hr;
    short buf[2048];
} Sp;

static void Emit(Sp *sp, SPEVENTENUM id, SPEVENTLPARAMTYPE type, WPARAM w, LPARAM l)
{
    SPEVENT e;
    memset(&e, 0, sizeof e);
    e.eEventId = id;
    e.elParamType = type;
    e.ullAudioStreamOffset = sp->off;
    e.wParam = w;
    e.lParam = l;
    sp->site->AddEvents(&e, 1);
}

/* look at what the application asked for; nonzero: stop synthesizing */
static int CheckActions(Sp *sp)
{
    DWORD a;
    if (sp->stop) return 1;
    a = sp->site->GetActions();
    if (a & SPVES_ABORT) {
        sp->stop = sp->aborted = 1;
        return 1;
    }
    if (a & SPVES_RATE) {
        long r;
        if (SUCCEEDED(sp->site->GetRate(&r))) sp->rate = r;
    }
    if (a & SPVES_VOLUME) {
        USHORT u;
        if (SUCCEEDED(sp->site->GetVolume(&u))) sp->vol = u > 100 ? 100 : u;
    }
    if (a & SPVES_SKIP) {
        SPVSKIPTYPE t;
        long n;
        if (SUCCEEDED(sp->site->GetSkipInfo(&t, &n)) && t == SPVST_SENTENCE) {
            long cur = sp->curSent < 0 ? 0 : sp->curSent;
            long target = cur + n;
            if (target < 0) target = 0;
            if (target > sp->nsent) target = sp->nsent;
            sp->site->CompleteSkip(target - cur);
            sp->skipTo = (int)target;
            sp->stop = 1;
            return 1;
        }
        sp->site->CompleteSkip(0);
    }
    return 0;
}

/* 8-bit synthesizer samples (pcm == NULL: silence) -> 16-bit output */
static void WriteSamples(Sp *sp, const unsigned char *pcm, long n)
{
    long gain = (long)sp->fragVol * sp->vol * sp->set.volume / 100;   /* 0..10000 */
    if (sp->skipping) return;
    while (n > 0 && !CheckActions(sp)) {
        long k = n > 2048 ? 2048 : n, i;
        HRESULT hr;
        for (i = 0; i < k; i++)
            sp->buf[i] = pcm ? (short)(((long)pcm[i] - 128) * 256 * gain / 10000) : 0;
        hr = sp->site->Write(sp->buf, (ULONG)(k * 2), NULL);
        if (FAILED(hr)) {
            sp->hr = hr;
            sp->stop = sp->aborted = 1;
            return;
        }
        sp->off += (ULONGLONG)(k * 2);
        if (pcm) pcm += k;
        n -= k;
    }
}

static void Silence(Sp *sp, DWORD ms)
{
    long samples = (long)((double)ms * SV_SAMPLE_RATE / 1000.0 + 0.5);
    while (samples > 0 && !sp->skipping && !CheckActions(sp)) {
        long k = samples > SV_SAMPLE_RATE / 10 ? SV_SAMPLE_RATE / 10 : samples;
        WriteSamples(sp, NULL, k);
        samples -= k;
    }
}

/* ---------------------------------------------------------------- */
/* narration                                                         */

typedef struct { int value; long sample; } MarkPos;

typedef struct {
    Sp *sp;
    const Event *ev;
    const int *vals;
    int nev;
    int cur, end;               /* next event, end of this sentence's events */
    long pos;                   /* samples received from this sv_narrate */
    long done;                  /* samples written */
    unsigned char *pend;        /* samples done..pos */
    long cappend;
    MarkPos *marks;
    int nmarks, capmarks, firstmark;
    int needNext;               /* a phoneme's duration needs the next marker */
} Narr;

static void HandleEvent(Narr *st, int k, long dur)
{
    const Event *e = &st->ev[k];
    Sp *sp = st->sp;
    if (e->kind == EV_VOLUME) {
        sp->fragVol = e->a;
        return;
    }
    if (sp->skipping) {
        if (e->kind != EV_SENT || e->c < sp->skipTo) return;
        sp->skipping = 0;
    }
    switch (e->kind) {
    case EV_SENT:
        sp->curSent = e->c;
        Emit(sp, SPEI_SENTENCE_BOUNDARY, SPET_LPARAM_IS_UNDEFINED, e->b, e->a);
        break;
    case EV_WORD:
        Emit(sp, SPEI_WORD_BOUNDARY, SPET_LPARAM_IS_UNDEFINED, e->b, e->a);
        break;
    case EV_MARK:
        Emit(sp, SPEI_TTS_BOOKMARK, SPET_LPARAM_IS_STRING, e->a, (LPARAM)e->str);
        break;
    case EV_PAUSE:
        Silence(sp, e->a);
        break;
    case EV_PHONE: {
        DWORD ms = (DWORD)(dur * 1000 / SV_SAMPLE_RATE), nextPh = 7, nextVis = 0;
        int i;
        if (ms > 0xFFFF) ms = 0xFFFF;
        for (i = k + 1; i < st->nev; i++)
            if (st->ev[i].kind == EV_PHONE) { nextPh = st->ev[i].a; nextVis = st->ev[i].b; break; }
        if (sp->wantPhone)
            Emit(sp, SPEI_PHONEME, SPET_LPARAM_IS_UNDEFINED,
                 MAKELONG(nextPh, ms), MAKELONG(e->a, e->c));
        if (sp->wantViseme)
            Emit(sp, SPEI_VISEME, SPET_LPARAM_IS_UNDEFINED,
                 MAKELONG(nextVis, ms), MAKELONG(e->b, e->c));
        break;
    }
    }
}

/* events up to and including the one whose marker value is `value` */
static void EventsUpTo(Narr *st, int value, long dur)
{
    while (st->cur < st->end && !st->sp->stop) {
        int k = st->cur++;
        int last = st->vals[k] == value;
        HandleEvent(st, k, last ? dur : 0);
        if (last) break;
    }
}

static void WriteTo(Narr *st, long upto)
{
    long n = upto - st->done;
    if (n <= 0) return;
    WriteSamples(st->sp, st->pend, n);
    memmove(st->pend, st->pend + n, (size_t)(st->pos - upto));
    st->done = upto;
}

/* write the audio and events known so far */
static void Flush(Narr *st, int final)
{
    while (st->firstmark < st->nmarks && !st->sp->stop) {
        const MarkPos *m = &st->marks[st->firstmark];
        long next;
        if (m->sample > st->pos) { WriteTo(st, st->pos); return; }
        if (st->firstmark + 1 < st->nmarks) next = st->marks[st->firstmark + 1].sample;
        else if (final || !st->needNext) next = st->pos;
        else { WriteTo(st, m->sample); return; }
        WriteTo(st, m->sample);
        EventsUpTo(st, m->value, next - m->sample);
        st->firstmark++;
    }
    if (st->sp->stop) return;
    st->firstmark = st->nmarks = 0;
    WriteTo(st, st->pos);
}

static void OnMark(void *user, int value, long sample)
{
    Narr *st = (Narr *)user;
    if (st->nmarks == st->capmarks) {
        int cap = st->capmarks ? st->capmarks * 2 : 64;
        MarkPos *m = (MarkPos *)realloc(st->marks, (size_t)cap * sizeof *m);
        if (!m) return;
        st->marks = m;
        st->capmarks = cap;
    }
    st->marks[st->nmarks].value = value;
    st->marks[st->nmarks].sample = sample;
    st->nmarks++;
}

static void OnAudio(void *user, const unsigned char *pcm, long n)
{
    Narr *st = (Narr *)user;
    long have = st->pos - st->done;
    if (st->sp->stop) return;
    if (have + n > st->cappend) {
        long cap = st->cappend ? st->cappend : 16384;
        unsigned char *p;
        while (cap < have + n) cap *= 2;
        p = (unsigned char *)realloc(st->pend, (size_t)cap);
        if (!p) { st->sp->stop = st->sp->aborted = 1; sv_abort(st->sp->v); return; }
        st->pend = p;
        st->cappend = cap;
    }
    memcpy(st->pend + have, pcm, (size_t)n);
    st->pos += n;
    Flush(st, 0);
    if (CheckActions(st->sp)) sv_abort(st->sp->v);
}

static void ConfigureVoice(Sp *sp, const Seg *s)
{
    const SvDlgSettings *b = &sp->set;
    long r = ClampInt(sp->rate + s->rate, -10, 10);
    /* SAPI documents -10..10 for the pitch, but NVDA sends -25..25 (and
     * other clients may go further); the Hz clamp below bounds the result. */
    long m = ClampInt(s->mid, -100, 100), g = ClampInt(s->range, -10, 10);
    double rate = b->rate * pow(3.0, r / 10.0);
    double pitch = b->pitch * pow(2.0, m / 20.0);
    long range = b->f0range * (10 + g) / 10;
    if (s->emph) {
        rate *= 0.9;
        range = range * 3 / 2;
    }
    sv_set_voice_info(sp->v, &g_voices[b->personality].info, sizeof g_voices[b->personality].info);
    sv_set_rate(sp->v, ClampInt((long)(rate + 0.5), 20, 500));
    sv_set_pitch(sp->v, ClampInt((long)(pitch + 0.5), 10, 2000));
    sv_set_f0_range(sp->v, ClampInt(range, 0, 500));
    sv_set_f0_style(sp->v, b->f0style);
    sv_set_voicing_mode(sp->v, b->voicing);
    sv_set_vowel_factor(sp->v, b->vfactor);
    sv_set_f0_perturb(sp->v, b->perturb);
    sv_set_gender(sp->v, b->gender);
    sv_set_glottal_source(sp->v, b->glottal);
    sv_set_av_bias(sp->v, b->avbias);
    sv_set_ah_bias(sp->v, b->ahbias);
    sv_set_af_bias(sp->v, b->afbias);
    sv_set_speaking_mode(sp->v, b->wordmode ? SV_SPEAK_WORD : SV_SPEAK_NATURAL);
}

char *SvTextPhonemes(const WCHAR *text, int spell)
{
    Str s = { NULL, 0, 0 };
    char *ph;
    StrAdd(&s, "", 0);
    for (; *text; text++) {
        char o[8];
        int n = MapChar(*text, o);
        StrAdd(&s, o, n);
    }
    if (!s.p) return NULL;
    ph = Translate(s.p, NULL, NULL, 0, spell);
    free(s.p);
    return ph;
}

static int ChunkHasTarget(const Event *ev, int from, int to, int target)
{
    int i;
    for (i = from; i < to; i++)
        if (ev[i].kind == EV_SENT && ev[i].c >= target) return 1;
    return 0;
}

static void SpeakSegment(Sp *sp, Seg *seg)
{
    EvList phev = { NULL, 0, 0 };
    const Event *ev = seg->ev.ev;
    long *offs = NULL;
    int *vals = NULL, *phvals = NULL, nev = seg->ev.n, i, evbase = 0;
    char *ph, *p;

    if (nev) {
        offs = (long *)malloc(nev * sizeof *offs);
        vals = (int *)malloc(nev * sizeof *vals);
        if (!offs || !vals) { free(offs); free(vals); return; }
        for (i = 0; i < nev; i++) {
            offs[i] = seg->ev.ev[i].off;
            vals[i] = i % MARK_MOD + 1;
        }
    }
    if (seg->phon) ph = PhonemesWithMarks(seg, vals);
    else ph = Translate(seg->tin.p ? seg->tin.p : "", offs, vals, nev, seg->spell || sp->set.spell);
    free(offs);
    if (!ph) { free(vals); return; }
    if (sp->wantPhone || sp->wantViseme) {
        char *ph2 = AddPhoneMarks(ph, &seg->ev, vals, seg->emph, &phev, &phvals);
        if (ph2 && phvals) {
            free(ph);
            ph = ph2;
            ev = phev.ev;
            nev = phev.n;
            free(vals);
            vals = phvals;
            phvals = NULL;
        } else {
            free(ph2);
        }
    }

    /* sentence by sentence, as sv_narrate splits them */
    p = ph;
    while (*p && !CheckActions(sp)) {
        char *q = p, *last = p, save, save2;
        int depth = 0, nmark = 0, speech = 0;
        Narr st;
        for (;;) {
            char c = *q;
            if (!c) break;
            q++;
            if (c == '{') {
                depth++;
                if (!strncmp(q, "user ", 5)) nmark++;
                continue;
            }
            if (c == '}') { if (depth) depth--; continue; }
            if (depth) continue;
            if (c != ' ') last = q;
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) speech = 1;
            if (c == '.' || c == '?') break;
        }
        save = *q;
        *q = 0;
        /* a sentence without final punctuation must not end in a command
         * group (the synthesizer reports a phoneme error); markers cut off
         * here are reported after its audio */
        save2 = *last;
        *last = 0;
        memset(&st, 0, sizeof st);
        st.sp = sp;
        st.ev = ev;
        st.vals = vals;
        st.nev = nev;
        st.cur = evbase;
        st.end = evbase + nmark;
        if (st.end > nev) st.end = nev;
        st.needNext = sp->wantPhone || sp->wantViseme;
        if (speech && (!sp->skipping || ChunkHasTarget(ev, st.cur, st.end, sp->skipTo))) {
            ConfigureVoice(sp, seg);
            sv_set_mark_callback(sp->v, OnMark, &st);
            sv_narrate(sp->v, p, OnAudio, &st);
            sv_set_mark_callback(sp->v, NULL, NULL);
            if (!sp->stop) Flush(&st, 1);
        }
        /* markers that did not come back (a skipped sentence, or no
         * speech at all) */
        while (!sp->stop && st.cur < st.end) HandleEvent(&st, st.cur++, 0);
        free(st.marks);
        free(st.pend);
        evbase = st.end;
        *last = save2;
        *q = save;
        p = q;
    }
    /* events after the last marker the translator wrote */
    if (!sp->stop && evbase < nev) {
        Narr st;
        memset(&st, 0, sizeof st);
        st.sp = sp;
        st.ev = ev;
        st.vals = vals;
        st.nev = nev;
        for (i = evbase; i < nev && !sp->stop; i++) HandleEvent(&st, i, 0);
    }
    free(phev.ev);
    free(ph);
    free(vals);
}

/* one pass over the segments, from sentence sp->skipTo on */
static void SpeakPass(Sp *sp, Doc *d)
{
    Seg *seg;
    sp->stop = 0;
    sp->skipping = sp->skipTo > 0;
    sp->curSent = -1;
    sp->fragVol = 100;
    for (seg = d->head; seg && !sp->stop; seg = seg->next)
        if (seg->tin.n || seg->ev.n) SpeakSegment(sp, seg);
}

HRESULT SvSpeak(const SvDlgSettings *set, DWORD flags, const SPVTEXTFRAG *frags,
                ISpTTSEngineSite *site)
{
    Doc d;
    Sp *sp;
    ULONGLONG interest = 0;
    HRESULT hr;

    memset(&d, 0, sizeof d);
    d.speakPunc = (flags & SPF_NLP_SPEAK_PUNC) != 0;
    if (!ParseFrags(&d, frags)) { FreeDoc(&d); return E_OUTOFMEMORY; }

    sp = (Sp *)calloc(1, sizeof *sp);
    if (!sp) { FreeDoc(&d); return E_OUTOFMEMORY; }
    sp->v = sv_open();
    if (!sp->v) { free(sp); FreeDoc(&d); return E_OUTOFMEMORY; }
    sp->site = site;
    sp->set = *set;
    if (sp->set.personality < 0 || sp->set.personality >= SV_NUM_VOICES) sp->set.personality = 0;
    sp->vol = 100;
    sp->nsent = d.nsent;
    if (FAILED(site->GetRate(&sp->rate))) sp->rate = 0;
    if (FAILED(site->GetVolume(&sp->vol)) || sp->vol > 100) sp->vol = 100;
    if (SUCCEEDED(site->GetEventInterest(&interest))) {
        sp->wantPhone = (interest & ((ULONGLONG)1 << SPEI_PHONEME)) != 0;
        sp->wantViseme = (interest & ((ULONGLONG)1 << SPEI_VISEME)) != 0;
    }
    sv_set_trim(sp->v, 1);
    sv_set_skip_errors(sp->v, 1);

    for (;;) {
        SpeakPass(sp, &d);
        if (!sp->stop || sp->aborted) break;     /* else: skipped, go again */
    }

    hr = sp->hr;
    sv_close(sp->v);
    free(sp);
    FreeDoc(&d);
    return hr;
}
