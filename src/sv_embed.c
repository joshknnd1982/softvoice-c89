/*
 * sv_embed.c - parser for commands embedded in the phoneme string
 * (original: seg1:31BA..3807).
 *
 *     {name value [frame]; name value ...}
 *
 * Several brace groups separated only by blanks are read as one list.
 * Each command becomes one SvCmd {type, val, x}; `x` is an optional frame
 * offset into the phoneme that follows.  A command is the first name in
 * table order that the word starts with, as in the original.
 * Special forms:
 *     {150}          a number alone: pause (CMD_PAUSE_MS) of that many ms
 *     {c#4 [frame]}  a note: pitch command with a negative note number
 *     {p60}          "p" glued to a number: pitch
 * Numbers: optional sign, decimal digits, terminated by ' ', ';' or '}';
 * a trailing '%' makes the value negative (relative).
 */
#include <string.h>
#include "sv_ctx.h"
#include "sv_tables.h"

#define ERR ((sv_s16)0x8000)
#define NONE (-1L)

typedef struct { long p, w1, w2, w3; } Tok;

/* July 1995 and later: {usync n} (numeric) takes the code of allsyncs,
 * which moves up one slot (see CMD_ALLSYNCS) */
#ifdef SV_JUL95
#define NNAMES 58
#else
#define NNAMES 57
#endif

/* command names (DS:0A44) - searched in this order, first prefix match */
static const struct { const char *name; int type; } names[NNAMES] = {
    {"voice", CMD_VOICE}, {"user", CMD_USER}, {"pitch", CMD_PITCH},
    {"voicing", CMD_VOICING}, {"speak", CMD_SPEAK}, {"f0style", CMD_F0STYLE},
    {"f0range", CMD_F0RANGE}, {"rate", CMD_RATE}, {"volume", CMD_VOLUME},
    {"tempo", CMD_TEMPO}, {"perturb", CMD_PERTURB}, {"pause", CMD_PAUSE},
    {"vfactor", CMD_VFACTOR}, {"vibrato", CMD_VIBRATO}, {"tremelo", CMD_TREMOLO},
    {"tonelo", CMD_TONELO}, {"modrate", CMD_MODRATE}, {"modramp", CMD_MODRAMP},
    {"mod", CMD_MOD}, {"tone", CMD_TONE}, {"comma", CMD_COMMA},
    {"dash", CMD_DASH}, {"period", CMD_PERIOD}, {"avbias", CMD_AVBIAS},
    {"afbias", CMD_AFBIAS}, {"ahbias", CMD_AHBIAS}, {"avspeed", CMD_AVSPEED},
    {"afspeed", CMD_AFSPEED}, {"ahspeed", CMD_AHSPEED}, {"f1bias", CMD_F1BIAS},
    {"f2bias", CMD_F2BIAS}, {"f3bias", CMD_F3BIAS},
    {"f4bias", CMD_SPEAK},          /* the original's table gives it 0x212 */
    {"f5bias", CMD_F5BIAS}, {"b1bias", CMD_B1BIAS}, {"b2bias", CMD_B2BIAS},
    {"b3bias", CMD_B3BIAS}, {"b4bias", CMD_B4BIAS}, {"b5bias", CMD_B5BIAS},
    {"mouths", CMD_MOUTHS}, {"sentsync", CMD_SENTSYNC}, {"wordsync", CMD_WORDSYNC},
    {"phonsync", CMD_PHONSYNC}, {"p", CMD_PITCH}, {"syllsync", CMD_SYLLSYNC},
#ifdef SV_JUL95
    {"usync", CMD_USYNC},
#endif
    {"allsyncs", CMD_ALLSYNCS}, {"embed", CMD_EMBED}, {"transpose", CMD_TRANSPOSE},
    {"finetune", CMD_FINETUNE}, {"tract", CMD_TRACT}, {"glot", CMD_GLOT},
    {"hoarse", CMD_HOARSE}, {"f0up", CMD_F0UP}, {"f0down", CMD_F0DOWN},
    {"diplo", CMD_DIPLO}, {"articeff", CMD_ARTICEFF}, {"articspd", CMD_ARTICSPD}
};

/* keyword value lists (DS:0B34 ...) */
static const char *const kw_voice[] = {
    "male", "female", "largemale", "child", "giantmale", "mellowfemale",
    "mellowmale", "crispmale", "thefly", "robotoid", "martian", "colossus",
    "fastfred", "oldwoman", "munchkin", "troll", "nerd", "milktoast",
    "tipsy", "choirboy", "" };
static const char *const kw_tract[] = { "male", "female", "child", "giant", "" };
static const char *const kw_glot[] = {
    "default", "male", "female", "child", "high", "mellow", "impulse", "odd",
    "colossus", "" };
static const char *const kw_voicing[] = { "normal", "breathy", "whispered", "" };
static const char *const kw_f0style[] = {
#ifdef SV_OCT95
    "natural",          /* renamed from style1 in October 1995 */
#else
    "style1",
#endif
    "style2", "monotone", "sing", "random", "" };
static const char *const kw_speak[] = { "natural", "word", "spell", "none", "" };
static const char *const kw_onoff[] = { "off", "on", "" };

/* note letter -> semitone (DS:0CD8) */
static const int note_ofs[7] = { 9, 11, 0, 2, 4, 5, 7 };

static int chr(const SvCtx *c, long i) { return (sv_s8)c->text[i]; }

/* isdigit() through the C runtime's ctype table (DS:32B1); ch is a signed
 * char, so -128..-1 read the bytes before the table as in the original */
static int isdig(int ch) { return sv_ctype[(sv_u8)ch ^ 0x80] & 4; }

static int is_term(int a) { return a == ';' || a == '}' || a == 0; }

/* 32F8: split one command into up to three blank-separated words */
static void tokenize(const SvCtx *c, Tok *k)
{
    long s = k->p;
    int a;
    k->w1 = k->w2 = k->w3 = NONE;
    if (s < 0) return;
    do a = chr(c, s++); while (a == ' ');
    if (is_term(a)) return;
    k->w1 = --s;
    for (;;) {
        a = chr(c, s++);
        if (a == 0 || a == ' ') break;
        if (a == ';' || a == '}') return;
    }
    if (a == 0) return;
    do a = chr(c, s++); while (a == ' ');
    if (is_term(a)) return;
    k->w2 = --s;
    for (;;) {
        a = chr(c, s++);
        if (a == 0 || a == ' ') break;
        if (a == ';' || a == '}') return;
    }
    if (a == 0) return;
    do a = chr(c, s++); while (a == ' ');
    if (is_term(a)) return;
    k->w3 = s - 1;
}

/* 340E: start of the next command, or NONE */
static long next_cmd(const SvCtx *c, long s)
{
    int a;
    if (s < 0) return NONE;
    do a = chr(c, s++); while (!is_term(a));
    if (a == ';') return s;
    if (a == 0) return NONE;
    do a = chr(c, s++); while (a == ' ');
    return a == '{' ? s : NONE;
}

/* 3764 */
static sv_s16 number(const SvCtx *c, long s)
{
    int neg = 0, a;
    sv_u16 v = 0;
    if (chr(c, s) == 0) return ERR;
    if (chr(c, s) == '-') { neg = 1; s++; }
    else if (chr(c, s) == '+') s++;
    for (;;) {
        a = chr(c, s++);
        if (!isdig(a)) break;
        v = (sv_u16)(a + v * 10 - '0');
    }
    if (neg) v = (sv_u16)-v;
    if (a == ';' || a == '}' || a == ' ') return (sv_s16)v;
    if (a == '%' && !neg) return (sv_s16)(sv_u16)-v;
    return ERR;
}

static sv_s16 num_req(const SvCtx *c, long s) { return s < 0 ? ERR : number(c, s); }
static sv_s16 num_opt(const SvCtx *c, long s) { return s < 0 ? 0 : number(c, s); }

/* 3808 */
static sv_s16 keyword(const SvCtx *c, long s, const char *const *list)
{
    int i;
    if (s < 0) return ERR;
    for (i = 0; list[i][0]; i++)
        if (strncmp(c->text + s, list[i], strlen(list[i])) == 0) return (sv_s16)i;
    return ERR;
}

/* 3470: one command; returns ERR on failure */
static sv_s16 parse_cmd(const SvCtx *c, Tok *k, SvCmd *cmd)
{
    int a, i;
    long w2, w3;
    sv_s16 v;
    if (k->w1 < 0) return ERR;
    a = chr(c, k->w1);
    if (isdig(a)) {
        cmd->type = CMD_PAUSE_MS;
        cmd->x = 0;
        cmd->val = num_req(c, k->w1);
        return cmd->val;
    }
    if (a >= 'a' && a <= 'g') {
        int letter = a - 'a';
        int sharp = chr(c, k->w1 + 1) == '#';
        sv_s16 oct = num_req(c, k->w1 + 1 + sharp);
        if (oct >= 0 && oct <= 8) {
            cmd->type = CMD_PITCH;
            cmd->val = (sv_s16)-(oct * 12 + note_ofs[letter] + sharp);
            cmd->x = num_opt(c, k->w2);
            return cmd->x == ERR ? ERR : 0;
        }
    }
    if (chr(c, k->w1) == 'p' && isdig(chr(c, k->w1 + 1))) {
        k->w3 = k->w2;
        k->w2 = k->w1 + 1;
    }
    for (i = 0; i < NNAMES; i++)
        if (strncmp(c->text + k->w1, names[i].name, strlen(names[i].name)) == 0) break;
    if (i == NNAMES) return ERR;
    cmd->type = names[i].type;
    w2 = k->w2; w3 = k->w3;
    switch (cmd->type) {
    case CMD_VOICE:   v = keyword(c, w2, kw_voice); break;
    case CMD_TRACT:   v = keyword(c, w2, kw_tract); break;
    case CMD_GLOT:    v = keyword(c, w2, kw_glot); break;
    case CMD_VOICING: v = keyword(c, w2, kw_voicing); break;
    case CMD_F0STYLE: v = keyword(c, w2, kw_f0style); break;
    case CMD_SPEAK:   v = keyword(c, w2, kw_speak); break;
    case CMD_MOUTHS: case CMD_SENTSYNC: case CMD_SYLLSYNC: case CMD_PHONSYNC:
    case CMD_ALLSYNCS:
        v = keyword(c, w2, kw_onoff); break;
    default:          v = num_req(c, w2); break;
    }
    cmd->val = v;
    cmd->x = num_opt(c, w3);
    if (cmd->val == ERR || cmd->x == ERR) return ERR;
    return 0;
}

#ifdef SV_JUL95
/* "@w<n>" word-sync marker (July 1995 parser, 2829..287D).  *ch is the
 * character after "@w", *cursor just past it.  Returns n (ERR if none) and
 * leaves the first non-digit after *ch in *ch. */
sv_s16 sv_parse_wsync(SvCtx *c, long *cursor, int *ch, long *remaining)
{
    sv_s16 v = num_req(c, *cursor - 1);
    for (;;) {
        *ch = (unsigned char)c->text[(*cursor)++];
        if (*ch == 0) break;
        (*remaining)--;
        if (!isdig((sv_s8)*ch)) break;
    }
    return v;
}
#endif

/* 31BA: *cursor points just past '{'.  On success returns the advanced
 * command pointer, stores the character after the closing '}' in *ch,
 * leaves *cursor after it and charges the consumed characters to
 * *remaining.  NULL on a syntax error. */
SvCmd *sv_parse_embedded(SvCtx *c, long *cursor, SvCmd *cmdp, int *ch, long *remaining)
{
    long p = *cursor, last = *cursor, count;
    Tok k;
    while (p >= 0) {
        k.p = p;
        tokenize(c, &k);
        if (parse_cmd(c, &k, cmdp) == ERR) {
            cmdp->type = CMD_ERROR;
            *cursor = p;
            return NULL;
        }
        cmdp++;
        last = p;
        p = next_cmd(c, p);
    }
    count = last - *cursor;
    *cursor = last;
    while (c->text[*cursor] != 0) {
        count++;
        if (c->text[(*cursor)++] == '}') break;
    }
    *ch = (unsigned char)c->text[*cursor];
    (*cursor)++;
    *remaining -= count + 1;
    return cmdp;
}
