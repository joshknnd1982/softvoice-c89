# SoftVoice TTS reimplementation - portable C89
CC      ?= cc
CFLAGS  ?= -O2
WARN     = -std=c89 -pedantic -Wall -Wextra
# original release to replicate (see svtts.h): DEFS=-DSV_DEC94, -DSV_JUL95 or
# -DSV_OCT95; run "make clean" when changing it
DEFS    ?=
AR      ?= ar

LIBSRC = src/sv_api.c src/sv_parse.c src/sv_embed.c src/sv_syl.c src/sv_into.c \
         src/sv_dur.c src/sv_voice.c src/sv_math.c src/sv_targets.c src/sv_frames.c \
         src/sv_pitch.c src/sv_synth.c src/sv_tables.c src/sv_tran.c src/sv_trtab.c
LIBOBJ = $(LIBSRC:.c=.o)
CORE   = $(filter-out src/sv_api.c src/sv_tran.c src/sv_trtab.c,$(LIBSRC))

all: svtts libsvtts.a

libsvtts.a: $(LIBOBJ)
	$(AR) rcs $@ $(LIBOBJ)

svtts: src/svtts_cli.o libsvtts.a
	$(CC) $(CFLAGS) -o $@ src/svtts_cli.o libsvtts.a

src/%.o: src/%.c src/*.h
	$(CC) $(WARN) $(DEFS) $(CFLAGS) -c -o $@ $<

# test drivers; the comparison scripts in test/ also need the oracle (make -C re/emu)
test/stage_dump: test/stage_dump.c $(CORE) src/*.h
	$(CC) $(WARN) $(DEFS) -g -o $@ test/stage_dump.c $(CORE)
test/tran_test: test/tran_test.c src/sv_tran.c src/sv_trtab.c src/*.h
	$(CC) $(WARN) $(DEFS) -g -o $@ test/tran_test.c src/sv_tran.c src/sv_trtab.c

tests: svtts test/stage_dump test/tran_test

clean:
	rm -f src/*.o libsvtts.a svtts test/stage_dump test/tran_test
.PHONY: all clean tests
