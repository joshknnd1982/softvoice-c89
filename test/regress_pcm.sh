#!/bin/sh
# compare final PCM of every corpus line against the oracle
# usage: regress_pcm.sh [corpus] [ord=value ...]   (voice setters)
C=${1:-./test/corpus/all.txt}; [ $# -gt 0 ] && shift
pass=0; fail=0
while IFS= read -r line; do
  [ -z "$line" ] && continue
  timeout 300 ${EMU:-re/emu}/tts_oracle ${DLLDIR:-dll_apr95}/Svtts.dll /tmp/rp_o.raw "$line" "$@" >/dev/null 2>&1
  RAW=/tmp/rp_c.raw timeout 60 ./test/stage_dump "$line" 15 0 0 "$@" >/dev/null 2>&1
  if cmp -s /tmp/rp_o.raw /tmp/rp_c.raw; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL: $line ($(stat -c%s /tmp/rp_o.raw) vs $(stat -c%s /tmp/rp_c.raw))"; fi
done < "$C"
echo "pass=$pass fail=$fail"
