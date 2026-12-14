/*
 * svsapi5.h - SAPI 5 engine for SVTTS: shared declarations.
 *
 * SAPI calls ISpTTSEngine::Speak on its own thread and waits for it, so
 * the engine needs no thread or window of its own.
 */
#ifndef SVSAPI5_H
#define SVSAPI5_H

#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include "sapi.h"
#include "sapiddk.h"
#include "sperror.h"
#include "../common/svdlg.h"

extern "C" {
#include "../../src/svtts.h"
}

EXTERN_C const CLSID CLSID_SVTTS5Engine;
EXTERN_C const CLSID CLSID_SVTTS5SettingsUI;

#define SV_NUM_VOICES SV_PERSONALITY_COUNT

/* dllmain.cpp */
extern HINSTANCE g_hInst;
void ObjectCreated(void);
void ObjectDestroyed(void);

/* voices.cpp */
typedef struct {
    const char *name;        /* personality name ("Male", ...) */
    const char *gender;      /* token attributes */
    const char *age;
    SvVoiceInfo info;        /* preset, filled by VoicesInit */
    int rate, pitch, f0range;
} SvVoiceDesc;

extern SvVoiceDesc g_voices[SV_NUM_VOICES];

void VoicesInit(void);
/* "Male" and "SVTTS_Male" (the token's registry key) */
void VoiceDisplayName(int n, char *out, int size);
void VoiceKeyName(int n, char *out, int size);

class CEngineFactory : public IClassFactory {
    LONG m_cRef;
public:
    BOOL m_ui;                       /* makes CSettingsUI, not CEngine */
    CEngineFactory(BOOL ui = FALSE) : m_cRef(1), m_ui(ui) {}
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);
    STDMETHODIMP CreateInstance(LPUNKNOWN, REFIID, LPVOID *);
    STDMETHODIMP LockServer(BOOL);
};

class CEngine : public ISpTTSEngine, public ISpObjectWithToken {
    LONG m_cRef;
    ISpObjectToken *m_pToken;
    int m_personality;
public:
    CEngine();
    ~CEngine();
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);

    /* ISpTTSEngine */
    STDMETHODIMP Speak(DWORD dwSpeakFlags, REFGUID rguidFormatId,
                       const WAVEFORMATEX *pWaveFormatEx,
                       const SPVTEXTFRAG *pTextFragList, ISpTTSEngineSite *pOutputSite);
    STDMETHODIMP GetOutputFormat(const GUID *pTargetFmtId, const WAVEFORMATEX *pTargetWaveFormatEx,
                                 GUID *pOutputFormatId, WAVEFORMATEX **ppCoMemOutputWaveFormatEx);

    /* ISpObjectWithToken */
    STDMETHODIMP SetObjectToken(ISpObjectToken *pToken);
    STDMETHODIMP GetObjectToken(ISpObjectToken **ppToken);
};

class CSettingsUI : public ISpTokenUI {
    LONG m_cRef;
public:
    CSettingsUI();
    ~CSettingsUI();
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);
    STDMETHODIMP IsUISupported(const WCHAR *pszTypeOfUI, void *pvExtraData, ULONG cbExtraData,
                               IUnknown *punkObject, BOOL *pfSupported);
    STDMETHODIMP DisplayUI(HWND hwndParent, const WCHAR *pszTitle, const WCHAR *pszTypeOfUI,
                           void *pvExtraData, ULONG cbExtraData, ISpObjectToken *pToken,
                           IUnknown *punkObject);
};

/* settings.cpp: HKCU\Software\SVTTS\SAPI5\Voices\SVTTS_<name>; unset
 * values fall back to the personality's preset */
#define SV_SETTINGS_KEY "Software\\SVTTS\\SAPI5\\Voices"
void LoadVoiceSettings(int personality, SvDlgSettings *s);
BOOL SaveVoiceSettings(const SvDlgSettings *s);
/* the token's Personality value, else its key name SVTTS_<name>; -1 if neither */
int  TokenPersonality(ISpObjectToken *pToken);

/* synth.cpp */
HRESULT SvSpeak(const SvDlgSettings *set, DWORD flags, const SPVTEXTFRAG *frags,
                ISpTTSEngineSite *site);
/* text -> phonemes as Speak prepares plain text (the dialog's Test) */
char *SvTextPhonemes(const WCHAR *text, int spell);

/* phones.cpp: SAPI phone IDs -> SoftVoice phonemes (malloc'd, NULL on failure) */
char *PhonesToSv(const SPPHONEID *ids);
/* length of the SoftVoice phoneme at p (1 or 2, 0 if none); also its SAPI
 * phone ID and viseme (0 if none) and whether it is a stressable vowel */
int SvPhonemeAt(const char *p, int *sapi, int *viseme, int *vowel);

#endif
