/*
 * phones.cpp - the SAPI 5 American English phone set (language 0x409)
 * and the SoftVoice phonemes (the Amiga narrator alphabet).
 *
 * SAPI passes <pron sym="..."/> pronunciations to the engine as phone
 * IDs; the engine reports SPEI_PHONEME events with phone IDs and
 * SPEI_VISEME events with the viseme of each phoneme.
 */
#include "svsapi5.h"
#include <stdlib.h>
#include <string.h>

/* phone ID -> symbol; 1..9 are syllable boundary, punctuation and stress */
static const char *const kSapiPhone[] = {
    NULL, "-", "!", "&", ",", ".", "?", "_", "1", "2",
    "aa", "ae", "ah", "ao", "aw", "ax", "ay", "b", "ch", "d",
    "dh", "eh", "er", "ey", "f", "g", "h", "ih", "iy", "jh",
    "k", "l", "m", "n", "ng", "ow", "oy", "p", "r", "s",
    "sh", "t", "th", "uh", "uw", "v", "w", "y", "z", "zh"
};
#define N_SAPI_PHONES ((int)(sizeof kSapiPhone / sizeof kSapiPhone[0]))
#define SAPI_FIRST_PHONE 10

/* SAPI phone (ID 10..49) -> SoftVoice phoneme, and its viseme (SP_VISEME_n) */
static const struct { const char *sv; int viseme; int vowel; } kPhone[] = {
    { "AA", 2, 1 }, { "AE", 1, 1 }, { "AH", 1, 1 }, { "AO", 3, 1 }, { "AW", 9, 1 },
    { "AX", 1, 1 }, { "AY", 11, 1 }, { "B", 21, 0 }, { "CH", 16, 0 }, { "D", 19, 0 },
    { "DH", 17, 0 }, { "EH", 4, 1 }, { "ER", 5, 1 }, { "EY", 4, 1 }, { "F", 18, 0 },
    { "G", 20, 0 }, { "/H", 12, 0 }, { "IH", 6, 1 }, { "IY", 6, 1 }, { "J", 16, 0 },
    { "K", 20, 0 }, { "L", 14, 0 }, { "M", 21, 0 }, { "N", 19, 0 }, { "NX", 20, 0 },
    { "OW", 8, 1 }, { "OY", 10, 1 }, { "P", 21, 0 }, { "R", 13, 0 }, { "S", 15, 0 },
    { "SH", 16, 0 }, { "T", 19, 0 }, { "TH", 17, 0 }, { "UH", 4, 1 }, { "UW", 7, 1 },
    { "V", 18, 0 }, { "W", 7, 0 }, { "Y", 6, 0 }, { "Z", 15, 0 }, { "ZH", 16, 0 }
};

/* SoftVoice phonemes that SAPI has no phone of its own for: the SAPI
 * phone they are reported as (NULL: none, e.g. the glottal stop) */
static const struct { const char *sv; const char *sapi; int vowel; } kExtra[] = {
    { "IX", "ih", 1 }, { "OH", "ao", 1 }, { "DX", "d", 0 }, { "HH", "h", 0 },
    { "/C", "h", 0 }, { "LX", "l", 0 }, { "RX", "r", 0 }, { "WH", "w", 0 },
    { "IL", "l", 1 }, { "IM", "m", 1 }, { "IN", "n", 1 }, { "UL", "l", 1 },
    { "UM", "m", 1 }, { "UN", "n", 1 }, { "QX", NULL, 0 }, { "Q", NULL, 0 }
};

static int SapiId(const char *sym)
{
    int i;
    for (i = 1; i < N_SAPI_PHONES; i++)
        if (!strcmp(kSapiPhone[i], sym)) return i;
    return 0;
}

int SvPhonemeAt(const char *p, int *sapi, int *viseme, int *vowel)
{
    int i, len;
    *sapi = *viseme = *vowel = 0;
    for (len = 2; len >= 1; len--) {
        for (i = 0; i < (int)(sizeof kPhone / sizeof kPhone[0]); i++)
            if ((int)strlen(kPhone[i].sv) == len && !strncmp(p, kPhone[i].sv, len)) {
                *sapi = SAPI_FIRST_PHONE + i;
                *viseme = kPhone[i].viseme;
                *vowel = kPhone[i].vowel;
                return len;
            }
        for (i = 0; i < (int)(sizeof kExtra / sizeof kExtra[0]); i++)
            if ((int)strlen(kExtra[i].sv) == len && !strncmp(p, kExtra[i].sv, len)) {
                if (kExtra[i].sapi) {
                    *sapi = SapiId(kExtra[i].sapi);
                    *viseme = kPhone[*sapi - SAPI_FIRST_PHONE].viseme;
                }
                *vowel = kExtra[i].vowel;
                return len;
            }
    }
    return 0;
}

/* SAPI phone IDs -> SoftVoice phonemes.  Stress marks follow the vowel in
 * both alphabets ("h eh 1 l ow" -> "/HEH5LOW"); a word given without any
 * stress gets a primary stress on its first vowel, as the translator does. */
char *PhonesToSv(const SPPHONEID *ids)
{
    size_t n = 0, k = 0;
    char *out;
    long firstVowel = -1;      /* where the current word's first vowel ends */
    int stressed = 0, lastVowel = 0;
    while (ids[n]) n++;
    out = (char *)malloc(n * 4 + 8);
    if (!out) return NULL;
    for (size_t i = 0;; i++) {
        int id = ids[i];
        const char *sym = (id > 0 && id < N_SAPI_PHONES) ? kSapiPhone[id] : NULL;
        int wordEnd = !id || (sym && (*sym == '&' || *sym == ',' || *sym == '.' ||
                                      *sym == '?' || *sym == '!' || *sym == '_'));
        if (wordEnd) {
            if (!stressed && firstVowel >= 0) {   /* insert a primary stress */
                memmove(out + firstVowel + 1, out + firstVowel, k - firstVowel);
                out[firstVowel] = '5';
                k++;
            }
            firstVowel = -1;
            stressed = lastVowel = 0;
            if (!id) break;
        }
        if (!sym) continue;
        if (id >= SAPI_FIRST_PHONE) {
            const char *s = kPhone[id - SAPI_FIRST_PHONE].sv;
            memcpy(out + k, s, strlen(s));
            k += strlen(s);
            lastVowel = kPhone[id - SAPI_FIRST_PHONE].vowel;
            if (lastVowel && firstVowel < 0) firstVowel = (long)k;
            continue;
        }
        switch (*sym) {
        case '1': case '2':
            if (lastVowel) {
                out[k++] = *sym == '1' ? '5' : '3';
                stressed = 1;
            }
            lastVowel = 0;
            break;
        case '&': case '_': out[k++] = ' '; break;
        case ',': out[k++] = ','; out[k++] = ' '; break;
        case '.': case '!': out[k++] = '.'; out[k++] = ' '; break;
        case '?': out[k++] = '?'; out[k++] = ' '; break;
        default: break;          /* '-' syllable boundary */
        }
    }
    out[k] = 0;
    return out;
}
