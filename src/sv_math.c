/* Exact emulation of the MS C 16/32-bit integer runtime helpers. */
#include "sv_math.h"

sv_s32 sv_w32(sv_u32 u)
{
    u &= 0xFFFFFFFFUL;
    if (u & 0x80000000UL) return -(sv_s32)(~u & 0x7FFFFFFFUL) - 1;
    return (sv_s32)u;
}

/* 32-bit wrapping multiply (__aFlmul) */
sv_s32 sv_lmul(sv_s32 a, sv_s32 b)
{
    return SV_W32(SV_U32(a) * SV_U32(b));
}
/* signed 32-bit division truncating toward zero (__aFldiv) */
sv_s32 sv_ldiv(sv_s32 a, sv_s32 b)
{
    sv_u32 ua, ub, q;
    int neg = 0;
    a = SV_W32(a); b = SV_W32(b);
    if (a < 0) { ua = SV_U32(0UL - SV_U32(a)); neg = !neg; } else ua = (sv_u32)a;
    if (b < 0) { ub = SV_U32(0UL - SV_U32(b)); neg = !neg; } else ub = (sv_u32)b;
    q = ua / ub;
    return neg ? SV_W32(0UL - q) : SV_W32(q);
}
/* signed 32-bit remainder (sign of dividend) */
sv_s32 sv_lrem(sv_s32 a, sv_s32 b)
{
    return SV_W32(SV_U32(a) - SV_U32(sv_lmul(sv_ldiv(a, b), b)));
}
/* unsigned 32-bit division (__aFuldiv) */
sv_s32 sv_uldiv(sv_s32 a, sv_s32 b)
{
    return SV_W32(SV_U32(a) / SV_U32(b));
}
/* arithmetic shift right of a 32-bit value */
sv_s32 sv_sar32(sv_s32 x, int k)
{
    x = SV_W32(x);
    if (x >= 0) return x >> k;
    return -((-(x + 1)) >> k) - 1;
}
/* logical shift right of a 32-bit value */
sv_s32 sv_shr32(sv_s32 x, int k)
{
    return SV_W32(SV_U32(x) >> k);
}
/* arithmetic shift right of a 16-bit value */
sv_s16 sv_sar16(sv_s32 x, int k)
{
    sv_s32 v = SV_W16(x);
    if (v >= 0) return (sv_s16)(v >> k);
    return (sv_s16)(-((-(v + 1)) >> k) - 1);
}
/* signed 16-bit division (idiv) */
sv_s16 sv_idiv16(sv_s32 a, sv_s32 b)
{
    return SV_W16(sv_ldiv(SV_W16(a), SV_W16(b)));
}
