/*
 * voices.cpp - the 20 SoftVoice personalities as SAPI 4 modes.
 */
#include "svsapi.h"

/* {CD147DEE-1790-4E48-9C9D-16E82E280000}; the last byte is the mode number */
const GUID SVMODE_BASE =
{ 0xcd147dee, 0x1790, 0x4e48, { 0x9c, 0x9d, 0x16, 0xe8, 0x2e, 0x28, 0x00, 0x00 } };

SvModeDesc g_modes[SV_NUM_MODES] = {
    { "Male",          GENDER_MALE,    TTSAGE_ADULT,      "Normal" },
    { "Female",        GENDER_FEMALE,  TTSAGE_ADULT,      "Normal" },
    { "Large Male",    GENDER_MALE,    TTSAGE_ADULT,      "Deep" },
    { "Child",         GENDER_NEUTRAL, TTSAGE_CHILD,      "Normal" },
    { "Giant Male",    GENDER_MALE,    TTSAGE_ADULT,      "Deep" },
    { "Mellow Female", GENDER_FEMALE,  TTSAGE_ADULT,      "Breathy" },
    { "Mellow Male",   GENDER_MALE,    TTSAGE_ADULT,      "Breathy" },
    { "Crisp Male",    GENDER_MALE,    TTSAGE_ADULT,      "Crisp" },
    { "The Fly",       GENDER_NEUTRAL, TTSAGE_ADULT,      "Novelty" },
    { "Robotoid",      GENDER_NEUTRAL, TTSAGE_ADULT,      "Robotic" },
    { "Martian",       GENDER_NEUTRAL, TTSAGE_ADULT,      "Novelty" },
    { "Colossus",      GENDER_MALE,    TTSAGE_ADULT,      "Robotic" },
    { "Fast Fred",     GENDER_MALE,    TTSAGE_ADULT,      "Fast" },
    { "Old Woman",     GENDER_FEMALE,  TTSAGE_ELDERLY,    "Normal" },
    { "Munchkin",      GENDER_NEUTRAL, TTSAGE_CHILD,      "Novelty" },
    { "Troll",         GENDER_MALE,    TTSAGE_ADULT,      "Novelty" },
    { "Nerd",          GENDER_MALE,    TTSAGE_ADULT,      "Nasal" },
    { "Milktoast",     GENDER_MALE,    TTSAGE_ADULT,      "Timid" },
    { "Tipsy",         GENDER_MALE,    TTSAGE_ADULT,      "Singsong" },
    { "Choir Boy",     GENDER_MALE,    TTSAGE_CHILD,      "Singsong" }
};

void VoicesInit(void)
{
    SvVoice *v = sv_open();
    int i;
    if (!v) return;
    for (i = 0; i < SV_NUM_MODES; i++) {
        sv_set_personality(v, i);
        sv_get_voice_info(v, SV_VOICE_CURRENT, &g_modes[i].info, sizeof g_modes[i].info);
        g_modes[i].rate    = sv_get_param(v, SV_PARAM_RATE);
        g_modes[i].pitch   = sv_get_param(v, SV_PARAM_PITCH);
        g_modes[i].f0range = sv_get_param(v, SV_PARAM_F0RANGE);
        g_modes[i].f0style = sv_get_param(v, SV_PARAM_F0STYLE);
        g_modes[i].voicing = sv_get_param(v, SV_PARAM_VOICING);
        g_modes[i].vfactor = sv_get_param(v, SV_PARAM_VFACTOR);
        g_modes[i].perturb = sv_get_param(v, SV_PARAM_PERTURB);
        g_modes[i].tract   = sv_get_param(v, SV_PARAM_GENDER);
        g_modes[i].glottal = sv_get_param(v, SV_PARAM_GLOTTAL);
        g_modes[i].avbias  = sv_get_param(v, SV_PARAM_AVBIAS);
        g_modes[i].ahbias  = sv_get_param(v, SV_PARAM_AHBIAS);
        g_modes[i].afbias  = sv_get_param(v, SV_PARAM_AFBIAS);
    }
    sv_close(v);
}

void SettingsDefaults(int p, SvSettingsT *s)
{
    const SvModeDesc *d = &g_modes[p];
    s->personality = p;
    s->rate = d->rate;
    s->pitch = d->pitch;
    s->volume = 0xFFFFFFFF;
    s->f0range = d->f0range;
    s->f0style = d->f0style;
    s->voicing = d->voicing;
    s->wordmode = 0;
    s->spell = 0;
    s->prosody = 1;
    s->vfactor = d->vfactor;
    s->perturb = d->perturb;
    s->tract = d->tract;
    s->glottal = d->glottal;
    s->avbias = d->avbias;
    s->ahbias = d->ahbias;
    s->afbias = d->afbias;
}

void ModeGuid(int n, GUID *g)
{
    *g = SVMODE_BASE;
    g->Data4[7] = (BYTE)n;
}

int ModeFromGuid(REFGUID g)
{
    GUID t = g;
    int n = t.Data4[7];
    t.Data4[7] = 0;
    if (!IsEqualGUID(t, SVMODE_BASE) || n >= SV_NUM_MODES) return -1;
    return n;
}

static void ToW(const char *s, WCHAR *d, int n)
{
    MultiByteToWideChar(CP_ACP, 0, s, -1, d, n);
    d[n - 1] = 0;
}

void ModeInfoFill(int n, TTSMODEINFOW *mi)
{
    memset(mi, 0, sizeof *mi);
    mi->gEngineID = CLSID_SVTTSEngine;
    ToW("SVTTS", mi->szMfgName, TTSI_NAMELEN);
    ToW("SVTTS SoftVoice Synthesizer", mi->szProductName, TTSI_NAMELEN);
    ModeGuid(n, &mi->gModeID);
    ToW(g_modes[n].name, mi->szModeName, TTSI_NAMELEN);
    mi->language.LanguageID = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    ToW("General American", mi->language.szDialect, LANG_LEN);
    ToW(g_modes[n].name, mi->szSpeaker, TTSI_NAMELEN);
    ToW(g_modes[n].style, mi->szStyle, TTSI_STYLELEN);
    mi->wGender = g_modes[n].gender;
    mi->wAge = g_modes[n].age;
    mi->dwFeatures = TTSFEATURE_ANYWORD | TTSFEATURE_VOLUME | TTSFEATURE_SPEED |
                     TTSFEATURE_PITCH | TTSFEATURE_TAGGED | TTSFEATURE_WORDPOSITION |
                     TTSFEATURE_PCOPTIMIZED | TTSFEATURE_SAPI4;
    mi->dwInterfaces = TTSI_ITTSATTRIBUTES | TTSI_ITTSCENTRAL | TTSI_ITTSDIALOGS |
                       TTSI_IATTRIBUTES;
    mi->dwEngineFeatures = 0;
}

static void ToA(const WCHAR *s, char *d, int n)
{
    WideCharToMultiByte(CP_ACP, 0, s, -1, d, n, NULL, NULL);
    d[n - 1] = 0;
}

void ModeInfoToA(const TTSMODEINFOW *w, TTSMODEINFOA *a)
{
    memset(a, 0, sizeof *a);
    a->gEngineID = w->gEngineID;
    ToA(w->szMfgName, a->szMfgName, TTSI_NAMELEN);
    ToA(w->szProductName, a->szProductName, TTSI_NAMELEN);
    a->gModeID = w->gModeID;
    ToA(w->szModeName, a->szModeName, TTSI_NAMELEN);
    a->language.LanguageID = w->language.LanguageID;
    ToA(w->language.szDialect, a->language.szDialect, LANG_LEN);
    ToA(w->szSpeaker, a->szSpeaker, TTSI_NAMELEN);
    ToA(w->szStyle, a->szStyle, TTSI_STYLELEN);
    a->wGender = w->wGender;
    a->wAge = w->wAge;
    a->dwFeatures = w->dwFeatures;
    a->dwInterfaces = w->dwInterfaces;
    a->dwEngineFeatures = w->dwEngineFeatures;
}
