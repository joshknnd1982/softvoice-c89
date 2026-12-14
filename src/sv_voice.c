/*
 * SoftVoice TTS reimplementation - voice settings and narration init.
 * Original: SVTTS.DLL seg1 C1E0 (load personality preset), BF1A (init).
 */
#include <string.h>
#include "sv_ctx.h"
#include "sv_tables.h"

/* names of the 20 personalities (DS:3CF0..) */
const char *const sv_personality_names[20] = {
    "Male", "Female", "Large Male", "Child", "Giant Male", "Mellow Female",
    "Mellow Male", "Crisp Male", "The Fly", "Robotoid", "Martian", "Colossus",
    "Fast Fred", "Old Woman", "Munchkin", "Troll", "Nerd", "Milktoast",
    "Tipsy", "Choir Boy"
};

/* C1E0: the name pointer words at +00/+02 are left as they are */
void sv_load_preset(SvSettings *s, int idx, int full)
{
    if (full) {
        strncpy(s->name, sv_personality_names[idx], 0x20);
        s->name[0x1F] = 0;
    }
    s->pitch       = SV_PRESET(idx, PRE_PITCH);
    s->rate        = SV_PRESET(idx, PRE_RATE);
    s->gender      = SV_PRESET(idx, PRE_GENDER);
    s->glottal     = SV_PRESET(idx, PRE_GLOTTAL);
    s->voicing     = SV_PRESET(idx, PRE_VOICING);
    s->tone        = SV_PRESET(idx, PRE_TONE);
    s->f0style     = SV_PRESET(idx, PRE_F0STYLE);
    s->f0range     = SV_PRESET(idx, PRE_F0RANGE);
    s->perturb     = SV_PRESET(idx, PRE_PERTURB);
    s->hoarse      = SV_PRESET(idx, PRE_HOARSE);
    s->f0up        = SV_PRESET(idx, PRE_F0UP);
    s->f0down      = SV_PRESET(idx, PRE_F0DOWN);
    s->diplo       = SV_PRESET(idx, PRE_DIPLO);
    s->diplo_max   = SV_PRESET(idx, PRE_DIPLOMAX);
    s->diplo_thresh = SV_PRESET(idx, PRE_DIPLOTHR);
    s->vfactor     = SV_PRESET(idx, PRE_VFACTOR);
    s->articeff    = SV_PRESET(idx, PRE_ARTICEFF);
    s->articspd    = SV_PRESET(idx, PRE_ARTICSPD);
    s->avspeed     = SV_PRESET(idx, PRE_AVSPEED);
    s->ahspeed     = SV_PRESET(idx, PRE_AHSPEED);
    s->afspeed     = SV_PRESET(idx, PRE_AFSPEED);
    s->avbias      = SV_PRESET(idx, PRE_AVBIAS);
    s->ahbias      = SV_PRESET(idx, PRE_AHBIAS);
    s->afbias      = SV_PRESET(idx, PRE_AFBIAS);
    s->f1bias      = SV_PRESET(idx, PRE_F1BIAS);
    s->f2bias      = SV_PRESET(idx, PRE_F2BIAS);
    s->f3bias      = SV_PRESET(idx, PRE_F3BIAS);
    s->b1bias      = SV_PRESET(idx, PRE_B1BIAS);
    s->b2bias      = SV_PRESET(idx, PRE_B2BIAS);
    s->b3bias      = SV_PRESET(idx, PRE_B3BIAS);
    s->f4          = SV_PRESET(idx, PRE_F4);
    s->b4          = SV_PRESET(idx, PRE_B4);
    s->f5          = SV_PRESET(idx, PRE_F5);
    s->b5          = SV_PRESET(idx, PRE_B5);
    s->octave      = SV_PRESET(idx, PRE_OCTAVE);
}

/* BF1A */
void sv_narr_init(SvCtx *c, const SvSettings *s, sv_u32 mode)
{
    c->mode = mode;
    c->rate = s->rate;
    c->pitch = s->pitch;
    c->pitch2 = s->pitch;
    c->srate = 0x2B11;
    c->f0style = s->f0style;
    c->f0range = s->f0range;
    c->perturb = s->perturb;
    c->f0up = s->f0up;
    c->f0down = s->f0down;
    c->gender = s->gender;
    c->voicing = s->voicing;
    c->tone = s->tone;
    c->articeff = s->articeff;
    c->articspd = s->articspd;
    c->vfactor = (sv_u16)s->vfactor;   /* zero-extended here (BF9E), sign-extended by embedded commands */
    c->glottal = s->glottal;
    c->sentlen = 0;
    c->avbias = s->avbias;
    c->ahbias = s->ahbias;
    c->afbias = s->afbias;
    c->avspeed = s->avspeed;
    c->ahspeed = s->ahspeed;
    c->afspeed = s->afspeed;
    c->b1bias = s->b1bias;
    c->b2bias = s->b2bias;
    c->b3bias = s->b3bias;
    c->f1bias = s->f1bias;
    c->f2bias = s->f2bias;
    c->f3bias = s->f3bias;
    c->f4 = s->f4;
    c->f5 = s->f5;
    c->b4 = s->b4;
    c->b5 = s->b5;
    c->octave = s->octave;
    c->transpose = 0;
    c->tempo = 0x50;
    c->beat_ms = 0x2EE;
    c->mod_rising = 0;
    c->mod_last = 0;
    c->mod_depth = 0;
    c->modrate = 0x41;
    c->modramp = 10;
    c->dash_pause = 0x60;
    c->period_pause = 0x8C;
    c->comma_pause = 0xC8;
    c->last_mouth = 0xFF;
}
