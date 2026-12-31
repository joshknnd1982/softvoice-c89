/* SPDX-License-Identifier: MIT
 * adapter.c: SoftVoice for the shared Speech Dispatcher module (sd_engine.c).
 * This licence covers the files in linux/ only, not the engine. */
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define SVD_NO_PROTOTYPES
#define SVD_STATIC
#include "../nvda/dll/svttsdll.h"
#include "sd_engine.h"

/* The library is built four times, once as each original release; package.nix
 * puts the release in front of the names of its functions. */
#define DEC94(name) extern __typeof__(*(PFN_##name)0) dec94_##name;
#define APR95(name) extern __typeof__(*(PFN_##name)0) apr95_##name;
#define JUL95(name) extern __typeof__(*(PFN_##name)0) jul95_##name;
#define OCT95(name) extern __typeof__(*(PFN_##name)0) oct95_##name;
SVD_FUNCTIONS(DEC94)
SVD_FUNCTIONS(APR95)
SVD_FUNCTIONS(JUL95)
SVD_FUNCTIONS(OCT95)
#define DEC94_(name) dec94_##name,
#define APR95_(name) apr95_##name,
#define JUL95_(name) jul95_##name,
#define OCT95_(name) oct95_##name,
static const struct { SVD_FUNCTIONS(SVD_DECLARE_POINTER) } releases[4] = {
    { SVD_FUNCTIONS(DEC94_) }, { SVD_FUNCTIONS(APR95_) }, { SVD_FUNCTIONS(JUL95_) }, { SVD_FUNCTIONS(OCT95_) } };
static int now = 1;                      /* April 1995 */
#define sv releases[now]

const char *const sdm_name = "softvoice";
const int sdm_charset = SDM_CP1252;
const int sdm_max_chunk = 1000;
const int sdm_gap_ms = 120;
const int sdm_cut_at_marks = 0;
const char *const sdm_names = "*~^";
const int sdm_has_pitch = 1;
const int sdm_has_range = 1;
static SvdVoice *h;

const SdmVoice *sdm_voices(int *n)
{
    static const SdmVoice v[SVD_PERSONALITY_COUNT] = {     /* in the engine's order */
        { "Male", "en-US", "none", 'm' }, { "Female", "en-US", "none", 'f' },
        { "Large Male", "en-US", "none", 'm' }, { "Child", "en-US", "none", 'c' },
        { "Giant Male", "en-US", "none", 'm' }, { "Mellow Female", "en-US", "none", 'f' },
        { "Mellow Male", "en-US", "none", 'm' }, { "Crisp Male", "en-US", "none", 'm' },
        { "The Fly", "en-US", "none", 'm' }, { "Robotoid", "en-US", "none", 'm' },
        { "Martian", "en-US", "none", 'm' }, { "Colossus", "en-US", "none", 'm' },
        { "Fast Fred", "en-US", "none", 'm' }, { "Old Woman", "en-US", "none", 'f' },
        { "Munchkin", "en-US", "none", 'c' }, { "Troll", "en-US", "none", 'm' },
        { "Nerd", "en-US", "none", 'm' }, { "Milktoast", "en-US", "none", 'm' },
        { "Tipsy", "en-US", "none", 'm' }, { "Choir Boy", "en-US", "none", 'c' } };
    *n = SVD_PERSONALITY_COUNT;
    return v;
}
static const char *const tract[] = { "male", "female", "child", "giant" };
static const char *const glottal[] = { "plain", "male", "female", "child", "high", "mellow", "impulse", "odd", "colossus" };
static const char *const voicing[] = { "normal", "breathy", "whispered" };
static const char *const style[] = { "normal1", "normal2", "monotone", "sung", "random" };
static const char *const mode[] = { "natural", "words" };
static const char *const rates[] = { "11025", "8000" };
static const char *const release[] = { "december1994", "april1995", "september1995", "october1995" };
static char dict_file[SDM_FILE];
enum { O_TRACT, O_GLOTTAL, O_VOICING, O_STYLE, O_TONE, O_PERTURB, O_VFACTOR, O_F0UP, O_F0DOWN, O_ARTICEFF, O_ARTICSPD, O_AVBIAS, O_AHBIAS, O_AFBIAS, O_AVSPEED, O_AHSPEED, O_AFSPEED, O_F1BIAS, O_F2BIAS, O_F3BIAS, O_B1BIAS, O_B2BIAS, O_B3BIAS, O_F4, O_B4, O_F5, O_B5, O_OCTAVE, O_MODE, O_PAUSES, O_PHONEMES, O_RAW, O_RATE, O_RELEASE, O_DICTFILE };
SdmOption sdm_options[] = {
    { "VocalTract", "the size of the vocal tract", 0, 3, SDM_OWN, tract, 0, SDM_OWN },
    { "Glottal", "the sound of the vocal folds", 0, 8, SDM_OWN, glottal, 0, SDM_OWN },
    { "Voicing", "how the voice is made", 0, 2, SDM_OWN, voicing, 0, SDM_OWN },
    { "IntonationStyle", "how the pitch moves", 0, 4, SDM_OWN, style, 0, SDM_OWN },
    SDM_NUMBER("Tone", "how the spectrum tilts", -100, 100, SDM_OWN),
    SDM_NUMBER("Jitter", "how unsteady the pitch is", 0, 500, SDM_OWN),
    SDM_NUMBER("VowelLength", "how long vowels are, in percent", 10, 500, SDM_OWN),
    SDM_NUMBER("PitchUp", "how quickly the pitch rises", 0, 500, SDM_OWN),
    SDM_NUMBER("PitchDown", "how quickly the pitch falls", 0, 500, SDM_OWN),
    SDM_NUMBER("ArticulationEffort", "how strongly sounds are formed", 0, 500, SDM_OWN),
    SDM_NUMBER("ArticulationSpeed", "how quickly sounds are formed", 0, 500, SDM_OWN),
    SDM_NUMBER("VoicingLevel", "how much louder or softer the voiced sounds are", -60, 60, SDM_OWN),
    SDM_NUMBER("AspirationLevel", "how much louder or softer the breath is", -60, 60, SDM_OWN),
    SDM_NUMBER("FricationLevel", "how much louder or softer the hissing sounds are", -60, 60, SDM_OWN),
    SDM_NUMBER("VoicingSpeed", "how quickly voiced sounds change level", 0, 500, SDM_OWN),
    SDM_NUMBER("AspirationSpeed", "how quickly the breath changes level", 0, 500, SDM_OWN),
    SDM_NUMBER("FricationSpeed", "how quickly hissing sounds change level", 0, 500, SDM_OWN),
    SDM_NUMBER("F1Scale", "the first formant, in percent", 10, 300, SDM_OWN),
    SDM_NUMBER("F2Scale", "the second formant, in percent", 10, 300, SDM_OWN),
    SDM_NUMBER("F3Scale", "the third formant, in percent", 10, 300, SDM_OWN),
    SDM_NUMBER("B1Scale", "the first formant's bandwidth, in percent", 10, 1000, SDM_OWN),
    SDM_NUMBER("B2Scale", "the second formant's bandwidth, in percent", 10, 1000, SDM_OWN),
    SDM_NUMBER("B3Scale", "the third formant's bandwidth, in percent", 10, 1000, SDM_OWN),
    SDM_NUMBER("F4", "the fourth formant, in hertz", 500, 5500, SDM_OWN),
    SDM_NUMBER("B4", "the fourth formant's bandwidth, in hertz", 10, 5000, SDM_OWN),
    SDM_NUMBER("F5", "the fifth formant, in hertz", 500, 5500, SDM_OWN),
    SDM_NUMBER("B5", "the fifth formant's bandwidth, in hertz", 10, 5000, SDM_OWN),
    SDM_NUMBER("Octave", "how many octaves the notes of a song written with EmbeddedCommands are moved", -4, 4, SDM_OWN),
    SDM_WORDS("SpeakMode", "whether text is read naturally or a word at a time", mode, 1, 0),
    SDM_YES_NO("ShortPauses", "whether the pauses at punctuation are short", 0),
    SDM_YES_NO("Phonemes", "whether text is read as SoftVoice phonemes, and not as English", 0),
    SDM_YES_NO("EmbeddedCommands", "whether the engine's own commands in a text, such as {{pitch 90}}, are obeyed", 0),
    SDM_WORDS("SampleRate", "the engine's sample rate", rates, 1, 0),
    SDM_WORDS("Release", "which of the original releases speaks; they pronounce some words differently", release, 3, 1),
    SDM_NAMED_FILE("Dictionary", "a SoftVoice user dictionary; only the release october1995 reads one", dict_file),
    SDM_END };
#define OPT(o) (sdm_options[o].value)
int sdm_rate(void) { return OPT(O_RATE) ? SVD_SAMPLE_RATE_8K : SVD_SAMPLE_RATE; }
int sdm_open(const char *dir, char *err, int size)
{
    (void)dir;
    h = sv.svd_open();
    if (!h) snprintf(err, (size_t)size, "SoftVoice did not start");
    return h ? 0 : -1;
}
static int within(double v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : (int)(v + 0.5); }
void sdm_configure(void)
{
    static SvdVoice *opened[4];          /* each stays open: the other thread may be stopping it */
    int r = OPT(O_RELEASE);
    opened[now] = h;
    if (!opened[r]) opened[r] = releases[r].svd_open();
    if (opened[r]) { now = r; h = opened[r]; }
    else fprintf(stderr, "sd_softvoice: that release did not start\n");
    sv.svd_set_param(h, SVD_PARAM_SAMPLE_RATE, sdm_rate());
    sv.svd_set_param(h, SVD_PARAM_SPEAKMODE, OPT(O_MODE) ? SVD_SPEAK_WORD : SVD_SPEAK_NATURAL);
    sv.svd_unload_user_dictionary(h);
    if (*dict_file) {
        int rc = sv.svd_load_user_dictionary(h, dict_file);
        if (rc) fprintf(stderr, "sd_softvoice: %s: %s\n", dict_file, sv.svd_error_text(rc));
    }
}
static const struct { int option; size_t at; } fields[] = {      /* O_VOICING to O_OCTAVE in the engine's own block */
    { O_TRACT, offsetof(SvdVoiceInfo, gender) },
    { O_GLOTTAL, offsetof(SvdVoiceInfo, glottal) },
    { O_VOICING, offsetof(SvdVoiceInfo, voicing) },
    { O_STYLE, offsetof(SvdVoiceInfo, f0style) },
    { O_TONE, offsetof(SvdVoiceInfo, tone) },
    { O_PERTURB, offsetof(SvdVoiceInfo, perturb) },
    { O_VFACTOR, offsetof(SvdVoiceInfo, vfactor) },
    { O_F0UP, offsetof(SvdVoiceInfo, f0up) },
    { O_F0DOWN, offsetof(SvdVoiceInfo, f0down) },
    { O_ARTICEFF, offsetof(SvdVoiceInfo, articeff) },
    { O_ARTICSPD, offsetof(SvdVoiceInfo, articspd) },
    { O_AVBIAS, offsetof(SvdVoiceInfo, avbias) },
    { O_AHBIAS, offsetof(SvdVoiceInfo, ahbias) },
    { O_AFBIAS, offsetof(SvdVoiceInfo, afbias) },
    { O_AVSPEED, offsetof(SvdVoiceInfo, avspeed) },
    { O_AHSPEED, offsetof(SvdVoiceInfo, ahspeed) },
    { O_AFSPEED, offsetof(SvdVoiceInfo, afspeed) },
    { O_F1BIAS, offsetof(SvdVoiceInfo, f1bias) },
    { O_F2BIAS, offsetof(SvdVoiceInfo, f2bias) },
    { O_F3BIAS, offsetof(SvdVoiceInfo, f3bias) },
    { O_B1BIAS, offsetof(SvdVoiceInfo, b1bias) },
    { O_B2BIAS, offsetof(SvdVoiceInfo, b2bias) },
    { O_B3BIAS, offsetof(SvdVoiceInfo, b3bias) },
    { O_F4, offsetof(SvdVoiceInfo, f4) },
    { O_B4, offsetof(SvdVoiceInfo, b4) },
    { O_F5, offsetof(SvdVoiceInfo, f5) },
    { O_B5, offsetof(SvdVoiceInfo, b5) },
    { O_OCTAVE, offsetof(SvdVoiceInfo, octave) },
};
int sdm_speak(const char *text, const SdmParams *p, const int *offs, const int *ids, int n)
{
    static const char pauses[] = "{{comma 60; dash 40; period 60}} ";
    size_t skip = OPT(O_PAUSES) ? sizeof pauses - 1 : 0, i;
    SvdVoiceInfo v;
    char *s, *c;
    int *o = NULL, rc, r;
    /* Each personality has a rate, pitch and pitch range of its own, which 50 keeps. */
    sv.svd_set_personality(h, p->voice);
    sv.svd_get_voice_info(h, SVD_VOICE_CURRENT, &v, SVD_VOICEINFO_SIZE);
    for (i = 0; i < sizeof fields / sizeof *fields; i++)
        if (OPT(fields[i].option) != SDM_OWN) {
            short x = (short)OPT(fields[i].option);
            memcpy((char *)&v + fields[i].at, &x, sizeof x);
        }
    v.rate = (short)within(v.rate * pow(2, (p->rate - 50) / (p->rate > 50 ? 30.0 : 50.0)), 20, 500);
    v.pitch = (short)within(v.pitch * pow(2, (p->pitch - 50) / 30.0), 10, 2000);
    r = p->range;
    v.f0range = (short)within(r <= 50 ? v.f0range * r / 50.0 : v.f0range + (300 - v.f0range) * (r - 50) / 50.0, 0, 500);
    rc = sv.svd_set_voice_info(h, &v, SVD_VOICEINFO_SIZE);
    if (rc) fprintf(stderr, "sd_softvoice: %s\n", sv.svd_error_text(rc));

    s = (char *)malloc(skip + strlen(text) + 1);
    if (n) o = (int *)malloc((size_t)n * sizeof *o);
    if (!s || (n && !o)) { free(s); free(o); return -1; }
    memcpy(s, pauses, skip);
    strcpy(s + skip, text);
    for (c = s + skip; *c && !OPT(O_RAW); c++) {    /* "{{" starts the engine's commands, and this is someone's text */
        if (*c == '{') *c = '(';
        else if (*c == '}') *c = ')';
    }
    for (rc = 0; rc < n; rc++) o[rc] = offs[rc] + (int)skip;
    rc = sv.svd_speak_marked(h, s, SVD_TRIM | (OPT(O_PHONEMES) ? SVD_PHONEMES : 0), p->volume, sdm_out, NULL, o, ids, n);
    free(s);
    free(o);
    return rc;
}
void sdm_abort(void) { if (h) sv.svd_abort(h); }
