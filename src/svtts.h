/*
 * svtts.h - portable C89 reimplementation of the SoftVoice text-to-speech
 * engine (SVTTS.DLL / SVTRAN.DLL, SoftVoice Inc. 1993-95).
 *
 * Output: unsigned 8-bit mono PCM at 11025 Hz (or 8000), bit-identical to
 * the original DLLs.
 *
 *   SvVoice *v = sv_open();
 *   sv_set_personality(v, SV_PERSONALITY_FEMALE);
 *   sv_speak(v, "Hello world.", my_sink, my_file);
 *   sv_close(v);
 */
#ifndef SVTTS_H
#define SVTTS_H

/*
 * Release replicated (define for every file of the library, e.g.
 * make DEFS=-DSV_DEC94; default: the April 22 1995 DLLs, see README.md):
 *   SV_DEC94  SVTTS Dec 29 1994 + SVTRAN Dec 28 1994
 *   SV_JUL95  SVTTS Jul 19 1995 + SVTRAN Sep 21 1995
 *   SV_OCT95  SVTTS Oct 21 1995 + SVTRAN Oct 30 1995 (implies SV_JUL95)
 */
#if defined(SV_OCT95) && !defined(SV_JUL95)
#define SV_JUL95
#endif
#if defined(SV_DEC94) && defined(SV_JUL95)
#error "SV_DEC94 cannot be combined with SV_JUL95 or SV_OCT95"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* sv_set_sample_rate(); 11025 Hz is the default and the only rate the
 * original DLLs select */
#define SV_SAMPLE_RATE    11025
#define SV_SAMPLE_RATE_8K 8000

/* error codes (same values as the original) */
#define SV_OK            0
#define SV_ERR_PHONEME   0x1B59   /* phoneme code error */
#define SV_ERR_NOMEM     0x1B5A
#define SV_ERR_HANDLE    0x1B61   /* invalid speech engine handle */
#define SV_ERR_RANGE     0x1B62   /* parameter out of range */
#define SV_ERR_EMBED     0x1B67   /* embedded command error */
#if defined(SV_OCT95)
#define SV_ERR_UDICT_OPEN   0x1B6A   /* can't open user dictionary */
#define SV_ERR_UDICT_EOF    0x1B6B   /* premature EOF on user dictionary */
#define SV_ERR_UDICT_FORMAT 0x1B6C   /* format error in user dictionary */
#endif

/* notification messages passed to the event callback */
#define SV_EV_WORD       0x3EB    /* start of a word */
#define SV_EV_MOUTH      0x3EF    /* mouth shape changed (value 0..) */

/* notification bits for sv_set_event_mask() */
#define SV_EVMASK_WORD   0x01UL
#define SV_EVMASK_MOUTH  0x10UL

/* sv_set_gender(): vocal tract size */
#define SV_GENDER_MALE          0
#define SV_GENDER_FEMALE        1
#define SV_GENDER_CHILD         2
#define SV_GENDER_GIANT         3       /* giant (big) male */

/* sv_set_glottal_source(): glottal source waveform */
#define SV_GLOTTAL_DEFAULT      0
#define SV_GLOTTAL_MALE         1
#define SV_GLOTTAL_FEMALE       2
#define SV_GLOTTAL_CHILD        3
#define SV_GLOTTAL_HIGH         4
#define SV_GLOTTAL_MELLOW       5
#define SV_GLOTTAL_IMPULSE      6
#define SV_GLOTTAL_ODD          7
#define SV_GLOTTAL_COLOSSUS     8

/* sv_set_f0_style(): intonation contour */
#define SV_F0STYLE_NORMAL1      0
#define SV_F0STYLE_NORMAL2      1
#define SV_F0STYLE_MONOTONE     2
#define SV_F0STYLE_SING         3
#define SV_F0STYLE_RANDOM       4

/* sv_set_voicing_mode() */
#define SV_VOICING_NORMAL       0
#define SV_VOICING_BREATHY      1
#define SV_VOICING_WHISPERED    2

/* sv_set_personality(): preset voices (names from sv_personality_name()) */
#define SV_PERSONALITY_MALE          0
#define SV_PERSONALITY_FEMALE        1
#define SV_PERSONALITY_LARGE_MALE    2
#define SV_PERSONALITY_CHILD         3
#define SV_PERSONALITY_GIANT_MALE    4
#define SV_PERSONALITY_MELLOW_FEMALE 5
#define SV_PERSONALITY_MELLOW_MALE   6
#define SV_PERSONALITY_CRISP_MALE    7
#define SV_PERSONALITY_THE_FLY       8
#define SV_PERSONALITY_ROBOTOID      9
#define SV_PERSONALITY_MARTIAN       10
#define SV_PERSONALITY_COLOSSUS      11
#define SV_PERSONALITY_FAST_FRED     12
#define SV_PERSONALITY_OLD_WOMAN     13
#define SV_PERSONALITY_MUNCHKIN      14
#define SV_PERSONALITY_TROLL         15
#define SV_PERSONALITY_NERD          16
#define SV_PERSONALITY_MILKTOAST     17
#define SV_PERSONALITY_TIPSY         18
#define SV_PERSONALITY_CHOIR_BOY     19
#define SV_PERSONALITY_COUNT         20

/* sv_set_speaking_mode() */
#define SV_SPEAK_NATURAL        0
#define SV_SPEAK_WORD           1       /* a pause after every word */
#define SV_SPEAK_SPELL          2       /* letter by letter (sv_speak only) */
#define SV_SPEAK_NONE           3       /* accepted by the original; acts as natural */

typedef struct SvVoice SvVoice;

/* receives PCM in the original's wave buffers: 8192 bytes at the start of
 * each sentence, then 4096 (SV_DEC94: 3000 throughout); the last buffer of
 * a sentence is padded with silence (0x80) */
typedef void (*SvSink)(void *user, const unsigned char *pcm, long n);
/* msg: SV_EV_*, ms: time since the start of the sentence */
typedef void (*SvEvent)(void *user, int msg, int value, long ms);

SvVoice *sv_open(void);
void sv_close(SvVoice *v);

/* voice parameters: SV_OK, SV_ERR_RANGE outside the original's ranges,
 * SV_ERR_HANDLE for a NULL voice */
int sv_set_rate(SvVoice *v, int wpm);              /* 20..500 */
int sv_set_pitch(SvVoice *v, int hz);              /* 10..2000 */
int sv_set_gender(SvVoice *v, int g);              /* SV_GENDER_* */
int sv_set_glottal_source(SvVoice *v, int g);      /* SV_GLOTTAL_* */
int sv_set_f0_perturb(SvVoice *v, int n);          /* 0..500 */
int sv_set_f0_range(SvVoice *v, int n);            /* 0..500 */
int sv_set_f0_style(SvVoice *v, int n);            /* SV_F0STYLE_* */
int sv_set_vowel_factor(SvVoice *v, int n);
int sv_set_voicing_mode(SvVoice *v, int n);        /* SV_VOICING_* */
int sv_set_personality(SvVoice *v, int n);         /* SV_PERSONALITY_* */
int sv_set_speaking_mode(SvVoice *v, int n);       /* SV_SPEAK_* */
int sv_set_av_bias(SvVoice *v, int n);
int sv_set_ah_bias(SvVoice *v, int n);
int sv_set_af_bias(SvVoice *v, int n);
void sv_set_event_mask(SvVoice *v, unsigned long mask, SvEvent fn, void *user);

/* SV_SAMPLE_RATE or SV_SAMPLE_RATE_8K, else SV_ERR_RANGE; takes effect with
 * the next sv_narrate/sv_speak.  8000 Hz is the original synthesizer's
 * unused 8 kHz mode (formants scaled by 11/8 into the 11025 Hz tables),
 * bit-identical to the DLL with the rate patched, including its flaw: F4,
 * F5 and their bandwidths are rescaled in their smoothing state every
 * frame, so they soon sit on the table limits. */
int sv_set_sample_rate(SvVoice *v, long hz);

/* generic access through the individual setters; sv_get_param returns 0
 * for a NULL voice or unknown parameter */
typedef enum {
    SV_PARAM_RATE, SV_PARAM_PITCH, SV_PARAM_GENDER, SV_PARAM_GLOTTAL,
    SV_PARAM_PERTURB, SV_PARAM_F0RANGE, SV_PARAM_F0STYLE, SV_PARAM_VFACTOR,
    SV_PARAM_VOICING, SV_PARAM_AVBIAS, SV_PARAM_AHBIAS, SV_PARAM_AFBIAS,
    SV_PARAM_SPEAKMODE,
    SV_PARAM_SAMPLE_RATE,       /* Hz, sv_set_sample_rate() */
    SV_PARAM_COUNT
} SvParam;
int sv_get_param(SvVoice *v, SvParam p);
int sv_set_param(SvVoice *v, SvParam p, int value);

/* drop the silence padding of each sentence's last wave buffer */
void sv_set_trim(SvVoice *v, int on);

/* "{user n}" in phonemes (or "{{user n}}" in text) reports n, without
 * changing the audio, before the buffer holding the following phoneme is
 * delivered; `sample` is its position among the samples this
 * sv_narrate/sv_speak call has handed to the sink. */
typedef void (*SvMarkCallback)(void *user, int value, long sample);
void sv_set_mark_callback(SvVoice *v, SvMarkCallback fn, void *user);

/* on a phoneme or embedded-command error, skip that sentence and go on
 * (the original stops narrating); the first error is still returned */
void sv_set_skip_errors(SvVoice *v, int on);

/* stop a narration running in another thread (SVABORT): sv_narrate and
 * sv_speak return after the current buffer */
void sv_abort(SvVoice *v);

/* the original's 0x6A-byte SVVOICEINFO (field meanings from SoftVoice's
 * SVTTSVOICEINFO, X40 svtts.h 2004).  Comments: byte offset, the embedded
 * command that changes the value in {braces}; "not used" fields are never
 * read by the narration code. */
typedef struct {
    short name_ptr_off;      /* +00 lpszVoiceName: far pointer to the name, */
    short name_ptr_seg;      /* +02 offset/segment; not used here (0) */
    short pitch;             /* +04 Hz, 10..2000 {pitch} */
    short rate;              /* +06 words per minute, 20..500 {rate} */
    short gender;            /* +08 vocal tract, SV_GENDER_* {tract} */
    short glottal;           /* +0A SV_GLOTTAL_* {glot} */
    short voicing;           /* +0C SV_VOICING_* {voicing} */
    short tone;              /* +0E spectral tilt offset {tone} */
    short f0style;           /* +10 SV_F0STYLE_* {f0style} */
    short f0range;           /* +12 intonation range in %, 0..500 {f0range} */
    short perturb;           /* +14 F0 jitter, 0..500 {perturb} */
    short hoarse;            /* +16 hoarseness in % {hoarse}: not used */
    short f0up;              /* +18 F0 smoothing for rising pitch {f0up} */
    short f0down;            /* +1A F0 smoothing for falling pitch {f0down} */
    short diplo;             /* +1C diplophonic pulsing amount {diplo}: not used */
    short diplo_max;         /* +1E maximum diplophonic %: not used (25 in
                                every preset) */
    short diplo_thresh;      /* +20 pitch in Hz below which diplophonia
                                begins: not used (110 in every preset) */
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
    short f4;                /* +40 F4 in Hz ({f4bias} is not applied) */
    short b4;                /* +42 B4 in Hz ({b4bias} is not applied) */
    short f5;                /* +44 F5 in Hz ({f5bias} is not applied) */
    short b5;                /* +46 B5 in Hz ({b5bias} is not applied) */
    short octave;            /* +48 octave offset of sung notes ({c4} etc.) */
    char name[32];           /* +4A personality name */
} SvVoiceInfo;

/* `size` of the voice info calls (cbSize): SV_VOICEINFO_SIZE copies the
 * whole block, any other value only +04..+48 (not the name pointer or name) */
#define SV_VOICEINFO_SIZE 0x6A
/* sv_get_voice_info `index` for the voice's current settings */
#define SV_VOICE_CURRENT  0xFF

/* SVGETVOICEINFO: SV_VOICE_CURRENT gives the voice's settings, 0..19 the
 * preset of that personality without changing the voice (with the full
 * size the name is filled in, at most 31 characters + NUL).  SV_ERR_RANGE
 * for other indices, SV_ERR_HANDLE for a NULL voice.  The name pointer
 * words +00/+02 are left alone for a preset and copied for the current
 * settings. */
int sv_get_voice_info(SvVoice *v, int index, SvVoiceInfo *info, int size);
/* SVSETVOICEINFO: pitch, rate, glottal source, F0 perturbation, F0 range
 * and F0 style go through their setters in that order; at the first out
 * of range SV_ERR_RANGE is returned (the ones before it stay set) and
 * nothing else changes.  Otherwise the block is copied (`size` as above);
 * the other fields are not checked, as in the original. */
int sv_set_voice_info(SvVoice *v, const SvVoiceInfo *info, int size);

const char *sv_personality_name(int n);            /* NULL if out of range */
const char *sv_error_text(int err);

/* SoftVoice's SVTTSVERSIONINFO, with the replicated release's values:
 *
 *   build      version      registration          release date        voice info
 *   SV_DEC94   0x00000055   Willow Pond           December 28, 1994   0x4A
 *   (April)    0x00010004   Willow Pond           April 22, 1995      0x6A
 *   SV_JUL95   0x00010006   Theatrix Interactive  July 19, 1995       0x6A
 *   SV_OCT95   0x00010008   Theatrix Interactive  October 21, 1995    0x6A
 *
 * version = major << 16 | minor (0.85, 1.04, 1.06, 1.08).  The Dec 1994
 * voice info block has no name, but the voice info calls here always use
 * the 0x6A-byte SvVoiceInfo. */
typedef struct {
    unsigned long version;           /* ulVersion */
    const char *registration;        /* lpszRegistration: licensee */
    const char *release_date;        /* lpszReleaseDate */
    unsigned short voice_info_size;  /* cbVoiceInfoLength */
} SvVersionInfo;
/* SVGETVERSIONINFO: SV_OK, or SV_ERR_RANGE for a NULL info (unchecked in
 * the original).  The strings are static. */
int sv_get_version_info(SvVersionInfo *info);

/* speak a phoneme string (SVNARRATE).  Returns SV_OK or an error code. */
int sv_narrate(SvVoice *v, const char *phonemes, SvSink sink, void *user);

/* translator flags; the original's bit values depend on the release */
#if defined(SV_JUL95)
#define SV_TR_STRESS_ALL      0x0002UL  /* stress every unstressed word */
#define SV_TR_WORD_SYNC       0x0008UL  /* " @w<n> " before each word, n = its
                                           offset in the text */
#define SV_TR_NO_EMBED        0x0010UL  /* no {{...}} pass-through */
#define SV_TR_QUESTION_PERIOD 0x0040UL  /* "?" becomes "." as in the earlier
                                           releases */
#else
#define SV_TR_STRESS_ALL      0x0001UL
#endif
#if defined(SV_OCT95)
#define SV_TR_SPELL_CHARS     0x0004UL  /* name every character ("ABC!" ->
                                           EY5 BIY5 SIY5 EH1KSKLAXMEY5SHUN
                                           POY5NT), ", " between words */
#endif
/* not in the original: skip the character where the original loops
 * forever on some malformed numbers (e.g. "(10000)"), filling the output
 * with ", " */
#define SV_TR_ROBUST 0x0100UL
/* not in the original: SV_TR_SPELL_CHARS in every build ("3.1" -> THRIY5
 * POY5NT WAH5N), but characters >= 0x80 are skipped instead of filling the
 * output.  "{{...}}" at a word start is still passed through. */
#define SV_TR_SPELL  0x0200UL

/* English text -> phonemes (SVTEXTTOPHON).  Returns 0, SV_ERR_NOMEM, or if
 * out is too small (the output then ends before a word): SV_OCT95 -1 - the
 * text offset of the word left out; other builds, as the original, the
 * number of characters of the current word already read, which may be 0
 * (so 0 does not prove the output is complete: sv_translate() checks). */
long sv_text_to_phonemes(const char *text, char *out, long size, unsigned long flags);

/* as sv_text_to_phonemes, and insert " {user vals[i]}" before the first
 * word starting at or after text offset offs[i] (ascending; markers past
 * the last word go at the end).  The phonemes are otherwise unchanged. */
long sv_text_to_phonemes_marked(const char *text, char *out, long size, unsigned long flags,
                                const long *offs, const int *vals, int n);

/* sv_text_to_phonemes_marked() into a malloc'd string (free() it), doubling
 * the buffer until the translation fits; after three doublings the
 * truncated result is returned with *err = SV_ERR_NOMEM (sv_speak speaks
 * it).  offs/vals may be NULL when n is 0; v (SV_OCT95: its user
 * dictionary) may be NULL; flags are not taken from the voice.  NULL on
 * failure with *err (if err is not NULL) = SV_ERR_NOMEM, or SV_ERR_RANGE
 * for a NULL text. */
char *sv_translate(SvVoice *v, const char *text, unsigned long flags,
                   const long *offs, const int *vals, int n, int *err);

/* before passing a marked translation to sv_narrate(): markers at the very
 * end (words without phonemes at the end of the text) would form a
 * sentence of their own, which sv_narrate() rejects with SV_ERR_PHONEME.
 * Removes each trailing " {user n}" in place, storing n in vals in text
 * order (report them after the audio, as sv_speak_marked() does); at most
 * max, or all if vals is NULL (values dropped).  Returns the number removed. */
int sv_strip_trailing_marks(char *phonemes, int *vals, int max);

/* a new voice with src's voice info, speaking mode, sample rate and
 * (SV_OCT95) a copy of its user dictionary, e.g. to speak on another thread.
 * Not copied: callbacks, sv_set_trim/sv_set_skip_errors, and state left by
 * embedded commands.  NULL if out of memory or src is NULL. */
SvVoice *sv_clone(SvVoice *src);

/* translate (SV_TR_ROBUST, plus SV_TR_SPELL in SV_SPEAK_SPELL mode) and speak */
int sv_speak(SvVoice *v, const char *text, SvSink sink, void *user);

/* as sv_speak, and the mark callback gets vals[i] where the first word
 * starting at or after text offset offs[i] (ascending) begins.  Markers
 * after the last phoneme are reported after the audio, with sample = the
 * number of samples delivered, unless sv_abort stopped the speech. */
int sv_speak_marked(SvVoice *v, const char *text, const long *offs, const int *vals, int n,
                    SvSink sink, void *user);

/* as sv_speak, and if phonemes is not NULL store the phoneme string in
 * *phonemes (malloc'd, free() it; NULL if the translation failed), also
 * when narration fails.  The original's SVTTS (translator flag 0x80). */
int sv_speak_phonemes(SvVoice *v, const char *text, SvSink sink, void *user, char **phonemes);

/* sv_speak_marked() + sv_speak_phonemes(): *phonemes is the whole marked
 * translation, trailing markers included (NULL on failure before
 * narration); use sv_strip_trailing_marks() before sv_narrate() on it. */
int sv_speak_phonemes_marked(SvVoice *v, const char *text, const long *offs, const int *vals,
                             int n, SvSink sink, void *user, char **phonemes);

#if defined(SV_OCT95)
/* SvLoadUserDictionary / SvUnloadUserDictionary: an "SVXF" file looked up
 * before the built-in dictionary by sv_speak() and
 * sv_text_to_phonemes_voice(); loading replaces the previous one.  Return
 * SV_OK, SV_ERR_UDICT_*, SV_ERR_NOMEM or SV_ERR_HANDLE. */
int sv_load_user_dictionary(SvVoice *v, const char *path);
int sv_unload_user_dictionary(SvVoice *v);
/* sv_text_to_phonemes_marked() with the voice's user dictionary (SVTEXTTOPHON
 * with a speech handle); v may be NULL */
long sv_text_to_phonemes_voice(SvVoice *v, const char *text, char *out, long size,
                               unsigned long flags, const long *offs, const int *vals, int n);
#endif

#ifdef __cplusplus
}
#endif
#endif
