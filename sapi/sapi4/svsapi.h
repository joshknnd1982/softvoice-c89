/*
 * svsapi.h - SAPI 4 engine for SVTTS: shared declarations.
 *
 * Threading: the mode is an apartment object.  Every call into the audio
 * destination and every notification to the application happens on the
 * thread that selected the mode (through a hidden message window).  A
 * worker thread runs the synthesizer and hands audio and events to that
 * thread through a locked queue.
 */
#ifndef SVSAPI_H
#define SVSAPI_H

#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <objerror.h>
#include <speech.h>

extern "C" {
#include "../../src/svtts.h"
}

DEFINE_GUID(CLSID_SVTTSEngine,
0xdd970609, 0x136a, 0x494a, 0x95, 0x31, 0x51, 0xa1, 0xe0, 0xd5, 0xf0, 0x47);

/* mode n (personality n) is {CD147DEE-1790-4E48-9C9D-16E82E2800nn} */
extern const GUID SVMODE_BASE;

#define SV_NUM_MODES   SV_PERSONALITY_COUNT
#define SV_ENGINE_NAME "SVTTS"           /* registry value name */

/* ---------------------------------------------------------------- */
/* globals (dllmain.cpp)                                             */

extern HINSTANCE g_hInst;
extern LONG      g_cObjects;
extern LONG      g_cLocks;

void ObjectCreated(void);
void ObjectDestroyed(void);

/* ---------------------------------------------------------------- */
/* voice table (voices.cpp)                                          */

typedef struct {
    const char *name;        /* personality name ("Male", ...) */
    WORD  gender;            /* GENDER_* */
    WORD  age;               /* TTSAGE_* */
    const char *style;
    SvVoiceInfo info;        /* preset, filled by VoicesInit */
    int   rate, pitch, f0range, f0style, voicing;
    int   vfactor, perturb, tract, glottal, avbias, ahbias, afbias;
} SvModeDesc;

extern SvModeDesc g_modes[SV_NUM_MODES];

void VoicesInit(void);
void ModeGuid(int n, GUID *g);
int  ModeFromGuid(REFGUID g);                /* -1 if not one of ours */
void ModeInfoFill(int n, TTSMODEINFOW *mi);
void ModeInfoToA(const TTSMODEINFOW *w, TTSMODEINFOA *a);

/* ---------------------------------------------------------------- */
/* class factory and enumerator                                      */

class CEngineFactory : public IClassFactory {
    LONG m_cRef;
public:
    CEngineFactory() : m_cRef(1) {}
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);
    STDMETHODIMP CreateInstance(LPUNKNOWN, REFIID, LPVOID *);
    STDMETHODIMP LockServer(BOOL);
};

class CEngineEnum : public ITTSEnumW, public ITTSEnumA {
    LONG  m_cRef;
    DWORD m_pos;
public:
    CEngineEnum(DWORD pos = 0);
    ~CEngineEnum();
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);
    /* ITTSEnumW / ITTSEnumA (Skip and Reset are shared) */
    STDMETHODIMP Next(ULONG, PTTSMODEINFOW, ULONG *);
    STDMETHODIMP Next(ULONG, PTTSMODEINFOA, ULONG *);
    STDMETHODIMP Skip(ULONG);
    STDMETHODIMP Reset(void);
    STDMETHODIMP Clone(ITTSEnumW **);
    STDMETHODIMP Clone(ITTSEnumA **);
    STDMETHODIMP Select(GUID, PITTSCENTRALW *, LPUNKNOWN);
    STDMETHODIMP Select(GUID, PITTSCENTRALA *, LPUNKNOWN);
};

/* ---------------------------------------------------------------- */
/* voice settings (what the attributes and tags change)              */

typedef struct {
    int   personality;       /* SV_PERSONALITY_*, the voice being used */
    int   rate;              /* words per minute, 20..500 */
    int   pitch;             /* Hz, 10..2000 */
    DWORD volume;            /* SAPI volume: low word left, high word right */
    int   f0range;           /* pitch range, percent of normal */
    int   f0style;           /* intonation contour, SV_F0STYLE_* */
    int   voicing;           /* SV_VOICING_* */
    int   wordmode;          /* \RmW\: pause after every word */
    int   spell;             /* \RmS\: spell words letter by letter */
    int   prosody;           /* \Pro\: 0 = monotone */
    /* set only by the settings dialog (and reset with the voice) */
    int   vfactor;           /* vowel length, % of normal */
    int   perturb;           /* pitch perturbation */
    int   tract;             /* vocal tract, SV_GENDER_* */
    int   glottal;           /* glottal source, SV_GLOTTAL_* */
    int   avbias, ahbias, afbias;   /* voicing, aspiration, frication bias, dB */
} SvSettingsT;

/* the settings of personality p as a mode starts with it (voices.cpp) */
void SettingsDefaults(int p, SvSettingsT *s);

/* ---------------------------------------------------------------- */
/* engine internals                                                  */

class CMode;

/* app-side record of one TextData buffer */
struct BufRec {
    DWORD id;
    PITTSBUFNOTIFYSINK sink;          /* AddRef'd, may be NULL */
    BOOL started;
    BufRec *next;
};

/* app-side record of a bookmark passed to the audio destination */
struct PendingMark {
    DWORD id;                         /* id given to IAudioDest::BookMark */
    int   kind;                       /* EV_MARK or EV_WORD */
    DWORD value;
    PITTSBUFNOTIFYSINK sink;          /* AddRef'd */
    PendingMark *next;
};

/* registered ITTSNotifySink(2)W/A */
struct NotifyRec {
    DWORD key;
    LPUNKNOWN sink;
    BOOL wide;                        /* W or A interface (same layout for what we call) */
    NotifyRec *next;
};

/* text waiting for the worker */
struct InBuf {
    DWORD id;
    DWORD gen;
    WCHAR *text;                      /* NUL terminated */
    DWORD *byteofs;                   /* byte offset of each character (A text), or NULL */
    DWORD flags;                      /* TTSDATAFLAG_TAGGED */
    VOICECHARSET charset;
    InBuf *next;
};

/* output of the worker, consumed on the app thread */
enum { OUT_PCM, OUT_EVENT, OUT_DONE };
enum { EV_WORD = 1, EV_MARK, EV_PAUSE, EV_VOLUME, EV_ENG };

struct OutItem {
    int   type;
    DWORD bufId;
    DWORD gen;
    int   kind;                       /* OUT_EVENT: EV_WORD / EV_MARK */
    DWORD value;
    BYTE *data;                       /* OUT_PCM */
    DWORD len, pos, cap;
    OutItem *next;
};

/* audio destination notification sink (embedded in CMode) */
class CAudioNotify : public IAudioDestNotifySink {
public:
    CMode *m_pMode;
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);
    STDMETHODIMP AudioStop(WORD);
    STDMETHODIMP AudioStart(void);
    STDMETHODIMP FreeSpace(DWORD, BOOL);
    STDMETHODIMP BookMark(DWORD, BOOL);
};

/* ITTSCentralA (its TextData/Phoneme have the same C++ signature as the
 * W versions, so it needs an object of its own) */
class CCentralA : public ITTSCentralA {
public:
    CMode *m_pMode;
    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);
    STDMETHODIMP Inject(PCSTR);
    STDMETHODIMP ModeGet(PTTSMODEINFOA);
    STDMETHODIMP Phoneme(VOICECHARSET, DWORD, SDATA, PSDATA);
    STDMETHODIMP PosnGet(PQWORD);
    STDMETHODIMP TextData(VOICECHARSET, DWORD, SDATA, PVOID, IID);
    STDMETHODIMP ToFileTime(PQWORD, FILETIME *);
    STDMETHODIMP AudioPause(void);
    STDMETHODIMP AudioResume(void);
    STDMETHODIMP AudioReset(void);
    STDMETHODIMP Register(PVOID, IID, DWORD *);
    STDMETHODIMP UnRegister(DWORD);
};

class CMode : public ITTSCentralW,
              public ITTSAttributesW, public ITTSAttributesA,
              public IAttributesW, public IAttributesA,
              public ITTSDialogsW, public ITTSDialogsA {
    friend class CAudioNotify;
    friend class CCentralA;
public:
    CMode(int mode);
    ~CMode();
    HRESULT Init(LPUNKNOWN pAudio);

    STDMETHODIMP QueryInterface(REFIID, LPVOID *);
    STDMETHODIMP_(ULONG) AddRef(void);
    STDMETHODIMP_(ULONG) Release(void);

    /* ITTSCentralW */
    STDMETHODIMP Inject(PCWSTR);
    STDMETHODIMP ModeGet(PTTSMODEINFOW);
    STDMETHODIMP Phoneme(VOICECHARSET, DWORD, SDATA, PSDATA);
    STDMETHODIMP PosnGet(PQWORD);
    STDMETHODIMP TextData(VOICECHARSET, DWORD, SDATA, PVOID, IID);
    STDMETHODIMP ToFileTime(PQWORD, FILETIME *);
    STDMETHODIMP AudioPause(void);
    STDMETHODIMP AudioResume(void);
    STDMETHODIMP AudioReset(void);
    STDMETHODIMP Register(PVOID, IID, DWORD *);
    STDMETHODIMP UnRegister(DWORD);

    /* ITTSAttributesW and ITTSAttributesA (identical signatures) */
    STDMETHODIMP PitchGet(WORD *);
    STDMETHODIMP PitchSet(WORD);
    STDMETHODIMP RealTimeGet(DWORD *);
    STDMETHODIMP RealTimeSet(DWORD);
    STDMETHODIMP SpeedGet(DWORD *);
    STDMETHODIMP SpeedSet(DWORD);
    STDMETHODIMP VolumeGet(DWORD *);
    STDMETHODIMP VolumeSet(DWORD);

    /* IAttributesW / IAttributesA */
    STDMETHODIMP DWORDGet(DWORD, DWORD *);
    STDMETHODIMP DWORDSet(DWORD, DWORD);
    STDMETHODIMP StringGet(DWORD, PWSTR, DWORD, DWORD *);
    STDMETHODIMP StringGet(DWORD, PSTR, DWORD, DWORD *);
    STDMETHODIMP StringSet(DWORD, PCWSTR);
    STDMETHODIMP StringSet(DWORD, PCSTR);
    STDMETHODIMP MemoryGet(DWORD, PVOID *, DWORD *);
    STDMETHODIMP MemorySet(DWORD, PVOID, DWORD);

    /* ITTSDialogsW / ITTSDialogsA */
    STDMETHODIMP AboutDlg(HWND, PCWSTR);
    STDMETHODIMP AboutDlg(HWND, PCSTR);
    STDMETHODIMP LexiconDlg(HWND, PCWSTR);
    STDMETHODIMP LexiconDlg(HWND, PCSTR);
    STDMETHODIMP GeneralDlg(HWND, PCWSTR);
    STDMETHODIMP GeneralDlg(HWND, PCSTR);
    STDMETHODIMP TranslateDlg(HWND, PCWSTR);
    STDMETHODIMP TranslateDlg(HWND, PCSTR);

    /* dialog.cpp: the General dialog (voice settings and a test) */
    HRESULT GeneralDialog(HWND parent, const char *title);

    LRESULT OnMessage(UINT msg, WPARAM wp, LPARAM lp);

    static DWORD WINAPI WorkerThunk(LPVOID p);

private:
    LONG m_cRef;
    int  m_mode;                        /* personality of the selected mode */
    TTSMODEINFOW m_info;
    CCentralA    m_centralA;
    CAudioNotify m_notify;

    LPUNKNOWN   m_pAudioUnk;
    PIAUDIO     m_pAudio;
    PIAUDIODEST m_pDest;
    BOOL        m_passed;               /* notify sink handed to the audio object */
    int         m_bytesPerSample;       /* 2 (16-bit) or 1 (8-bit) output */
    HWND        m_hwnd;

    /* shared with the worker, under m_cs */
    CRITICAL_SECTION m_cs;
    SvSettingsT m_set;
    DWORD       m_realtime;
    DWORD       m_gen;                  /* bumped by AudioReset */
    InBuf      *m_inHead, *m_inTail;
    OutItem    *m_outHead, *m_outTail;
    DWORD       m_outBytes;
    BOOL        m_workerBusy;
    BOOL        m_quit;
    SvVoice    *m_wvoice;               /* worker's synthesizer (for sv_abort) */
    HANDLE      m_evWake;
    HANDLE      m_thread;
    int         m_threadPriority;
    DWORD       m_sinkFlags;
    LONG        m_posted;               /* WM_SV_DATA is pending */

    /* app thread only */
    DWORD        m_nextBufId;
    BufRec      *m_bufs;
    PendingMark *m_marks;
    DWORD        m_nextMarkId;
    NotifyRec   *m_sinks;
    DWORD        m_nextKey;
    BOOL         m_claimed, m_paused;
    BOOL         m_inSend, m_resend;
    OutItem     *m_trash;               /* freed when m_inSend ends */

    /* mode.cpp */
    HRESULT QueueText(const WCHAR *text, DWORD *byteofs, DWORD flags,
                      VOICECHARSET cs, PITTSBUFNOTIFYSINK sink);
    HRESULT InjectTags(const WCHAR *text);
    HRESULT PhonemeConvert(DWORD flags, const WCHAR *text, BOOL wide, PSDATA out);
    void SendAudioIfCan(void);
    void ResetQueues(void);
    void NotifyAttrib(DWORD attr);
    void NotifyAudio(BOOL start, QWORD t);
    BufRec *FindBuf(DWORD id);
    void FreeItems(OutItem *p);
    void PostData(void);
    void SetSettingsDefaults(int personality, SvSettingsT *s);

    /* synth.cpp (worker thread) */
    DWORD Worker(void);
    void  ProcessBuffer(SvVoice *v, InBuf *b);
public:
    BOOL  Stale(DWORD gen);
    void  PushItem(OutItem *it);
    void  PushPcm(DWORD bufId, DWORD gen, const unsigned char *pcm, long n, DWORD gain);
    void  PushSilence(DWORD bufId, DWORD gen, DWORD ms);
    void  PushEvent(DWORD bufId, DWORD gen, int type, int kind, DWORD value);
    void  WaitForSpace(DWORD gen);
    void  ApplyTagToSettings(const char *name, const char *arg, SvSettingsT *s, DWORD *changed);
    void  GetSettings(SvSettingsT *s);
    void  UpdateSettings(const SvSettingsT *s, DWORD changed);
    /* dialog.cpp: Apply / OK of the General dialog */
    void  ApplyDialogSettings(const SvSettingsT *o, const SvSettingsT *n);
};

/* window messages of the hidden window */
#define WM_SV_DATA     (WM_APP + 1)     /* worker produced output */
#define WM_SV_ATTRIB   (WM_APP + 2)     /* wParam = TTSNSAC_* */
#define WM_SV_ASTART   (WM_APP + 3)
#define WM_SV_ASTOP    (WM_APP + 4)     /* wParam = reason */

/* "changed" bits for UpdateSettings / NotifyAttrib */
#define CHG_PITCH   0x01
#define CHG_SPEED   0x02
#define CHG_VOLUME  0x04
#define CHG_VOICE   0x08
#define CHG_OTHER   0x10

/* synth.cpp */
void TagApply(const char *name, const char *arg, int basePersonality, SvSettingsT *s, DWORD *changed);
int  TagIsSetting(const char *name);
int  VoiceMatch(const char *arg, int current);
char *SvCleanText(const WCHAR *text, BOOL tagged);
char *SvTranslate(const char *tin, const long *offs, const int *vals, int n, BOOL spell);

/* small helpers */
int   ClampInt(long v, long lo, long hi);
DWORD VolumeGain(DWORD vol);            /* 0..65535 */

#endif
