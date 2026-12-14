/* svttsdll.c - flat C interface to the engine as a DLL / shared library;
 * see svttsdll.h */
#include <stdlib.h>
#include <string.h>
#include "../../src/svtts.h"
#define SVD_BUILD
#include "svttsdll.h"

/* svttsdll.h restates the engine's constants so it can stand alone: keep
 * them in step (compile error otherwise) */
#define SVD_SAME(name, a, b) typedef char svd_check_##name[(a) == (b) ? 1 : -1]
SVD_SAME(rate, SVD_SAMPLE_RATE, SV_SAMPLE_RATE);
SVD_SAME(rate8k, SVD_SAMPLE_RATE_8K, SV_SAMPLE_RATE_8K);
SVD_SAME(ok, SVD_OK, SV_OK);
SVD_SAME(e_ph, SVD_ERR_PHONEME, SV_ERR_PHONEME);
SVD_SAME(e_mem, SVD_ERR_NOMEM, SV_ERR_NOMEM);
SVD_SAME(e_handle, SVD_ERR_HANDLE, SV_ERR_HANDLE);
SVD_SAME(e_range, SVD_ERR_RANGE, SV_ERR_RANGE);
SVD_SAME(e_embed, SVD_ERR_EMBED, SV_ERR_EMBED);
#if defined(SV_OCT95)
SVD_SAME(e_ud1, SVD_ERR_UDICT_OPEN, SV_ERR_UDICT_OPEN);
SVD_SAME(e_ud2, SVD_ERR_UDICT_EOF, SV_ERR_UDICT_EOF);
SVD_SAME(e_ud3, SVD_ERR_UDICT_FORMAT, SV_ERR_UDICT_FORMAT);
#endif
SVD_SAME(p_rate, SVD_PARAM_RATE, SV_PARAM_RATE);
SVD_SAME(p_pitch, SVD_PARAM_PITCH, SV_PARAM_PITCH);
SVD_SAME(p_gender, SVD_PARAM_GENDER, SV_PARAM_GENDER);
SVD_SAME(p_glottal, SVD_PARAM_GLOTTAL, SV_PARAM_GLOTTAL);
SVD_SAME(p_perturb, SVD_PARAM_PERTURB, SV_PARAM_PERTURB);
SVD_SAME(p_f0range, SVD_PARAM_F0RANGE, SV_PARAM_F0RANGE);
SVD_SAME(p_f0style, SVD_PARAM_F0STYLE, SV_PARAM_F0STYLE);
SVD_SAME(p_vfactor, SVD_PARAM_VFACTOR, SV_PARAM_VFACTOR);
SVD_SAME(p_voicing, SVD_PARAM_VOICING, SV_PARAM_VOICING);
SVD_SAME(p_avbias, SVD_PARAM_AVBIAS, SV_PARAM_AVBIAS);
SVD_SAME(p_ahbias, SVD_PARAM_AHBIAS, SV_PARAM_AHBIAS);
SVD_SAME(p_afbias, SVD_PARAM_AFBIAS, SV_PARAM_AFBIAS);
SVD_SAME(p_speakmode, SVD_PARAM_SPEAKMODE, SV_PARAM_SPEAKMODE);
SVD_SAME(p_srate, SVD_PARAM_SAMPLE_RATE, SV_PARAM_SAMPLE_RATE);
SVD_SAME(p_count, SVD_PARAM_COUNT, SV_PARAM_COUNT);
SVD_SAME(g_giant, SVD_GENDER_GIANT, SV_GENDER_GIANT);
SVD_SAME(gl_colossus, SVD_GLOTTAL_COLOSSUS, SV_GLOTTAL_COLOSSUS);
SVD_SAME(f0_random, SVD_F0STYLE_RANDOM, SV_F0STYLE_RANDOM);
SVD_SAME(v_whisper, SVD_VOICING_WHISPERED, SV_VOICING_WHISPERED);
SVD_SAME(s_spell, SVD_SPEAK_SPELL, SV_SPEAK_SPELL);
SVD_SAME(s_none, SVD_SPEAK_NONE, SV_SPEAK_NONE);
SVD_SAME(pers_choir, SVD_PERSONALITY_CHOIR_BOY, SV_PERSONALITY_CHOIR_BOY);
SVD_SAME(pers_count, SVD_PERSONALITY_COUNT, SV_PERSONALITY_COUNT);
SVD_SAME(ev_word, SVD_EV_WORD, SV_EV_WORD);
SVD_SAME(ev_mouth, SVD_EV_MOUTH, SV_EV_MOUTH);
SVD_SAME(evm_word, SVD_EVMASK_WORD, SV_EVMASK_WORD);
SVD_SAME(evm_mouth, SVD_EVMASK_MOUTH, SV_EVMASK_MOUTH);
SVD_SAME(tr_robust, SVD_TR_ROBUST, SV_TR_ROBUST);
SVD_SAME(tr_spell, SVD_TR_SPELL, SV_TR_SPELL);
SVD_SAME(vi_current, SVD_VOICE_CURRENT, SV_VOICE_CURRENT);
SVD_SAME(vi_size, SVD_VOICEINFO_SIZE, SV_VOICEINFO_SIZE);
SVD_SAME(vi_struct, sizeof(SvdVoiceInfo), sizeof(SvVoiceInfo));
SVD_SAME(vi_struct2, sizeof(SvdVoiceInfo), SVD_VOICEINFO_SIZE);

SVD_API int SVDCALL svd_version(void) { return SVD_VERSION; }

SVD_API int SVDCALL svd_release(void)
{
#if defined(SV_OCT95)
    return SVD_RELEASE_OCT95;
#elif defined(SV_JUL95)
    return SVD_RELEASE_JUL95;
#elif defined(SV_DEC94)
    return SVD_RELEASE_DEC94;
#else
    return SVD_RELEASE_APR95;
#endif
}

SVD_API int SVDCALL svd_sample_rate(void) { return SV_SAMPLE_RATE; }

SVD_API int SVDCALL svd_get_version_info(unsigned long *version, const char **registration,
                                         const char **release_date)
{
    SvVersionInfo vi;
    int rc = sv_get_version_info(&vi);
    if (rc) return rc;
    if (version) *version = vi.version;
    if (registration) *registration = vi.registration;
    if (release_date) *release_date = vi.release_date;
    return SVD_OK;
}

SVD_API SvdVoice *SVDCALL svd_open(void) { return sv_open(); }
SVD_API void SVDCALL svd_close(SvdVoice *v) { sv_close(v); }
SVD_API SvdVoice *SVDCALL svd_clone(SvdVoice *src) { return sv_clone(src); }

SVD_API int SVDCALL svd_get_param(SvdVoice *v, int p) { return sv_get_param(v, (SvParam)p); }
SVD_API int SVDCALL svd_set_param(SvdVoice *v, int p, int value) { return sv_set_param(v, (SvParam)p, value); }
SVD_API int SVDCALL svd_set_personality(SvdVoice *v, int n) { return sv_set_personality(v, n); }
SVD_API const char *SVDCALL svd_personality_name(int n) { return sv_personality_name(n); }

SVD_API int SVDCALL svd_get_voice_info(SvdVoice *v, int index, SvdVoiceInfo *info, int size)
{
    SvVoiceInfo vi;
    int rc;
    if (!info) return SV_ERR_RANGE;
    memcpy(&vi, info, sizeof vi);       /* a partial copy keeps the rest */
    rc = sv_get_voice_info(v, index, &vi, size);
    if (!rc) memcpy(info, &vi, sizeof vi);
    return rc;
}

SVD_API int SVDCALL svd_set_voice_info(SvdVoice *v, const SvdVoiceInfo *info, int size)
{
    SvVoiceInfo vi;
    if (!info) return SV_ERR_RANGE;
    memcpy(&vi, info, sizeof vi);
    return sv_set_voice_info(v, &vi, size);
}

SVD_API const char *SVDCALL svd_error_text(int err)
{
    if (err == SVD_ERR_UNSUPPORTED) return "Not supported by this engine release";
    return sv_error_text(err);
}

SVD_API void SVDCALL svd_abort(SvdVoice *v) { sv_abort(v); }

SVD_API void SVDCALL svd_set_event_callback(SvdVoice *v, unsigned long mask,
                                           SvdEventCallback cb, void *user)
{
    if (!cb) mask = 0;
    sv_set_event_mask(v, mask, mask ? (SvEvent)cb : NULL, mask ? user : NULL);
}

SVD_API int SVDCALL svd_load_user_dictionary(SvdVoice *v, const char *path)
{
#if defined(SV_OCT95)
    if (!path) return SV_ERR_UDICT_OPEN;
    return sv_load_user_dictionary(v, path);
#else
    (void)v; (void)path;
    return SVD_ERR_UNSUPPORTED;
#endif
}

SVD_API int SVDCALL svd_unload_user_dictionary(SvdVoice *v)
{
#if defined(SV_OCT95)
    return sv_unload_user_dictionary(v);
#else
    (void)v;
    return SVD_ERR_UNSUPPORTED;
#endif
}

/* SVD_TR_* -> the release's SV_TR_* bits; SVD_OK or an error code */
static int map_tr_flags(unsigned long in, unsigned long *out)
{
    static const unsigned long known = SVD_TR_STRESS_ALL | SVD_TR_SPELL_CHARS | SVD_TR_WORD_SYNC
        | SVD_TR_NO_EMBED | SVD_TR_QUESTION_PERIOD | SVD_TR_ROBUST | SVD_TR_SPELL;
    unsigned long f = 0;
    if (in & ~known) return SV_ERR_RANGE;
    if (in & SVD_TR_STRESS_ALL) f |= SV_TR_STRESS_ALL;
    if (in & SVD_TR_ROBUST) f |= SV_TR_ROBUST;
    if (in & SVD_TR_SPELL) f |= SV_TR_SPELL;
#if defined(SV_OCT95)
    if (in & SVD_TR_SPELL_CHARS) f |= SV_TR_SPELL_CHARS;
#else
    if (in & SVD_TR_SPELL_CHARS) return SVD_ERR_UNSUPPORTED;
#endif
#if defined(SV_JUL95)
    if (in & SVD_TR_WORD_SYNC) f |= SV_TR_WORD_SYNC;
    if (in & SVD_TR_NO_EMBED) f |= SV_TR_NO_EMBED;
    if (in & SVD_TR_QUESTION_PERIOD) f |= SV_TR_QUESTION_PERIOD;
#else
    if (in & (SVD_TR_WORD_SYNC | SVD_TR_NO_EMBED | SVD_TR_QUESTION_PERIOD)) return SVD_ERR_UNSUPPORTED;
#endif
    *out = f;
    return SVD_OK;
}

/* the engine takes long offsets; *offs NULL if there are no marks */
static int copy_offsets(const int *mark_offs, const int *mark_vals, int *nmarks, long **offs)
{
    int i;
    *offs = NULL;
    if (*nmarks <= 0 || !mark_offs || !mark_vals) { *nmarks = 0; return SVD_OK; }
    *offs = (long *)malloc((size_t)*nmarks * sizeof **offs);
    if (!*offs) return SV_ERR_NOMEM;
    for (i = 0; i < *nmarks; i++) (*offs)[i] = mark_offs[i];
    return SVD_OK;
}

SVD_API long SVDCALL svd_text_to_phonemes(const char *text, char *out, long size, unsigned long flags)
{
    unsigned long f;
    int rc = map_tr_flags(flags, &f);
    if (rc) return rc;
    return sv_text_to_phonemes(text, out, size, f);
}

SVD_API char *SVDCALL svd_translate(SvdVoice *v, const char *text, unsigned long flags,
                                    const int *mark_offs, const int *mark_vals, int nmarks,
                                    int *err)
{
    unsigned long f;
    long *offs;
    char *ph;
    int rc = map_tr_flags(flags, &f);
    if (!rc) rc = copy_offsets(mark_offs, mark_vals, &nmarks, &offs);
    if (rc) { if (err) *err = rc; return NULL; }
    ph = sv_translate(v, text, f, offs, mark_vals, nmarks, err);
    free(offs);
    return ph;
}

SVD_API int SVDCALL svd_strip_trailing_marks(char *phonemes, int *vals, int max)
{
    if (!phonemes) return 0;
    return sv_strip_trailing_marks(phonemes, vals, max);
}

SVD_API void SVDCALL svd_free(void *p) { free(p); }

/* ---- speech --------------------------------------------------------- */

typedef struct { int value; long sample; } Mark;

typedef struct {
    SvVoice *v;
    SvdAudioCallback cb;
    void *user;
    int volume;                 /* 0..100 */
    int skip_lead;              /* still dropping leading silence */
    int stopped;
    long pos;                   /* engine samples received so far */
    Mark *marks;                /* reported by the engine, not yet passed on */
    int nmarks, capmarks, firstmark;
    short buf[0x2000];
} SpeakState;

static void on_mark(void *user, int value, long sample)
{
    SpeakState *st = (SpeakState *)user;
    if (st->nmarks == st->capmarks) {
        int cap = st->capmarks ? st->capmarks * 2 : 16;
        Mark *m = (Mark *)realloc(st->marks, (size_t)cap * sizeof *m);
        if (!m) return;
        st->marks = m;
        st->capmarks = cap;
    }
    st->marks[st->nmarks].value = value;
    st->marks[st->nmarks].sample = sample;
    st->nmarks++;
}

static int emit_audio(SpeakState *st, const unsigned char *pcm, long n)
{
    long i = 0, k;
    if (st->skip_lead) {
        while (i < n && pcm[i] == 0x80) i++;
        if (i == n) return 0;
        st->skip_lead = 0;
    }
    while (i < n) {
        long m = n - i;
        if (m > (long)(sizeof st->buf / sizeof st->buf[0])) m = (long)(sizeof st->buf / sizeof st->buf[0]);
        for (k = 0; k < m; k++)
            st->buf[k] = (short)(((int)pcm[i + k] - 128) * 256 * st->volume / 100);
        if (st->cb(st->user, st->buf, (int)m, -1)) return 1;
        i += m;
    }
    return 0;
}

/* pass on markers positioned at or before engine sample `upto` (-1: all) */
static int emit_marks(SpeakState *st, long upto)
{
    while (st->firstmark < st->nmarks && (upto < 0 || st->marks[st->firstmark].sample <= upto)) {
        if (st->cb(st->user, NULL, 0, st->marks[st->firstmark].value)) return 1;
        st->firstmark++;
    }
    if (st->firstmark == st->nmarks) st->firstmark = st->nmarks = 0;
    return 0;
}

static void stop(SpeakState *st)
{
    st->stopped = 1;
    sv_abort(st->v);
}

static void sink(void *user, const unsigned char *pcm, long n)
{
    SpeakState *st = (SpeakState *)user;
    long done = 0, start = st->pos;   /* engine sample number of pcm[0] */
    if (st->stopped) return;
    /* split the buffer at the markers that fall into it */
    while (done < n) {
        long cut = n;
        if (st->firstmark < st->nmarks) {
            long at = st->marks[st->firstmark].sample - start;   /* index in this buffer */
            if (at < done) at = done;
            if (at < cut) cut = at;
        }
        if (cut > done && emit_audio(st, pcm + done, cut - done)) { stop(st); return; }
        st->pos += cut - done;
        done = cut;
        if (emit_marks(st, st->pos)) { stop(st); return; }
    }
}

SVD_API int SVDCALL svd_speak_marked(SvdVoice *v, const char *text, int flags, int volume,
                                     SvdAudioCallback cb, void *user,
                                     const int *mark_offs, const int *mark_vals, int nmarks)
{
    SpeakState *st;
    long *offs = NULL;
    int rc = 0;
    if (!v || !text || !cb) return SV_ERR_HANDLE;
    st = (SpeakState *)calloc(1, sizeof *st);
    if (!st) return SV_ERR_NOMEM;
    st->v = v;
    st->cb = cb;
    st->user = user;
    st->volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    st->skip_lead = (flags & SVD_TRIM) != 0;
    sv_set_trim(v, (flags & SVD_TRIM) != 0);
    sv_set_skip_errors(v, (flags & SVD_TRIM) != 0);
    sv_set_mark_callback(v, on_mark, st);
    if (flags & SVD_PHONEMES) {
        rc = sv_narrate(v, text, sink, st);
    } else {
        rc = copy_offsets(mark_offs, mark_vals, &nmarks, &offs);
        if (!rc) rc = sv_speak_marked(v, text, offs, mark_vals, nmarks, sink, st);
    }
    /* markers after the last sample; dropped if stopped or on error */
    if (!st->stopped && !rc) emit_marks(st, -1);
    sv_set_mark_callback(v, NULL, NULL);
    free(st->marks);
    free(st);
    free(offs);
    return rc;
}

SVD_API int SVDCALL svd_speak(SvdVoice *v, const char *text, int flags, int volume,
                              SvdAudioCallback cb, void *user)
{
    return svd_speak_marked(v, text, flags, volume, cb, user, NULL, NULL, 0);
}
