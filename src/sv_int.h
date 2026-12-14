/*
 * SoftVoice TTS reimplementation - internal definitions.
 *
 * Integer semantics follow the original 16-bit MS C build:
 *   int   -> 16 bit (we use sv_s16 / sv_u16)
 *   long  -> 32 bit (we use sv_s32 / sv_u32)
 * All arithmetic that can overflow is done through the wrap helpers below
 * so that results are bit-identical on any host with >= 32-bit long.
 */
#ifndef SV_INT_H
#define SV_INT_H

#include <stddef.h>
#include "svtts.h"

typedef signed char sv_s8;
typedef unsigned char sv_u8;
typedef short sv_s16;
typedef unsigned short sv_u16;
typedef long sv_s32;
typedef unsigned long sv_u32;

/* wrap an arbitrary long to a signed 16-bit value */
#define SV_W16(x) ((sv_s16)((((sv_s32)(x) & 0xFFFFL) ^ 0x8000L) - 0x8000L))
#define SV_U16(x) ((sv_u16)((sv_u32)(x) & 0xFFFFUL))
/* wrap to signed 32-bit without signed overflow, also when long is
 * exactly 32 bits (Windows, 32-bit Unix) */
#define SV_W32(x) sv_w32((sv_u32)(x))
#define SV_U32(x) ((sv_u32)(x) & 0xFFFFFFFFUL)

/* phoneme codes */
#define PH_SIL      0
#define PH_PERIOD   1
#define PH_QUEST    2
#define PH_COMMA    3
#define PH_DASH     4
#define PH_LPAREN   5
#define PH_RPAREN   6
#define PH_COLON    7
#define PH_QX       27
#define PH_R        54
#define PH_OH       92
#define PH_STRESS0  94
#define PH_TICK     104   /* '  -> stress 5 */
#define PH_DQUOTE   105   /* "  -> stress 2 */
#define PH_STAR     106
#define PH_END      255

#define SV_NPHON 107

/* error codes (returned by API) */
#define SVERR_OK          0
#define SVERR_PHONEME     0x1B59
#define SVERR_NOMEM       0x1B5A
#define SVERR_HANDLE      0x1B61
#define SVERR_RANGE       0x1B62
#define SVERR_EMBED       0x1B67

/* Unnamed phoneme codes produced by the parser (vowel + R merges) */
#define PH_IXR      43
#define PH_EXR      45
#define PH_AXR      47
#define PH_OXR      49
#define PH_UXR      51

/*
 * Per-phoneme parameter table sv_phtab: SV_PHTAB_WORDS words per phoneme.
 * Diphthongs (F_DIPH) take their end targets from the following row.
 */
#define SV_PHTAB_WORDS 13
enum {
    PHT_FEAT_LO = 0, PHT_FEAT_HI = 1,  /* feature word (F_* below) */
    PHT_F1 = 2, PHT_F2 = 3, PHT_F3 = 4,  /* formant targets (Hz) */
    PHT_B1 = 5, PHT_B2 = 6, PHT_B3 = 7,  /* bandwidth targets (Hz) */
    PHT_DURMIN = 8, PHT_DURMAX = 9,    /* duration range (ms) */
    PHT_AV_MOUTH = 10                  /* low byte AV target, high byte mouth shape */
};
#define SV_PHTAB(code, w) (sv_phtab[(code) * SV_PHTAB_WORDS + (w)])
/* feature word of a phoneme (needs sv_tables.h) */
#define SV_PH_FEAT(code) ((sv_u32)SV_PHTAB(code, PHT_FEAT_LO) | \
                          ((sv_u32)SV_PHTAB(code, PHT_FEAT_HI) << 16))

/*
 * Phoneme feature word (sv_phtab words 0-1; SvRec.feat, SvWin.feat), used
 * by the frame generator.  Members as listed (codes 43..51 are the vowel+R
 * merges IXR EXR AXR OXR UXR; 58, 76, 80, 83, 85 are allophones without a
 * name in the input syntax).
 */
#define F_AFFRICATE 0x00000001UL  /* CH J */
#define F_ALVEOLAR  0x00000002UL  /* N DX S Z D T UN */
#define F_ASPIRATE  0x00000004UL  /* WH /H */
#define F_DENTAL    0x00000008UL  /* TH DH */
#define F_DIPH      0x00000010UL  /* moves to a second target (next table row):
                                     IH AE AO UH ER EY AY OY AW OW UW, R vowels */
#define F_PALATAL   0x00000020UL  /* IY Y */
#define F_FRICATIVE 0x00000040UL  /* S SH F TH Z ZH V DH */
#define F_FRONT     0x00000080UL  /* IY IH EH AE IX EY Y */
#define F_GLOTTAL   0x00000100UL  /* , - : QX Q /H: glottal closure or pause */
#define F_HIGH      0x00000200UL  /* IY IH UH IX UW W Y WH */
#define F_LABIAL    0x00000400UL  /* WH W M F V B P UM */
#define F_LATERAL   0x00000800UL  /* L LX UL */
#define F_LAX       0x00001000UL  /* IH EH AE AO UH AX IX */
#define F_APPROX    0x00002000UL  /* R L W Y WH RX LX UL: liquids and glides */
#define F_LOW       0x00004000UL  /* AE AA AO AY AW */
#define F_NASAL     0x00008000UL  /* M N NX UM UN */
#define F_POSTALV   0x00010000UL  /* SH ZH CH J Y */
#define F_BACKVELAR 0x00020000UL  /* G K (not the fronted allophones) */
#define F_PLOSIVE   0x00040000UL  /* B D G P T K CH J: stops with a release */
#define F_RHOTIC    0x00080000UL  /* R RX ER */
#define F_RVOWEL    0x00100000UL  /* IXR EXR AXR OXR UXR */
#define F_ROUND     0x00200000UL  /* AO UH OY OW UW OXR W WH */
#define F_REDUCED   0x00400000UL  /* AX IX */
#define F_SONORANT  0x00800000UL  /* vowels, R L W Y WH, nasals, /H, pauses */
#define F_CLOSURE   0x01000000UL  /* oral or nasal closure: stops, M N NX DX Q */
#define F_SYLLABIC  0x02000000UL  /* vowels and UL UM UN */
#define F_VELAR     0x04000000UL  /* NX G K */
#define F_VOICED    0x08000000UL
#define F_VOWEL     0x10000000UL
#define F_PAUSE     0x20000000UL  /* . ? , - : QX */
#define F_YGLIDE    0x40000000UL  /* IY EY AY OY: front offglide */
#define F_WGLIDE    0x80000000UL  /* AW OW UW: back offglide */

/*
 * Phoneme class word (sv_phflags), a second table used by the parser,
 * syllable, duration and intonation stages and by the allophone rules
 * (which address its bits by number through sv_bit[]).  Only the bits the
 * code tests directly are named.
 */
#define PC_SENTEND    0x00000001UL  /* . ? */
#define PC_CONSONANT  0x00000002UL
#define PC_SONORANT   0x00000004UL  /* vowels, syllabics, liquids, glides, nasals */
#define PC_STRESSMARK 0x00000200UL  /* ' " */
#define PC_LABIAL     0x00000400UL  /* M F V B P */
#define PC_FRICATIVE  0x00001000UL  /* S SH F TH Z ZH V DH J */
#define PC_AFFRICATE  0x00004000UL  /* CH J */
#define PC_NASAL      0x00008000UL  /* M N NX */
#define PC_LIQUID     0x00010000UL  /* R L RX LX */
#define PC_GLIDE      0x00020000UL  /* W Y WH */
#define PC_PHRASEEND  0x00080000UL  /* . ? , : */
#define PC_DELETED    0x00100000UL  /* word space, ( ): dropped before synthesis */
#define PC_VSTOP      0x00800000UL  /* B D G J DX */
#define PC_USTOP      0x01000000UL  /* P T K CH */
#define PC_PAUSE      0x02000000UL  /* . ? , - : QX */
#define PC_BOUNDARY   0x04000000UL  /* word space . ? , - : */
#define PC_VOICED     0x08000000UL
#define PC_VOWEL      0x10000000UL  /* vowels and syllabics */
#define PC_SILENCE    0x20000000UL  /* . ? , - : QX (same members as PC_PAUSE) */
#define PC_DIGIT      0x40000000UL  /* stress digits 0..9 */
#define PC_STOP       (PC_VSTOP | PC_USTOP)

/*
 * Per-phoneme stress byte st[] (parallel to ph[]).  The parser stores a
 * stress digit as PST_STRESSED | PST_STRESS_SYL | digit on the vowel;
 * sv_mark_syllables() and sv_syllabify() add the rest.
 */
#define PST_LEVEL       0x0F    /* stress digit 0..9 */
#define PST_STRESS_SYL  0x10    /* in a stressed syllable (vowel or onset) */
#define PST_STRESSED    0x20    /* carries a stress digit (on the syllable start: the syllable does) */
#define PST_POLYSYL     0x40    /* word has more than one syllable */
#define PST_SYL_START   0x80    /* first phoneme of a syllable */

/*
 * Per-phoneme flag byte fl[] (parallel to ph[]).  The paren marks are
 * only used up to sv_syllable_stress(); sv_durations() then replaces the
 * low six bits with (dur + 4) / 8, capped at 60, and keeps the top two.
 */
#define PFL_RPAREN      0x10    /* ')' follows this phoneme */
#define PFL_LPAREN      0x20    /* '(' precedes this phoneme */
#define PFL_PHRASE_FINAL 0x40   /* last vowel of a word onwards, before a pause or ')' */
#define PFL_WORD_FINAL  0x80    /* last vowel of a word */
#define PFL_DUR         0x3F    /* after sv_durations(): frame count, capped at 60 */

/*
 * SvRec.flags.  Bits 0x04..0x80 are copied from the syllable marks by
 * sv_rec_flags(): flags = ((fl & 0xCF) >> 4) | (st & 0xF0), so the PFL_
 * marks land on RF_PHRASE_FINAL/RF_WORD_FINAL and the PST_ marks keep
 * their values.
 */
#define RF_PHRASE_FINAL 0x0004UL      /* fl 0x40: in the last syllable before a phrase end */
#define RF_WORD_FINAL   0x0008UL      /* fl 0x80: last vowel of a word */
#define RF_STRESS_SYL   0x0010UL      /* st 0x10: in a stressed syllable (vowel or onset) */
#define RF_STRESSED     0x0020UL      /* st 0x20: carries a stress digit */
#define RF_POLYSYL      0x0040UL      /* st 0x40: word has more than one syllable */
#define RF_SYL_START    0x0080UL      /* st 0x80: first phoneme of a syllable */
#define RF_WORD_START   0x0100UL      /* follows a word boundary */
#define RF_BEAT         0x04000000UL  /* starts a '*' beat group (byte +13 bit 2) */

/* per-phoneme record (22 bytes in the original) */
typedef struct {
    sv_s32 cmd;      /* +00 index+1 into command list of first command (0 = none) */
                     /* +04 (a long the code never uses) */
    sv_s16 code;     /* +08 phoneme code */
    sv_s16 dur;      /* +0A duration in ms */
    sv_s16 stress;   /* +0C stress digit */
    sv_u32 feat;     /* +0E phoneme feature word F_* (copied from phoneme table) */
    sv_u32 flags;    /* +12 RF_* */
} SvRec;

/* embedded command list entry (6 bytes) */
typedef struct {
    sv_s16 type;     /* CMD_* */
    sv_s16 val;
    sv_s16 x;        /* frame offset into the phoneme (0 = start) */
} SvCmd;

/* embedded command types (names from the command table at DS:0A44) */
#define CMD_END        0x1E    /* terminates a phoneme's command list */
#define CMD_PAUSE_MS   0x28    /* {150}: a number alone */
#define CMD_VOICE      0x32    /* personality preset */
#define CMD_USER       0x3C    /* user position marker */
#define CMD_ERROR      0x46    /* written at a syntax error */
#define CMD_PAUSE      0x50
#define CMD_COMMA      0x5A
#define CMD_DASH       0x64
#define CMD_PERIOD     0x6E
#define CMD_EMBED      0x78
#define CMD_VOLUME     0x82
#define CMD_TRANSPOSE  0x8C
#define CMD_FINETUNE   0x96
#define CMD_VIBRATO    0xA0
#define CMD_TREMOLO    0xA2    /* "tremelo" */
#define CMD_TONELO     0xA4
#define CMD_MODRATE    0xAA
#define CMD_MOD        0xAC
#define CMD_MODRAMP    0xAE
#define CMD_PITCH      0xB4    /* also notes {c4} and {p60} */
#define CMD_RATE       0xBE
#define CMD_TRACT      0xC8    /* sets the gender */
#define CMD_GLOT       0xD2
#define CMD_VOICING    0xDC
#define CMD_TONE       0xE6
#define CMD_F0STYLE    0xF0
#define CMD_F0RANGE    0xFA
#define CMD_PERTURB    0x104
#define CMD_HOARSE     0x10E
#define CMD_F0UP       0x118
#define CMD_F0DOWN     0x122
#define CMD_DIPLO      0x12C
#define CMD_VFACTOR    0x136
#define CMD_ARTICEFF   0x140
#define CMD_ARTICSPD   0x14A
#define CMD_AVSPEED    0x154
#define CMD_AHSPEED    0x15E
#define CMD_AFSPEED    0x168
#define CMD_AVBIAS     0x172
#define CMD_AHBIAS     0x17C
#define CMD_AFBIAS     0x186
#define CMD_F1BIAS     0x1F4
#define CMD_F2BIAS     0x1FE
#define CMD_F3BIAS     0x208
#define CMD_SPEAK      0x212   /* "f4bias" has the same code in the original */
#define CMD_F5BIAS     0x21C
#define CMD_B1BIAS     0x226
#define CMD_B2BIAS     0x230
#define CMD_B3BIAS     0x23A
#define CMD_B4BIAS     0x244
#define CMD_B5BIAS     0x24E
#define CMD_BEATS      0x2BC   /* '*' run: number of beats */
#define CMD_TEMPO      0x2C6
#define CMD_MOUTHS     0x320
#define CMD_SENTSYNC   0x32A
#define CMD_WORDSYNC   0x334   /* also "@w<n>" (July 1995 and later) */
#define CMD_SYLLSYNC   0x33E
#define CMD_PHONSYNC   0x348
#define CMD_USYNC      0x352   /* July 1995 and later */
#ifdef SV_JUL95
#define CMD_ALLSYNCS   0x35C
#else
#define CMD_ALLSYNCS   0x352
#endif

/* voice settings block (0x6A bytes at voice+0x32 in the original), the
 * public SvVoiceInfo */
typedef SvVoiceInfo SvSettings;
/* compile-time check of the layout */
typedef char sv_settings_size_check[sizeof(SvSettings) == 0x6A ? 1 : -1];

/* personality preset (36 words, sv_presets): byte offsets of the words.
 * Same order as the settings block, except that the octave is word 2
 * instead of the last one, and the AV/AH/AF smoothing words come before
 * the AV/AH/AF biases. */
#define PRE_NAME      0x00   /* near pointer to the name in the original */
#define PRE_PITCH     0x02
#define PRE_OCTAVE    0x04
#define PRE_RATE      0x06
#define PRE_GENDER    0x08
#define PRE_GLOTTAL   0x0A
#define PRE_VOICING   0x0C
#define PRE_TONE      0x0E
#define PRE_F0STYLE   0x10
#define PRE_F0RANGE   0x12
#define PRE_PERTURB   0x14
#define PRE_HOARSE    0x16
#define PRE_F0UP      0x18
#define PRE_F0DOWN    0x1A
#define PRE_DIPLO     0x1C
#define PRE_DIPLOMAX  0x1E
#define PRE_DIPLOTHR  0x20
#define PRE_VFACTOR   0x22
#define PRE_ARTICEFF  0x24
#define PRE_ARTICSPD  0x26
#define PRE_AVSPEED   0x28
#define PRE_AHSPEED   0x2A
#define PRE_AFSPEED   0x2C
#define PRE_AVBIAS    0x2E
#define PRE_AHBIAS    0x30
#define PRE_AFBIAS    0x32
#define PRE_F1BIAS    0x34
#define PRE_F2BIAS    0x36
#define PRE_F3BIAS    0x38
#define PRE_B1BIAS    0x3A
#define PRE_B2BIAS    0x3C
#define PRE_B3BIAS    0x3E
#define PRE_F4        0x40
#define PRE_B4        0x42
#define PRE_F5        0x44
#define PRE_B5        0x46
/* word of preset i at byte offset off (needs sv_tables.h) */
#define SV_PRESET(i, off) ((sv_s16)sv_presets[(i) * 36 + (off) / 2])

sv_s32 sv_w32(sv_u32 u);

#endif
