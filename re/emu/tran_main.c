/* oracle: run original SVTRAN.DLL SVTEXTTOPHON on stdin lines
   usage: tran_oracle [Svtran.dll] [flags] [size]   (APILOG, COV, SHOWRET env)
   UDICT=file (Oct 1995 SVTRAN): use that SVXF user dictionary */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "win.h"

/* Builds the speech block SVTTS.27 returns, as SVLOADUSERDICTIONARY (Oct SVTTS
   183A) fills it: at +16 the entry count, data size and 28 section offsets
   (dwords from the file), then at +8E a far pointer to the data. */
static int load_udict(const char *path)
{
    static unsigned char fb[0x10090];
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(fb, 1, sizeof fb, f) : 0;
    uint32_t size, data;
    uint8_t *b;
    if (f) fclose(f);
    if (n < 144 || memcmp(fb, "SVXF", 4)) return 0;
    size = fb[28] | fb[29] << 8 | (uint32_t)fb[30] << 16 | (uint32_t)fb[31] << 24;
    if (size > 0xffff || 144 + size > n) return 0;
    svwarp_block = emu_farbuf(0x100);
    data = emu_farbuf(size + 1);
    b = farptr(svwarp_block);
    memset(b, 0, 0x100);
    memcpy(b + 0x16, fb + 24, 8 + 28 * 4);
    b[0x8e] = (uint8_t)data; b[0x8f] = (uint8_t)(data >> 8);
    b[0x90] = (uint8_t)(data >> 16); b[0x91] = (uint8_t)(data >> 24);
    memcpy(farptr(data), fb + 144, size);
    farptr(data)[size] = 0;
    return 1;
}

int main(int argc, char **argv)
{
    NEMod *m;
    char line[8192];
    uint32_t txt, out;
    unsigned long flags = argc > 2 ? strtoul(argv[2], 0, 0) : 0;
    unsigned long size = argc > 3 ? strtoul(argv[3], 0, 0) : 0x4000;
    if (getenv("APILOG")) api_log = 1;
    if (getenv("COV")) covcount = calloc(MEMSIZE, 4);
    m = ne_load(argc > 1 ? argv[1] : "Svtran.dll");
    emu_setup_stack();
    emu_libinit(m);
    txt = emu_farbuf(0x10000); out = emu_farbuf(0x10000);
    if (getenv("UDICT") && !load_udict(getenv("UDICT"))) {
        fprintf(stderr, "%s: not an SVXF user dictionary\n", getenv("UDICT"));
        return 1;
    }
    while (fgets(line, sizeof line, stdin)) {
        uint16_t a[10]; uint32_t r;
        size_t n = strlen(line);
        if (n && line[n-1] == '\n') line[--n] = 0;
        strcpy((char *)farptr(txt), line);
        memset(farptr(out), 0xcc, 0x8000);
        a[0] = txt >> 16; a[1] = (uint16_t)txt; a[2] = out >> 16; a[3] = (uint16_t)out;
        a[4] = (uint16_t)(size >> 16); a[5] = (uint16_t)size; a[6] = (uint16_t)(flags >> 16); a[7] = (uint16_t)flags;
        a[8] = 0; a[9] = svwarp_block ? 1 : 0;   /* hSpeech (Oct only; ignored before) */
        emu_setup_stack();
        r = emu_call_ord(m, 2, a, 10);
        printf("%s\n", (char *)farptr(out));
        if (getenv("SHOWRET")) printf("ret=%08x\n", r);
        fflush(stdout);
    }
    if (covcount) { FILE *cf = fopen(getenv("COV"), "wb"); uint32_t base = selbase[m->segsel[1] >> 3]; uint32_t k; for (k = 0; k < m->seglen[1]; k++) if (covcount[base + k]) fprintf(cf, "%04x %u\n", k, covcount[base + k]); fclose(cf); }
    return 0;
}
