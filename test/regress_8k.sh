#!/bin/sh
# compare final PCM at 8000 Hz of every corpus line against the oracle
# usage: regress_8k.sh [corpus] [ord=value ...]   (voice setters)
# The oracle runs a copy of SVTTS.DLL with the narration init's 2B11h (11025)
# patched to 8000 (offset P8, default: the known April/Dec/Jul/Oct one).
# Build test/stage_dump with the macro matching $DLLDIR.
C=${1:-./test/corpus/all.txt}; [ $# -gt 0 ] && shift
DL=${DLLDIR:-dll_apr95}
TT=
for f in "$DL"/*; do case "$(basename "$f" | tr a-z A-Z)" in SVTTS.DLL) TT=$f;; esac; done
[ -n "$TT" ] || { echo "no SVTTS.DLL in $DL" >&2; exit 2; }
at() { od -An -tx1 -j $(($1)) -N 2 "$TT" | tr -d ' '; }
if [ -z "$P8" ]; then
  # file offsets of the 0x2B11 immediate: apr, dec, jul, oct (see test/variants.sh)
  for o in 0xC29C 0xBFDC 0xBC48 0xC6CC; do
    [ "$(at $o)" = 112b ] && { P8=$o; break; }
  done
  [ -n "$P8" ] || { echo "no 2B11h narration init found in $TT; set P8" >&2; exit 2; }
elif [ "$(at $P8)" != 112b ]; then
  echo "no 2B11h at $P8 in $TT" >&2; exit 2
fi
TTX=/tmp/rp_8k.dll
cp "$TT" "$TTX" && printf '\100\037' | dd of="$TTX" bs=1 seek=$((P8)) conv=notrunc 2>/dev/null || exit 2
pass=0; fail=0
while IFS= read -r line; do
  [ -z "$line" ] && continue
  rm -f /tmp/rp8_o.raw /tmp/rp8_c.raw
  timeout 300 ${EMU:-re/emu}/tts_oracle "$TTX" /tmp/rp8_o.raw "$line" "$@" >/dev/null 2>&1
  SRATE=8000 RAW=/tmp/rp8_c.raw timeout 60 ./test/stage_dump "$line" 15 0 0 "$@" >/dev/null 2>&1
  if cmp -s /tmp/rp8_o.raw /tmp/rp8_c.raw; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL: $line ($(wc -c < /tmp/rp8_o.raw 2>/dev/null) vs $(wc -c < /tmp/rp8_c.raw 2>/dev/null))"; fi
done < "$C"
echo "pass=$pass fail=$fail"
