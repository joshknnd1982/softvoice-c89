/*
 * svdlg.cpp - the voice settings dialog.  Apply (enabled while the controls
 * differ from what was last applied) and OK hand the settings to the
 * engine's callback.  Test synthesizes on its own thread and plays on the
 * default wave device, not the engine's audio output (which may be a file,
 * or busy).
 */
#include "svdlg.h"
#include <mmsystem.h>
#include <commctrl.h>
#include <stdlib.h>
#include <string.h>
#include "svdlgres.h"

/* pointer-sized window data and callbacks: the Platform SDK headers (x64
 * builds) have the *Ptr forms; VC6's headers are 32-bit only and lack them */
#ifdef DWLP_USER
#define DLG_GETPTR(d)    GetWindowLongPtrA(d, DWLP_USER)
#define DLG_SETPTR(d, p) SetWindowLongPtrA(d, DWLP_USER, (LONG_PTR)(p))
#define CALLBACK_ARG(h)  ((DWORD_PTR)(h))
typedef INT_PTR DlgResult;
#else
#ifndef DWL_USER
#define DWL_USER 8
#endif
#define DLG_GETPTR(d)    GetWindowLongA(d, DWL_USER)
#define DLG_SETPTR(d, p) SetWindowLongA(d, DWL_USER, (LONG)(p))
#define CALLBACK_ARG(h)  ((DWORD)(h))
typedef BOOL DlgResult;
#endif

#define WM_SV_TESTDONE (WM_APP + 20)
#define TEST_MAXLEN    2000

static const char kDefaultTest[] =
    "Hello.  This is the SVTTS SoftVoice synthesizer, speaking with the current settings.";

static const char *const kF0Styles[] = {
    "Normal 1", "Normal 2", "Monotone", "Sung", "Random"
};
static const char *const kVoicings[] = { "Normal", "Breathy", "Whispered" };
static const char *const kGenders[] = { "Male", "Female", "Child", "Big Male" };
static const char *const kGlottals[] = {
    "Default", "Male", "Female", "Child", "High", "Mellow", "Impulse", "Odd", "Colossus"
};

static int Clamp(long v, long lo, long hi)
{
    return (int)(v < lo ? lo : v > hi ? hi : v);
}

void SvDlgPreset(int p, SvDlgSettings *s)
{
    SvVoice *v = sv_open();
    memset(s, 0, sizeof *s);
    s->personality = p;
    s->volume = 100;
    s->prosody = 1;
    if (!v) return;
    sv_set_personality(v, p);
    s->rate    = sv_get_param(v, SV_PARAM_RATE);
    s->pitch   = sv_get_param(v, SV_PARAM_PITCH);
    s->f0range = sv_get_param(v, SV_PARAM_F0RANGE);
    s->f0style = sv_get_param(v, SV_PARAM_F0STYLE);
    s->voicing = sv_get_param(v, SV_PARAM_VOICING);
    s->vfactor = sv_get_param(v, SV_PARAM_VFACTOR);
    s->perturb = sv_get_param(v, SV_PARAM_PERTURB);
    s->gender  = sv_get_param(v, SV_PARAM_GENDER);
    s->glottal = sv_get_param(v, SV_PARAM_GLOTTAL);
    s->avbias  = sv_get_param(v, SV_PARAM_AVBIAS);
    s->ahbias  = sv_get_param(v, SV_PARAM_AHBIAS);
    s->afbias  = sv_get_param(v, SV_PARAM_AFBIAS);
    sv_close(v);
}

/* ---------------------------------------------------------------- */
/* test playback                                                     */

struct TestPlay {
    HWND dlg;
    SvDlgSettings set;
    SvDlgPhonemesFn phonemes;
    WCHAR *wtext;
    char *atext;
    SvVoice *voice;
    HANDLE evStop;              /* set to stop the playback */
    volatile LONG stopping;
    short *pcm;                 /* 16-bit output */
    long n, cap;
};

static void TestSink(void *user, const unsigned char *pcm, long n)
{
    TestPlay *t = (TestPlay *)user;
    long i, gain = t->set.volume;
    if (t->stopping) { sv_abort(t->voice); return; }
    if (t->n + n > t->cap) {
        long cap = t->cap ? t->cap : SV_SAMPLE_RATE;
        short *p;
        while (cap < t->n + n) cap *= 2;
        p = (short *)realloc(t->pcm, (size_t)cap * sizeof *p);
        if (!p) { sv_abort(t->voice); return; }
        t->pcm = p;
        t->cap = cap;
    }
    for (i = 0; i < n; i++)
        t->pcm[t->n + i] = (short)(((long)pcm[i] - 128) * 256 * gain / 100);
    t->n += n;
}

static void PlayPcm(TestPlay *t)
{
    WAVEFORMATEX wf;
    WAVEHDR wh;
    HWAVEOUT wo;
    HANDLE evDone, ev[2];

    if (!t->n) return;
    evDone = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!evDone) return;
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = SV_SAMPLE_RATE;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2;
    wf.nAvgBytesPerSec = SV_SAMPLE_RATE * 2;
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, CALLBACK_ARG(evDone), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        CloseHandle(evDone);
        return;
    }
    memset(&wh, 0, sizeof wh);
    wh.lpData = (LPSTR)t->pcm;
    wh.dwBufferLength = (DWORD)t->n * 2;
    if (waveOutPrepareHeader(wo, &wh, sizeof wh) == MMSYSERR_NOERROR) {
        if (waveOutWrite(wo, &wh, sizeof wh) == MMSYSERR_NOERROR) {
            ev[0] = t->evStop;
            ev[1] = evDone;
            while (!(wh.dwFlags & WHDR_DONE)) {
                if (WaitForMultipleObjects(2, ev, FALSE, INFINITE) == WAIT_OBJECT_0) {
                    waveOutReset(wo);
                    break;
                }
            }
        }
        waveOutUnprepareHeader(wo, &wh, sizeof wh);
    }
    waveOutClose(wo);
    CloseHandle(evDone);
}

static char *DefaultPhonemes(const char *text, int spell)
{
    return sv_translate(NULL, text, SV_TR_ROBUST | (spell ? SV_TR_SPELL : 0), NULL, NULL, 0, NULL);
}

static DWORD WINAPI TestThread(LPVOID p)
{
    TestPlay *t = (TestPlay *)p;
    const SvDlgSettings *s = &t->set;
    char *ph = t->phonemes ? t->phonemes(t->wtext, s->spell) : DefaultPhonemes(t->atext, s->spell);
    if (ph && !t->stopping) {
        sv_set_personality(t->voice, s->personality);
        sv_set_rate(t->voice, s->rate);
        sv_set_pitch(t->voice, s->pitch);
        sv_set_f0_range(t->voice, s->f0range);
        sv_set_f0_style(t->voice, s->prosody ? s->f0style : SV_F0STYLE_MONOTONE);
        sv_set_voicing_mode(t->voice, s->voicing);
        sv_set_vowel_factor(t->voice, s->vfactor);
        sv_set_f0_perturb(t->voice, s->perturb);
        sv_set_gender(t->voice, s->gender);
        sv_set_glottal_source(t->voice, s->glottal);
        sv_set_av_bias(t->voice, s->avbias);
        sv_set_ah_bias(t->voice, s->ahbias);
        sv_set_af_bias(t->voice, s->afbias);
        sv_set_speaking_mode(t->voice, s->wordmode ? SV_SPEAK_WORD : SV_SPEAK_NATURAL);
        sv_set_trim(t->voice, 1);
        sv_set_skip_errors(t->voice, 1);
        sv_narrate(t->voice, ph, TestSink, t);
        if (!t->stopping) PlayPcm(t);
    }
    free(ph);
    PostMessageA(t->dlg, WM_SV_TESTDONE, 0, 0);
    return 0;
}

static void FreeTest(TestPlay *t)
{
    if (!t) return;
    if (t->voice) sv_close(t->voice);
    if (t->evStop) CloseHandle(t->evStop);
    free(t->wtext);
    free(t->atext);
    free(t->pcm);
    free(t);
}

/* ---------------------------------------------------------------- */
/* the dialog                                                        */

struct DlgState {
    SvDlgParams *p;
    SvDlgSettings shown;        /* what the controls were last loaded from */
    SvDlgSettings applied;      /* what Apply (or the caller) last set */
    BOOL loading;               /* LoadControls is setting the controls */
    TestPlay *play;
    HANDLE thread;
};

static void ReadControls(HWND d, DlgState *st, SvDlgSettings *s);

/* Apply is enabled while the controls show something not yet applied */
static void UpdateApply(HWND d, DlgState *st)
{
    SvDlgSettings cur;
    HWND b = GetDlgItem(d, IDC_APPLY);
    BOOL changed;
    if (!st || st->loading) return;  /* controls notify before WM_INITDIALOG */
    ReadControls(d, st, &cur);
    changed = memcmp(&cur, &st->applied, sizeof cur) != 0;
    if (!changed && GetFocus() == b)
        SendMessageA(d, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(d, IDOK), TRUE);
    EnableWindow(b, changed);
}

/* applies the settings shown; FALSE if the caller could not */
static BOOL ApplySettings(HWND d, DlgState *st)
{
    SvDlgSettings cur;
    ReadControls(d, st, &cur);
    if (!memcmp(&cur, &st->applied, sizeof cur)) return TRUE;
    if (st->p->apply && !st->p->apply(st->p->applyCtx, &cur)) {
        MessageBoxA(d, "The settings could not be applied.", NULL, MB_OK | MB_ICONERROR);
        return FALSE;
    }
    st->applied = cur;
    UpdateApply(d, st);
    return TRUE;
}

static void SetSpin(HWND d, int id, int lo, int hi, int v)
{
    SendDlgItemMessageA(d, id, UDM_SETRANGE, 0, MAKELONG(hi, lo));
    SendDlgItemMessageA(d, id, UDM_SETPOS, 0, MAKELONG(v, 0));
}

static void LoadControls(HWND d, DlgState *st, const SvDlgSettings *s)
{
    st->shown = *s;
    st->loading = TRUE;
    SendDlgItemMessageA(d, IDC_VOICE, CB_SETCURSEL, s->personality, 0);
    SetSpin(d, IDC_RATESPIN, 20, 500, s->rate);
    SetSpin(d, IDC_PITCHSPIN, 10, 2000, s->pitch);
    SetSpin(d, IDC_RANGESPIN, 0, 500, s->f0range);
    SetSpin(d, IDC_VOLUMESPIN, 0, 100, s->volume);
    SendDlgItemMessageA(d, IDC_F0STYLE, CB_SETCURSEL,
                        s->prosody ? s->f0style : SV_F0STYLE_MONOTONE, 0);
    SendDlgItemMessageA(d, IDC_VOICING, CB_SETCURSEL, s->voicing, 0);
    SetSpin(d, IDC_VFACTORSPIN, SVDLG_VFACTOR_MIN, SVDLG_VFACTOR_MAX, s->vfactor);
    SetSpin(d, IDC_PERTURBSPIN, 0, SVDLG_PERTURB_MAX, s->perturb);
    SendDlgItemMessageA(d, IDC_GENDER, CB_SETCURSEL, s->gender, 0);
    SendDlgItemMessageA(d, IDC_GLOTTAL, CB_SETCURSEL, s->glottal, 0);
    SetSpin(d, IDC_AVBIASSPIN, SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, s->avbias);
    SetSpin(d, IDC_AHBIASSPIN, SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, s->ahbias);
    SetSpin(d, IDC_AFBIASSPIN, SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, s->afbias);
    CheckDlgButton(d, IDC_WORDMODE, s->wordmode ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(d, IDC_SPELL, s->spell ? BST_CHECKED : BST_UNCHECKED);
    st->loading = FALSE;
    UpdateApply(d, st);
}

/* the preset of personality p, as choosing a voice gives it; the volume,
 * word mode and spelling stay as they are */
static void VoicePreset(int p, const SvDlgSettings *cur, SvDlgSettings *s)
{
    SvDlgPreset(p, s);
    s->volume = cur->volume;
    s->wordmode = cur->wordmode;
    s->spell = cur->spell;
}

static int GetNum(HWND d, int id, int lo, int hi, int def)
{
    BOOL ok;
    UINT v = GetDlgItemInt(d, id, &ok, FALSE);
    return ok ? Clamp((long)(v > 0x7FFFFFFF ? 0x7FFFFFFF : v), lo, hi) : def;
}

static int GetSigned(HWND d, int id, int lo, int hi, int def)
{
    BOOL ok;
    int v = (int)GetDlgItemInt(d, id, &ok, TRUE);
    return ok ? Clamp(v, lo, hi) : def;
}

/* the settings the controls show */
static void ReadControls(HWND d, DlgState *st, SvDlgSettings *s)
{
    const SvDlgSettings *sh = &st->shown;
    int f0, shownF0;
    LRESULT r;

    *s = *sh;
    r = SendDlgItemMessageA(d, IDC_VOICE, CB_GETCURSEL, 0, 0);
    if (r >= 0 && r < SV_PERSONALITY_COUNT) s->personality = (int)r;
    s->rate = GetNum(d, IDC_RATE, 20, 500, sh->rate);
    s->pitch = GetNum(d, IDC_PITCH, 10, 2000, sh->pitch);
    s->f0range = GetNum(d, IDC_RANGE, 0, 500, sh->f0range);
    s->volume = GetNum(d, IDC_VOLUME, 0, 100, sh->volume);

    /* prosody off shows as Monotone; it stays off unless the contour is changed */
    shownF0 = sh->prosody ? sh->f0style : SV_F0STYLE_MONOTONE;
    r = SendDlgItemMessageA(d, IDC_F0STYLE, CB_GETCURSEL, 0, 0);
    f0 = r >= 0 && r <= SV_F0STYLE_RANDOM ? (int)r : shownF0;
    if (f0 != shownF0) { s->f0style = f0; s->prosody = 1; }

    r = SendDlgItemMessageA(d, IDC_VOICING, CB_GETCURSEL, 0, 0);
    if (r >= 0 && r <= SV_VOICING_WHISPERED) s->voicing = (int)r;
    s->vfactor = GetNum(d, IDC_VFACTOR, SVDLG_VFACTOR_MIN, SVDLG_VFACTOR_MAX, sh->vfactor);
    s->perturb = GetNum(d, IDC_PERTURB, 0, SVDLG_PERTURB_MAX, sh->perturb);
    r = SendDlgItemMessageA(d, IDC_GENDER, CB_GETCURSEL, 0, 0);
    if (r >= 0 && r <= SV_GENDER_GIANT) s->gender = (int)r;
    r = SendDlgItemMessageA(d, IDC_GLOTTAL, CB_GETCURSEL, 0, 0);
    if (r >= 0 && r <= SV_GLOTTAL_COLOSSUS) s->glottal = (int)r;
    s->avbias = GetSigned(d, IDC_AVBIAS, SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, sh->avbias);
    s->ahbias = GetSigned(d, IDC_AHBIAS, SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, sh->ahbias);
    s->afbias = GetSigned(d, IDC_AFBIAS, SVDLG_BIAS_MIN, SVDLG_BIAS_MAX, sh->afbias);
    s->wordmode = IsDlgButtonChecked(d, IDC_WORDMODE) == BST_CHECKED;
    s->spell = IsDlgButtonChecked(d, IDC_SPELL) == BST_CHECKED;
}

static void TestFinished(HWND d, DlgState *st)
{
    WaitForSingleObject(st->thread, INFINITE);
    CloseHandle(st->thread);
    st->thread = NULL;
    FreeTest(st->play);
    st->play = NULL;
    if (GetFocus() == GetDlgItem(d, IDC_STOP))
        SendMessageA(d, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(d, IDC_SPEAK), TRUE);
    EnableWindow(GetDlgItem(d, IDC_STOP), FALSE);
}

static void StopTest(HWND d, DlgState *st, BOOL wait)
{
    if (!st->play) return;
    InterlockedExchange((LONG *)&st->play->stopping, 1);
    sv_abort(st->play->voice);
    SetEvent(st->play->evStop);
    if (wait && st->thread) TestFinished(d, st);
}

static void StartTest(HWND d, DlgState *st)
{
    TestPlay *t;
    int n;
    DWORD tid;

    StopTest(d, st, TRUE);
    t = (TestPlay *)calloc(1, sizeof *t);
    if (!t) return;
    t->atext = (char *)malloc(TEST_MAXLEN + 1);
    if (!t->atext) { FreeTest(t); return; }
    GetDlgItemTextA(d, IDC_TESTTEXT, t->atext, TEST_MAXLEN + 1);
    if (!t->atext[0]) lstrcpyA(t->atext, kDefaultTest);
    n = MultiByteToWideChar(CP_ACP, 0, t->atext, -1, NULL, 0);
    t->wtext = (WCHAR *)malloc((size_t)n * sizeof(WCHAR));
    if (t->wtext) MultiByteToWideChar(CP_ACP, 0, t->atext, -1, t->wtext, n);
    t->dlg = d;
    t->phonemes = st->p->phonemes;
    ReadControls(d, st, &t->set);
    t->voice = sv_open();
    t->evStop = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!t->wtext || !t->voice || !t->evStop) { FreeTest(t); return; }
    st->thread = CreateThread(NULL, 0, TestThread, t, 0, &tid);
    if (!st->thread) { FreeTest(t); return; }
    st->play = t;
    EnableWindow(GetDlgItem(d, IDC_STOP), TRUE);
}

static DlgResult CALLBACK SettingsProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    DlgState *st = (DlgState *)DLG_GETPTR(d);
    int i;

    switch (msg) {
    case WM_INITDIALOG:
        st = (DlgState *)lp;
        DLG_SETPTR(d, st);
        if (st->p->title) SetWindowTextA(d, st->p->title);
        if (st->p->note) SetDlgItemTextA(d, IDC_NOTE, st->p->note);
        for (i = 0; i < SV_PERSONALITY_COUNT; i++)
            SendDlgItemMessageA(d, IDC_VOICE, CB_ADDSTRING, 0, (LPARAM)sv_personality_name(i));
        for (i = 0; i < (int)(sizeof kF0Styles / sizeof kF0Styles[0]); i++)
            SendDlgItemMessageA(d, IDC_F0STYLE, CB_ADDSTRING, 0, (LPARAM)kF0Styles[i]);
        for (i = 0; i < (int)(sizeof kVoicings / sizeof kVoicings[0]); i++)
            SendDlgItemMessageA(d, IDC_VOICING, CB_ADDSTRING, 0, (LPARAM)kVoicings[i]);
        for (i = 0; i < (int)(sizeof kGenders / sizeof kGenders[0]); i++)
            SendDlgItemMessageA(d, IDC_GENDER, CB_ADDSTRING, 0, (LPARAM)kGenders[i]);
        for (i = 0; i < (int)(sizeof kGlottals / sizeof kGlottals[0]); i++)
            SendDlgItemMessageA(d, IDC_GLOTTAL, CB_ADDSTRING, 0, (LPARAM)kGlottals[i]);
        SendDlgItemMessageA(d, IDC_RATE, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_PITCH, EM_LIMITTEXT, 4, 0);
        SendDlgItemMessageA(d, IDC_RANGE, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_VOLUME, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_VFACTOR, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_PERTURB, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_AVBIAS, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_AHBIAS, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_AFBIAS, EM_LIMITTEXT, 3, 0);
        SendDlgItemMessageA(d, IDC_TESTTEXT, EM_LIMITTEXT, TEST_MAXLEN, 0);
        SetDlgItemTextA(d, IDC_TESTTEXT, kDefaultTest);
        st->applied = st->p->set;
        LoadControls(d, st, &st->p->set);
        if (st->p->fixedVoice) {
            EnableWindow(GetDlgItem(d, IDC_VOICE), FALSE);
            SendMessageA(d, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(d, IDC_RATE), TRUE);
            return FALSE;
        }
        return TRUE;            /* focus on the first control (Voice) */

    case WM_SV_TESTDONE:
        if (st && st->thread) TestFinished(d, st);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_VOICE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                SvDlgSettings cur, s;
                LRESULT r = SendDlgItemMessageA(d, IDC_VOICE, CB_GETCURSEL, 0, 0);
                if (r >= 0 && r < SV_PERSONALITY_COUNT && r != st->shown.personality) {
                    ReadControls(d, st, &cur);
                    VoicePreset((int)r, &cur, &s);
                    LoadControls(d, st, &s);
                }
            }
            return TRUE;
        case IDC_DEFAULTS: {
            SvDlgSettings s;
            SvDlgPreset(st->p->defaultPersonality, &s);
            LoadControls(d, st, &s);
            return TRUE;
        }
        case IDC_RATE: case IDC_PITCH: case IDC_RANGE: case IDC_VOLUME:
        case IDC_VFACTOR: case IDC_PERTURB:
        case IDC_AVBIAS: case IDC_AHBIAS: case IDC_AFBIAS:
            if (HIWORD(wp) == EN_CHANGE) UpdateApply(d, st);
            return TRUE;
        case IDC_F0STYLE: case IDC_VOICING: case IDC_GENDER: case IDC_GLOTTAL:
            if (HIWORD(wp) == CBN_SELCHANGE) UpdateApply(d, st);
            return TRUE;
        case IDC_WORDMODE: case IDC_SPELL:
            if (HIWORD(wp) == BN_CLICKED) UpdateApply(d, st);
            return TRUE;
        case IDC_APPLY:
            ApplySettings(d, st);
            return TRUE;
        case IDC_SPEAK:
            StartTest(d, st);
            return TRUE;
        case IDC_STOP:
            StopTest(d, st, FALSE);
            return TRUE;
        case IDOK:
            if (!ApplySettings(d, st)) return TRUE;
            StopTest(d, st, TRUE);
            EndDialog(d, IDOK);
            return TRUE;
        case IDCANCEL:
            StopTest(d, st, TRUE);
            EndDialog(d, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

int SvSettingsDialog(HINSTANCE inst, HWND parent, SvDlgParams *p)
{
    DlgState st;
    INITCOMMONCONTROLSEX icc;
    int r;

    icc.dwSize = sizeof icc;
    icc.dwICC = ICC_UPDOWN_CLASS;
    InitCommonControlsEx(&icc);
    memset(&st, 0, sizeof st);
    st.p = p;
    r = (int)DialogBoxParamA(inst, MAKEINTRESOURCEA(IDD_GENERAL), parent,
                             (DLGPROC)SettingsProc, (LPARAM)&st);
    if (r != -1) p->set = st.applied;
    return r;
}
