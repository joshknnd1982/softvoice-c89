/*
 * synth.cpp - SAPI control tags, text preparation and the worker thread.
 *
 * A TextData buffer is split into segments at the tags that change the
 * voice; words, \Mrk\, \Pau\ and \Vol\ are events at text positions within
 * a segment.  sv_translate() puts a "{user n}" marker before the word at
 * each event, the phonemes are narrated sentence by sentence (so attribute
 * changes apply from the next sentence), and the audio is split at each
 * marker's sample position so every event lands exactly in place.
 */
#include "svsapi.h"
#include <stdlib.h>
#include <string.h>

#define MARK_MOD 30000          /* "{user n}" values are 16-bit: 1..30000 */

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

typedef struct {
    int kind;
    DWORD value;
    long off;                   /* position in the segment's text */
} Event;

typedef struct Action {
    char name[8];
    char arg[256];
    struct Action *next;
} Action;

typedef struct Seg {
    Action *actions, **atail;   /* setting tags applied at the start */
    Str tin;                    /* translator input (or phonemes) */
    Event *ev;
    int nev, cev;
    int spell;                  /* \RmS=1\ in force: translate with SV_TR_SPELL */
    struct Seg *next;
} Seg;

static int AddEvent(Seg *s, int kind, DWORD value)
{
    if (s->nev == s->cev) {
        int cap = s->cev ? s->cev * 2 : 64;
        Event *e = (Event *)realloc(s->ev, (size_t)cap * sizeof *e);
        if (!e) return 0;
        s->ev = e;
        s->cev = cap;
    }
    s->ev[s->nev].kind = kind;
    s->ev[s->nev].value = value;
    s->ev[s->nev].off = s->tin.n;
    s->nev++;
    return 1;
}

static Seg *NewSeg(void)
{
    Seg *s = (Seg *)calloc(1, sizeof *s);
    if (s) s->atail = &s->actions;
    return s;
}

static void FreeSegs(Seg *s)
{
    while (s) {
        Seg *n = s->next;
        Action *a = s->actions;
        while (a) { Action *an = a->next; free(a); a = an; }
        free(s->tin.p);
        free(s->ev);
        free(s);
        s = n;
    }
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
    if (c == '{') { o[0] = '('; return 1; }          /* no embedded commands from */
    if (c == '}') { o[0] = ')'; return 1; }          /* plain text: use \Eng\     */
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

/* ---------------------------------------------------------------- */
/* tags                                                              */

/* p points just after the opening backslash.  Returns the number of
 * characters up to and including the closing backslash, or 0 if the tag
 * is not closed.  name: the leading letters, lower case; arg: the rest
 * (after '=' if there is one), in the ANSI code page. */
static int ParseTag(const WCHAR *p, char *name, int nn, char *arg, int na)
{
    int len = 0, i = 0, k;
    char buf[300];
    while (p[len] && p[len] != '\\') len++;
    if (!p[len]) return 0;
    k = WideCharToMultiByte(CP_ACP, 0, p, len < 299 ? len : 299, buf, sizeof buf - 1, NULL, NULL);
    buf[k > 0 ? k : 0] = 0;
    while (buf[i] && i < nn - 1 &&
           ((buf[i] >= 'a' && buf[i] <= 'z') || (buf[i] >= 'A' && buf[i] <= 'Z'))) {
        name[i] = (char)(buf[i] | 0x20);
        i++;
    }
    name[i] = 0;
    while (buf[i] && ((buf[i] >= 'a' && buf[i] <= 'z') || (buf[i] >= 'A' && buf[i] <= 'Z'))) i++;
    if (buf[i] == '=') i++;
    lstrcpynA(arg, buf + i, na);
    return len + 1;
}

static long TagNum(const char *a)
{
    while (*a == ' ' || *a == '"') a++;
    return atol(a);
}

/* copy a value without quotes and blanks, lower case */
static void Norm(const char *s, char *d, int n)
{
    int k = 0;
    for (; *s && k < n - 1; s++) {
        char c = *s;
        if (c == '"' || c == ' ' || c == '\t' || c == '-' || c == '_') continue;
        if (c >= 'A' && c <= 'Z') c |= 0x20;
        d[k++] = c;
    }
    d[k] = 0;
}

/* \Vce=charact=value,...\ -> the personality that matches best
 * (characteristics are listed in order of importance) */
int VoiceMatch(const char *arg, int current)
{
    int score[SV_NUM_MODES], i, best = current, any = 0, weight = 1 << 12;
    char item[128], key[64], val[64];
    const char *p = arg;
    memset(score, 0, sizeof score);
    while (*p) {
        const char *e = strchr(p, ',');
        int n = e ? (int)(e - p) : (int)strlen(p);
        char *eq;
        if (n > (int)sizeof item - 1) n = sizeof item - 1;
        memcpy(item, p, n);
        item[n] = 0;
        p += n + (e ? 1 : 0);
        eq = strchr(item, '=');
        if (eq) { *eq = 0; Norm(item, key, sizeof key); Norm(eq + 1, val, sizeof val); }
        else { lstrcpyA(key, "speaker"); Norm(item, val, sizeof val); }
        if (!val[0]) continue;
        for (i = 0; i < SV_NUM_MODES; i++) {
            const SvModeDesc *d = &g_modes[i];
            char nm[64];
            int hit = 0;
            if (!lstrcmpA(key, "speaker") || !lstrcmpA(key, "name")) {
                Norm(d->name, nm, sizeof nm);
                hit = !lstrcmpA(val, nm);
            } else if (!lstrcmpA(key, "gender")) {
                hit = (!lstrcmpA(val, "male") && d->gender == GENDER_MALE) ||
                      (!lstrcmpA(val, "female") && d->gender == GENDER_FEMALE) ||
                      (!lstrcmpA(val, "neutral") && d->gender == GENDER_NEUTRAL);
            } else if (!lstrcmpA(key, "age")) {
                if (!lstrcmpA(val, "baby") || !lstrcmpA(val, "toddler") ||
                    !lstrcmpA(val, "child") || !lstrcmpA(val, "adolescent"))
                    hit = d->age <= TTSAGE_ADOLESCENT;
                else if (!lstrcmpA(val, "adult"))
                    hit = d->age == TTSAGE_ADULT;
                else if (!lstrcmpA(val, "elderly"))
                    hit = d->age == TTSAGE_ELDERLY;
            } else if (!lstrcmpA(key, "style")) {
                Norm(d->style, nm, sizeof nm);
                hit = !lstrcmpA(val, nm);
            } else if (!lstrcmpA(key, "language")) {
                hit = !strncmp(val, "english", 7) || !lstrcmpA(val, "1033") ||
                      !lstrcmpA(val, "0x409");
            }
            if (hit) { score[i] += weight; any = 1; }
        }
        if (weight > 1) weight >>= 1;
    }
    if (!any) return current;
    for (i = 0; i < SV_NUM_MODES; i++)
        if (score[i] > score[best]) best = i;
    return best;
}

/* tags that change the voice and start a new segment */
int TagIsSetting(const char *n)
{
    static const char *const k[] = {
        "spd", "rspd", "pit", "rpit", "pra", "rprn", "chr", "vce", "rst",
        "rmw", "rms", "pro", NULL };
    int i;
    for (i = 0; k[i]; i++)
        if (!lstrcmpA(n, k[i])) return 1;
    return 0;
}

static DWORD TagVolume(const char *arg)
{
    DWORD v = (DWORD)strtoul(arg[0] == '"' ? arg + 1 : arg, NULL, 0);
    if (v <= 0xFFFF) v |= v << 16;
    return v;
}

/* apply a setting tag (or \Vol\) to s; base = personality of the mode */
void TagApply(const char *n, const char *arg, int base, SvSettingsT *s, DWORD *chg)
{
    const SvModeDesc *d = &g_modes[s->personality];
    long v = TagNum(arg);
    if (!lstrcmpA(n, "spd"))       { s->rate = ClampInt(v, 20, 500); *chg |= CHG_SPEED; }
    else if (!lstrcmpA(n, "rspd")) { s->rate = ClampInt(d->rate * v / 100, 20, 500); *chg |= CHG_SPEED; }
    else if (!lstrcmpA(n, "pit"))  { s->pitch = ClampInt(v, 10, 2000); *chg |= CHG_PITCH; }
    else if (!lstrcmpA(n, "rpit")) { s->pitch = ClampInt(d->pitch * v / 100, 10, 2000); *chg |= CHG_PITCH; }
    else if (!lstrcmpA(n, "pra"))  { s->f0range = ClampInt(s->pitch ? v * 200 / s->pitch : 100, 0, 500); *chg |= CHG_OTHER; }
    else if (!lstrcmpA(n, "rprn")) { s->f0range = ClampInt(d->f0range * v / 100, 0, 500); *chg |= CHG_OTHER; }
    else if (!lstrcmpA(n, "vol"))  { s->volume = TagVolume(arg); *chg |= CHG_VOLUME; }
    else if (!lstrcmpA(n, "rmw"))  { s->wordmode = v != 0; *chg |= CHG_OTHER; }
    else if (!lstrcmpA(n, "rms"))  { s->spell = v != 0; *chg |= CHG_OTHER; }
    else if (!lstrcmpA(n, "pro"))  { s->prosody = v != 0; *chg |= CHG_OTHER; }
    else if (!lstrcmpA(n, "rst") || !lstrcmpA(n, "vce")) {
        int p = !lstrcmpA(n, "rst") ? base : VoiceMatch(arg, s->personality);
        if (p != s->personality || n[0] == 'r') {
            SettingsDefaults(p, s);
            *chg |= CHG_VOICE | CHG_PITCH | CHG_SPEED | CHG_VOLUME;
        }
    } else if (!lstrcmpA(n, "chr")) {
        char item[64];
        const char *p = arg;
        while (*p) {
            const char *e = strchr(p, ',');
            int k = e ? (int)(e - p) : (int)strlen(p);
            char raw[64];
            if (k > 63) k = 63;
            memcpy(raw, p, k);
            raw[k] = 0;
            p += k + (e ? 1 : 0);
            Norm(raw, item, sizeof item);
            if (!lstrcmpA(item, "normal")) {
                s->f0style = d->f0style; s->voicing = d->voicing; s->prosody = 1;
            } else if (!lstrcmpA(item, "monotone")) s->f0style = SV_F0STYLE_MONOTONE;
            else if (!lstrcmpA(item, "whisper"))    s->voicing = SV_VOICING_WHISPERED;
            else if (!lstrcmpA(item, "breathy"))    s->voicing = SV_VOICING_BREATHY;
            else if (!lstrcmpA(item, "sing") || !lstrcmpA(item, "singsong")) s->f0style = SV_F0STYLE_SING;
            else continue;
            *chg |= CHG_OTHER;
        }
    }
}

/* ---------------------------------------------------------------- */
/* buffer -> segments                                                */

/* \Eng;GUID:command\ or \Eng:command\: a SoftVoice embedded command */
static const char *EngCommand(const char *arg)
{
    const char *c = strchr(arg, ':');
    if (!c) return NULL;
    if (arg[0] == ';') {          /* a GUID: must be ours */
        char g[64];
        WCHAR w[64];
        GUID id;
        int n = (int)(c - arg - 1);
        if (n <= 0 || n > 60) return NULL;
        memcpy(g, arg + 1, n);
        g[n] = 0;
        MultiByteToWideChar(CP_ACP, 0, g, -1, w, 64);
        if (FAILED(CLSIDFromString(w, &id)) || !IsEqualGUID(id, CLSID_SVTTSEngine))
            return NULL;
    }
    return c + 1;
}

static Seg *ParseBuffer(const WCHAR *text, const DWORD *byteofs, BOOL tagged,
                        BOOL phonetic, int spell)
{
    Seg *head = NewSeg(), *cur = head;
    int prevSpace = 1;
    long i;
    if (!head) return NULL;
    head->spell = spell;
    for (i = 0; text[i]; i++) {
        WCHAR c = text[i];
        if (tagged && c == '\\' && text[i + 1] != '\\') {
            char name[8], arg[256];
            int n = ParseTag(text + i + 1, name, sizeof name, arg, sizeof arg);
            if (!n) break;                    /* unclosed tag: ignored */
            i += n;
            if (TagIsSetting(name)) {
                Action *a;
                if (cur->tin.n || cur->nev) {
                    Seg *s = NewSeg();
                    if (!s) break;
                    cur->next = s;
                    cur = s;
                }
                a = (Action *)calloc(1, sizeof *a);
                if (a) {
                    lstrcpyA(a->name, name);
                    lstrcpyA(a->arg, arg);
                    *cur->atail = a;
                    cur->atail = &a->next;
                }
                if (!lstrcmpA(name, "rms")) spell = TagNum(arg) != 0;
                else if (!lstrcmpA(name, "rst") || !lstrcmpA(name, "vce")) spell = 0;
                cur->spell = spell;     /* cur has no text yet */
            } else if (!lstrcmpA(name, "mrk")) {
                DWORD v = strtoul(arg[0] == '"' ? arg + 1 : arg, NULL, 10);
                if (v) AddEvent(cur, EV_MARK, v);
            } else if (!lstrcmpA(name, "pau")) {
                long v = TagNum(arg);
                if (v > 0) AddEvent(cur, EV_PAUSE, (DWORD)v);
            } else if (!lstrcmpA(name, "vol")) {
                AddEvent(cur, EV_VOLUME, TagVolume(arg));
            } else if (!lstrcmpA(name, "eng")) {
                const char *cmd = EngCommand(arg);
                if (cmd && !strchr(cmd, '{') && !strchr(cmd, '}') && !strchr(cmd, '.')) {
                    StrAdd(&cur->tin, phonetic ? " {" : " {{", -1);
                    StrAdd(&cur->tin, cmd, -1);
                    StrAdd(&cur->tin, phonetic ? "} " : "}} ", -1);
                }
            }
            /* Com, Ctx, Dem, Emp, Prn, Prt and unknown tags: ignored */
            StrAddC(&cur->tin, ' ');
            prevSpace = 1;
            continue;
        }
        if (tagged && c == '\\') i++;         /* "\\" is a literal backslash */
        if (phonetic) {
            StrAddC(&cur->tin, (char)(c < 0x80 && c >= 0x20 ? c : ' '));
            continue;
        }
        if (IsWSpace(c)) {
            StrAddC(&cur->tin, ' ');
            prevSpace = 1;
            continue;
        }
        if (prevSpace) {
            AddEvent(cur, EV_WORD, byteofs ? byteofs[i] : (DWORD)i * sizeof(WCHAR));
            prevSpace = 0;
        }
        {
            char o[8];
            int n = MapChar(c, o);
            StrAdd(&cur->tin, o, n);
        }
    }
    return head;
}

/* text without tags, for ITTSCentral::Phoneme */
char *SvCleanText(const WCHAR *text, BOOL tagged)
{
    Seg *segs = ParseBuffer(text, NULL, tagged, FALSE, 0), *s;
    Str out = { NULL, 0, 0 };
    if (!segs) return NULL;
    StrAdd(&out, "", 0);
    for (s = segs; s; s = s->next)
        if (s->tin.n) { StrAdd(&out, s->tin.p, s->tin.n); StrAddC(&out, ' '); }
    FreeSegs(segs);
    return out.p;
}

/* English text -> phonemes, with markers */
char *SvTranslate(const char *tin, const long *offs, const int *vals, int n, BOOL spell)
{
    return sv_translate(NULL, tin, SV_TR_ROBUST | (spell ? SV_TR_SPELL : 0), offs, vals, n, NULL);
}

/* ---------------------------------------------------------------- */
/* worker -> app thread queue                                        */

BOOL CMode::Stale(DWORD gen)
{
    return gen != *(volatile DWORD *)&m_gen || *(volatile BOOL *)&m_quit;
}

void CMode::PushItem(OutItem *it)
{
    EnterCriticalSection(&m_cs);
    if (it->gen != m_gen) {
        LeaveCriticalSection(&m_cs);
        free(it->data);
        free(it);
        return;
    }
    it->next = NULL;
    if (m_outTail) m_outTail->next = it; else m_outHead = it;
    m_outTail = it;
    if (it->type == OUT_PCM) m_outBytes += it->len;
    LeaveCriticalSection(&m_cs);
    PostData();
}

void CMode::PushEvent(DWORD bufId, DWORD gen, int type, int kind, DWORD value)
{
    OutItem *it = (OutItem *)calloc(1, sizeof *it);
    if (!it) return;
    it->type = type;
    it->bufId = bufId;
    it->gen = gen;
    it->kind = kind;
    it->value = value;
    PushItem(it);
}

#define PCM_CHUNK 16384

/* append bytes of output-format audio; src == NULL: silence */
static void ConvertPcm(BYTE *dst, const unsigned char *src, long n, int bps, DWORD gain)
{
    long i;
    if (bps == 2) {
        short *d = (short *)dst;
        for (i = 0; i < n; i++)
            d[i] = src ? (short)(((long)src[i] - 128) * 256 * (long)gain / 65535) : 0;
    } else {
        for (i = 0; i < n; i++)
            dst[i] = src ? (BYTE)(((long)src[i] - 128) * (long)gain / 65535 + 128) : 0x80;
    }
}

void CMode::PushPcm(DWORD bufId, DWORD gen, const unsigned char *pcm, long n, DWORD gain)
{
    int bps = m_bytesPerSample;
    while (n > 0) {
        OutItem *it;
        long k;
        EnterCriticalSection(&m_cs);
        if (gen != m_gen) { LeaveCriticalSection(&m_cs); return; }
        it = m_outTail;
        if (it && it->type == OUT_PCM && it->bufId == bufId && it->gen == gen &&
            it->len + (DWORD)bps <= it->cap) {
            k = (long)((it->cap - it->len) / bps);
            if (k > n) k = n;
            ConvertPcm(it->data + it->len, pcm, k, bps, gain);
            it->len += (DWORD)(k * bps);
            m_outBytes += (DWORD)(k * bps);
            LeaveCriticalSection(&m_cs);
        } else {
            LeaveCriticalSection(&m_cs);
            it = (OutItem *)calloc(1, sizeof *it);
            if (!it) return;
            it->cap = PCM_CHUNK;
            it->data = (BYTE *)malloc(it->cap);
            if (!it->data) { free(it); return; }
            it->type = OUT_PCM;
            it->bufId = bufId;
            it->gen = gen;
            k = (long)(it->cap / bps);
            if (k > n) k = n;
            ConvertPcm(it->data, pcm, k, bps, gain);
            it->len = (DWORD)(k * bps);
            PushItem(it);
        }
        if (pcm) pcm += k;
        n -= k;
    }
    PostData();
}

void CMode::WaitForSpace(DWORD gen)
{
    DWORD limit = (DWORD)SV_SAMPLE_RATE * m_bytesPerSample;     /* one second */
    while (!Stale(gen)) {
        BOOL over;
        EnterCriticalSection(&m_cs);
        over = m_outBytes > limit;
        LeaveCriticalSection(&m_cs);
        if (!over) break;
        WaitForSingleObject(m_evWake, 200);
    }
}

void CMode::PushSilence(DWORD bufId, DWORD gen, DWORD ms)
{
    DWORD samples = (DWORD)((double)ms * SV_SAMPLE_RATE / 1000.0 + 0.5);
    while (samples > 0 && !Stale(gen)) {
        DWORD k = samples > SV_SAMPLE_RATE / 4 ? SV_SAMPLE_RATE / 4 : samples;
        PushPcm(bufId, gen, NULL, (long)k, 0);
        samples -= k;
        WaitForSpace(gen);
    }
}

/* ---------------------------------------------------------------- */
/* settings                                                          */

void CMode::UpdateSettings(const SvSettingsT *s, DWORD chg)
{
    (void)s;
    if (chg & (CHG_PITCH | CHG_SPEED | CHG_VOLUME))
        PostMessageA(m_hwnd, WM_SV_ATTRIB, chg, 0);
}

void CMode::ApplyTagToSettings(const char *name, const char *arg, SvSettingsT *out, DWORD *chg)
{
    EnterCriticalSection(&m_cs);
    TagApply(name, arg, m_mode, &m_set, chg);
    if (out) *out = m_set;
    LeaveCriticalSection(&m_cs);
}

/* ITTSCentral::Inject (app thread): tags take effect at once */
HRESULT CMode::InjectTags(const WCHAR *text)
{
    long i;
    DWORD chg = 0;
    for (i = 0; text[i]; i++) {
        char name[8], arg[256];
        int n;
        if (text[i] != '\\') continue;
        n = ParseTag(text + i + 1, name, sizeof name, arg, sizeof arg);
        if (!n) break;
        i += n;
        if (TagIsSetting(name) || !lstrcmpA(name, "vol")) {
            ApplyTagToSettings(name, arg, NULL, &chg);
        } else if (!lstrcmpA(name, "mrk")) {
            /* a bookmark for the text now being spoken: ahead of the
             * audio not yet given to the destination */
            DWORD v = strtoul(arg, NULL, 10);
            OutItem *it;
            if (!v) continue;
            it = (OutItem *)calloc(1, sizeof *it);
            if (!it) return E_OUTOFMEMORY;
            it->type = OUT_EVENT;
            it->kind = EV_MARK;
            it->value = v;
            EnterCriticalSection(&m_cs);
            it->gen = m_gen;
            if (m_outHead) {
                it->bufId = m_outHead->bufId;
                it->next = m_outHead;
                m_outHead = it;
            } else if (m_bufs) {
                it->bufId = m_bufs->id;
                m_outHead = m_outTail = it;
            } else {
                free(it);
                it = NULL;
            }
            LeaveCriticalSection(&m_cs);
            if (it) PostData();
        }
    }
    if (chg & CHG_PITCH)  NotifyAttrib(TTSNSAC_PITCH);
    if (chg & CHG_SPEED)  NotifyAttrib(TTSNSAC_SPEED);
    if (chg & CHG_VOLUME) NotifyAttrib(TTSNSAC_VOLUME);
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* narration                                                         */

typedef struct { int value; long sample; } MarkPos;

typedef struct {
    CMode *m;
    SvVoice *v;
    DWORD bufId, gen;
    const Event *ev;
    const int *vals;
    int cur, end;               /* next event, end of this sentence's events */
    long pos;                   /* samples received from this sv_narrate */
    MarkPos *marks;
    int nmarks, capmarks, firstmark;
    DWORD gain;
    int stopped;
} Narr;

static void HandleEvent(Narr *st, const Event *e)
{
    switch (e->kind) {
    case EV_WORD:
    case EV_MARK:
        st->m->PushEvent(st->bufId, st->gen, OUT_EVENT, e->kind, e->value);
        break;
    case EV_PAUSE:
        st->m->PushSilence(st->bufId, st->gen, e->value);
        break;
    case EV_VOLUME: {
        char arg[16];
        DWORD chg = 0;
        SvSettingsT s;
        wsprintfA(arg, "%lu", e->value);
        st->m->ApplyTagToSettings("vol", arg, &s, &chg);
        st->gain = VolumeGain(s.volume);
        st->m->UpdateSettings(&s, chg);
        break;
    }
    }
}

/* events up to and including the one whose marker value is `value` */
static void EventsUpTo(Narr *st, int value)
{
    while (st->cur < st->end) {
        int k = st->cur++;
        HandleEvent(st, &st->ev[k]);
        if (st->vals[k] == value) break;
    }
}

static void OnMark(void *user, int value, long sample)
{
    Narr *st = (Narr *)user;
    if (st->nmarks == st->capmarks) {
        int cap = st->capmarks ? st->capmarks * 2 : 16;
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
    long done = 0;
    if (st->stopped) return;
    if (st->m->Stale(st->gen)) {
        st->stopped = 1;
        sv_abort(st->v);
        return;
    }
    while (done < n) {
        long cut = n;
        if (st->firstmark < st->nmarks) {
            long at = st->marks[st->firstmark].sample - (st->pos - done);
            if (at < done) at = done;
            if (at < cut) cut = at;
        }
        if (cut > done) {
            st->m->PushPcm(st->bufId, st->gen, pcm + done, cut - done, st->gain);
            st->pos += cut - done;
            done = cut;
        }
        while (st->firstmark < st->nmarks && st->marks[st->firstmark].sample <= st->pos)
            EventsUpTo(st, st->marks[st->firstmark++].value);
        if (st->firstmark == st->nmarks) st->firstmark = st->nmarks = 0;
        if (cut == n) break;
    }
    st->m->WaitForSpace(st->gen);
    if (st->m->Stale(st->gen)) {
        st->stopped = 1;
        sv_abort(st->v);
    }
}

static void ConfigureVoice(SvVoice *v, const SvSettingsT *s)
{
    sv_set_voice_info(v, &g_modes[s->personality].info, sizeof g_modes[s->personality].info);
    sv_set_rate(v, s->rate);
    sv_set_pitch(v, s->pitch);
    sv_set_f0_range(v, s->f0range);
    sv_set_f0_style(v, s->prosody ? s->f0style : SV_F0STYLE_MONOTONE);
    sv_set_voicing_mode(v, s->voicing);
    sv_set_vowel_factor(v, s->vfactor);
    sv_set_f0_perturb(v, s->perturb);
    sv_set_gender(v, s->tract);
    sv_set_glottal_source(v, s->glottal);
    sv_set_av_bias(v, s->avbias);
    sv_set_ah_bias(v, s->ahbias);
    sv_set_af_bias(v, s->afbias);
    sv_set_speaking_mode(v, s->wordmode ? SV_SPEAK_WORD : SV_SPEAK_NATURAL);
}

/* phonemes of one segment: insert the markers ourselves */
static char *PhonemesWithMarks(const Seg *seg, const int *vals)
{
    Str out = { NULL, 0, 0 };
    long i;
    int e = 0;
    StrAdd(&out, "", 0);
    for (i = 0; i <= seg->tin.n; i++) {
        while (e < seg->nev && seg->ev[e].off <= i) {
            char t[24];
            wsprintfA(t, " {user %d} ", vals[e++]);
            StrAdd(&out, t, -1);
        }
        if (i < seg->tin.n) StrAddC(&out, seg->tin.p[i]);
    }
    return out.p;
}

void CMode::ProcessBuffer(SvVoice *v, InBuf *b)
{
    SvSettingsT s;
    Seg *segs, *seg;
    BOOL phonetic = b->charset == CHARSET_ENGINEPHONETIC;

    GetSettings(&s);
    segs = ParseBuffer(b->text, b->byteofs, (b->flags & TTSDATAFLAG_TAGGED) != 0,
                       phonetic, s.spell);
    for (seg = segs; seg && !Stale(b->gen); seg = seg->next) {
        Action *a;
        DWORD chg = 0;
        long *offs = NULL;
        int *vals = NULL, i, evbase = 0;
        char *ph, *p;
        Str prefix = { NULL, 0, 0 };

        for (a = seg->actions; a; a = a->next)
            ApplyTagToSettings(a->name, a->arg, NULL, &chg);
        if (chg) UpdateSettings(NULL, chg);
        if (!seg->tin.n && !seg->nev) continue;

        if (seg->nev) {
            offs = (long *)malloc(seg->nev * sizeof *offs);
            vals = (int *)malloc(seg->nev * sizeof *vals);
            if (!offs || !vals) { free(offs); free(vals); continue; }
            for (i = 0; i < seg->nev; i++) {
                offs[i] = seg->ev[i].off;
                vals[i] = i % MARK_MOD + 1;
            }
        }
        if (phonetic) ph = PhonemesWithMarks(seg, vals);
        else ph = SvTranslate(seg->tin.p ? seg->tin.p : "", offs, vals, seg->nev, seg->spell);
        free(offs);
        if (!ph) { free(vals); continue; }

        /* sentence by sentence, as sv_narrate splits them */
        StrAdd(&prefix, "", 0);
        p = ph;
        while (*p && !Stale(b->gen)) {
            char *q = p, *last = p, save, save2;
            int depth = 0, nmark = 0, speech = 0;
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
            /* a sentence without final punctuation must not end in a
             * command group (the synthesizer reports a phoneme error);
             * markers cut off here are reported after its audio */
            save2 = *last;
            *last = 0;
            {
                Narr st;
                memset(&st, 0, sizeof st);
                st.m = this;
                st.v = v;
                st.bufId = b->id;
                st.gen = b->gen;
                st.ev = seg->ev;
                st.vals = vals;
                st.cur = evbase;
                st.end = evbase + nmark;
                if (st.end > seg->nev) st.end = seg->nev;
                if (speech) {
                    Str text = { NULL, 0, 0 };
                    GetSettings(&s);
                    st.gain = VolumeGain(s.volume);
                    ConfigureVoice(v, &s);
                    StrAdd(&text, prefix.p, prefix.n);
                    StrAdd(&text, p, -1);
                    if (text.p) {
                        sv_set_trim(v, 1);
                        sv_set_skip_errors(v, 1);
                        sv_set_mark_callback(v, OnMark, &st);
                        sv_narrate(v, text.p, OnAudio, &st);
                        sv_set_mark_callback(v, NULL, NULL);
                    }
                    free(text.p);
                } else {
                    GetSettings(&s);
                    st.gain = VolumeGain(s.volume);
                }
                /* markers that did not come back (a skipped sentence,
                 * or no speech at all) */
                if (!st.stopped && !Stale(b->gen))
                    while (st.cur < st.end) HandleEvent(&st, &seg->ev[st.cur++]);
                free(st.marks);
                evbase = st.end;
            }
            *last = save2;
            /* \Eng\ commands stay in force for the rest of the segment */
            {
                char *r = p;
                while ((r = strchr(r, '{')) != NULL) {
                    char *e = strchr(r, '}');
                    if (!e) break;
                    if (strncmp(r + 1, "user ", 5) && !(r[1] >= '0' && r[1] <= '9')) {
                        StrAdd(&prefix, r, (long)(e - r + 1));
                        StrAddC(&prefix, ' ');
                    }
                    r = e + 1;
                }
            }
            *q = save;
            p = q;
        }
        /* events after the last marker the translator wrote */
        if (!Stale(b->gen) && evbase < seg->nev) {
            Narr st;
            memset(&st, 0, sizeof st);
            st.m = this; st.v = v; st.bufId = b->id; st.gen = b->gen;
            st.ev = seg->ev; st.vals = vals;
            for (i = evbase; i < seg->nev; i++) HandleEvent(&st, &seg->ev[i]);
        }
        free(prefix.p);
        free(ph);
        free(vals);
    }
    /* cut short by a reset: the setting tags not reached yet still
     * apply, or a buffer like "\RmS=1\x\RmS=0\" leaves the mode
     * spelling (or with a changed rate...) for every later buffer */
    if (seg) {
        DWORD chg = 0;
        Action *a;
        for (; seg; seg = seg->next)
            for (a = seg->actions; a; a = a->next)
                ApplyTagToSettings(a->name, a->arg, NULL, &chg);
        if (chg) UpdateSettings(NULL, chg);
    }
    FreeSegs(segs);
    PushEvent(b->id, b->gen, OUT_DONE, 0, 0);
}

DWORD WINAPI CMode::WorkerThunk(LPVOID p)
{
    return ((CMode *)p)->Worker();
}

DWORD CMode::Worker(void)
{
    SvVoice *v = sv_open();
    EnterCriticalSection(&m_cs);
    m_wvoice = v;
    LeaveCriticalSection(&m_cs);
    for (;;) {
        InBuf *b;
        EnterCriticalSection(&m_cs);
        if (m_quit) { LeaveCriticalSection(&m_cs); break; }
        b = m_inHead;
        if (b) {
            m_inHead = b->next;
            if (!m_inHead) m_inTail = NULL;
            m_workerBusy = TRUE;
        }
        LeaveCriticalSection(&m_cs);
        if (!b) {
            WaitForSingleObject(m_evWake, INFINITE);
            continue;
        }
        if (!Stale(b->gen)) {
            if (v) ProcessBuffer(v, b);
            else PushEvent(b->id, b->gen, OUT_DONE, 0, 0);
        }
        free(b->text);
        free(b->byteofs);
        free(b);
        EnterCriticalSection(&m_cs);
        m_workerBusy = FALSE;
        LeaveCriticalSection(&m_cs);
        PostData();
    }
    EnterCriticalSection(&m_cs);
    m_wvoice = NULL;
    LeaveCriticalSection(&m_cs);
    if (v) sv_close(v);
    return 0;
}
