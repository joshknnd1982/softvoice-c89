/*
 * sv_api.c - public interface: voices, parameter setters and the
 * narration driver (original: SVOPENSPEECH, SVSET*, SVNARRATE, the
 * sentence routine at seg1:2262 and NARRATORWNDPROC's buffer refill).
 */
#include <stdlib.h>
#include <string.h>
#include "svtts.h"
#include "sv_ctx.h"
#include "sv_tran.h"
#include "sv_tables.h"

struct SvVoice {
    SvSettings s;            /* voice+32 */
    sv_u32 mode;             /* voice+2E speaking mode */
    int spell;               /* SV_SPEAK_SPELL: sv_speak spells (SV_TR_SPELL) */
    unsigned long evmask;    /* SVNARRATE notification flags */
    SvEvent event;
    void *event_user;
    sv_u8 rt[SV_RT_SIZE];    /* run-time DGROUP bytes, kept between calls */
    int rt_init;
    volatile int abort_req;
    int trim;                /* deliver only real samples (no buffer padding) */
    long srate;              /* output sample rate (N+26 when narrating) */
    int skip_errors;         /* skip a bad sentence instead of stopping */
    SvMarkCallback mark;
    void *mark_user;
#if defined(SV_OCT95)
    SvUserDict udict;        /* SvLoadUserDictionary */
#endif
};

/* Voice near pointer and timeGetTime() in the "speech started/done"
 * records, as in the reference environment.  They only reach the output
 * when the signal overdrives the clipping table (see sv_synth.c). */
#if defined(SV_JUL95)
/* July/October 1995 also write the record at "sentence started" (0x3EA);
 * the reference clock advances 10 ms per read, two reads per sentence */
#ifdef SV_OCT95
#define RT_HANDLE 0x6BF8
#else
#define RT_HANDLE 0x67C8
#endif
#define RT_TIME   1030UL
#define RT_TIME_STEP 20UL
#else
#define RT_HANDLE 0x6918
#define RT_TIME   1020UL
#endif
#define RT_USER   0x004F0000UL

/* wave buffer sizes: first buffer of a sentence, then the following ones;
 * buffers SVNARRATE queues for each sentence however short it is */
#ifdef SV_DEC94
#define BUF_FIRST 3000L
#define BUF_NEXT  3000L
#define BUF_MIN   2
#else
#define BUF_FIRST 0x2000L
#define BUF_NEXT  0x1000L
#define BUF_MIN   1
#endif

void *sv_calloc_cmds(SvCtx *c, long n)
{
    (void)c;
    return calloc((size_t)n, sizeof(SvCmd));
}

SvVoice *sv_open(void)
{
    SvVoice *v = (SvVoice *)calloc(1, sizeof *v);
    if (!v) return NULL;
    sv_load_preset(&v->s, 0, 1);
    v->srate = SV_SAMPLE_RATE;
    return v;
}

void sv_close(SvVoice *v)
{
#if defined(SV_OCT95)
    if (v) sv_udict_free(&v->udict);
#endif
    free(v);
}

#if defined(SV_OCT95)
int sv_load_user_dictionary(SvVoice *v, const char *path)
{
    if (!v) return SV_ERR_HANDLE;
    return (int)sv_udict_load(&v->udict, path);
}

int sv_unload_user_dictionary(SvVoice *v)
{
    if (!v) return SV_ERR_HANDLE;
    sv_udict_free(&v->udict);
    return SV_OK;
}

long sv_text_to_phonemes_voice(SvVoice *v, const char *text, char *out, long size,
                               unsigned long flags, const long *offs, const int *vals, int n)
{
    return sv_tran_ud(v ? &v->udict : NULL, text, out, size, flags, offs, vals, n, NULL);
}
#endif

/* range check; the field is stored only when it returns SV_OK */
static int check(const SvVoice *v, long val, long lo, long hi)
{
    if (!v) return SV_ERR_HANDLE;
    if (val < lo || val > hi) return SV_ERR_RANGE;
    return SV_OK;
}
#define SET_FIELD(field, lo, hi) \
    { int rc = check(v, n, lo, hi); if (rc == SV_OK) v->s.field = (sv_s16)n; return rc; }
#define ANY_LO (-32768L)
#define ANY_HI 65535L

int sv_set_rate(SvVoice *v, int n)            SET_FIELD(rate, 20, 500)
int sv_set_pitch(SvVoice *v, int n)           SET_FIELD(pitch, 10, 2000)
int sv_set_gender(SvVoice *v, int n)          SET_FIELD(gender, SV_GENDER_MALE, SV_GENDER_GIANT)
int sv_set_glottal_source(SvVoice *v, int n)  SET_FIELD(glottal, SV_GLOTTAL_DEFAULT, SV_GLOTTAL_COLOSSUS)
int sv_set_f0_perturb(SvVoice *v, int n)      SET_FIELD(perturb, 0, 500)
int sv_set_f0_range(SvVoice *v, int n)        SET_FIELD(f0range, 0, 500)
int sv_set_f0_style(SvVoice *v, int n)        SET_FIELD(f0style, SV_F0STYLE_NORMAL1, SV_F0STYLE_RANDOM)
int sv_set_vowel_factor(SvVoice *v, int n)    SET_FIELD(vfactor, ANY_LO, ANY_HI)
int sv_set_voicing_mode(SvVoice *v, int n)    SET_FIELD(voicing, SV_VOICING_NORMAL, SV_VOICING_WHISPERED)
int sv_set_av_bias(SvVoice *v, int n)         SET_FIELD(avbias, ANY_LO, ANY_HI)
int sv_set_ah_bias(SvVoice *v, int n)         SET_FIELD(ahbias, ANY_LO, ANY_HI)
int sv_set_af_bias(SvVoice *v, int n)         SET_FIELD(afbias, ANY_LO, ANY_HI)

int sv_set_personality(SvVoice *v, int n)
{
    if (!v) return SV_ERR_HANDLE;
    if (n < 0 || n >= SV_PERSONALITY_COUNT) return SV_ERR_RANGE;
    sv_load_preset(&v->s, n, 1);
    return SV_OK;
}

int sv_set_speaking_mode(SvVoice *v, int n)
{
    if (!v) return SV_ERR_HANDLE;
    if (n < SV_SPEAK_NATURAL || n > SV_SPEAK_NONE) return SV_ERR_RANGE;
    v->mode = n == SV_SPEAK_WORD ? 0x20 : 0;
    v->spell = n == SV_SPEAK_SPELL;
    return SV_OK;
}

int sv_set_sample_rate(SvVoice *v, long hz)
{
    if (!v) return SV_ERR_HANDLE;
    if (hz != SV_SAMPLE_RATE && hz != SV_SAMPLE_RATE_8K) return SV_ERR_RANGE;
    v->srate = hz;
    return SV_OK;
}

int sv_get_param(SvVoice *v, SvParam p)
{
    if (!v) return 0;
    switch (p) {
    case SV_PARAM_SAMPLE_RATE: return (int)v->srate;
    case SV_PARAM_RATE:      return v->s.rate;
    case SV_PARAM_PITCH:     return v->s.pitch;
    case SV_PARAM_GENDER:    return v->s.gender;
    case SV_PARAM_GLOTTAL:   return v->s.glottal;
    case SV_PARAM_PERTURB:   return v->s.perturb;
    case SV_PARAM_F0RANGE:   return v->s.f0range;
    case SV_PARAM_F0STYLE:   return v->s.f0style;
    case SV_PARAM_VFACTOR:   return v->s.vfactor;
    case SV_PARAM_VOICING:   return v->s.voicing;
    case SV_PARAM_AVBIAS:    return v->s.avbias;
    case SV_PARAM_AHBIAS:    return v->s.ahbias;
    case SV_PARAM_AFBIAS:    return v->s.afbias;
    case SV_PARAM_SPEAKMODE:
        return v->spell ? SV_SPEAK_SPELL : v->mode == 0x20 ? SV_SPEAK_WORD : SV_SPEAK_NATURAL;
    default:                 return 0;
    }
}

int sv_set_param(SvVoice *v, SvParam p, int n)
{
    switch (p) {
    case SV_PARAM_RATE:      return sv_set_rate(v, n);
    case SV_PARAM_PITCH:     return sv_set_pitch(v, n);
    case SV_PARAM_GENDER:    return sv_set_gender(v, n);
    case SV_PARAM_GLOTTAL:   return sv_set_glottal_source(v, n);
    case SV_PARAM_PERTURB:   return sv_set_f0_perturb(v, n);
    case SV_PARAM_F0RANGE:   return sv_set_f0_range(v, n);
    case SV_PARAM_F0STYLE:   return sv_set_f0_style(v, n);
    case SV_PARAM_VFACTOR:   return sv_set_vowel_factor(v, n);
    case SV_PARAM_VOICING:   return sv_set_voicing_mode(v, n);
    case SV_PARAM_AVBIAS:    return sv_set_av_bias(v, n);
    case SV_PARAM_AHBIAS:    return sv_set_ah_bias(v, n);
    case SV_PARAM_AFBIAS:    return sv_set_af_bias(v, n);
    case SV_PARAM_SPEAKMODE: return sv_set_speaking_mode(v, n);
    case SV_PARAM_SAMPLE_RATE: return sv_set_sample_rate(v, n);
    default:                 return SV_ERR_RANGE;
    }
}

void sv_set_mark_callback(SvVoice *v, SvMarkCallback fn, void *user)
{
    if (!v) return;
    v->mark = fn;
    v->mark_user = user;
}

void sv_set_skip_errors(SvVoice *v, int on)
{
    if (v) v->skip_errors = on != 0;
}

void sv_set_trim(SvVoice *v, int on)
{
    if (v) v->trim = on != 0;
}

void sv_abort(SvVoice *v)
{
    if (v) v->abort_req = 1;
}

void sv_set_event_mask(SvVoice *v, unsigned long mask, SvEvent fn, void *user)
{
    if (!v) return;
    v->evmask = mask;
    v->event = fn;
    v->event_user = user;
}

/* C35A: copy a voice info block; the full size copies all of it, any
 * other size only the parameters +04..+48 */
static void copy_voice_info(SvVoiceInfo *dst, const SvVoiceInfo *src, int size)
{
    if (size == SV_VOICEINFO_SIZE) {
        *dst = *src;
    } else {
        SvVoiceInfo keep = *dst;
        *dst = *src;
        dst->name_ptr_off = keep.name_ptr_off;
        dst->name_ptr_seg = keep.name_ptr_seg;
        memcpy(dst->name, keep.name, sizeof dst->name);
    }
}

/* SVGETVOICEINFO (CDFA) */
int sv_get_voice_info(SvVoice *v, int index, SvVoiceInfo *info, int size)
{
    if (!v) return SV_ERR_HANDLE;
    if (index == SV_VOICE_CURRENT)
        copy_voice_info(info, &v->s, size);
    else if (index >= 0 && index < SV_PERSONALITY_COUNT)
        sv_load_preset(info, index, size == SV_VOICEINFO_SIZE);   /* C1E0 */
    else
        return SV_ERR_RANGE;
    return SV_OK;
}

/* SVSETVOICEINFO (CD44): the checked fields go through their setters
 * first, which already store them; the copy follows only if all pass */
int sv_set_voice_info(SvVoice *v, const SvVoiceInfo *info, int size)
{
    if (!v) return SV_ERR_HANDLE;
    if (sv_set_pitch(v, info->pitch) || sv_set_rate(v, info->rate) ||
        sv_set_glottal_source(v, info->glottal) || sv_set_f0_perturb(v, info->perturb) ||
        sv_set_f0_range(v, info->f0range) || sv_set_f0_style(v, info->f0style))
        return SV_ERR_RANGE;
    copy_voice_info(&v->s, info, size);
    return SV_OK;
}

/* SVGETVERSIONINFO (CD02): constants only, no handle; the values come
 * from the DLL's code and strings (sv_tables.c) */
int sv_get_version_info(SvVersionInfo *info)
{
    if (!info) return SV_ERR_RANGE;
    info->version = sv_version;
    info->registration = sv_registration;
    info->release_date = sv_release_date;
    info->voice_info_size = sv_voiceinfo_len;
    return SV_OK;
}

const char *sv_personality_name(int n)
{
    return (n < 0 || n >= SV_PERSONALITY_COUNT) ? NULL : sv_personality_names[n];
}

const char *sv_error_text(int err)
{
    static const char *const txt[] = {
        "No error", "Phoneme code error",
#if defined(SV_DEC94)
        "Can't allocate internal (PSD) memory",
        "Can't allocate internal (COEF) memory",
        "Can't allocate waveform header",
        "Can't allocate waveform data block",
        "Can't lock memory block",
        "waveOutPrepareHeader error",
        "waveOutWrite error",
#else
#if defined(SV_OCT95)
        "Can't allocate necessary memory",
#else
        "Internal Error - Can't allocate PSD memory",
#endif
        "Internal Error - Can't allocate COEF memory",
        "Internal Error - Can't allocate waveform header",
        "Internal Error - Can't allocate waveform data block",
        "Internal Error - Can't lock memory block",
        "Internal Error - waveOutPrepareHeader error",
        "Internal Error - waveOutWrite error",
#endif
        "Invalid speech engine handle", "Parameter out of range",
        "No waveOut devices installed", "Audio format not supported",
        "Can't open waveOut device", "Speech device busy",
        "Embedded command error",
#ifndef SV_DEC94
        "Override abort failed",
        "Internal Error - Can't create window",
#endif
#ifdef SV_OCT95
        "Can't open user dictionary",
        "Premature EOF on user dictionary",
        "Format error in user dictionary",
        "Evaluation period has expired (demo versions only)",
#endif
        "Error index out of range"
    };
    const int last = (int)(sizeof txt / sizeof txt[0]) - 1;   /* the out-of-range text */
    int i = err == 0 ? 0 : err - 0x1B58;
    if (i < 0 || i >= last) i = last;
    return txt[i];
}

static void free_sentence(SvCtx *c)
{
    free(c->blk); c->blk = NULL;
    free(c->rec); c->rec = NULL;
    free(c->cmds); c->cmds = NULL;
    free(c->syblk); c->syblk = NULL;
    free(c->frames); c->frames = NULL;
    c->nframes = 0;
    free(c->marks); c->marks = NULL;
    c->nmarks = c->nextmark = 0;
}

/* one sentence: phoneme parse through frame generation (2262) */
static int sentence(SvCtx *c)
{
    int rc;
    c->cap = (int)((c->sentlen + 5) * 2);
    c->blk = (sv_u8 *)calloc((size_t)c->cap * 3, 1);
    c->rec = (SvRec *)calloc((size_t)c->cap, sizeof(SvRec));
    if (!c->blk || !c->rec) return SV_ERR_NOMEM;
    c->ph = c->blk; c->st = c->ph + c->cap; c->fl = c->st + c->cap;
    if ((rc = sv_parse(c)) != 0) return rc;
    sv_mark_syllables(c);
    sv_apply_rules(c);
    sv_syllabify(c);
    if (sv_alloc_syllables(c) != 0) return SV_ERR_NOMEM;
    sv_syllable_stress(c);
    sv_intonation(c);
    sv_rec_flags(c);
    sv_durations(c);
    sv_tempo(c);
    c->fl[2] |= 0x0a;
    if ((rc = sv_alloc_frames(c)) != 0) return rc;
    sv_frames(c);
    sv_pitch_interp(c);
    sv_pitch_smooth(c);
    sv_pitch_smooth(c);
    sv_modulation(c);
    if (sv_collect_marks(c) != 0) return SV_ERR_NOMEM;
    return 0;
}

static void mark_relay(void *user, int value, long sample)
{
    SvVoice *v = (SvVoice *)user;
    if (v->mark) v->mark(v->mark_user, value, sample);
}

int sv_narrate(SvVoice *v, const char *phonemes, SvSink sink, void *user)
{
    SvCtx *c;
    int rc = 0, first = 1;
#ifdef SV_JUL95
    sv_u32 rt_time = RT_TIME;
#endif
    long delivered = 0;          /* samples handed to the sink so far */
    int err = 0;                 /* first skipped error (skip_errors) */
    sv_u8 *buf;
    if (!v) return SV_ERR_HANDLE;
    v->abort_req = 0;
    c = (SvCtx *)calloc(1, sizeof *c);
    buf = (sv_u8 *)malloc((size_t)BUF_FIRST);
    if (!c || !buf) { free(c); free(buf); return SV_ERR_NOMEM; }
    if (!v->rt_init) {
        sv_rt_init(v->rt);
        v->rt_init = 1;
    }
    memcpy(c->rt, v->rt, SV_RT_SIZE);
    sv_rt_busy(c, 1);
    sv_narr_init(c, &v->s, v->mode | (sv_u32)v->evmask);
    c->srate = (sv_s16)v->srate;     /* BF59 fixes it at 11025 */
    c->evflags = c->mode;
    c->event = v->event;
    c->event_user = v->event_user;
    c->mark_fn = (SvMarkFn)0;
    c->mark_user = v;
    c->text = phonemes;
    for (;;) {
        long n = 0;
        c->textpos += c->sentlen;                 /* 7D98 */
        while (c->text[c->textpos + n]) {
            char ch = c->text[c->textpos + n++];
            if (ch == '.' || ch == '?') break;
        }
        c->sentlen = n;
        if (!n || v->abort_req) break;
        rc = sentence(c);
        if (rc) {
            free_sentence(c);
            if (v->skip_errors && rc != SV_ERR_NOMEM) { err = rc; rc = 0; continue; }
            break;
        }
        {
            long len = BUF_FIRST;
            long k = 0;                       /* wave buffer of this sentence */
            c->mark_base = delivered;
            c->mark_fn = v->mark ? mark_relay : (SvMarkFn)0;
            sv_synth_start(c);
            while ((c->synth_active || k < BUF_MIN) && !v->abort_req) {
                long real;
                sv_rt_buffer(c, k++);
                real = sv_synth_run(c, buf, len);
                if (!v->trim) { if (sink) sink(user, buf, len); delivered += len; }
                else if (real > 0) { if (sink) sink(user, buf, real); delivered += real; }
                if (first && len == BUF_FIRST) {
                    sv_rt_start(c, RT_HANDLE, RT_TIME, RT_USER);
                    first = 0;
                }
#ifdef SV_JUL95
                else if (k == 1) {            /* 0x3EA record of a later sentence */
                    rt_time += RT_TIME_STEP;
                    sv_rt_start(c, RT_HANDLE, rt_time, RT_USER);
                }
#endif
                len = BUF_NEXT;
            }
        }
        free_sentence(c);
    }
    sv_rt_done(c, RT_HANDLE, RT_TIME, RT_USER);
    sv_rt_busy(c, 0);
    memcpy(v->rt, c->rt, SV_RT_SIZE);
    free(buf);
    free(c);
    return rc ? rc : err;
}

char *sv_translate(SvVoice *v, const char *text, unsigned long flags,
                   const long *offs, const int *vals, int n, int *err)
{
    long size, r;
    int tries, cut;
    char *ph;
    if (err) *err = SV_OK;
    if (!text) { if (err) *err = SV_ERR_RANGE; return NULL; }
    if (n < 0) n = 0;
    size = (long)strlen(text) * ((flags & SV_TR_SPELL) ? 24 : 8) + 24L * n + 256;
    for (tries = 0;; tries++) {
        ph = (char *)malloc((size_t)size);
        if (!ph) break;
#if defined(SV_OCT95)
        r = sv_tran_ud(v ? &v->udict : NULL, text, ph, size, flags, offs, vals, n, &cut);
#else
        (void)v;
        r = sv_tran_ud(NULL, text, ph, size, flags, offs, vals, n, &cut);
#endif
        /* a runaway translation (a malformed number without SV_TR_ROBUST,
         * some high-bit input) fills any buffer: after 3 doublings keep the
         * truncated result and say so */
        if (r != SV_TRERR_NOMEM && (!cut || tries >= 3)) {
            if (cut && err) *err = SV_ERR_NOMEM;
            return ph;
        }
        free(ph);
        if (r == SV_TRERR_NOMEM) break;
        size *= 2;
    }
    if (err) *err = SV_ERR_NOMEM;
    return NULL;
}

SvVoice *sv_clone(SvVoice *src)
{
    SvVoice *v;
    if (!src) return NULL;
    v = sv_open();
    if (!v) return NULL;
    v->s = src->s;
    v->mode = src->mode;
    v->spell = src->spell;
    v->srate = src->srate;
#if defined(SV_OCT95)
    if (src->udict.data) {
        v->udict = src->udict;
        v->udict.data = (unsigned char *)malloc((size_t)src->udict.size + 1);
        if (!v->udict.data) { free(v); return NULL; }
        memcpy(v->udict.data, src->udict.data, (size_t)src->udict.size + 1);
    }
#endif
    return v;
}

int sv_speak(SvVoice *v, const char *text, SvSink sink, void *user)
{
    return sv_speak_phonemes(v, text, sink, user, NULL);
}

static unsigned long speak_flags(const SvVoice *v)
{
    return SV_TR_ROBUST | (v->spell ? SV_TR_SPELL : 0);   /* SV_SPEAK_SPELL */
}

int sv_speak_phonemes(SvVoice *v, const char *text, SvSink sink, void *user, char **phonemes)
{
    char *ph;
    int rc;
    if (phonemes) *phonemes = NULL;
    if (!v) return SV_ERR_HANDLE;
    ph = sv_translate(v, text, speak_flags(v), NULL, NULL, 0, &rc);
    if (!ph) return rc;
    rc = sv_narrate(v, ph, sink, user);
    if (phonemes) {
        /* hand back the phonemes, shrunk to fit */
        char *p = (char *)realloc(ph, strlen(ph) + 1);
        *phonemes = p ? p : ph;
    } else {
        free(ph);
    }
    return rc;
}

/* sv_speak_marked: counts the samples, for the markers after the audio */
typedef struct { SvSink sink; void *user; long samples; } Counted;

static void counted_sink(void *user, const unsigned char *pcm, long n)
{
    Counted *c = (Counted *)user;
    c->samples += n;
    c->sink(c->user, pcm, n);
}

/* also cuts the space before each marker: a space left behind would add a
 * silent sentence buffer */
int sv_strip_trailing_marks(char *phonemes, int *vals, int max)
{
    long e;
    int k = 0, i;
    if (!phonemes) return 0;
    e = (long)strlen(phonemes);
    while (e > 0 && phonemes[e - 1] == '}' && (!vals || k < max)) {
        long b = e - 1;
        while (b > 0 && phonemes[b] != '{') b--;
        if (b < 1 || phonemes[b - 1] != ' ' || strncmp(phonemes + b, "{user ", 6)) break;
        if (vals) vals[k] = atoi(phonemes + b + 6);
        k++;
        e = b - 1;
    }
    phonemes[e] = 0;
    if (vals)                   /* collected from the end: into text order */
        for (i = 0; i < k / 2; i++) {
            int t = vals[i];
            vals[i] = vals[k - 1 - i];
            vals[k - 1 - i] = t;
        }
    return k;
}

int sv_speak_marked(SvVoice *v, const char *text, const long *offs, const int *vals, int n,
                    SvSink sink, void *user)
{
    return sv_speak_phonemes_marked(v, text, offs, vals, n, sink, user, NULL);
}

int sv_speak_phonemes_marked(SvVoice *v, const char *text, const long *offs, const int *vals,
                             int n, SvSink sink, void *user, char **phonemes)
{
    Counted cnt;
    int *tail, ntail, i, rc;
    size_t len;
    char *ph;
    if (phonemes) *phonemes = NULL;
    if (!v) return SV_ERR_HANDLE;
    if (!text || n < 0 || (n > 0 && (!offs || !vals))) return SV_ERR_RANGE;
    ph = sv_translate(v, text, speak_flags(v), offs, vals, n, &rc);
    if (!ph) return rc;
    len = strlen(ph);
    /* every " {user n}" is at least 9 characters, so this holds them all
     * (including any passed through from "{{user n}}" in the text) */
    tail = (int *)malloc((len / 9 + 1) * sizeof *tail);
    if (!tail) { free(ph); return SV_ERR_NOMEM; }
    ntail = sv_strip_trailing_marks(ph, tail, (int)(len / 9 + 1));
    cnt.sink = sink;
    cnt.user = user;
    cnt.samples = 0;
    rc = sv_narrate(v, ph, counted_sink, &cnt);
    /* ... and report them after the audio, in text order */
    if (v->mark && !v->abort_req)
        for (i = 0; i < ntail; i++) v->mark(v->mark_user, tail[i], cnt.samples);
    free(tail);
    if (phonemes) {
        /* hand back the whole marked translation: the strip only cut the
         * string at the space before the first trailing marker */
        size_t e = strlen(ph);
        char *p;
        if (e < len) ph[e] = ' ';
        p = (char *)realloc(ph, len + 1);
        *phonemes = p ? p : ph;
    } else {
        free(ph);
    }
    return rc;
}
