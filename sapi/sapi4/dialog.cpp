/*
 * dialog.cpp - ITTSDialogs::GeneralDlg: the shared settings dialog
 * (../common/svdlg.cpp) on this mode's settings.  Apply/OK act like the
 * attributes (from the next sentence, with AttribChanged); nothing is saved.
 */
#include "svsapi.h"
#include "../common/svdlg.h"

static int VolumePercent(DWORD vol)
{
    return (int)((VolumeGain(vol) * 100UL + 32767UL) / 65535UL);
}

/* the test text, prepared as the engine prepares untagged text */
static char *TestPhonemes(const WCHAR *text, int spell)
{
    char *tin = SvCleanText(text, FALSE);
    char *ph = tin ? SvTranslate(tin, NULL, NULL, 0, spell) : NULL;
    free(tin);
    return ph;
}

struct DialogApply {
    CMode *mode;
    SvSettingsT o;              /* the settings as last applied */
};

static BOOL ApplyCallback(void *ctx, const SvDlgSettings *n)
{
    DialogApply *a = (DialogApply *)ctx;
    SvSettingsT s = a->o;

    s.personality = n->personality;
    s.rate = n->rate;
    s.pitch = n->pitch;
    /* keep the exact (possibly unbalanced) volume unless it was changed */
    if (n->volume != VolumePercent(a->o.volume)) {
        DWORD w = (DWORD)n->volume * 65535UL / 100UL;
        s.volume = w | (w << 16);
    }
    s.f0range = n->f0range;
    s.f0style = n->f0style;
    s.voicing = n->voicing;
    s.wordmode = n->wordmode;
    s.spell = n->spell;
    s.prosody = n->prosody;
    s.vfactor = n->vfactor;
    s.perturb = n->perturb;
    s.tract = n->gender;
    s.glottal = n->glottal;
    s.avbias = n->avbias;
    s.ahbias = n->ahbias;
    s.afbias = n->afbias;
    a->mode->ApplyDialogSettings(&a->o, &s);
    a->o = s;
    return TRUE;
}

void CMode::ApplyDialogSettings(const SvSettingsT *o, const SvSettingsT *n)
{
    EnterCriticalSection(&m_cs);
    /* fields the dialog changed; leave what tags changed meanwhile */
    if (n->personality != o->personality) m_set.personality = n->personality;
    if (n->rate != o->rate)         m_set.rate = n->rate;
    if (n->pitch != o->pitch)       m_set.pitch = n->pitch;
    if (n->volume != o->volume)     m_set.volume = n->volume;
    if (n->f0range != o->f0range)   m_set.f0range = n->f0range;
    if (n->f0style != o->f0style)   m_set.f0style = n->f0style;
    if (n->prosody != o->prosody)   m_set.prosody = n->prosody;
    if (n->voicing != o->voicing)   m_set.voicing = n->voicing;
    if (n->wordmode != o->wordmode) m_set.wordmode = n->wordmode;
    if (n->spell != o->spell)       m_set.spell = n->spell;
    if (n->vfactor != o->vfactor)   m_set.vfactor = n->vfactor;
    if (n->perturb != o->perturb)   m_set.perturb = n->perturb;
    if (n->tract != o->tract)       m_set.tract = n->tract;
    if (n->glottal != o->glottal)   m_set.glottal = n->glottal;
    if (n->avbias != o->avbias)     m_set.avbias = n->avbias;
    if (n->ahbias != o->ahbias)     m_set.ahbias = n->ahbias;
    if (n->afbias != o->afbias)     m_set.afbias = n->afbias;
    LeaveCriticalSection(&m_cs);
    if (n->pitch != o->pitch)   NotifyAttrib(TTSNSAC_PITCH);
    if (n->rate != o->rate)     NotifyAttrib(TTSNSAC_SPEED);
    if (n->volume != o->volume) NotifyAttrib(TTSNSAC_VOLUME);
}

HRESULT CMode::GeneralDialog(HWND parent, const char *title)
{
    SvDlgParams p;
    DialogApply a;
    SvDlgSettings *n = &p.set;
    const SvSettingsT *o = &a.o;
    int r;

    if (parent && !IsWindow(parent)) return TTSERR_INVALIDWINDOW;
    a.mode = this;
    GetSettings(&a.o);
    memset(&p, 0, sizeof p);
    p.title = title;
    p.note = "Changes take effect from the next sentence spoken.  Control tags in "
             "the text, such as \\Spd=180\\, can still change these settings.";
    p.defaultPersonality = m_mode;
    p.phonemes = TestPhonemes;
    p.apply = ApplyCallback;
    p.applyCtx = &a;
    n->personality = o->personality;
    n->rate = o->rate;
    n->pitch = o->pitch;
    n->f0range = o->f0range;
    n->f0style = o->f0style;
    n->voicing = o->voicing;
    n->volume = VolumePercent(o->volume);
    n->wordmode = o->wordmode;
    n->spell = o->spell;
    n->prosody = o->prosody;
    n->vfactor = o->vfactor;
    n->perturb = o->perturb;
    n->gender = o->tract;
    n->glottal = o->glottal;
    n->avbias = o->avbias;
    n->ahbias = o->ahbias;
    n->afbias = o->afbias;

    AddRef();                   /* the application may release us from a callback */
    r = SvSettingsDialog(g_hInst, parent, &p);
    Release();
    return r == -1 ? E_FAIL : S_OK;
}
