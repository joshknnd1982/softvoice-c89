/*
 * svdlg.h - the voice settings dialog shared by the SAPI 4 and SAPI 5
 * engines.  It edits an SvDlgSettings and knows nothing about SAPI.  The
 * engine's .rc includes svdlg.rc; link winmm.lib and comctl32.lib.
 */
#ifndef SVDLG_H
#define SVDLG_H

#include <windows.h>
#include "../../src/svtts.h"

typedef struct {
    int personality;         /* SV_PERSONALITY_* */
    int rate;                /* words per minute, 20..500 */
    int pitch;               /* Hz, 10..2000 */
    int f0range;             /* pitch range, % of normal, 0..500 */
    int f0style;             /* SV_F0STYLE_* */
    int voicing;             /* SV_VOICING_* */
    int volume;              /* percent, 0..100 */
    int wordmode;            /* pause after every word */
    int spell;               /* spell words letter by letter */
    int prosody;             /* 0: monotone whatever f0style says (SAPI 4 \Pro=0\) */
    int vfactor;             /* vowel length, % of normal, 10..500 */
    int perturb;             /* pitch perturbation (jitter), 0..500 */
    int gender;              /* vocal tract, SV_GENDER_* */
    int glottal;             /* glottal source, SV_GLOTTAL_* */
    int avbias;              /* voicing (AV) bias, dB, -50..50 */
    int ahbias;              /* aspiration (AH) bias, dB, -50..50 */
    int afbias;              /* frication (AF) bias, dB, -50..50 */
} SvDlgSettings;

/* ranges of the voice quality settings */
#define SVDLG_VFACTOR_MIN  10
#define SVDLG_VFACTOR_MAX  500
#define SVDLG_PERTURB_MAX  500
#define SVDLG_BIAS_MIN     (-50)
#define SVDLG_BIAS_MAX     50

/* the test text -> phonemes for sv_narrate (malloc'd, NULL on failure) */
typedef char *(*SvDlgPhonemesFn)(const WCHAR *text, int spell);

/* applies the settings (Apply, and OK); FALSE if they could not be, which
 * keeps the dialog open */
typedef BOOL (*SvDlgApplyFn)(void *ctx, const SvDlgSettings *s);

typedef struct {
    const char *title;       /* caption, or NULL for "SVTTS Settings" */
    const char *note;        /* line under the settings, or NULL */
    int defaultPersonality;  /* what Defaults goes back to */
    int fixedVoice;          /* the voice can't be changed (shown, disabled) */
    SvDlgPhonemesFn phonemes;    /* NULL: sv_text_to_phonemes */
    SvDlgApplyFn apply;      /* called by Apply and OK */
    void *applyCtx;
    SvDlgSettings set;       /* in: the current settings; out: the ones last applied */
} SvDlgParams;

/* the personality's own settings, volume 100, word mode and spelling off */
void SvDlgPreset(int personality, SvDlgSettings *s);

/* modal; IDOK, IDCANCEL (settings applied before Cancel stay applied), or
 * -1 if the dialog could not be created */
int SvSettingsDialog(HINSTANCE inst, HWND parent, SvDlgParams *p);

#endif
