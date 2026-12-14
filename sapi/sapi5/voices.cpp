/*
 * voices.cpp - the 20 SoftVoice personalities, one SAPI 5 voice token each.
 */
#include "svsapi5.h"

SvVoiceDesc g_voices[SV_NUM_VOICES] = {
    { "Male",          "Male",    "Adult"  },
    { "Female",        "Female",  "Adult"  },
    { "Large Male",    "Male",    "Adult"  },
    { "Child",         "Neutral", "Child"  },
    { "Giant Male",    "Male",    "Adult"  },
    { "Mellow Female", "Female",  "Adult"  },
    { "Mellow Male",   "Male",    "Adult"  },
    { "Crisp Male",    "Male",    "Adult"  },
    { "The Fly",       "Neutral", "Adult"  },
    { "Robotoid",      "Neutral", "Adult"  },
    { "Martian",       "Neutral", "Adult"  },
    { "Colossus",      "Male",    "Adult"  },
    { "Fast Fred",     "Male",    "Adult"  },
    { "Old Woman",     "Female",  "Senior" },
    { "Munchkin",      "Neutral", "Child"  },
    { "Troll",         "Male",    "Adult"  },
    { "Nerd",          "Male",    "Adult"  },
    { "Milktoast",     "Male",    "Adult"  },
    { "Tipsy",         "Male",    "Adult"  },
    { "Choir Boy",     "Male",    "Child"  }
};

void VoicesInit(void)
{
    SvVoice *v = sv_open();
    int i;
    if (!v) return;
    for (i = 0; i < SV_NUM_VOICES; i++) {
        sv_set_personality(v, i);
        sv_get_voice_info(v, SV_VOICE_CURRENT, &g_voices[i].info, sizeof g_voices[i].info);
        g_voices[i].rate    = sv_get_param(v, SV_PARAM_RATE);
        g_voices[i].pitch   = sv_get_param(v, SV_PARAM_PITCH);
        g_voices[i].f0range = sv_get_param(v, SV_PARAM_F0RANGE);
    }
    sv_close(v);
}

void VoiceDisplayName(int n, char *out, int size)
{
    char t[64];
    lstrcpynA(t, g_voices[n].name, sizeof t);
    lstrcpynA(out, t, size);
}

void VoiceKeyName(int n, char *out, int size)
{
    char t[64];
    const char *s = g_voices[n].name;
    int k = 6;
    lstrcpyA(t, "SVTTS_");
    for (; *s && k < (int)sizeof t - 1; s++)
        if (*s != ' ') t[k++] = *s;
    t[k] = 0;
    lstrcpynA(out, t, size);
}
