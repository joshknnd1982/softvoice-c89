#!/bin/sh
# end to end: English text -> (oracle SVTRAN + oracle SVTTS) vs svtts CLI
# usage: regress_api.sh corpus [ord=value ...]
C=$1; shift
pass=0; fail=0
while IFS= read -r line; do
  [ -z "$line" ] && continue
  ph=$(printf '%s\n' "$line" | ${EMU:-re/emu}/tran_oracle ${DLLDIR:-dll_apr95}/Svtran.dll)
  timeout 300 ${EMU:-re/emu}/tts_oracle ${DLLDIR:-dll_apr95}/Svtts.dll /tmp/ra_o.raw "$ph" "$@" >/dev/null 2>&1
  S=""; for a in "$@"; do S="$S -S $a"; done
  ./svtts -r $S -o /tmp/ra_c.raw -- "$line" 2>/dev/null
  if cmp -s /tmp/ra_o.raw /tmp/ra_c.raw; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL: $line"; fi
done < "$C"
echo "pass=$pass fail=$fail"
