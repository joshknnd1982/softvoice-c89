/* SPDX-License-Identifier: MIT
 * adapter.c: SoftVoice for the shared Speech Dispatcher module (sd_engine.c).
 * This licence covers the files in linux/ only, not the engine. */
#include <math.h>
#include <stdio.h>
#include "../nvda/dll/svttsdll.h"
#include "sd_engine.h"

const char *const sdm_name = "softvoice";
const int sdm_charset = SDM_CP1252;
const int sdm_max_chunk = 1000;
const int sdm_gap_ms = 120;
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
int sdm_rate(void) { return SVD_SAMPLE_RATE; }
int sdm_open(const char *dir, char *err, int size)
{
    (void)dir;
    h = svd_open();
    if (!h) snprintf(err, (size_t)size, "SoftVoice did not start");
    return h ? 0 : -1;
}
static int within(double v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : (int)(v + 0.5); }
int sdm_speak(const char *text, const SdmParams *p, const int *offs, const int *ids, int n)
{
    /* Each personality has a rate and pitch of its own, which 50 keeps. */
    svd_set_personality(h, p->voice);
    svd_set_param(h, SVD_PARAM_RATE, within(svd_get_param(h, SVD_PARAM_RATE)
                  * pow(2, (p->rate - 50) / (p->rate > 50 ? 30.0 : 50.0)), 20, 500));
    svd_set_param(h, SVD_PARAM_PITCH, within(svd_get_param(h, SVD_PARAM_PITCH)
                  * pow(2, (p->pitch - 50) / 30.0), 10, 2000));
    return svd_speak_marked(h, text, SVD_TRIM, p->volume, sdm_out, NULL, offs, ids, n);
}
void sdm_abort(void) { if (h) svd_abort(h); }
