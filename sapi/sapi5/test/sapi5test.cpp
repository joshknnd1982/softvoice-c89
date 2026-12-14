/*
 * sapi5test.cpp - drives svtts5.dll.
 *
 * Direct mode (default): loads ..\svtts5.dll without registration and
 * calls ISpTTSEngine::Speak itself, with its own ISpTTSEngineSite (audio
 * to a WAV file, every event printed) and a small parser for the SAPI XML
 * tags the engine sees as fragment states.  Actions can be scripted at
 * byte offsets of the output to test skipping, aborting and rate/volume
 * changes.
 *
 * SAPI mode (-sapi): speaks through ISpVoice with the registered SVTTS
 * voices (regsvr32 svtts5.dll first), so SAPI's own XML parser, format
 * converter and event queue are used.
 *
 *   sapi5test [options] [text]
 *     -voice n        personality 0..19 (SAPI mode: voice "<name>")
 *     -dll path       direct mode: the engine DLL (default ..\svtts5.dll, or
 *                     ..\x64\svtts5.dll for the 64-bit sapi5test64.exe,
 *                     ..\ia64\svtts5.dll for the Itanium sapi5testia64.exe)
 *     -o file.wav     output (default sapi5test.wav)
 *     -f file         text from a file (UTF-8 or ANSI)
 *     -punc           SPF_NLP_SPEAK_PUNC
 *     -noxml          SPF_IS_NOT_XML (direct mode: the text is one fragment)
 *     -phones         ask for phoneme and viseme events
 *     -quiet          do not print word/phoneme events
 *     -skip B N       at output byte B, skip N sentences
 *     -abort B        at output byte B, abort
 *     -rate B R       at output byte B, set the rate to R (-10..10)
 *     -volume B V     at output byte B, set the volume to V (0..100)
 *     -baserate R, -basevolume V
 *     -sapi           use SAPI
 *     -play           use SAPI, to the speakers
 *     -list           SAPI mode: list the SVTTS voice tokens
 *     -phoneids       check the engine's phone IDs against SAPI's converter
 *     -dlg            open the voice's settings dialog first (direct: ISpTokenUI;
 *                     SAPI mode: ISpObjectToken::DisplayUI)
 *     -hkcu           SAPI mode with the per-user test voices of hkcu.bat, even
 *                     when the voices are also registered for the machine
 */
#define _WIN32_WINNT 0x0400     /* CoInitializeEx */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sapi.h"
#include "../sapiddk.h"
#include "../sperror.h"
#include <wchar.h>

static const GUID kWaveFmt =
{ 0xc31adbae, 0x527f, 0x4ff5, { 0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c } };
static const CLSID kEngineClsid =
{ 0xff529b01, 0x2f30, 0x4f27, { 0xbd, 0x90, 0xf2, 0xb8, 0xf2, 0x82, 0x65, 0xad } };

static const CLSID kSettingsClsid =
{ 0x322458cc, 0x7e13, 0x4a79, { 0x9c, 0x63, 0x6d, 0x26, 0x8f, 0xc9, 0xb8, 0xc2 } };
static int g_dlg, g_hkcu;
/* direct mode: the engine DLL of the same architecture as this program */
#if defined(_M_IA64)
static const char *g_dll = "..\\ia64\\svtts5.dll";
#elif defined(_WIN64)
static const char *g_dll = "..\\x64\\svtts5.dll";
#else
static const char *g_dll = "..\\svtts5.dll";
#endif

static const char *const kNames[20] = {
    "Male", "Female", "Large Male", "Child", "Giant Male", "Mellow Female",
    "Mellow Male", "Crisp Male", "The Fly", "Robotoid", "Martian", "Colossus",
    "Fast Fred", "Old Woman", "Munchkin", "Troll", "Nerd", "Milktoast", "Tipsy",
    "Choir Boy"
};

/* the engine's phone table (phones.cpp), for <pron sym> in direct mode */
static const char *const kPhones[] = {
    NULL, "-", "!", "&", ",", ".", "?", "_", "1", "2",
    "aa", "ae", "ah", "ao", "aw", "ax", "ay", "b", "ch", "d",
    "dh", "eh", "er", "ey", "f", "g", "h", "ih", "iy", "jh",
    "k", "l", "m", "n", "ng", "ow", "oy", "p", "r", "s",
    "sh", "t", "th", "uh", "uw", "v", "w", "y", "z", "zh"
};
#define NPHONES (int)(sizeof kPhones / sizeof kPhones[0])

#define SV_RATE_BYTES 22050.0

static const WCHAR *g_text;
static int g_quiet;

/* ---------------------------------------------------------------- */
/* WAV output                                                        */

/* the header of a 16-bit mono WAV file with n bytes of samples */
static void WavHeader(FILE *f, DWORD n, DWORD rate)
{
    DWORD v;
    WORD w;
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f); v = 36 + n; fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f);
    w = 1; fwrite(&w, 2, 1, f); w = 1; fwrite(&w, 2, 1, f);
    fwrite(&rate, 4, 1, f); v = rate * 2; fwrite(&v, 4, 1, f);
    w = 2; fwrite(&w, 2, 1, f); w = 16; fwrite(&w, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f);
}

/* ---------------------------------------------------------------- */
/* event printing                                                    */

static void PrintText(ULONG pos, ULONG len)
{
    ULONG i, n = (ULONG)wcslen(g_text);
    putchar('"');
    for (i = pos; i < pos + len && i < n; i++) {
        WCHAR c = g_text[i];
        putchar(c < 0x80 && c >= 0x20 ? (char)c : '?');
    }
    putchar('"');
}

static void PrintEvent(const SPEVENT *e)
{
    double ms = (double)(LONGLONG)e->ullAudioStreamOffset / (SV_RATE_BYTES) * 1000.0;
    switch (e->eEventId) {
    case SPEI_WORD_BOUNDARY:
        if (g_quiet) return;
        printf("%8.1f ms  word      %3lu+%-3lu ", ms, (ULONG)e->lParam, (ULONG)e->wParam);
        PrintText((ULONG)e->lParam, (ULONG)e->wParam);
        break;
    case SPEI_SENTENCE_BOUNDARY:
        printf("%8.1f ms  sentence  %3lu+%-3lu ", ms, (ULONG)e->lParam, (ULONG)e->wParam);
        PrintText((ULONG)e->lParam, (ULONG)e->wParam);
        break;
    case SPEI_TTS_BOOKMARK:
        printf("%8.1f ms  bookmark  \"%ls\" (%ld)", ms,
               e->elParamType == SPET_LPARAM_IS_STRING ? (const WCHAR *)e->lParam : L"?",
               (long)e->wParam);
        break;
    case SPEI_PHONEME: {
        int ph = LOWORD(e->lParam), nx = LOWORD(e->wParam);
        if (g_quiet) return;
        printf("%8.1f ms  phoneme   %-2s %3u ms next %-2s%s%s", ms,
               ph < NPHONES && kPhones[ph] ? kPhones[ph] : "?", HIWORD(e->wParam),
               nx < NPHONES && kPhones[nx] ? kPhones[nx] : "?",
               HIWORD(e->lParam) & SPVFEATURE_STRESSED ? " stressed" : "",
               HIWORD(e->lParam) & SPVFEATURE_EMPHASIS ? " emphasis" : "");
        break;
    }
    case SPEI_VISEME:
        if (g_quiet) return;
        printf("%8.1f ms  viseme    %2u %3u ms next %2u", ms, LOWORD(e->lParam),
               HIWORD(e->wParam), LOWORD(e->wParam));
        break;
    case SPEI_START_INPUT_STREAM: printf("%8.1f ms  start", ms); break;
    case SPEI_END_INPUT_STREAM:   printf("%8.1f ms  end", ms); break;
    case SPEI_VOICE_CHANGE:       printf("%8.1f ms  voice change", ms); break;
    default: printf("%8.1f ms  event %d", ms, e->eEventId); break;
    }
    putchar('\n');
}

/* ---------------------------------------------------------------- */
/* direct mode: our own site                                         */

typedef struct { ULONGLONG at; int type; long n; int done; } Act;   /* type: SPVES_* */

class Site : public ISpTTSEngineSite {
public:
    FILE *wav;              /* audio goes here (may be NULL) */
    DWORD n;
    ULONGLONG interest;
    Act acts[16];
    int nacts;
    long rate;
    USHORT volume;
    DWORD pending;          /* SPVES_* raised and not yet collected */
    long skipN;
    int events;

    Site() : wav(NULL), n(0), interest(0), nacts(0), rate(0), volume(100),
             pending(0), skipN(0), events(0) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **pp)
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ISpTTSEngineSite)) ||
            IsEqualIID(riid, __uuidof(ISpEventSink))) { *pp = this; return S_OK; }
        *pp = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP AddEvents(const SPEVENT *e, ULONG c)
    {
        ULONG i;
        for (i = 0; i < c; i++) {
            if (e[i].ullAudioStreamOffset < n)
                printf("*** event before the audio already written (%lu < %lu)\n",
                       (ULONG)e[i].ullAudioStreamOffset, n);
            events++;
            PrintEvent(&e[i]);
        }
        return S_OK;
    }
    STDMETHODIMP GetEventInterest(ULONGLONG *p) { *p = interest; return S_OK; }
    STDMETHODIMP_(DWORD) GetActions()
    {
        int i;
        for (i = 0; i < nacts; i++) {
            Act *a = &acts[i];
            if (a->done || n < a->at) continue;
            a->done = 1;
            if (a->type == SPVES_RATE) { rate = a->n; printf("--- rate %ld\n", rate); }
            if (a->type == SPVES_VOLUME) { volume = (USHORT)a->n; printf("--- volume %ld\n", a->n); }
            if (a->type == SPVES_SKIP) { skipN = a->n; printf("--- skip %ld\n", skipN); }
            if (a->type == SPVES_ABORT) printf("--- abort\n");
            pending |= a->type;
        }
        return pending;
    }
    STDMETHODIMP Write(const void *p, ULONG cb, ULONG *written)
    {
        if (pending & SPVES_ABORT) printf("*** write after abort\n");
        if (wav) fwrite(p, 1, cb, wav);
        n += cb;
        if (written) *written = cb;
        return S_OK;
    }
    STDMETHODIMP GetRate(long *p) { *p = rate; pending &= ~SPVES_RATE; return S_OK; }
    STDMETHODIMP GetVolume(USHORT *p) { *p = volume; pending &= ~SPVES_VOLUME; return S_OK; }
    STDMETHODIMP GetSkipInfo(SPVSKIPTYPE *t, long *c) { *t = SPVST_SENTENCE; *c = skipN; return S_OK; }
    STDMETHODIMP CompleteSkip(long c)
    {
        printf("--- skipped %ld\n", c);
        pending &= ~SPVES_SKIP;
        return S_OK;
    }
};

/* a voice token that only knows its personality */
class Token : public ISpObjectToken {
public:
    DWORD personality;
    Token(DWORD p) : personality(p) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **pp)
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ISpObjectToken)) ||
            IsEqualIID(riid, __uuidof(ISpDataKey))) { *pp = this; return S_OK; }
        *pp = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP SetData(LPCWSTR, ULONG, const BYTE *) { return E_NOTIMPL; }
    STDMETHODIMP GetData(LPCWSTR, ULONG *, BYTE *) { return SPERR_NOT_FOUND; }
    STDMETHODIMP SetStringValue(LPCWSTR, LPCWSTR) { return E_NOTIMPL; }
    STDMETHODIMP GetStringValue(LPCWSTR, LPWSTR *) { return SPERR_NOT_FOUND; }
    STDMETHODIMP SetDWORD(LPCWSTR, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP GetDWORD(LPCWSTR name, DWORD *p)
    {
        if (!wcscmp(name, L"Personality")) { *p = personality; return S_OK; }
        return SPERR_NOT_FOUND;
    }
    STDMETHODIMP OpenKey(LPCWSTR, ISpDataKey **) { return SPERR_NOT_FOUND; }
    STDMETHODIMP CreateKey(LPCWSTR, ISpDataKey **) { return E_NOTIMPL; }
    STDMETHODIMP DeleteKey(LPCWSTR) { return E_NOTIMPL; }
    STDMETHODIMP DeleteValue(LPCWSTR) { return E_NOTIMPL; }
    STDMETHODIMP EnumKeys(ULONG, LPWSTR *) { return SPERR_NO_MORE_ITEMS; }
    STDMETHODIMP EnumValues(ULONG, LPWSTR *) { return SPERR_NO_MORE_ITEMS; }
    STDMETHODIMP SetId(LPCWSTR, LPCWSTR, BOOL) { return E_NOTIMPL; }
    STDMETHODIMP GetId(LPWSTR *) { return E_NOTIMPL; }
    STDMETHODIMP GetCategory(ISpObjectTokenCategory **) { return E_NOTIMPL; }
    STDMETHODIMP CreateInstance(IUnknown *, DWORD, REFIID, void **) { return E_NOTIMPL; }
    STDMETHODIMP GetStorageFileName(REFCLSID, LPCWSTR, LPCWSTR, ULONG, LPWSTR *) { return E_NOTIMPL; }
    STDMETHODIMP RemoveStorageFileName(REFCLSID, LPCWSTR, BOOL) { return E_NOTIMPL; }
    STDMETHODIMP Remove(const CLSID *) { return E_NOTIMPL; }
    STDMETHODIMP IsUISupported(LPCWSTR, void *, ULONG, IUnknown *, BOOL *p) { *p = FALSE; return S_OK; }
    STDMETHODIMP DisplayUI(HWND, LPCWSTR, LPCWSTR, void *, ULONG, IUnknown *) { return E_NOTIMPL; }
    STDMETHODIMP MatchesAttributes(LPCWSTR, BOOL *p) { *p = FALSE; return S_OK; }
};

/* ---------------------------------------------------------------- */
/* direct mode: a small SAPI XML subset -> fragments                 */

#define MAXFRAG 512
static SPVTEXTFRAG g_frags[MAXFRAG];
static int g_nfrags;
static WCHAR g_attr[MAXFRAG][128];
static SPPHONEID g_phones[MAXFRAG][64];

static int Attr(const WCHAR *tag, int len, const WCHAR *name, WCHAR *out, int n)
{
    int nl = (int)wcslen(name), i;
    for (i = 0; i + nl < len; i++) {
        if (!wcsncmp(tag + i, name, nl) && tag[i + nl] == '=' && (i == 0 || tag[i - 1] == ' ')) {
            const WCHAR *p = tag + i + nl + 1;
            WCHAR q = *p == '"' || *p == '\'' ? *p++ : ' ';
            int k = 0;
            while (p < tag + len && *p != q && *p != '/' && k < n - 1) out[k++] = *p++;
            out[k] = 0;
            return 1;
        }
    }
    return 0;
}

static int ParsePhones(const WCHAR *sym, SPPHONEID *ids, int max)
{
    int n = 0;
    while (*sym && n < max - 1) {
        char t[8];
        int k = 0, i;
        while (*sym == ' ') sym++;
        while (*sym && *sym != ' ' && k < 7) t[k++] = (char)*sym++;
        t[k] = 0;
        if (!k) break;
        for (i = 1; i < NPHONES; i++)
            if (!strcmp(kPhones[i], t)) { ids[n++] = (SPPHONEID)i; break; }
        if (i == NPHONES) printf("unknown phone \"%s\"\n", t);
    }
    ids[n] = 0;
    return n;
}

static SPVTEXTFRAG *AddFrag(const SPVSTATE *st, SPVACTIONS a, const WCHAR *t, ULONG len, ULONG off)
{
    SPVTEXTFRAG *f;
    if (g_nfrags == MAXFRAG) return NULL;
    f = &g_frags[g_nfrags];
    memset(f, 0, sizeof *f);
    f->State = *st;
    f->State.eAction = a;
    f->pTextStart = t;
    f->ulTextLen = len;
    f->ulTextSrcOffset = off;
    if (g_nfrags) g_frags[g_nfrags - 1].pNext = f;
    g_nfrags++;
    return f;
}

static void BuildFrags(const WCHAR *text)
{
    SPVSTATE stack[32];
    int sp = 0;
    const WCHAR *p = text, *run = text;
    memset(&stack[0], 0, sizeof stack[0]);
    stack[0].Volume = 100;
    stack[0].LangID = 0x409;
    for (;;) {
        if (*p == '<' || !*p) {
            if (p > run) AddFrag(&stack[sp], stack[sp].eAction, run, (ULONG)(p - run), (ULONG)(run - text));
            if (!*p) break;
            {
                const WCHAR *e = wcschr(p, '>');
                int len, close, self;
                WCHAR name[32], v[128];
                int k = 0;
                const WCHAR *q;
                if (!e) break;
                len = (int)(e - p - 1);
                q = p + 1;
                close = *q == '/';
                if (close) q++;
                while (q < e && *q != ' ' && *q != '/' && k < 31) name[k++] = towlower(*q++);
                name[k] = 0;
                self = e[-1] == '/';
                if (close) {
                    if (sp > 0) sp--;
                } else if (!wcscmp(name, L"bookmark")) {
                    if (Attr(p + 1, len, L"mark", g_attr[g_nfrags], 128))
                        AddFrag(&stack[sp], SPVA_Bookmark, g_attr[g_nfrags],
                                (ULONG)wcslen(g_attr[g_nfrags]), (ULONG)(p - text));
                } else if (!wcscmp(name, L"silence")) {
                    SPVSTATE s = stack[sp];
                    if (Attr(p + 1, len, L"msec", v, 128)) s.SilenceMSecs = _wtol(v);
                    AddFrag(&s, SPVA_Silence, NULL, 0, (ULONG)(p - text));
                } else if (sp < 31) {
                    SPVSTATE s = stack[sp];
                    if (!wcscmp(name, L"rate")) {
                        if (Attr(p + 1, len, L"absspeed", v, 128)) s.RateAdj = _wtol(v);
                        if (Attr(p + 1, len, L"speed", v, 128)) s.RateAdj += _wtol(v);
                    } else if (!wcscmp(name, L"pitch")) {
                        if (Attr(p + 1, len, L"absmiddle", v, 128)) s.PitchAdj.MiddleAdj = _wtol(v);
                        if (Attr(p + 1, len, L"middle", v, 128)) s.PitchAdj.MiddleAdj += _wtol(v);
                        if (Attr(p + 1, len, L"absrange", v, 128)) s.PitchAdj.RangeAdj = _wtol(v);
                        if (Attr(p + 1, len, L"range", v, 128)) s.PitchAdj.RangeAdj += _wtol(v);
                    } else if (!wcscmp(name, L"volume")) {
                        if (Attr(p + 1, len, L"level", v, 128)) s.Volume = _wtol(v) * s.Volume / 100;
                    } else if (!wcscmp(name, L"emph")) {
                        s.EmphAdj = 1;
                    } else if (!wcscmp(name, L"spell")) {
                        s.eAction = SPVA_SpellOut;
                    } else if (!wcscmp(name, L"pron")) {
                        if (Attr(p + 1, len, L"sym", v, 128)) {
                            ParsePhones(v, g_phones[g_nfrags], 64);
                            s.pPhoneIds = g_phones[g_nfrags];
                            s.eAction = SPVA_Pronounce;
                        }
                        if (self) AddFrag(&s, SPVA_Pronounce, NULL, 0, (ULONG)(p - text));
                    }
                    if (!self) stack[++sp] = s;
                }
                p = e + 1;
                run = p;
                continue;
            }
        }
        p++;
    }
}

static int RunDirect(const WCHAR *text, int voice, DWORD flags, Site *site, const char *out)
{
    typedef HRESULT (STDAPICALLTYPE *GCO)(REFCLSID, REFIID, void **);
    HMODULE h = LoadLibraryA(g_dll);
    GCO gco;
    IClassFactory *cf = NULL;
    ISpTTSEngine *eng = NULL;
    ISpObjectWithToken *wt = NULL;
    Token tok((DWORD)voice);
    GUID fmt;
    WAVEFORMATEX *wfx = NULL;
    HRESULT hr;
    DWORD t0;

    if (!h) { printf("cannot load %s (error %lu)\n", g_dll, GetLastError()); return 1; }
    gco = (GCO)GetProcAddress(h, "DllGetClassObject");
    if (g_dlg) {                /* the voice's EngineProperties UI first */
        ISpTokenUI *ui = NULL;
        BOOL ok = FALSE;
        hr = gco(kSettingsClsid, IID_IClassFactory, (void **)&cf);
        if (SUCCEEDED(hr)) {
            hr = cf->CreateInstance(NULL, __uuidof(ISpTokenUI), (void **)&ui);
            cf->Release();
        }
        if (FAILED(hr) || !ui) { printf("settings UI: %08lx\n", hr); return 1; }
        hr = ui->IsUISupported(SPDUI_EngineProperties, NULL, 0, NULL, &ok);
        printf("IsUISupported: %08lx, %d\n", hr, ok);
        hr = ui->DisplayUI(NULL, NULL, SPDUI_EngineProperties, NULL, 0, &tok, NULL);
        printf("DisplayUI: %08lx\n", hr);
        ui->Release();
    }
    hr = gco(kEngineClsid, IID_IClassFactory, (void **)&cf);
    if (FAILED(hr)) { printf("DllGetClassObject: %08lx\n", hr); return 1; }
    hr = cf->CreateInstance(NULL, __uuidof(ISpTTSEngine), (void **)&eng);
    cf->Release();
    if (FAILED(hr)) { printf("CreateInstance: %08lx\n", hr); return 1; }
    if (SUCCEEDED(eng->QueryInterface(__uuidof(ISpObjectWithToken), (void **)&wt))) {
        hr = wt->SetObjectToken(&tok);
        if (FAILED(hr)) printf("SetObjectToken: %08lx\n", hr);
        wt->Release();
    }
    hr = eng->GetOutputFormat(&kWaveFmt, NULL, &fmt, &wfx);
    if (FAILED(hr) || !wfx) { printf("GetOutputFormat: %08lx\n", hr); return 1; }
    printf("voice %d (%s), format %lu Hz %u-bit %u ch\n", voice, kNames[voice],
           wfx->nSamplesPerSec, wfx->wBitsPerSample, wfx->nChannels);

    site->wav = fopen(out, "wb");
    if (site->wav) WavHeader(site->wav, 0, wfx->nSamplesPerSec);
    else printf("cannot write %s\n", out);
    if (flags & SPF_IS_XML) BuildFrags(text);
    else {
        SPVSTATE s;
        memset(&s, 0, sizeof s);
        s.Volume = 100;
        AddFrag(&s, SPVA_Speak, text, (ULONG)wcslen(text), 0);
    }
    t0 = GetTickCount();
    hr = eng->Speak(flags, fmt, wfx, g_nfrags ? g_frags : NULL, site);
    printf("Speak: %08lx, %lu bytes (%.2f s) in %lu ms, %d events\n", hr, site->n,
           site->n / SV_RATE_BYTES, GetTickCount() - t0, site->events);
    if (site->wav) { WavHeader(site->wav, site->n, wfx->nSamplesPerSec); fclose(site->wav); }
    CoTaskMemFree(wfx);
    eng->Release();
    return FAILED(hr);
}

/* ---------------------------------------------------------------- */
/* SAPI mode                                                         */

/* a WAV file as SAPI output stream */
class WavOut : public ISpStreamFormat {
    LONG m_ref;
    WAVEFORMATEX m_fmt;
public:
    FILE *f;
    DWORD n;
    WavOut(const char *path, const WAVEFORMATEX *fmt) : m_ref(1), n(0)
    {
        m_fmt = *fmt;
        f = fopen(path, "wb");
        if (f) WavHeader(f, 0, fmt->nSamplesPerSec);
    }
    void Finish() { if (f) { WavHeader(f, n, m_fmt.nSamplesPerSec); fclose(f); f = NULL; } }
    STDMETHODIMP QueryInterface(REFIID riid, void **pp)
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IStream) ||
            IsEqualIID(riid, IID_ISequentialStream) || IsEqualIID(riid, __uuidof(ISpStreamFormat))) {
            *pp = (ISpStreamFormat *)this;
            AddRef();
            return S_OK;
        }
        *pp = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&m_ref); }
    STDMETHODIMP_(ULONG) Release()
    {
        LONG r = InterlockedDecrement(&m_ref);
        if (!r) { Finish(); delete this; }
        return r;
    }
    STDMETHODIMP Read(void *, ULONG, ULONG *) { return E_NOTIMPL; }
    STDMETHODIMP Write(const void *p, ULONG cb, ULONG *w)
    {
        if (f) fwrite(p, 1, cb, f);
        n += cb;
        if (w) *w = cb;
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER d, DWORD origin, ULARGE_INTEGER *pos)
    {
        if (d.QuadPart != 0 || origin == STREAM_SEEK_SET) {
            if (origin != STREAM_SEEK_SET || d.QuadPart != (LONGLONG)n) return E_NOTIMPL;
        }
        if (pos) pos->QuadPart = n;
        return S_OK;
    }
    STDMETHODIMP SetSize(ULARGE_INTEGER) { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) { return S_OK; }
    STDMETHODIMP Revert() { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *s, DWORD)
    {
        memset(s, 0, sizeof *s);
        s->type = STGTY_STREAM;
        s->cbSize.QuadPart = n;
        return S_OK;
    }
    STDMETHODIMP Clone(IStream **) { return E_NOTIMPL; }
    STDMETHODIMP GetFormat(GUID *id, WAVEFORMATEX **pp)
    {
        *id = kWaveFmt;
        *pp = (WAVEFORMATEX *)CoTaskMemAlloc(sizeof m_fmt);
        if (!*pp) return E_OUTOFMEMORY;
        **pp = m_fmt;
        return S_OK;
    }
};

static ISpObjectToken *FindVoice(int voice, int list)
{
    ISpObjectTokenCategory *cat = NULL;
    IEnumSpObjectTokens *en = NULL;
    ISpObjectToken *tok = NULL, *found = NULL;
    WCHAR want[64];
    swprintf(want, L"%hs", kNames[voice]);
    if (FAILED(CoCreateInstance(__uuidof(SpObjectTokenCategory), NULL, CLSCTX_ALL,
                                __uuidof(ISpObjectTokenCategory), (void **)&cat)))
        return NULL;
    if (!g_hkcu && SUCCEEDED(cat->SetId(SPCAT_VOICES, FALSE)) &&
        SUCCEEDED(cat->EnumTokens(L"Vendor=SVTTS", NULL, &en))) {
        while (en->Next(1, &tok, NULL) == S_OK) {
            WCHAR *name = NULL, *id = NULL;
            tok->GetStringValue(NULL, &name);
            tok->GetId(&id);
            if (list) printf("%ls  (%ls)\n", name ? name : L"?", id ? id : L"?");
            if (!found && name && !wcscmp(name, want)) { found = tok; tok->AddRef(); }
            CoTaskMemFree(name);
            CoTaskMemFree(id);
            tok->Release();
        }
        en->Release();
    }
    cat->Release();
    if (!found && !list) {
        /* a per-user test registration (hkcu.bat): SAPI does not list
         * those, but opens them by ID */
        WCHAR id[256], key[64];
        const char *s = kNames[voice];
        int k = 0;
        for (; *s; s++) if (*s != ' ') key[k++] = *s;
        key[k] = 0;
        swprintf(id, L"HKEY_CURRENT_USER\\Software\\Microsoft\\Speech\\Voices\\Tokens\\SVTTS_%ls", key);
        if (SUCCEEDED(CoCreateInstance(__uuidof(SpObjectToken), NULL, CLSCTX_ALL,
                                       __uuidof(ISpObjectToken), (void **)&found))) {
            if (FAILED(found->SetId(NULL, id, FALSE))) { found->Release(); found = NULL; }
            else printf("using %ls\n", id);
        }
    }
    return found;
}

static int RunSapi(const WCHAR *text, int voice, DWORD flags, int play, const char *out,
                   int phones, int baserate, int basevolume, Act *acts, int nacts)
{
    ISpVoice *v = NULL;
    WavOut *wav = NULL;
    ISpObjectToken *tok;
    WAVEFORMATEX wfx;
    WCHAR wout[MAX_PATH];
    ULONGLONG interest = SPFEI(SPEI_START_INPUT_STREAM) | SPFEI(SPEI_END_INPUT_STREAM) |
                         SPFEI(SPEI_WORD_BOUNDARY) | SPFEI(SPEI_SENTENCE_BOUNDARY) |
                         SPFEI(SPEI_TTS_BOOKMARK) | SPFEI(SPEI_VOICE_CHANGE);
    HRESULT hr;
    SPEVENT e;
    ULONG got;
    int i, nev = 0;

    if (phones) interest |= SPFEI(SPEI_PHONEME) | SPFEI(SPEI_VISEME);
    tok = voice < 0 ? NULL : FindVoice(voice, 0);
    if (voice >= 0 && !tok) { printf("voice \"%s\" is not registered\n", kNames[voice]); return 1; }
    hr = CoCreateInstance(__uuidof(SpVoice), NULL, CLSCTX_ALL, __uuidof(ISpVoice), (void **)&v);
    if (FAILED(hr)) { printf("SpVoice: %08lx\n", hr); return 1; }
    if (g_dlg && tok) {         /* SAPI finds the dialog through the token's UI key */
        BOOL ok = FALSE;
        hr = tok->IsUISupported(SPDUI_EngineProperties, NULL, 0, NULL, &ok);
        printf("token IsUISupported: %08lx, %d\n", hr, ok);
        if (ok) printf("token DisplayUI: %08lx\n",
                       tok->DisplayUI(NULL, NULL, SPDUI_EngineProperties, NULL, 0, NULL));
    }
    hr = tok ? v->SetVoice(tok) : S_OK;
    if (tok) tok->Release();
    if (FAILED(hr)) { printf("SetVoice: %08lx\n", hr); return 1; }
    if (!play) {
        wfx.wFormatTag = WAVE_FORMAT_PCM; wfx.nChannels = 1; wfx.nSamplesPerSec = 11025;
        wfx.wBitsPerSample = 16; wfx.nBlockAlign = 2; wfx.nAvgBytesPerSec = 22050; wfx.cbSize = 0;
        /* not SpFileStream: SAPI gives the events to a stream that takes
         * them (ISpEventSink) instead of to the application */
        (void)wout;
        wav = new WavOut(out, &wfx);
        if (!wav->f) { printf("cannot write %s\n", out); return 1; }
        hr = v->SetOutput(wav, FALSE);
        if (FAILED(hr)) { printf("SetOutput: %08lx\n", hr); return 1; }
    }
    v->SetNotifyWin32Event();          /* events are queued for GetEvents */
    hr = v->SetInterest(interest, interest);
    if (FAILED(hr)) printf("SetInterest: %08lx\n", hr);
    v->SetRate(baserate);
    v->SetVolume((USHORT)basevolume);
    hr = v->Speak(text, flags | (nacts ? SPF_ASYNC : 0), NULL);
    if (FAILED(hr)) { printf("Speak: %08lx\n", hr); return 1; }
    /* scripted actions, by time (bytes of 11025 Hz 16-bit audio) */
    for (i = 0; i < nacts; i++) {
        DWORD ms = (DWORD)(acts[i].at * 1000 / 22050);
        /* by the clock: real time to the speakers, but a file is written
         * much faster than that */
        Sleep(play ? ms : ms / 50);
        if (acts[i].type == SPVES_SKIP) {
            ULONG sk = 0;
            hr = v->Skip(L"Sentence", acts[i].n, &sk);
            printf("--- Skip(%ld): %08lx, %lu skipped\n", acts[i].n, hr, sk);
        } else if (acts[i].type == SPVES_ABORT) {
            hr = v->Speak(NULL, SPF_PURGEBEFORESPEAK, NULL);
            printf("--- purge: %08lx\n", hr);
        } else if (acts[i].type == SPVES_RATE) {
            v->SetRate(acts[i].n);
            printf("--- rate %ld\n", acts[i].n);
        } else if (acts[i].type == SPVES_VOLUME) {
            v->SetVolume((USHORT)acts[i].n);
            printf("--- volume %ld\n", acts[i].n);
        }
    }
    hr = v->WaitUntilDone(INFINITE);
    {
        SPVOICESTATUS vs;
        v->GetStatus(&vs, NULL);
        printf("WaitUntilDone: %08lx, last result %08lx\n", hr, vs.hrLastResult);
    }
    for (;;) {
        got = 0;
        hr = v->GetEvents(1, &e, &got);
        if (!nev && !got) printf("GetEvents %08lx interest %08lx:%08lx\n", hr, (ULONG)(interest >> 32), (ULONG)interest);
        if (FAILED(hr)) printf("GetEvents: %08lx\n", hr);
        if (!got) break;
        PrintEvent(&e);
        if (e.elParamType == SPET_LPARAM_IS_STRING || e.elParamType == SPET_LPARAM_IS_POINTER)
            CoTaskMemFree((void *)e.lParam);
        else if (e.elParamType == SPET_LPARAM_IS_TOKEN || e.elParamType == SPET_LPARAM_IS_OBJECT)
            ((IUnknown *)e.lParam)->Release();
        nev++;
    }
    printf("%d events\n", nev);
    v->SetOutput(NULL, FALSE);
    if (wav) { wav->Finish(); wav->Release(); }
    v->Release();
    return 0;
}

/* the engine's phone IDs against SAPI's American English phone converter */
static int CheckPhoneIds(void)
{
    ISpObjectTokenCategory *cat = NULL;
    IEnumSpObjectTokens *en = NULL;
    ISpObjectToken *tok = NULL;
    ISpPhoneConverter *pc = NULL;
    int i, bad = 0;
    if (FAILED(CoCreateInstance(__uuidof(SpObjectTokenCategory), NULL, CLSCTX_ALL,
                                __uuidof(ISpObjectTokenCategory), (void **)&cat)) ||
        FAILED(cat->SetId(SPCAT_PHONECONVERTERS, FALSE)) ||
        FAILED(cat->EnumTokens(L"Language=409", NULL, &en)) ||
        en->Next(1, &tok, NULL) != S_OK ||
        FAILED(tok->CreateInstance(NULL, CLSCTX_ALL, __uuidof(ISpPhoneConverter), (void **)&pc))) {
        printf("no American English phone converter\n");
        return 1;
    }
    for (i = 1; i < NPHONES; i++) {
        WCHAR w[8];
        SPPHONEID id[8];
        MultiByteToWideChar(CP_ACP, 0, kPhones[i], -1, w, 8);
        if (FAILED(pc->PhoneToId(w, id)) || id[0] != i || id[1]) {
            printf("phone \"%s\": SAPI ID %d, engine %d\n", kPhones[i], id[0], i);
            bad++;
        }
    }
    printf("%d of %d phone IDs match\n", NPHONES - 1 - bad, NPHONES - 1);
    pc->Release(); tok->Release(); en->Release(); cat->Release();
    return bad != 0;
}

/* ---------------------------------------------------------------- */

static WCHAR *ReadFileText(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n;
    char *b;
    WCHAR *w;
    int k;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)malloc(n + 1);
    fread(b, 1, n, f);
    b[n] = 0;
    fclose(f);
    k = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, b, -1, NULL, 0);
    if (k > 0) {
        w = (WCHAR *)malloc(k * sizeof(WCHAR));
        MultiByteToWideChar(CP_UTF8, 0, b, -1, w, k);
    } else {
        k = MultiByteToWideChar(CP_ACP, 0, b, -1, NULL, 0);
        w = (WCHAR *)malloc(k * sizeof(WCHAR));
        MultiByteToWideChar(CP_ACP, 0, b, -1, w, k);
    }
    free(b);
    if (w[0] == 0xFEFF) memmove(w, w + 1, wcslen(w) * sizeof(WCHAR));
    return w;
}

static LONG WINAPI Crash(EXCEPTION_POINTERS *x)
{
    MEMORY_BASIC_INFORMATION mi;
    char mod[MAX_PATH] = "?";
    void *a = x->ExceptionRecord->ExceptionAddress;
    if (VirtualQuery(a, &mi, sizeof mi))
        GetModuleFileNameA((HMODULE)mi.AllocationBase, mod, sizeof mod);
    fflush(stdout);
    fprintf(stderr, "\n*** exception %08lx at %p = %s+%lx\n", x->ExceptionRecord->ExceptionCode, a, mod,
            (unsigned long)((char *)a - (char *)mi.AllocationBase));
    return EXCEPTION_EXECUTE_HANDLER;
}

int main(int argc, char **argv)
{
    SetUnhandledExceptionFilter(Crash);
    int voice = 0, sapi = 0, play = 0, list = 0, phones = 0, phoneids = 0, i, r;
    int baserate = 0, basevolume = 100;
    DWORD flags = SPF_IS_XML;
    const char *out = "sapi5test.wav";
    WCHAR *text = NULL;
    Site site;
    Act acts[16];
    int nacts = 0;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-voice") && i + 1 < argc) voice = atoi(argv[++i]) % 20;   /* -1: SAPI's default */
        else if (!strcmp(a, "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(a, "-f") && i + 1 < argc) {
            text = ReadFileText(argv[++i]);
            if (!text) { printf("cannot read %s\n", argv[i]); return 1; }
        }
        else if (!strcmp(a, "-punc")) flags |= SPF_NLP_SPEAK_PUNC;
        else if (!strcmp(a, "-noxml")) { flags &= ~SPF_IS_XML; flags |= SPF_IS_NOT_XML; }
        else if (!strcmp(a, "-phones")) phones = 1;
        else if (!strcmp(a, "-quiet")) g_quiet = 1;
        else if (!strcmp(a, "-sapi")) sapi = 1;
        else if (!strcmp(a, "-play")) play = sapi = 1;
        else if (!strcmp(a, "-list")) list = sapi = 1;
        else if (!strcmp(a, "-phoneids")) phoneids = 1;
        else if (!strcmp(a, "-dlg")) g_dlg = 1;
        else if (!strcmp(a, "-dll") && i + 1 < argc) g_dll = argv[++i];
        else if (!strcmp(a, "-hkcu")) g_hkcu = sapi = 1;
        else if (!strcmp(a, "-baserate") && i + 1 < argc) baserate = atoi(argv[++i]);
        else if (!strcmp(a, "-basevolume") && i + 1 < argc) basevolume = atoi(argv[++i]);
        else if ((!strcmp(a, "-skip") || !strcmp(a, "-rate") || !strcmp(a, "-volume")) &&
                 i + 2 < argc && nacts < 16) {
            acts[nacts].type = a[1] == 's' ? SPVES_SKIP : a[1] == 'r' ? SPVES_RATE : SPVES_VOLUME;
            acts[nacts].at = (ULONGLONG)atol(argv[i + 1]);
            acts[nacts].n = atol(argv[i + 2]);
            acts[nacts].done = 0;
            nacts++;
            i += 2;
        } else if (!strcmp(a, "-abort") && i + 1 < argc && nacts < 16) {
            acts[nacts].type = SPVES_ABORT;
            acts[nacts].at = (ULONGLONG)atol(argv[++i]);
            acts[nacts].n = 0;
            acts[nacts].done = 0;
            nacts++;
        } else if (a[0] == '-') {
            printf("unknown option %s\n", a);
            return 1;
        } else {
            int k = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0);
            text = (WCHAR *)malloc(k * sizeof(WCHAR));
            MultiByteToWideChar(CP_ACP, 0, a, -1, text, k);
        }
    }
    if (!text)
        text = L"Hello, this is <emph>SVTTS</emph> speaking through SAPI 5. "
               L"<bookmark mark=\"1\"/>Now <rate absspeed=\"5\">a little faster,</rate> "
               L"<pitch absmiddle=\"8\">higher,</pitch> <volume level=\"40\">quieter</volume>, "
               L"and <silence msec=\"500\"/> after a pause. "
               L"<spell>SAPI</spell> is spelled. I say <pron sym=\"h eh 1 l ow\">hello</pron>.";
    g_text = text;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (phoneids) {
        r = CheckPhoneIds();
    } else if (list) {
        FindVoice(0, 1);
        r = 0;
    } else if (sapi) {
        r = RunSapi(text, voice, flags, play, out, phones, baserate, basevolume, acts, nacts);
    } else {
        memcpy(site.acts, acts, sizeof acts);
        site.nacts = nacts;
        site.rate = baserate;
        site.volume = (USHORT)basevolume;
        if (phones) site.interest = SPFEI(SPEI_PHONEME) | SPFEI(SPEI_VISEME);
        site.interest |= SPFEI(SPEI_WORD_BOUNDARY) | SPFEI(SPEI_SENTENCE_BOUNDARY) |
                         SPFEI(SPEI_TTS_BOOKMARK);
        r = RunDirect(text, voice, flags, &site, out);
    }
    CoUninitialize();
    return r;
}
