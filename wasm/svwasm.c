/* svwasm.c - C side of the JavaScript API (web/svtts-core.js).  The engine's
 * sv_* functions are exported as they are; these wrap the calls that need a
 * callback or a returned buffer.  PCM goes to svw_js_pcm (svwasm_lib.js)
 * block by block as it is made. */
#include <stdlib.h>
#include <string.h>
#include "../src/svtts.h"

/* svwasm_lib.js: forward to Module.onPcm / Module.onMark */
extern void svw_js_pcm(int id, const unsigned char *pcm, long n);
extern void svw_js_mark(int id, int value, long sample);

typedef struct { int id; } Req;

static void sink(void *user, const unsigned char *pcm, long n)
{
    Req *r = (Req *)user;
    svw_js_pcm(r->id, pcm, n);
}

static void mark(void *user, int value, long sample)
{
    svw_js_mark(((Req *)user)->id, value, sample);
}

#define MARK_MOD 30000          /* "{user n}" values are 16-bit: 1..30000 */

/* phonemes: input is SoftVoice phonemes (sv_narrate), else text (sv_speak) */
int svw_speak(SvVoice *v, int id, const char *text, int phonemes)
{
    Req req;
    req.id = id;
    if (!text) return SV_ERR_RANGE;
    return phonemes ? sv_narrate(v, text, sink, &req) : sv_speak(v, text, sink, &req);
}

/* svw_speak for text, plus word i (text offset offs[i], ascending) reported
 * to Module.onMark as value i % MARK_MOD + 1 at the sample it starts at.
 * The audio is identical to svw_speak's. */
int svw_speak_words(SvVoice *v, int id, const char *text, const long *offs, int n)
{
    Req req;
    int *vals, i, rc;
    if (!text || n < 0) return SV_ERR_RANGE;
    vals = (int *)malloc(((size_t)n + 1) * sizeof *vals);
    if (!vals) return SV_ERR_NOMEM;
    for (i = 0; i < n; i++) vals[i] = i % MARK_MOD + 1;
    req.id = id;
    sv_set_mark_callback(v, mark, &req);
    rc = sv_speak_marked(v, text, offs, vals, n, sink, &req);
    sv_set_mark_callback(v, NULL, NULL);
    free(vals);
    return rc;
}

/* text -> phonemes as svtts -t; malloc'd, caller frees */
char *svw_translate(const char *text)
{
    int err;
    char *ph = sv_translate(NULL, text, SV_TR_ROBUST, NULL, NULL, 0, &err);
    if (ph && err) { free(ph); ph = NULL; }    /* runaway: fail, as svtts -t */
    return ph;
}
