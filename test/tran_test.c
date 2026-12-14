/* run the translator on stdin lines (same interface as tran_oracle);
 * SV_OCT95 builds: UDICT=file uses that user dictionary */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/sv_tran.h"
int main(int argc, char **argv)
{
    static char line[8192], out[0x8000];
    unsigned long flags = argc > 1 ? strtoul(argv[1], 0, 0) : 0;
    long size = argc > 2 ? strtol(argv[2], 0, 0) : 0x4000;
    SvUserDict *ud = NULL;
#if defined(SV_OCT95)
    static SvUserDict d;
    if (getenv("UDICT")) {
        long e = sv_udict_load(&d, getenv("UDICT"));
        if (e) { fprintf(stderr, "user dictionary: error %lx\n", (unsigned long)e); return 1; }
        ud = &d;
    }
#endif
    while (fgets(line, sizeof line, stdin)) {
        size_t n = strlen(line);
        long r;
        if (n && line[n - 1] == '\n') line[--n] = 0;
        memset(out, 0, sizeof out);
        r = sv_tran_ud(ud, line, out, size, flags, NULL, NULL, 0, NULL);
        printf("%s\n", out);
        if (getenv("SHOWRET")) printf("ret=%08lx\n", (unsigned long)r & 0xffffffffUL);
        fflush(stdout);
    }
#if defined(SV_OCT95)
    sv_udict_free(&d);
#endif
    return 0;
}
