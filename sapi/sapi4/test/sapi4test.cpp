/*
 * sapi4test.cpp - exercises svtts4.dll through its SAPI 4 interfaces
 * without registering it (the DLL is loaded directly).
 *
 *   sapi4test [-dll path] [-mode n] [-play] [-ansi] [-o out.wav] [-reset ms]
 *             [-pause ms] [-phon] [-list] [-multi] [-phonetic] [-release ms]
 *             [-after "text"] [-dlg] [-f textfile | "text"]
 *
 * -dlg opens ITTSDialogs::GeneralDlg, prints the attributes it leaves, then speaks
 *
 * Without -play the audio goes to a WAV file through the SAPI file audio
 * destination (CLSID_AudioDestFile).  Every notification is printed.
 */
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <initguid.h>
#include <objerror.h>
#include <stdio.h>
#include <stdlib.h>
#include <speech.h>

DEFINE_GUID(CLSID_SVTTSEngine,
0xdd970609, 0x136a, 0x494a, 0x95, 0x31, 0x51, 0xa1, 0xe0, 0xd5, 0xf0, 0x47);

static DWORD g_t0;
static int g_done, g_started, g_marks, g_words, g_astop, g_astart;
static const WCHAR *g_text;
static BOOL g_ansi;
static const char *g_atext;

static void Log(const char *fmt, ...)
{
    va_list ap;
    printf("[%5lu] ", GetTickCount() - g_t0);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

class CBufSink : public ITTSBufNotifySink {
public:
    LONG m_ref;
    CBufSink() : m_ref(1) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **pp)
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITTSBufNotifySink)) {
            *pp = this; AddRef(); return S_OK;
        }
        *pp = NULL; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return ++m_ref; }
    STDMETHODIMP_(ULONG) Release() { return --m_ref; }
    STDMETHODIMP TextDataDone(QWORD t, DWORD f)
    {
        Log("TextDataDone  t=%I64u flags=%lu", t, f);
        g_done++;
        return S_OK;
    }
    STDMETHODIMP TextDataStarted(QWORD t) { Log("TextDataStarted t=%I64u", t); g_started++; return S_OK; }
    STDMETHODIMP BookMark(QWORD t, DWORD n) { Log("BookMark %lu  t=%I64u", n, t); g_marks++; return S_OK; }
    STDMETHODIMP WordPosition(QWORD t, DWORD off)
    {
        char w[40];
        int i = 0;
        if (g_ansi) {
            while (g_atext[off + i] && g_atext[off + i] != ' ' && i < 39) { w[i] = g_atext[off + i]; i++; }
        } else {
            const WCHAR *p = (const WCHAR *)((const char *)g_text + off);
            while (p[i] && p[i] != ' ' && i < 39) { w[i] = (char)p[i]; i++; }
        }
        w[i] = 0;
        Log("WordPosition %3lu \"%s\"  t=%I64u", off, w, t);
        g_words++;
        return S_OK;
    }
};

class CNotifySink : public ITTSNotifySinkW {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **pp)
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITTSNotifySinkW)) {
            *pp = this; return S_OK;
        }
        *pp = NULL; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP AttribChanged(DWORD a) { Log("AttribChanged %lu", a); return S_OK; }
    STDMETHODIMP AudioStart(QWORD t) { Log("AudioStart t=%I64u", t); g_astart++; return S_OK; }
    STDMETHODIMP AudioStop(QWORD t) { Log("AudioStop  t=%I64u", t); g_astop++; return S_OK; }
    STDMETHODIMP Visual(QWORD, WCHAR, WCHAR, DWORD, PTTSMOUTH) { return S_OK; }
};

static void Pump(DWORD ms, int *until, int want)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((long)(end - GetTickCount()) > 0) {
        if (until && *until >= want) break;
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
    }
}

static long WavDataBytes(const char *path, WAVEFORMATEX *wf)
{
    FILE *f = fopen(path, "rb");
    unsigned char h[12];
    long data = -1;
    if (!f) return -1;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4)) {
        for (;;) {
            unsigned char c[8];
            long n;
            if (fread(c, 1, 8, f) != 8) break;
            n = c[4] | (c[5] << 8) | (c[6] << 16) | ((long)c[7] << 24);
            if (!memcmp(c, "fmt ", 4)) {
                memset(wf, 0, sizeof *wf);
                fread(wf, 1, n < (long)sizeof *wf ? n : sizeof *wf, f);
                if (n > (long)sizeof *wf) fseek(f, n - sizeof *wf, SEEK_CUR);
            } else if (!memcmp(c, "data", 4)) { data = n; break; }
            else fseek(f, (n + 1) & ~1, SEEK_CUR);
        }
    }
    fclose(f);
    return data;
}

int main(int argc, char **argv)
{
    const char *dll = "..\\svtts4.dll", *out = "sapi4test.wav";
    const char *text = "\\Mrk=100\\Hello world. \\Spd=220\\This is \\Mrk=200\\the SVTTS "
                       "engine, speaking \\Pau=400\\ through SAPI 4. \\Rst\\\\Vce=Speaker=Old Woman\\"
                       "And now a different voice, at \\Vol=20000\\ lower volume.";
    int mode = 0, play = 0, i, resetms = 0, pausems = 0, list = 0, phon = 0;
    int multi = 0, phonetic = 0, releasems = 0, dlg = 0;
    const char *after = NULL;
    HMODULE h;
    HRESULT (STDAPICALLTYPE *getco)(REFCLSID, REFIID, LPVOID *);
    IClassFactory *cf = NULL;
    ITTSEnumW *en = NULL;
    ITTSCentralW *tts = NULL;
    ITTSCentralA *ttsa = NULL;
    ITTSAttributesW *attr = NULL;
    IAttributesW *iattr = NULL;
    IUnknown *audio = NULL;
    IAudioFile *afile = NULL;
    TTSMODEINFOW mi;
    ULONG got;
    HRESULT hr;
    CBufSink bsink;
    CNotifySink nsink;
    DWORD key;
    WCHAR *wtext;
    SDATA sd;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-dll") && i + 1 < argc) dll = argv[++i];
        else if (!strcmp(argv[i], "-mode") && i + 1 < argc) mode = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "-reset") && i + 1 < argc) resetms = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-after") && i + 1 < argc) after = argv[++i];
        else if (!strcmp(argv[i], "-pause") && i + 1 < argc) pausems = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-play")) play = 1;
        else if (!strcmp(argv[i], "-ansi")) g_ansi = TRUE;
        else if (!strcmp(argv[i], "-list")) list = 1;
        else if (!strcmp(argv[i], "-phon")) phon = 1;
        else if (!strcmp(argv[i], "-multi")) multi = 1;
        else if (!strcmp(argv[i], "-dlg")) dlg = 1;
        else if (!strcmp(argv[i], "-phonetic")) phonetic = 1;
        else if (!strcmp(argv[i], "-release") && i + 1 < argc) releasems = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) {    /* text from a file */
            FILE *f = fopen(argv[++i], "rb");
            static char buf[65536];
            size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
            if (f) fclose(f);
            while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) n--;
            buf[n] = 0;
            text = buf;
        }
        else text = argv[i];
    }
    g_t0 = GetTickCount();
    CoInitialize(NULL);

    h = LoadLibraryA(dll);
    if (!h) { printf("cannot load %s\n", dll); return 1; }
    *(FARPROC *)&getco = GetProcAddress(h, "DllGetClassObject");
    hr = getco(CLSID_SVTTSEngine, IID_IClassFactory, (void **)&cf);
    if (FAILED(hr)) { printf("DllGetClassObject %08lx\n", hr); return 1; }
    hr = cf->CreateInstance(NULL, IID_ITTSEnumW, (void **)&en);
    if (FAILED(hr)) { printf("CreateInstance %08lx\n", hr); return 1; }

    if (list) {
        while (en->Next(1, &mi, &got) == S_OK && got == 1)
            printf("  %-24ls speaker=%-14ls gender=%u age=%u style=%ls\n", mi.szModeName,
                   mi.szSpeaker, mi.wGender, mi.wAge, mi.szStyle);
        en->Reset();
    }
    en->Skip(mode);
    if (en->Next(1, &mi, &got) != S_OK) { printf("no mode %d\n", mode); return 1; }
    Log("mode: %ls", mi.szModeName);

    if (play) {
        hr = CoCreateInstance(CLSID_MMAudioDest, NULL, CLSCTX_ALL, IID_IUnknown, (void **)&audio);
    } else {
        WCHAR w[MAX_PATH];
        hr = CoCreateInstance(CLSID_AudioDestFile, NULL, CLSCTX_ALL, IID_IAudioFile, (void **)&afile);
        if (SUCCEEDED(hr)) {
            MultiByteToWideChar(CP_ACP, 0, out, -1, w, MAX_PATH);
            DeleteFileA(out);
            hr = afile->Set(w, 1);
            if (FAILED(hr)) printf("IAudioFile::Set %08lx\n", hr);
            afile->QueryInterface(IID_IUnknown, (void **)&audio);
        }
    }
    if (FAILED(hr) || !audio) { printf("audio object %08lx\n", hr); return 1; }

    hr = en->Select(mi.gModeID, &tts, audio);
    if (FAILED(hr)) { printf("Select %08lx\n", hr); return 1; }
    tts->QueryInterface(IID_ITTSAttributesW, (void **)&attr);
    tts->QueryInterface(IID_IAttributesW, (void **)&iattr);
    tts->QueryInterface(IID_ITTSCentralA, (void **)&ttsa);
    tts->Register(&nsink, IID_ITTSNotifySinkW, &key);
    if (dlg) {
        ITTSDialogsW *dw = NULL;
        tts->QueryInterface(IID_ITTSDialogsW, (void **)&dw);
        if (dw) {
            hr = dw->GeneralDlg(NULL, NULL);
            Log("GeneralDlg %08lx", hr);
            dw->Release();
        }
        if (attr) {
            WORD p; DWORD s, v;
            attr->PitchGet(&p); attr->SpeedGet(&s); attr->VolumeGet(&v);
            Log("after dialog: pitch %u Hz, speed %lu wpm, volume %08lx", p, s, v);
        }
    }

    if (attr) {
        WORD p; DWORD s, v;
        attr->PitchGet(&p); attr->SpeedGet(&s); attr->VolumeGet(&v);
        Log("attributes: pitch %u Hz, speed %lu wpm, volume %08lx", p, s, v);
    }
    if (iattr) {
        DWORD a, b, c;
        iattr->DWORDGet(TTSATTR_SPEEDRELATIVE, &a);
        iattr->DWORDGet(TTSATTR_PITCHMIN, &b);
        iattr->DWORDGet(TTSATTR_PITCHMAX, &c);
        Log("IAttributes: speed relative %08lx, pitch %lu..%lu", a, b, c);
    }
    if (phon) {
        SDATA in, ph;
        in.pData = (void *)L"Hello world, I have 123 apples.";
        in.dwSize = (wcslen((WCHAR *)in.pData) + 1) * 2;
        hr = tts->Phoneme(CHARSET_ENGINEPHONETIC, 0, in, &ph);
        Log("Phoneme W %08lx: %ls", hr, SUCCEEDED(hr) ? (WCHAR *)ph.pData : L"");
        if (SUCCEEDED(hr)) CoTaskMemFree(ph.pData);
        in.pData = (void *)"Good \\Mrk=3\\morning.";
        in.dwSize = 21;
        hr = ttsa->Phoneme(CHARSET_ENGINEPHONETIC, TTSDATAFLAG_TAGGED, in, &ph);
        Log("Phoneme A %08lx: %s", hr, SUCCEEDED(hr) ? (char *)ph.pData : "");
        if (SUCCEEDED(hr)) CoTaskMemFree(ph.pData);
    }

    i = MultiByteToWideChar(CP_ACP, 0, text, -1, NULL, 0);
    wtext = (WCHAR *)malloc(i * sizeof(WCHAR));
    MultiByteToWideChar(CP_ACP, 0, text, -1, wtext, i);
    g_text = wtext;
    g_atext = text;
    if (g_ansi) {
        sd.pData = (void *)text;
        sd.dwSize = strlen(text) + 1;
        hr = ttsa->TextData(CHARSET_TEXT, TTSDATAFLAG_TAGGED, sd, &bsink, IID_ITTSBufNotifySink);
    } else {
        sd.pData = wtext;
        sd.dwSize = i * sizeof(WCHAR);
        hr = tts->TextData(CHARSET_TEXT, TTSDATAFLAG_TAGGED, sd, &bsink, IID_ITTSBufNotifySink);
    }
    Log("TextData %08lx: %s", hr, text);

    if (multi) {
        /* two more buffers behind the first, an injected tag, a reset,
         * then the engine must still work */
        SDATA d2;
        static const WCHAR b2[] = L"Second buffer, \\Mrk=2\\with a mark.";
        static const WCHAR b3[] = L"Third buffer.";
        d2.pData = (void *)b2; d2.dwSize = sizeof b2;
        Log("TextData 2 %08lx", tts->TextData(CHARSET_TEXT, TTSDATAFLAG_TAGGED, d2, &bsink, IID_ITTSBufNotifySink));
        d2.pData = (void *)b3; d2.dwSize = sizeof b3;
        Log("TextData 3 %08lx", tts->TextData(CHARSET_TEXT, 0, d2, &bsink, IID_ITTSBufNotifySink));
        Pump(800, NULL, 0);
        Log("Inject %08lx", tts->Inject(L"\\Spd=300\\\\Mrk=77\\"));
        Pump(2500, NULL, 0);
        Log("AudioReset %08lx", tts->AudioReset());
        Pump(300, NULL, 0);
        d2.pData = (void *)L"\\Mrk=9\\After the reset."; d2.dwSize = 48;
        Log("TextData 4 %08lx", tts->TextData(CHARSET_TEXT, TTSDATAFLAG_TAGGED, d2, &bsink, IID_ITTSBufNotifySink));
        Pump(15000, &g_done, 4);
    }
    if (phonetic) {
        SDATA d2;
        static const WCHAR ph[] = L"/HEH5LOW \\Mrk=1\\WER5LD. {rate 80}DHIHS IHZ FOW5NIYMZ.";
        d2.pData = (void *)ph; d2.dwSize = sizeof ph;
        Log("TextData phonemes %08lx", tts->TextData(CHARSET_ENGINEPHONETIC, TTSDATAFLAG_TAGGED, d2, &bsink, IID_ITTSBufNotifySink));
        Pump(15000, &g_done, 2);
    }
    if (releasems) {
        Pump(releasems, NULL, 0);
        Log("releasing the engine while it speaks");
        tts->UnRegister(key);
        if (attr) attr->Release();
        if (iattr) iattr->Release();
        if (ttsa) ttsa->Release();
        Log("Release -> %lu", tts->Release());
        audio->Release();
        if (afile) afile->Release();
        en->Release();
        cf->Release();
        Log("remaining sink refs: %ld, DllCanUnloadNow %08lx", bsink.m_ref - 1,
            ((HRESULT (STDAPICALLTYPE *)(void))GetProcAddress(h, "DllCanUnloadNow"))());
        return 0;
    }
    if (pausems) {
        Pump(pausems, NULL, 0);
        Log("AudioPause %08lx", tts->AudioPause());
        Pump(1500, NULL, 0);
        Log("AudioResume %08lx", tts->AudioResume());
    }
    if (resetms) {
        Pump(resetms, NULL, 0);
        Log("AudioReset %08lx", tts->AudioReset());
    }
    if (after) {
        /* a second buffer: settings left over from the first show here */
        static WCHAR wa[4096];
        SDATA d2;
        Pump(300, NULL, 0);
        g_done = 0;
        MultiByteToWideChar(CP_ACP, 0, after, -1, wa, 4096);
        d2.pData = wa;
        d2.dwSize = (lstrlenW(wa) + 1) * sizeof(WCHAR);
        Log("TextData after %08lx: %s", tts->TextData(CHARSET_TEXT, TTSDATAFLAG_TAGGED, d2,
            &bsink, IID_ITTSBufNotifySink), after);
    }
    Pump(60000, &g_done, 1);
    if (play) Pump(30000, &g_astop, 1);
    else Pump(500, NULL, 0);

    Log("summary: started=%d done=%d bookmarks=%d words=%d audiostart=%d audiostop=%d",
        g_started, g_done, g_marks, g_words, g_astart, g_astop);

    tts->UnRegister(key);
    if (attr) attr->Release();
    if (iattr) iattr->Release();
    if (ttsa) ttsa->Release();
    tts->Release();
    if (afile) { afile->Flush(); afile->Release(); }
    audio->Release();
    en->Release();
    cf->Release();
    Log("remaining sink refs: %ld", bsink.m_ref - 1);
    if (!play) {
        WAVEFORMATEX wf;
        long n = WavDataBytes(out, &wf);
        if (n >= 0)
            Log("%s: %ld Hz %d-bit, %ld bytes = %.2f s", out, wf.nSamplesPerSec, wf.wBitsPerSample,
                n, (double)n / wf.nAvgBytesPerSec);
        else Log("%s: no WAV data", out);
    }
    CoUninitialize();
    return 0;
}
