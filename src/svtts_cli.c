/*
 * svtts - command line front end: text or phonemes to a WAV file.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "svtts.h"
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#define SET_BINARY(f) _setmode(_fileno(f), _O_BINARY)   /* no LF -> CRLF in PCM */
#else
#define SET_BINARY(f) ((void)0)
#endif

static void usage(void)
{
    fprintf(stderr,
        "usage: svtts [options] [--] [text...]\n"
        "  -o FILE        output file (default out.wav, '-' = stdout)\n"
        "  -f FILE        read the text from FILE ('-' = stdin)\n"
        "  -p             input is phonemes, not English text\n"
        "  -t             only translate: print the phonemes\n"
        "  -r             write raw 8-bit PCM instead of WAV\n"
        "  -srate N       sample rate: 11025 (default) or 8000\n"
#if defined(SV_OCT95)
        "  -d FILE        user dictionary (SVXF file, see re/tools/mkudict.py)\n"
#endif
        );
    fprintf(stderr,
        "  -v N           personality 0..19 (-l lists them)\n"
        "  -rate N -pitch N -gender N -glottal N -perturb N -f0range N\n"
        "  -f0style N -vfactor N -voicing N -mode N -avbias N -ahbias N -afbias N\n"
        "  -S N=V         raw call: original setter ordinal N with value V\n");
    exit(2);
}

typedef struct { FILE *f; long n; } Out;

static void sink(void *user, const unsigned char *pcm, long n)
{
    Out *o = (Out *)user;
    fwrite(pcm, 1, (size_t)n, o->f);
    o->n += n;
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static void wav_header(FILE *f, unsigned long n, unsigned long rate)
{
    unsigned char h[44];
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + n);
    memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
    h[20] = 1; h[21] = 0; h[22] = 1; h[23] = 0;             /* PCM, mono */
    put32(h + 24, rate); put32(h + 28, rate);                /* 1 byte per sample */
    h[32] = 1; h[33] = 0; h[34] = 8; h[35] = 0;             /* 8 bit */
    memcpy(h + 36, "data", 4); put32(h + 40, n);
    fwrite(h, 1, 44, f);
}

static char *read_all(const char *name)
{
    FILE *f = strcmp(name, "-") ? fopen(name, "rb") : stdin;
    char *b = NULL;
    size_t n = 0, cap = 0, k;
    if (!f) { perror(name); exit(1); }
    for (;;) {
        if (n + 4096 + 1 > cap) {
            cap = cap ? cap * 2 : 8192;
            b = (char *)realloc(b, cap);
            if (!b) { fprintf(stderr, "out of memory\n"); exit(1); }
        }
        k = fread(b + n, 1, 4096, f);
        n += k;
        if (k == 0) break;
    }
    b[n] = 0;
    if (f != stdin) fclose(f);
    for (k = 0; k < n; k++) if (b[k] == '\n' || b[k] == '\r' || b[k] == '\t') b[k] = ' ';
    return b;
}

static int ordinal_set(SvVoice *v, int ord, int val)
{
    switch (ord) {
    case 6:  return sv_set_rate(v, val);
    case 7:  return sv_set_pitch(v, val);
    case 8:  return sv_set_gender(v, val);
    case 9:  return sv_set_glottal_source(v, val);
    case 10: return sv_set_f0_perturb(v, val);
    case 11: return sv_set_f0_range(v, val);
    case 12: return sv_set_f0_style(v, val);
    case 13: return sv_set_vowel_factor(v, val);
    case 14: return sv_set_voicing_mode(v, val);
    case 15: return sv_set_personality(v, val);
    case 16: return sv_set_speaking_mode(v, val);
    case 18: return sv_set_av_bias(v, val);
    case 19: return sv_set_ah_bias(v, val);
    case 20: return sv_set_af_bias(v, val);
    default: return SV_ERR_RANGE;
    }
}

int main(int argc, char **argv)
{
    static const struct { const char *opt; int ord; } opts[] = {
        {"-rate", 6}, {"-pitch", 7}, {"-gender", 8}, {"-glottal", 9},
        {"-perturb", 10}, {"-f0range", 11}, {"-f0style", 12}, {"-vfactor", 13},
        {"-voicing", 14}, {"-v", 15}, {"-mode", 16}, {"-avbias", 18},
        {"-ahbias", 19}, {"-afbias", 20}
    };
    const char *outname = "out.wav", *inname = NULL;
    int phon = 0, tonly = 0, raw = 0, i, rc, noopt = 0;
    char *text = NULL;
    size_t tl = 0;
    SvVoice *v = sv_open();
    Out o;
    if (!v) return 1;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        unsigned k;
        int done = 0;
        if (!noopt && !strcmp(a, "--")) { noopt = 1; continue; }
        if (noopt || a[0] != '-' || !a[1]) {
            size_t l = strlen(a);
            text = (char *)realloc(text, tl + l + 2);
            if (!text) return 1;
            if (tl) text[tl++] = ' ';
            memcpy(text + tl, a, l + 1);
            tl += l;
            continue;
        }
        for (k = 0; k < sizeof opts / sizeof opts[0]; k++)
            if (!strcmp(a, opts[k].opt)) {
                if (++i >= argc) usage();
                rc = ordinal_set(v, opts[k].ord, atoi(argv[i]));
                if (rc) { fprintf(stderr, "%s %s: %s\n", a, argv[i], sv_error_text(rc)); return 2; }
                done = 1;
            }
        if (done) continue;
        if (!strcmp(a, "-o") && i + 1 < argc) outname = argv[++i];
        else if (!strcmp(a, "-f") && i + 1 < argc) inname = argv[++i];
        else if (!strcmp(a, "-p")) phon = 1;
        else if (!strcmp(a, "-t")) tonly = 1;
        else if (!strcmp(a, "-r")) raw = 1;
        else if (!strcmp(a, "-srate") && i + 1 < argc) {
            rc = sv_set_sample_rate(v, atol(argv[++i]));
            if (rc) { fprintf(stderr, "-srate %s: %s\n", argv[i], sv_error_text(rc)); return 2; }
        }
#if defined(SV_OCT95)
        else if (!strcmp(a, "-d") && i + 1 < argc) {
            rc = sv_load_user_dictionary(v, argv[++i]);
            if (rc) { fprintf(stderr, "%s: %s\n", argv[i], sv_error_text(rc)); return 1; }
        }
#endif
        else if (!strcmp(a, "-S") && i + 1 < argc) {
            int ord, val;
            if (sscanf(argv[++i], "%d=%d", &ord, &val) != 2) usage();
            ordinal_set(v, ord, val);     /* errors ignored, as by the original's callers */
        } else if (!strcmp(a, "-l")) {
            for (k = 0; k < SV_PERSONALITY_COUNT; k++) printf("%2u %s\n", k, sv_personality_name((int)k));
            return 0;
        } else usage();
    }
    if (inname) { free(text); text = read_all(inname); }
    if (!text) usage();

    if (tonly) {
        int err;
        char *ph = sv_translate(v, text, SV_TR_ROBUST, NULL, NULL, 0, &err);
        if (!ph || err) { free(ph); fprintf(stderr, "translation failed\n"); return 1; }
        printf("%s\n", ph);
        return 0;
    }

    if (!strcmp(outname, "-")) SET_BINARY(stdout);
    o.f = strcmp(outname, "-") ? fopen(outname, "wb") : stdout;
    if (!o.f) { perror(outname); return 1; }
    o.n = 0;
    if (!raw) wav_header(o.f, 0, (unsigned long)sv_get_param(v, SV_PARAM_SAMPLE_RATE));
    rc = phon ? sv_narrate(v, text, sink, &o) : sv_speak(v, text, sink, &o);
    if (!raw && o.f != stdout && fseek(o.f, 0, SEEK_SET) == 0)
        wav_header(o.f, (unsigned long)o.n, (unsigned long)sv_get_param(v, SV_PARAM_SAMPLE_RATE));
    if (o.f != stdout) fclose(o.f);
    if (rc) fprintf(stderr, "svtts: %s\n", sv_error_text(rc));
    sv_close(v);
    free(text);
    return rc ? 1 : 0;
}
