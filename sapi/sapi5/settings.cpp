/*
 * settings.cpp - per-user, per-personality voice settings, edited with the
 * shared dialog (../common/svdlg.cpp) through ISpTokenUI EngineProperties.
 * They are the voice's base, scaled by the application's rate, pitch and
 * volume; Speak re-reads them on every call.
 */
#include "svsapi5.h"
#include <stddef.h>

static const struct { const char *name; int lo, hi; size_t off; } kValues[] = {
    { "Rate",       20,  500, offsetof(SvDlgSettings, rate) },
    { "Pitch",      10, 2000, offsetof(SvDlgSettings, pitch) },
    { "PitchRange",  0,  500, offsetof(SvDlgSettings, f0range) },
    { "Contour",     0, SV_F0STYLE_RANDOM, offsetof(SvDlgSettings, f0style) },
    { "Voicing",     0, SV_VOICING_WHISPERED, offsetof(SvDlgSettings, voicing) },
    { "Volume",      0,  100, offsetof(SvDlgSettings, volume) },
    { "WordMode",    0,    1, offsetof(SvDlgSettings, wordmode) },
    { "Spell",       0,    1, offsetof(SvDlgSettings, spell) },
    { "VowelLength", SVDLG_VFACTOR_MIN, SVDLG_VFACTOR_MAX, offsetof(SvDlgSettings, vfactor) },
    { "Perturbation", 0, SVDLG_PERTURB_MAX, offsetof(SvDlgSettings, perturb) },
    { "VocalTract",  0, SV_GENDER_GIANT, offsetof(SvDlgSettings, gender) },
    { "GlottalSource", 0, SV_GLOTTAL_COLOSSUS, offsetof(SvDlgSettings, glottal) },
    { "VoicingBias", SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, offsetof(SvDlgSettings, avbias) },
    { "AspirationBias", SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, offsetof(SvDlgSettings, ahbias) },
    { "FricationBias", SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, offsetof(SvDlgSettings, afbias) }
};
#define NVALUES (sizeof kValues / sizeof kValues[0])

static void SettingsKey(int personality, char *out)
{
    char name[64];
    VoiceKeyName(personality, name, sizeof name);
    wsprintfA(out, "%s\\%s", SV_SETTINGS_KEY, name);
}

void LoadVoiceSettings(int personality, SvDlgSettings *s)
{
    char key[256];
    HKEY k;
    size_t i;
    if (personality < 0 || personality >= SV_NUM_VOICES) personality = 0;
    SvDlgPreset(personality, s);
    SettingsKey(personality, key);
    if (RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    for (i = 0; i < NVALUES; i++) {
        DWORD v, type, len = sizeof v;
        if (RegQueryValueExA(k, kValues[i].name, NULL, &type, (BYTE *)&v, &len) == ERROR_SUCCESS &&
            type == REG_DWORD && len == sizeof v) {
            /* the biases are stored as signed DWORDs */
            long x = kValues[i].lo < 0 ? (long)(LONG)v : v > 0x7FFFFFFF ? 0x7FFFFFFF : (long)v;
            *(int *)((char *)s + kValues[i].off) =
                (int)(x < kValues[i].lo ? kValues[i].lo : x > kValues[i].hi ? kValues[i].hi : x);
        }
    }
    RegCloseKey(k);
}

BOOL SaveVoiceSettings(const SvDlgSettings *s)
{
    char key[256];
    SvDlgSettings def;
    HKEY k;
    size_t i;
    LONG r = ERROR_SUCCESS;

    SettingsKey(s->personality, key);
    SvDlgPreset(s->personality, &def);
    /* only what differs from the preset is stored */
    if (RegCreateKeyExA(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; i < NVALUES && r == ERROR_SUCCESS; i++) {
        DWORD v = (DWORD)*(const int *)((const char *)s + kValues[i].off);
        DWORD d = (DWORD)*(const int *)((const char *)&def + kValues[i].off);
        if (v != d) r = RegSetValueExA(k, kValues[i].name, 0, REG_DWORD, (const BYTE *)&v, sizeof v);
        else RegDeleteValueA(k, kValues[i].name);
    }
    RegCloseKey(k);
    if (!memcmp(s, &def, sizeof def)) RegDeleteKeyA(HKEY_CURRENT_USER, key);
    return r == ERROR_SUCCESS;
}

int TokenPersonality(ISpObjectToken *pToken)
{
    DWORD n = 0;
    WCHAR *id = NULL;
    int found = -1;
    if (!pToken) return -1;
    if (SUCCEEDED(pToken->GetDWORD(L"Personality", &n)) && n < SV_NUM_VOICES) return (int)n;
    if (SUCCEEDED(pToken->GetId(&id)) && id) {
        int i;
        char key[64], tail[256];
        const WCHAR *p = id, *q;
        for (q = id; *q; q++) if (*q == '\\') p = q + 1;
        WideCharToMultiByte(CP_ACP, 0, p, -1, tail, sizeof tail, NULL, NULL);
        for (i = 0; i < SV_NUM_VOICES; i++) {
            VoiceKeyName(i, key, sizeof key);
            if (!lstrcmpiA(key, tail)) { found = i; break; }
        }
        CoTaskMemFree(id);
    }
    return found;
}

/* ---------------------------------------------------------------- */
/* ISpTokenUI                                                        */

CSettingsUI::CSettingsUI() : m_cRef(1) { ObjectCreated(); }
CSettingsUI::~CSettingsUI() { ObjectDestroyed(); }

STDMETHODIMP CSettingsUI::QueryInterface(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ISpTokenUI))
        *ppv = (ISpTokenUI *)this;
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CSettingsUI::AddRef(void) { return InterlockedIncrement(&m_cRef); }

STDMETHODIMP_(ULONG) CSettingsUI::Release(void)
{
    LONG r = InterlockedDecrement(&m_cRef);
    if (!r) delete this;
    return r;
}

STDMETHODIMP CSettingsUI::IsUISupported(const WCHAR *type, void *extra, ULONG cbExtra,
                                        IUnknown *obj, BOOL *pf)
{
    (void)extra; (void)cbExtra; (void)obj;
    if (!pf) return E_POINTER;
    *pf = type && !lstrcmpiW(type, SPDUI_EngineProperties);
    return S_OK;
}

static BOOL ApplyCallback(void *ctx, const SvDlgSettings *s)
{
    (void)ctx;
    return SaveVoiceSettings(s);
}

STDMETHODIMP CSettingsUI::DisplayUI(HWND parent, const WCHAR *title, const WCHAR *type,
                                    void *extra, ULONG cbExtra, ISpObjectToken *pToken,
                                    IUnknown *obj)
{
    SvDlgParams p;
    char t[256];
    int n = -1, r;
    (void)extra; (void)cbExtra;

    if (!type || lstrcmpiW(type, SPDUI_EngineProperties)) return E_INVALIDARG;
    if (parent && !IsWindow(parent)) return E_INVALIDARG;
    n = TokenPersonality(pToken);
    if (n < 0 && obj) {             /* the engine object itself */
        ISpObjectWithToken *wt = NULL;
        ISpObjectToken *tok = NULL;
        if (SUCCEEDED(obj->QueryInterface(IID_ISpObjectWithToken, (void **)&wt))) {
            if (wt->GetObjectToken(&tok) == S_OK && tok) {
                n = TokenPersonality(tok);
                tok->Release();
            }
            wt->Release();
        }
    }
    if (n < 0) n = 0;

    memset(&p, 0, sizeof p);
    if (title && title[0]) {
        WideCharToMultiByte(CP_ACP, 0, title, -1, t, sizeof t, NULL, NULL);
        t[sizeof t - 1] = 0;
    } else {
        wsprintfA(t, "SVTTS %s Settings", g_voices[n].name);
    }
    p.title = t;
    p.note = "Applies to all programs using this voice, from the next text they "
             "speak.  A program's own rate, pitch and volume settings scale these values.";
    p.defaultPersonality = n;
    p.fixedVoice = 1;
    p.phonemes = SvTextPhonemes;
    p.apply = ApplyCallback;    /* Apply and OK save the settings */
    LoadVoiceSettings(n, &p.set);

    AddRef();
    r = SvSettingsDialog(g_hInst, parent, &p);
    Release();
    return r == -1 ? E_FAIL : S_OK;
}
