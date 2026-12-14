/*
 * svttsdll.h - flat C interface of the SoftVoice engine DLL (svtts.dll on
 * Windows, a shared library elsewhere), e.g. for Python ctypes or programs
 * that load it with LoadLibrary/GetProcAddress (dlopen/dlsym).
 *
 * cdecl and plain C types only, so the same caller code works with 32- and
 * 64-bit builds.  This header stands alone: it does not need the engine's
 * src/svtts.h, and its constants have the same values as the engine's.
 *
 * Linking with an import library:
 *     #include "svttsdll.h"
 *     SvdVoice *v = svd_open();
 *
 * Loading at run time (define SVD_NO_PROTOTYPES if you want variables with
 * the functions' names):
 *     HMODULE dll = LoadLibraryA("svtts.dll");
 *     PFN_svd_open p_open = (PFN_svd_open)GetProcAddress(dll, "svd_open");
 *
 * or fill a table of all of them with SVD_FUNCTIONS (see the end of this file):
 *     struct { SVD_FUNCTIONS(SVD_DECLARE_POINTER) } svd;
 *     #define LOAD(name) if (!(svd.name = (PFN_##name)GetProcAddress(dll, #name))) goto fail;
 *     SVD_FUNCTIONS(LOAD)
 */
#ifndef SVTTSDLL_H
#define SVTTSDLL_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
#define SVDCALL __cdecl
#else
#define SVDCALL
#endif

#if defined(SVD_BUILD)                  /* defined by svttsdll.c */
#ifdef _WIN32
#define SVD_API __declspec(dllexport)
#else
#define SVD_API __attribute__((visibility("default")))
#endif
#elif defined(_WIN32) && !defined(SVD_STATIC)
#define SVD_API __declspec(dllimport)
#else
#define SVD_API
#endif

/* svd_version(): interface version, major << 8 | minor.  0x0300 added
 * everything not marked otherwise below; 0x0200 has open/close/clone,
 * get/set_param, set_personality, personality_name, error_text, abort,
 * text_to_phonemes (with raw flags, see SVD_TR_*), speak, speak_marked,
 * sample_rate and version. */
#define SVD_VERSION 0x0300

/* the engine release the DLL was built as (svd_release()) */
#define SVD_RELEASE_DEC94  0x9412   /* SVTTS Dec 29 1994 + SVTRAN Dec 28 1994 */
#define SVD_RELEASE_APR95  0x9504   /* Apr 22 1995 (default build) */
#define SVD_RELEASE_JUL95  0x9507   /* SVTTS Jul 19 1995 + SVTRAN Sep 21 1995 */
#define SVD_RELEASE_OCT95  0x9510   /* SVTTS Oct 21 1995 + SVTRAN Oct 30 1995 */

/* default sample rate (svd_sample_rate()); SVD_PARAM_SAMPLE_RATE can select
 * SVD_SAMPLE_RATE_8K, and the audio callback then gets 8000 Hz samples */
#define SVD_SAMPLE_RATE    11025
#define SVD_SAMPLE_RATE_8K 8000

/* error codes (svd_error_text() describes them) */
#define SVD_OK                0
#define SVD_ERR_PHONEME       0x1B59   /* phoneme code error */
#define SVD_ERR_NOMEM         0x1B5A
#define SVD_ERR_HANDLE        0x1B61   /* invalid speech engine handle */
#define SVD_ERR_RANGE         0x1B62   /* parameter out of range */
#define SVD_ERR_EMBED         0x1B67   /* embedded command error */
#define SVD_ERR_UDICT_OPEN    0x1B6A   /* can't open user dictionary */
#define SVD_ERR_UDICT_EOF     0x1B6B   /* premature EOF on user dictionary */
#define SVD_ERR_UDICT_FORMAT  0x1B6C   /* format error in user dictionary */
/* not an engine code: the release the DLL was built as lacks the feature */
#define SVD_ERR_UNSUPPORTED   0x1C00

/* flags for svd_speak / svd_speak_marked */
#define SVD_PHONEMES     0x01   /* input is phonemes, not English text */
#define SVD_TRIM         0x02   /* screen-reader mode: drop buffer padding and
                                   leading silence, skip sentences with errors */

/* svd_get_param / svd_set_param */
#define SVD_PARAM_RATE         0    /* words per minute, 20..500 */
#define SVD_PARAM_PITCH        1    /* Hz, 10..2000 */
#define SVD_PARAM_GENDER       2    /* SVD_GENDER_* */
#define SVD_PARAM_GLOTTAL      3    /* SVD_GLOTTAL_* */
#define SVD_PARAM_PERTURB      4    /* F0 perturbation, 0..500 */
#define SVD_PARAM_F0RANGE      5    /* intonation range in %, 0..500 */
#define SVD_PARAM_F0STYLE      6    /* SVD_F0STYLE_* */
#define SVD_PARAM_VFACTOR      7    /* vowel duration factor in % */
#define SVD_PARAM_VOICING      8    /* SVD_VOICING_* */
#define SVD_PARAM_AVBIAS       9    /* voicing amplitude offset */
#define SVD_PARAM_AHBIAS       10   /* aspiration amplitude offset */
#define SVD_PARAM_AFBIAS       11   /* frication amplitude offset */
#define SVD_PARAM_SPEAKMODE    12   /* SVD_SPEAK_* */
#define SVD_PARAM_SAMPLE_RATE  13   /* SVD_SAMPLE_RATE or SVD_SAMPLE_RATE_8K */
#define SVD_PARAM_COUNT        14

/* SVD_PARAM_GENDER: vocal tract size */
#define SVD_GENDER_MALE    0
#define SVD_GENDER_FEMALE  1
#define SVD_GENDER_CHILD   2
#define SVD_GENDER_GIANT   3

/* SVD_PARAM_GLOTTAL: glottal source waveform */
#define SVD_GLOTTAL_DEFAULT   0
#define SVD_GLOTTAL_MALE      1
#define SVD_GLOTTAL_FEMALE    2
#define SVD_GLOTTAL_CHILD     3
#define SVD_GLOTTAL_HIGH      4
#define SVD_GLOTTAL_MELLOW    5
#define SVD_GLOTTAL_IMPULSE   6
#define SVD_GLOTTAL_ODD       7
#define SVD_GLOTTAL_COLOSSUS  8

/* SVD_PARAM_F0STYLE: intonation contour */
#define SVD_F0STYLE_NORMAL1   0
#define SVD_F0STYLE_NORMAL2   1
#define SVD_F0STYLE_MONOTONE  2
#define SVD_F0STYLE_SING      3
#define SVD_F0STYLE_RANDOM    4

/* SVD_PARAM_VOICING */
#define SVD_VOICING_NORMAL     0
#define SVD_VOICING_BREATHY    1
#define SVD_VOICING_WHISPERED  2

/* SVD_PARAM_SPEAKMODE */
#define SVD_SPEAK_NATURAL  0
#define SVD_SPEAK_WORD     1    /* a pause after every word */
#define SVD_SPEAK_SPELL    2    /* letter by letter (text only) */
#define SVD_SPEAK_NONE     3    /* accepted; acts as natural */

/* svd_set_personality(): preset voices, named by svd_personality_name() */
#define SVD_PERSONALITY_MALE          0
#define SVD_PERSONALITY_FEMALE        1
#define SVD_PERSONALITY_LARGE_MALE    2
#define SVD_PERSONALITY_CHILD         3
#define SVD_PERSONALITY_GIANT_MALE    4
#define SVD_PERSONALITY_MELLOW_FEMALE 5
#define SVD_PERSONALITY_MELLOW_MALE   6
#define SVD_PERSONALITY_CRISP_MALE    7
#define SVD_PERSONALITY_THE_FLY       8
#define SVD_PERSONALITY_ROBOTOID      9
#define SVD_PERSONALITY_MARTIAN       10
#define SVD_PERSONALITY_COLOSSUS      11
#define SVD_PERSONALITY_FAST_FRED     12
#define SVD_PERSONALITY_OLD_WOMAN     13
#define SVD_PERSONALITY_MUNCHKIN      14
#define SVD_PERSONALITY_TROLL         15
#define SVD_PERSONALITY_NERD          16
#define SVD_PERSONALITY_MILKTOAST     17
#define SVD_PERSONALITY_TIPSY         18
#define SVD_PERSONALITY_CHOIR_BOY     19
#define SVD_PERSONALITY_COUNT         20

/* translator flags for svd_text_to_phonemes / svd_translate.  The same
 * values in every build (the engine's own bits depend on the release; these
 * are the Jul/Oct 1995 ones).  A flag the build's release lacks gives
 * SVD_ERR_UNSUPPORTED, an unknown bit SVD_ERR_RANGE. */
#define SVD_TR_STRESS_ALL      0x0002UL /* stress every unstressed word */
#define SVD_TR_SPELL_CHARS     0x0004UL /* Oct 95: name every character,
                                           ", " between words */
#define SVD_TR_WORD_SYNC       0x0008UL /* Jul/Oct 95: " @w<n> " before each
                                           word, n = its offset in the text */
#define SVD_TR_NO_EMBED        0x0010UL /* Jul/Oct 95: no {{...}} pass-through */
#define SVD_TR_QUESTION_PERIOD 0x0040UL /* Jul/Oct 95: "?" becomes "." */
#define SVD_TR_ROBUST          0x0100UL /* skip the character where the original
                                           loops on malformed numbers such as
                                           "(10000)" (used when speaking) */
#define SVD_TR_SPELL           0x0200UL /* every build: name every character,
                                           skipping those >= 0x80 */

/* svd_set_event_callback(): messages and mask bits */
#define SVD_EV_WORD        0x3EB    /* start of a word (value 0) */
#define SVD_EV_MOUTH       0x3EF    /* mouth shape changed (value 0..) */
#define SVD_EVMASK_WORD    0x01UL
#define SVD_EVMASK_MOUTH   0x10UL

/* svd_get_voice_info `index` for the voice's current settings (0..19 give
 * a personality's preset) */
#define SVD_VOICE_CURRENT  0xFF
/* `size` of the voice info calls: SVD_VOICEINFO_SIZE copies the whole
 * block, any other value only `pitch` .. `octave` (not the name) */
#define SVD_VOICEINFO_SIZE 0x6A

/* the engine's 0x6A-byte voice info block (SoftVoice's SVTTSVOICEINFO).
 * All 16-bit fields, so the layout is the same with any packing.  The
 * embedded command that changes a field is in {braces}. */
typedef struct {
    short name_ptr_off;      /* +00 far pointer to the name in the original; */
    short name_ptr_seg;      /* +02 not used (0) */
    short pitch;             /* +04 Hz, 10..2000 {pitch} */
    short rate;              /* +06 words per minute, 20..500 {rate} */
    short gender;            /* +08 vocal tract, SVD_GENDER_* {tract} */
    short glottal;           /* +0A SVD_GLOTTAL_* {glot} */
    short voicing;           /* +0C SVD_VOICING_* {voicing} */
    short tone;              /* +0E spectral tilt offset {tone} */
    short f0style;           /* +10 SVD_F0STYLE_* {f0style} */
    short f0range;           /* +12 intonation range in %, 0..500 {f0range} */
    short perturb;           /* +14 F0 jitter, 0..500 {perturb} */
    short hoarse;            /* +16 {hoarse}: not used by the engine */
    short f0up;              /* +18 F0 smoothing for rising pitch {f0up} */
    short f0down;            /* +1A F0 smoothing for falling pitch {f0down} */
    short diplo;             /* +1C {diplo}: not used */
    short diplo_max;         /* +1E not used */
    short diplo_thresh;      /* +20 not used */
    short vfactor;           /* +22 vowel duration factor in % {vfactor} */
    short articeff;          /* +24 articulation effort {articeff} */
    short articspd;          /* +26 articulation speed {articspd} */
    short avbias;            /* +28 voicing amplitude offset {avbias} */
    short ahbias;            /* +2A aspiration amplitude offset {ahbias} */
    short afbias;            /* +2C frication amplitude offset {afbias} */
    short avspeed;           /* +2E voicing amplitude smoothing {avspeed} */
    short ahspeed;           /* +30 aspiration amplitude smoothing {ahspeed} */
    short afspeed;           /* +32 frication amplitude smoothing {afspeed} */
    short f1bias;            /* +34 F1 scale in % {f1bias} */
    short f2bias;            /* +36 F2 scale in % {f2bias} */
    short f3bias;            /* +38 F3 scale in % {f3bias} */
    short b1bias;            /* +3A B1 scale in % {b1bias} */
    short b2bias;            /* +3C B2 scale in % {b2bias} */
    short b3bias;            /* +3E B3 scale in % {b3bias} */
    short f4;                /* +40 F4 in Hz */
    short b4;                /* +42 B4 in Hz */
    short f5;                /* +44 F5 in Hz */
    short b5;                /* +46 B5 in Hz */
    short octave;            /* +48 octave offset of sung notes */
    char name[32];           /* +4A personality name */
} SvdVoiceInfo;

/* a voice (speech engine handle); opaque */
typedef struct SvVoice SvdVoice;

/* receives 16-bit signed mono samples at the voice's sample rate (count > 0,
 * mark = -1), or a position marker (count = 0, mark = value of the marker)
 * exactly between the samples before and after it.  Return nonzero to stop. */
typedef int (SVDCALL *SvdAudioCallback)(void *user, const short *samples, int count, int mark);

/* word / mouth events (SVD_EV_*); ms is the time since the start of the
 * sentence.  Called on the speaking thread while a buffer is synthesized,
 * so slightly before the audio callback gets that buffer's samples. */
typedef void (SVDCALL *SvdEventCallback)(void *user, int msg, int value, long ms);


/* ---- function types, for GetProcAddress / dlsym --------------------- */

typedef int (SVDCALL *PFN_svd_version)(void);
typedef int (SVDCALL *PFN_svd_release)(void);
typedef int (SVDCALL *PFN_svd_sample_rate)(void);
typedef int (SVDCALL *PFN_svd_get_version_info)(unsigned long *version, const char **registration,
                                                const char **release_date);
typedef SvdVoice *(SVDCALL *PFN_svd_open)(void);
typedef void (SVDCALL *PFN_svd_close)(SvdVoice *v);
typedef SvdVoice *(SVDCALL *PFN_svd_clone)(SvdVoice *src);
typedef int (SVDCALL *PFN_svd_get_param)(SvdVoice *v, int param);
typedef int (SVDCALL *PFN_svd_set_param)(SvdVoice *v, int param, int value);
typedef int (SVDCALL *PFN_svd_set_personality)(SvdVoice *v, int n);
typedef const char *(SVDCALL *PFN_svd_personality_name)(int n);
typedef int (SVDCALL *PFN_svd_get_voice_info)(SvdVoice *v, int index, SvdVoiceInfo *info, int size);
typedef int (SVDCALL *PFN_svd_set_voice_info)(SvdVoice *v, const SvdVoiceInfo *info, int size);
typedef const char *(SVDCALL *PFN_svd_error_text)(int err);
typedef void (SVDCALL *PFN_svd_abort)(SvdVoice *v);
typedef void (SVDCALL *PFN_svd_set_event_callback)(SvdVoice *v, unsigned long mask,
                                                   SvdEventCallback cb, void *user);
typedef int (SVDCALL *PFN_svd_load_user_dictionary)(SvdVoice *v, const char *path);
typedef int (SVDCALL *PFN_svd_unload_user_dictionary)(SvdVoice *v);
typedef long (SVDCALL *PFN_svd_text_to_phonemes)(const char *text, char *out, long size,
                                                 unsigned long flags);
typedef char *(SVDCALL *PFN_svd_translate)(SvdVoice *v, const char *text, unsigned long flags,
                                           const int *mark_offs, const int *mark_vals, int nmarks,
                                           int *err);
typedef int (SVDCALL *PFN_svd_strip_trailing_marks)(char *phonemes, int *vals, int max);
typedef void (SVDCALL *PFN_svd_free)(void *p);
typedef int (SVDCALL *PFN_svd_speak)(SvdVoice *v, const char *text, int flags, int volume,
                                     SvdAudioCallback cb, void *user);
typedef int (SVDCALL *PFN_svd_speak_marked)(SvdVoice *v, const char *text, int flags, int volume,
                                            SvdAudioCallback cb, void *user,
                                            const int *mark_offs, const int *mark_vals, int nmarks);

/* X(name) for every exported function, e.g. SVD_FUNCTIONS(SVD_DECLARE_POINTER) */
#define SVD_FUNCTIONS(X) \
    X(svd_version) X(svd_release) X(svd_sample_rate) X(svd_get_version_info) \
    X(svd_open) X(svd_close) X(svd_clone) \
    X(svd_get_param) X(svd_set_param) X(svd_set_personality) X(svd_personality_name) \
    X(svd_get_voice_info) X(svd_set_voice_info) \
    X(svd_error_text) X(svd_abort) X(svd_set_event_callback) \
    X(svd_load_user_dictionary) X(svd_unload_user_dictionary) \
    X(svd_text_to_phonemes) X(svd_translate) X(svd_strip_trailing_marks) X(svd_free) \
    X(svd_speak) X(svd_speak_marked)
#define SVD_DECLARE_POINTER(name) PFN_##name name;


#ifndef SVD_NO_PROTOTYPES

/* ---- library ---------------------------------------------------------- */

/* SVD_VERSION of the DLL; check it before using newer functions */
SVD_API int SVDCALL svd_version(void);
/* SVD_RELEASE_* */
SVD_API int SVDCALL svd_release(void);
/* SVD_SAMPLE_RATE (the rate of a new voice) */
SVD_API int SVDCALL svd_sample_rate(void);
/* the engine's SVGETVERSIONINFO: version = major << 16 | minor (0.85,
 * 1.04, 1.06 or 1.08), licensee and release date (static strings).  Any
 * pointer may be NULL.  Returns SVD_OK. */
SVD_API int SVDCALL svd_get_version_info(unsigned long *version, const char **registration,
                                         const char **release_date);

/* ---- voices ----------------------------------------------------------- */

/* NULL if out of memory */
SVD_API SvdVoice *SVDCALL svd_open(void);
SVD_API void SVDCALL svd_close(SvdVoice *v);
/* private copy (voice info, speaking mode, sample rate, user dictionary;
 * not the event callback), so speech can run on another thread while the
 * original handle keeps being changed */
SVD_API SvdVoice *SVDCALL svd_clone(SvdVoice *src);

/* SVD_PARAM_*; get returns 0 for a NULL voice or unknown parameter, set
 * returns SVD_OK, SVD_ERR_RANGE or SVD_ERR_HANDLE */
SVD_API int SVDCALL svd_get_param(SvdVoice *v, int param);
SVD_API int SVDCALL svd_set_param(SvdVoice *v, int param, int value);
/* SVD_PERSONALITY_* */
SVD_API int SVDCALL svd_set_personality(SvdVoice *v, int n);
/* NULL if out of range */
SVD_API const char *SVDCALL svd_personality_name(int n);

/* every voice setting at once.  index SVD_VOICE_CURRENT: the voice's
 * settings, 0..19: a personality's preset without changing the voice.
 * size: SVD_VOICEINFO_SIZE, or any other value to leave out the name.
 * set checks pitch, rate, glottal source, F0 perturbation, range and style
 * in that order and stops with SVD_ERR_RANGE at the first bad one (the
 * ones before it stay set); the other fields are not checked. */
SVD_API int SVDCALL svd_get_voice_info(SvdVoice *v, int index, SvdVoiceInfo *info, int size);
SVD_API int SVDCALL svd_set_voice_info(SvdVoice *v, const SvdVoiceInfo *info, int size);

SVD_API const char *SVDCALL svd_error_text(int err);

/* stop svd_speak running in another thread: it returns after the current
 * buffer */
SVD_API void SVDCALL svd_abort(SvdVoice *v);

/* report the events in mask (SVD_EVMASK_*) to cb while this voice speaks;
 * mask 0 or cb NULL turns them off */
SVD_API void SVDCALL svd_set_event_callback(SvdVoice *v, unsigned long mask,
                                           SvdEventCallback cb, void *user);

/* Oct 95 builds only (else SVD_ERR_UNSUPPORTED): an "SVXF" user dictionary
 * looked up before the built-in one when this voice speaks text and in
 * svd_translate(); loading replaces the previous one.  SVD_OK,
 * SVD_ERR_UDICT_*, SVD_ERR_NOMEM or SVD_ERR_HANDLE. */
SVD_API int SVDCALL svd_load_user_dictionary(SvdVoice *v, const char *path);
SVD_API int SVDCALL svd_unload_user_dictionary(SvdVoice *v);

/* ---- translation ------------------------------------------------------ */

/* English text -> phonemes into out[size] (SVTEXTTOPHON), flags SVD_TR_*.
 * Returns 0, SVD_ERR_NOMEM, SVD_ERR_RANGE / SVD_ERR_UNSUPPORTED for bad
 * flags, or if out is too small (the output then ends before a word):
 * Oct 95 -1 - the text offset of the word left out; other releases the
 * number of characters of the current word already read, which may be 0
 * (use svd_translate() to be sure of the whole translation).
 * Before 0x0300 flags were passed on unchanged: the release's own bits. */
SVD_API long SVDCALL svd_text_to_phonemes(const char *text, char *out, long size,
                                          unsigned long flags);

/* text -> phonemes in a new string (release it with svd_free), with the
 * voice's user dictionary (v may be NULL).  For mark i, " {user
 * mark_vals[i]}" goes before the first word starting at or after byte
 * offset mark_offs[i] (ascending); NULL arrays or nmarks 0: none.
 * NULL on failure, with *err (if err is not NULL) = SVD_ERR_NOMEM,
 * SVD_ERR_RANGE or SVD_ERR_UNSUPPORTED; a translation that would not fit
 * even in a large buffer is returned truncated with *err = SVD_ERR_NOMEM,
 * else *err = SVD_OK.  Pass the result to svd_speak with SVD_PHONEMES after
 * svd_strip_trailing_marks() if it has marks. */
SVD_API char *SVDCALL svd_translate(SvdVoice *v, const char *text, unsigned long flags,
                                    const int *mark_offs, const int *mark_vals, int nmarks,
                                    int *err);

/* markers after the last phoneme would form a sentence of their own, which
 * phoneme speech rejects with SVD_ERR_PHONEME.  Removes each trailing
 * " {user n}" in place, storing n in vals in text order (report them
 * yourself after the audio); at most max, or all if vals is NULL (values
 * dropped).  Returns the number removed. */
SVD_API int SVDCALL svd_strip_trailing_marks(char *phonemes, int *vals, int max);

/* release a string returned by svd_translate */
SVD_API void SVDCALL svd_free(void *p);

/* ---- speech ----------------------------------------------------------- */

/* speak text (or phonemes with SVD_PHONEMES); blocks until done, aborted
 * (svd_abort from another thread) or stopped by the callback.  volume
 * 0..100 scales the samples.  Returns SVD_OK or an error code (with
 * SVD_TRIM the first error of the sentences skipped).
 * Optional markers: for text, mark_vals[i] is reported where the word at
 * byte offset mark_offs[i] of the text begins (offsets ascending, the
 * pronunciation is unaffected); markers in phoneme input are written as
 * "{user n}" and mark_offs is ignored. */
SVD_API int SVDCALL svd_speak_marked(SvdVoice *v, const char *text, int flags, int volume,
                                     SvdAudioCallback cb, void *user,
                                     const int *mark_offs, const int *mark_vals, int nmarks);
SVD_API int SVDCALL svd_speak(SvdVoice *v, const char *text, int flags, int volume,
                              SvdAudioCallback cb, void *user);

#endif /* SVD_NO_PROTOTYPES */

#ifdef __cplusplus
}
#endif
#endif
