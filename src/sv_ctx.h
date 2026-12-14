/* SoftVoice TTS reimplementation - engine context (one narration). */
#ifndef SV_CTX_H
#define SV_CTX_H
#include "sv_int.h"

typedef struct SvCtx SvCtx;

/* parameter track (60 bytes at DS:642C.. in the original) */
enum { T_F0, T_F1, T_F2, T_F3, T_B1, T_B2, T_B3, T_AV, T_AF, T_AH, T_AK,
       T_K1, T_Q1, T_TL, T_DI, T_MH, T_MW, NTRACK };
/*
 * A track's value over the current phoneme runs from the left boundary
 * lbnd towards the start target c_st (rate on_rate) and, from the right
 * boundary rbnd backwards, towards the end target c_en (rate off_rate);
 * the two curves are cross-faded between xfade_beg and xfade_end percent
 * of the phoneme.  rbnd lies bnd_pct percent of the way from c_en to the
 * next phoneme's start target n_st.
 */
typedef struct {
                             /* +02 (byte offset of the track buffer in seg3: SEG3_TRACK) */
    sv_s32 c_st, c_en;       /* +04,+08 targets of current phoneme (start/end) */
    sv_s32 p_st, p_en;       /* +0C,+10 previous phoneme */
    sv_s32 n_st, n_en;       /* +14,+18 next phoneme */
    sv_s32 lbnd, rbnd;       /* +1C,+20 boundary values */
    sv_s32 bnd_pct;          /* +24 position of rbnd, percent (default 50) */
    sv_s32 on_rate;          /* +28 smoothing column lbnd -> c_st (default 7) */
    sv_s32 off_rate;         /* +2C smoothing column rbnd -> c_en (default 7) */
    sv_s32 smooth;           /* +30 smoothing row 0..8 (default 3) */
    sv_s32 xfade_beg;        /* +34 cross-fade start, percent (default 25) */
    sv_s32 xfade_end;        /* +38 cross-fade end, percent (default 75) */
} SvTrack;

/*
 * seg3 scratch layout, in words: the cross-fade weights and the forward
 * curve of sv_track_interp, then one buffer per track (17 x 0x200 words).
 * The original addresses it with 16-bit byte offsets; sv_frames.c keeps
 * that wraparound.
 */
#define SEG3_XFADE      0x000   /* weight of the forward curve, 0x100 = all */
#define SEG3_FWD        0x200   /* forward curve, already weighted */
#define SEG3_TRACKS     0x400
#define SEG3_TRACK_LEN  0x200
#define SEG3_TRACK(k)   (SEG3_TRACKS + SEG3_TRACK_LEN * (k))
#define SEG3_WORDS      SEG3_TRACK(NTRACK)

/*
 * Per-syllable bytes (one array each, built by sv_syllable_stress).
 *
 * syl_stress:
 */
#define SYLS_LEVEL      0x0F    /* stress level */
#define SYLS_PAREN      0x10    /* inside parentheses */
#define SYLS_STRONG     0x20    /* strong (accented) syllable */
#define SYLS_PHRASEEND  0x40    /* a phrase end follows */
#define SYLS_BOUNDARY   0x80    /* a word or pause boundary follows */
/*
 * syl_emph: the low nibble is an emphasis level (signed when >= 7) or,
 * while parentheses are resolved, one of the marks below; the high nibble
 * is set on the last syllable of a phrase.
 */
#define SYLE_LEVEL      0x0F
#define SYLE_OPEN       0x02    /* '(' mark */
#define SYLE_CLOSE      0x0E    /* ')' mark */
#define SYLE_HIGH       0xF0
#define SYLE_RISE       0x70    /* final rise, pitch units * 2 (f0_rise) */
#define SYLE_RISE_N(n)  ((n) << 4)
#define SYLE_FALL_UP    0x80    /* accent fall grows 30% instead of shrinking 80% */
/* syl_type: */
#define SYLT_INIT       0x01    /* set on every syllable (87BE); never read */
#define SYLT_KIND       0x0C    /* sentence type of the final phrase: */
#define SYLT_PERIOD     0x04
#define SYLT_QUEST      0x08

/* sliding window entry: one phoneme of the frame generator */
typedef struct {
    int code;
    sv_u32 feat;             /* F_* */
    int stress_syl;          /* rec.flags & RF_STRESS_SYL */
    int stress;
    int nfr;                 /* frames */
    sv_u32 flags;            /* RF_* */
    int cls;                 /* CLS_* (54A0) */
} SvWin;

/* phoneme classes of sv_phoneme_class(), rows/columns of sv_cls_tab */
enum {
    CLS_VOWEL, CLS_APPROX, CLS_NASAL, CLS_VFRIC, CLS_VPLOS,
    CLS_UFRIC, CLS_UPLOS, CLS_ASPIRATE, CLS_GLOTTAL, CLS_OTHER
};

/* one 8 ms synthesis frame (32 bytes in the original, offsets given) */
typedef struct {
    sv_u8 f1, f2, f3;        /* +00..+02 F1..F3 codes (sv_q_formant); f1 0xFF = end marker */
    sv_u8 f4, f5;            /* +03,+04 F4, F5 codes (sv_q_f45) */
    sv_u8 pad05;             /* +05 */
    sv_u8 b1b2;              /* +06 B1 << 4 | B2 (sv_q_bw codes) */
    sv_u8 b3tl;              /* +07 B3 << 4 | spectral tilt 0..15 */
    sv_u8 b4b5;              /* +08 B4 << 4 | B5 (sv_q_bw45 codes) */
    sv_u8 k1;                /* +09 frication resonator frequency code */
    sv_u8 rate;              /* +0A speaking rate / 2 (frame length) */
    sv_u8 phon;              /* +0B phoneme code */
    sv_u8 pad0c;             /* +0C */
    sv_u8 gwave1, gwave2;    /* +0D,+0E glottal waveform indices */
    sv_u8 gmix;              /* +0F cross-fade gwave1 / gwave2 */
    sv_u8 av, ah, af, ak;    /* +10..+13 voicing, aspiration, frication,
                                parallel gain; av 0xFF = end marker */
    sv_u8 q1;                /* +14 frication resonator bandwidth << 4 */
    sv_u8 pad15, pad16;      /* +15,+16 */
    sv_u8 flags;             /* +17 FRF_* */
    sv_s16 f0;               /* +18 F0 in Hz; after sv_modulation() the
                                oscillator increment; 0xFFFF = end marker */
    sv_u8 mouth;             /* +1A mouth shape (SV_EV_MOUTH) */
    sv_u8 pad1b[5];          /* +1B..+1F */
} SvFrame;
typedef char sv_frame_size_check[sizeof(SvFrame) == 32 ? 1 : -1];

/* SvFrame.flags */
#define FRF_PHON_START 0x01  /* first frame of a phoneme */
#define FRF_WORD_START 0x02  /* first frame of a word (SV_EV_WORD) */
#define FRF_NASAL      0x10

/* one resonator of the waveform generator: output history and the two
 * coefficients as 16.16 accumulators with per-sample ramp increments */
typedef struct {
    sv_s16 y1, y2;
    sv_u32 bacc, bstep;
    sv_u32 cacc, cstep;
} SvReson;

enum { R_TILT, R_F1, R_F2, R_F3, R_F4, R_F5, R_PAR, R_COUNT };

typedef struct {
    SvReson r[R_COUNT];
    sv_u32 phase, inc;       /* glottal phase (10.16) and increment */
    sv_u16 w1, w2;           /* glottal waveform offsets in seg2 */
    sv_s16 m1, m2;           /* waveform cross-fade */
    sv_u32 avacc, avstep;    /* voicing amplitude (16.16, ramped) */
    sv_u16 ah_neg, ah_pos;   /* aspiration gain for g<0 / g>=0 */
    sv_u16 af_neg, af_pos;   /* frication gain */
    sv_s16 ak;               /* parallel resonator gain */
    sv_s16 gprev;            /* previous glottal sample (differentiator) */
    int noise_n;             /* samples until the noise table wraps */
    long noise_p;            /* word index into the noise table */
    long fidx;               /* current frame */
    sv_u16 nsamp, left;      /* samples per frame / remaining */
    sv_s32 ms;               /* elapsed time (ms) for notifications */
    long pos;                /* samples generated in this sentence */
    int started;
} SvSynth;

/* DGROUP bytes inside the output-clipping overread (see clip_tab() in
 * sv_synth.c) that the original changes at run time, mirrored in rt[]:
 *   April 1995      0A00..0A33  "speech started"/"done" records
 *   July/Oct 1995   09E2..0A25  the records, busy flag at 0A20, wave
 *                               buffer index at 0A24
 *   December 1994   0940..0949  notification window handle at 0942, wave
 *                               buffer index at 0946, busy flag at 0948
 *                               (no records) */
#if defined(SV_DEC94)
#define SV_RT_BASE 0x940L
#define SV_RT_SIZE 0x0A
#elif defined(SV_JUL95)
#define SV_RT_BASE 0x9E2L
#define SV_RT_SIZE 0x44
#else
#define SV_RT_BASE 0xA00L
#define SV_RT_SIZE 0x34
#endif

typedef struct { long frame; int value; } SvMarkPos;
typedef void (*SvMarkFn)(void *user, int value, long sample);
typedef void (*SvEventFn)(void *user, int msg, int value, long ms);

struct SvCtx {
    /* ---- input ---- */
    const char *text;        /* N+04: phoneme text (whole string) */
    long textpos;            /* offset of current sentence in text */
    long sentlen;            /* N+16: characters in current sentence */
    long endpos;             /* N+12: parse end position */
    sv_u32 mode;             /* N+2C: speaking-mode / sync flags */

    /* ---- per-sentence phoneme arrays (one block, 3*cap bytes) ---- */
    sv_u8 *blk;
    sv_u8 *ph;               /* N+08 phoneme codes */
    sv_u8 *st;               /* N+0A stress marks ('0'+digit) */
    sv_u8 *fl;               /* N+0C flags */
    int cap;                 /* N+0E */
    int count;               /* N+10 */
    SvRec *rec;              /* N+1A (cap records) */
    SvCmd *cmds;             /* N+1E */
    int ncmds_alloc;

    /* ---- settings copied from the voice at narration start ---- */
    sv_s16 rate;             /* N+22 */
    sv_s16 pitch;            /* N+24 */
    sv_s16 srate;            /* N+26 (always 11025 in the original) */
    sv_s16 f0style;          /* N+2A */
    sv_s16 gender;           /* N+30 */
    sv_s32 vfactor;          /* N+34 (long) */
    sv_s16 glottal;          /* N+38 */
    /* names in {braces} are the embedded commands that set the value */
    sv_s16 articeff;         /* N+3A {articeff} articulation effort: scales how far
                                F1..F3 move from the neutral vowel, x(n+10)/10 */
    sv_s16 articspd;         /* N+3C {articspd} articulation speed: formant and
                                bandwidth track smoothing (+3) */
    sv_s16 f0range;          /* N+3E */
    sv_s16 perturb;          /* N+40 */
    sv_s16 f0up, f0down;     /* N+42, N+44 {f0up} {f0down}: F0 smoothing
                                coefficients for rising / falling pitch */
    sv_s16 modrate;          /* N+46 {modrate} modulation rate, default 0x41 */
    sv_s16 modramp;          /* N+4A {modramp} frames to ramp the depth up, default 10 */
    sv_s16 mod_rising;       /* N+4C 1: depth is ramping up towards mod */
    sv_s16 mod_last;         /* N+4E previous {mod} target */
    sv_s32 mod_depth;        /* N+50 current modulation depth (<<8, ramped) */
    sv_s16 vibrato;          /* N+54 {vibrato} F0 modulation amount */
    sv_s16 tremolo;          /* N+56 {tremelo} AV/AH modulation amount */
    sv_s16 tonelo;           /* N+58 {tonelo} spectral tilt modulation amount */
    sv_s16 avspeed, ahspeed, afspeed; /* N+5A.. {avspeed}..: AV / AH / AF (and AK)
                                track smoothing (+3) */
    sv_s16 mod;              /* N+48 {mod} modulation target depth (% * 256 / 100) */
    sv_s16 avbias, ahbias, afbias; /* N+60, N+62, N+64 */
    sv_s16 tone;             /* N+66 {tone} spectral tilt offset */
    sv_s16 b1bias, b2bias, b3bias; /* N+68..6C {b1bias}..: B1..B3 scale in % */
    sv_s16 f1bias, f2bias, f3bias; /* N+6E..72 {f1bias}..: F1..F3 scale in % */
    sv_s16 f4, b4, f5, b5;   /* N+74..7A F4 / B4 / F5 / B5 in Hz (voice only) */
    sv_s16 f4_code, b4_code, f5_code, b5_code;  /* N+7C..82 quantized F4/B4/F5/B5 */
    sv_s16 tempo;            /* N+84 {tempo} beats per minute, default 80 */
    sv_s16 beat_ms;          /* N+86 60000 / tempo */
    sv_s16 octave;           /* N+88 octave offset of sung notes */
    sv_s16 transpose;        /* N+8A {transpose} semitones added to sung notes */
    sv_s16 dash_pause;       /* N+8C {dash} length of a dash pause (ms) */
    sv_s16 comma_pause;      /* N+8E {comma} length of a comma pause (ms) */
    sv_s16 period_pause;     /* N+90 {period} length of a period / question pause (ms) */
    sv_s16 voicing;          /* N+264 */
    sv_s16 pitch2;           /* N+232 */
    sv_s16 last_mouth;       /* N+284 SvFrame.mouth last reported as
                                SV_EV_MOUTH (0xFF: none yet) */

    /* ---- per-sentence syllable arrays (894C), one byte per syllable;
     * pitch values in units where 0x37 (110 after doubling) is the base
     * pitch ---- */
    sv_u8 *syblk;            /* N+9C */
    int nsyl;                /* N+9A */
    sv_u8 *syl_f0start;      /* N+9E pitch at the syllable start */
    sv_u8 *syl_f0peak;       /* N+A0 pitch at the peak (top line for strong syllables) */
    sv_u8 *syl_f0end;        /* N+A2 pitch at the syllable end */
    sv_u8 *syl_rise;         /* N+A4 accent rise into the peak */
    sv_u8 *syl_fall;         /* N+A6 accent fall after the peak */
    sv_u8 *syl_emph;         /* N+A8 SYLE_* */
    sv_u8 *syl_stress;       /* N+AA SYLS_* */
    sv_u8 *syl_type;         /* N+AC SYLT_* */
    int phr_pos;             /* syllable index of current phrase (bounds check) */
    /* current phrase (A242) */
    sv_s16 phr_num;          /* N+AE phrases started so far */
    sv_s16 phr_nstrong;      /* N+B0 strong syllables */
    sv_s16 phr_nsyl;         /* N+B2 syllables */
    sv_s16 phr_first_strong; /* N+B6 index of the first strong syllable */
    sv_s16 phr_last_strong;  /* N+B8 index of the last strong syllable */
    sv_s16 phr_breaks;       /* N+BA (boundaries in the phrase + 4) / 3 */
    sv_u8 *cur_ph, *cur_st, *cur_fl;   /* N+BC, N+BE, N+C0 */

    /* ---- frame array (C06C) ---- */
    SvFrame *frames;         /* N+C2 */
    sv_s32 nframes;          /* N+CE = nframes*32 in the original */

    /* ---- frame generator state (387C..) ---- */
    SvTrack tr[NTRACK];
    sv_s16 seg3[SEG3_WORDS]; /* scratch + track buffers (seg3, SEG3_*) */
    int bufp[NTRACK];        /* per-frame read pointers (63F4..6414) */
    SvWin pp, prev, cur, next, nn;
    int mouth, mouth_prev;   /* 68A6, 6900 mouth shape of this / the previous phoneme */
    int burst_n, burst_v;    /* 684C, 641E plosive burst frames / level */
    int trans_next, trans_cur; /* 68B4, 642A transition class of the next / current
                                phoneme (0 vowel, 1 closure, 2 fricative, 3 other) */
    int pitch0;              /* last held note (F0 styles 3 and 4) */
    /* F0 targets of the current syllable (6888), in units where 110 is
     * the base pitch */
    sv_s32 f0_start;         /* 6830 */
    sv_s32 f0_peak;          /* 6858 */
    sv_s32 f0_end;           /* 68A0 */
    int f0_rise;             /* 6418 final rise (syl_emph bits 4-6) */
    int f0_start_due;        /* 6902 start point not placed yet */
    int f0_final;            /* 64A4 phrase-final point placed */
    int asp_n, asp_v;        /* 688A, 6898 aspiration frames / level */
    /* 689E, 6426, 68F4, 6904: cursors into the syllable arrays */
    const sv_u8 *f0start_p, *f0peak_p, *f0end_p, *emph_p;

    /* ---- waveform generator (188A) ---- */
    SvSynth syn;
    int synth_reset;         /* N+280 */
    int synth_active;        /* N+286 */
    sv_u32 evflags;          /* N+2C notification mask */
    SvEventFn event;
    void *event_user;
    sv_u8 rt[SV_RT_SIZE];    /* DGROUP SV_RT_BASE.. (see above) */

    /* "{user n}" position markers of the current sentence */
    SvMarkPos *marks;
    int nmarks, nextmark;
    long mark_base;          /* samples delivered before this sentence */
    SvMarkFn mark_fn;
    void *mark_user;
};

void *sv_calloc_cmds(SvCtx *c, long n);
int sv_parse(SvCtx *c);
void sv_mark_syllables(SvCtx *c);
void sv_apply_rules(SvCtx *c);
void sv_syllabify(SvCtx *c);
int sv_alloc_syllables(SvCtx *c);
void sv_syllable_stress(SvCtx *c);
void sv_intonation(SvCtx *c);
void sv_rec_flags(SvCtx *c);
void sv_durations(SvCtx *c);
void sv_tempo(SvCtx *c);
int sv_alloc_frames(SvCtx *c);
void sv_frames(SvCtx *c);
void sv_synth_start(SvCtx *c);
long sv_synth_run(SvCtx *c, sv_u8 *out, long n);
void sv_rt_init(sv_u8 *rt);    /* fill an SV_RT_SIZE-byte run-time area */
int sv_collect_marks(SvCtx *c);
void sv_rt_start(SvCtx *c, sv_u16 handle, sv_u32 time, sv_u32 user);
void sv_rt_done(SvCtx *c, sv_u16 handle, sv_u32 time, sv_u32 user);
void sv_rt_busy(SvCtx *c, int on);   /* busy flag (Dec 1994, Jul/Oct 1995) */
void sv_rt_buffer(SvCtx *c, long k); /* before wave buffer k of a sentence */
void sv_pitch_interp(SvCtx *c);
void sv_pitch_smooth(SvCtx *c);
void sv_modulation(SvCtx *c);
void sv_load_preset(SvSettings *s, int idx, int full);
extern const char *const sv_personality_names[20];
void sv_narr_init(SvCtx *c, const SvSettings *s, sv_u32 mode);

#endif
