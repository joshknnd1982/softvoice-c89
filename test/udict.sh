#!/bin/sh
# User dictionaries (October 1995 SVTRAN) against the original DLL.
# usage: test/udict.sh
#
# Translates test/corpus/udict_text.txt with test/corpus/udict.dic (built from
# udict_words.txt by re/tools/mkudict.py) in the emulator and with tran_test
# built with SV_OCT95, for every October flag. Exit status 1 if they differ,
# or if either side does not give one output line per input line (e.g. the
# dictionary failed to load).
# If udict.dic is missing or older than udict_words.txt it is rebuilt into
# $WORK with mkudict.py ($PYTHON, default python3).
#
# The corpus leaves out the odd chars B7..ED before a word: their class is read
# from the selectors of SVTRAN's dictionary far pointers (RE_NOTES), which depend
# on the Windows loader (src uses the file's FFFF).
#
# Needs the emulator (make -C re/emu). Environment:
#   CC  EMU  WORK  DLL_OCT   as for test/variants.sh
#   TRAN_TEST   tran_test built with -DSV_OCT95 (default: built into $WORK)
#   PYTHON      Python 3, only needed to rebuild udict.dic
cd "$(dirname "$0")/.." || exit 2
EMU=${EMU:-re/emu}; WORK=${WORK:-/tmp/svtts_udict}; DL=${DLL_OCT:-dll_oct95}
if [ -z "$CC" ]; then if command -v cc >/dev/null 2>&1; then CC=cc; else CC=gcc; fi; fi
[ -x "$EMU/tran_oracle" ] || [ -x "$EMU/tran_oracle.exe" ] || { echo "build the emulator first: make -C $EMU" >&2; exit 2; }
TR=
for f in "$DL"/*; do [ "$(basename "$f" | tr a-z A-Z)" = SVTRAN.DLL ] && TR=$f; done
[ -n "$TR" ] || { echo "no SVTRAN.DLL in $DL" >&2; exit 2; }
mkdir -p "$WORK"
T=${TRAN_TEST:-$WORK/tran_test}
if [ -z "$TRAN_TEST" ]; then
  $CC -std=c89 -pedantic -Wall -Wextra -DSV_OCT95 -O2 -o "$T" test/tran_test.c src/sv_tran.c src/sv_trtab.c || exit 2
fi
D=test/corpus/udict.dic; C=test/corpus/udict_text.txt; W=test/corpus/udict_words.txt
if [ ! -f "$D" ] || [ "$W" -nt "$D" ]; then
  ${PYTHON:-python3} re/tools/mkudict.py "$W" "$WORK/udict.dic" || { echo "cannot build $D" >&2; exit 2; }
  D=$WORK/udict.dic
fi
NC=$(grep -c '' "$C")
FLAGS="0 2 4 8 0x10 0x40 0x4a"
for fl in $FLAGS; do   # the emulator is slow on these lines: all flags at once
  UDICT=$D timeout 1800 "$EMU/tran_oracle" "$TR" $fl < $C > "$WORK/ud_o$fl.txt" 2>/dev/null &
done
wait
st=0
for fl in $FLAGS; do
  O=$WORK/ud_o$fl.txt; N=$WORK/ud_c$fl.txt
  UDICT=$D timeout 300 "$T" $fl < $C > "$N"
  n=$(diff "$O" "$N" | grep -c '^[0-9]')
  lo=$(grep -c '' "$O"); lc=$(grep -c '' "$N")
  echo "udict flags=$fl lines=$lo/$lc differing=$n known=0"
  [ "$lo" = "$NC" ] && [ "$lc" = "$NC" ] || { st=1; echo "udict flags=$fl: expected $NC lines from each side"; }
  [ "$n" = 0 ] || { st=1; diff "$O" "$N" | head -40; }
done
exit $st
