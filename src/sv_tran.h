/*
 * sv_tran.h - English text to SoftVoice phoneme translator
 */
#ifndef SV_TRAN_H
#define SV_TRAN_H

#define SV_TRERR_NOMEM 0x1B5AL

/* the translator's public API (return values included) is in svtts.h */
#include "svtts.h"

#if defined(SV_OCT95)
/* the records of an "SVXF" user dictionary file, see user_dict() in sv_tran.c */
typedef struct SvUserDict {
    unsigned long count;        /* 0: no dictionary */
    unsigned long size;
    unsigned long offs[28];     /* sections A..Z, digits, others */
    unsigned char *data;        /* size + 1 bytes */
} SvUserDict;
/* Returns 0 or SV_ERR_UDICT_*, SV_ERR_NOMEM; d is left empty on error */
long sv_udict_load(SvUserDict *d, const char *path);
void sv_udict_free(SvUserDict *d);
#else
typedef struct SvUserDict SvUserDict;
#endif

/* sv_text_to_phonemes_marked() with a user dictionary (may be NULL).  If cut
 * is not NULL it is set to 1 when the output was truncated, 0 otherwise: the
 * return value alone cannot tell (before October 1995 it can be 0 for both). */
long sv_tran_ud(const SvUserDict *ud, const char *text, char *out, long size,
                unsigned long flags, const long *offs, const int *vals, int n, int *cut);

#endif
