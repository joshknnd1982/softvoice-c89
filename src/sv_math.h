/* MS C 16/32-bit integer runtime helpers (sv_math.c). */
#ifndef SV_MATH_H
#define SV_MATH_H
#include "sv_int.h"

sv_s32 sv_lmul(sv_s32 a, sv_s32 b);
sv_s32 sv_ldiv(sv_s32 a, sv_s32 b);
sv_s32 sv_lrem(sv_s32 a, sv_s32 b);
sv_s32 sv_uldiv(sv_s32 a, sv_s32 b);
sv_s32 sv_sar32(sv_s32 x, int k);
sv_s32 sv_shr32(sv_s32 x, int k);
sv_s16 sv_sar16(sv_s32 x, int k);
sv_s16 sv_idiv16(sv_s32 a, sv_s32 b);

#endif
