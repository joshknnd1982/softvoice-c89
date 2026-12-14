#!/bin/sh
# Full regression of every build configuration against its original DLLs.
# usage: test/variants.sh [apr] [dec] [jul] [oct]      (default: all four, run in parallel)
#
# Each configuration is built into $WORK/<cfg> and compared in the emulator:
#   * PCM of the phoneme corpora, default voice and the personalities $VOICES;
#   * the same at 8000 Hz against a DLL copy patched to 8000 Hz ($VOICES_8K);
#   * English text end to end (oracle SVTRAN + SVTTS vs the svtts CLI);
#   * translator on tran_big/tran_edge/english with every flag of that release;
#   * oct: user dictionaries (test/udict.sh).
# Known differences (README): PCM of orig_bug.txt, tran_big lines 4514/4849/5280.
# Exit status 1 if anything else differs.
#
# Needs the emulator (make -C re/emu). Environment:
#   CC      compiler (default cc, else gcc)
#   EMU     emulator directory (default re/emu)
#   WORK    build/output directory (default /tmp/svtts_variants)
#   VOICES  personalities to test (default "0 1 ... 19")
#   VOICES_8K  personalities to test at 8000 Hz (default "0 1 3 4 9 11 19")
#   DLL_APR DLL_DEC DLL_JUL DLL_OCT   DLL directories (default dll_apr95, dll_dec94,
#           dll_jul95, dll_oct95)
cd "$(dirname "$0")/.." || exit 2
EMU=${EMU:-re/emu}; WORK=${WORK:-/tmp/svtts_variants}
VOICES=${VOICES:-$(seq 0 19)}
VOICES_8K=${VOICES_8K:-0 1 3 4 9 11 19}
if [ -z "$CC" ]; then if command -v cc >/dev/null 2>&1; then CC=cc; else CC=gcc; fi; fi
CFGS=${*:-apr dec jul oct}
KNOWN_TRAN="4514 4849 5280"
[ -x "$EMU/tts_oracle" ] || [ -x "$EMU/tts_oracle.exe" ] || { echo "build the emulator first: make -C $EMU" >&2; exit 2; }

CORE="src/sv_parse.c src/sv_embed.c src/sv_syl.c src/sv_into.c src/sv_dur.c src/sv_voice.c src/sv_math.c
      src/sv_targets.c src/sv_frames.c src/sv_pitch.c src/sv_synth.c src/sv_tables.c"
WARN="-std=c89 -pedantic -Wall -Wextra"

# find a file case-insensitively (Svtts.dll / SVTTS.DLL)
dllfile() { for f in "$1"/*; do case "$(basename "$f" | tr a-z A-Z)" in "$2") echo "$f"; return;; esac; done; }

run_cfg() {
  cfg=$1
  case $cfg in
    # P8: file offset of the immediate 0x2B11 (11025) of "mov word [bx+N],2B11h"
    # in the narration init (seg1 BF59 in April)
    apr) DEFS=; DL=${DLL_APR:-dll_apr95}; WP=28; FL="0 1"; P8=0xC29C;;
    dec) DEFS=-DSV_DEC94; DL=${DLL_DEC:-dll_dec94}; WP=27; FL="0 1"; P8=0xBFDC;;
    jul) DEFS=-DSV_JUL95; DL=${DLL_JUL:-dll_jul95}; WP=28; FL="0 2 8 0x10 0x40 0x4a"; P8=0xBC48;;
    oct) DEFS=-DSV_OCT95; DL=${DLL_OCT:-dll_oct95}; WP=30; FL="0 2 4 8 0x10 0x40 0x4a"; P8=0xC6CC;;
    *) echo "unknown configuration $cfg" >&2; return 2;;
  esac
  B=$WORK/$cfg; mkdir -p "$B"; R=$B/result.txt; F=$B/fail.txt; : > "$R"; : > "$F"
  TT=$(dllfile "$DL" SVTTS.DLL); TR=$(dllfile "$DL" SVTRAN.DLL)
  [ -n "$TT" ] && [ -n "$TR" ] || { echo "$cfg: no SVTTS/SVTRAN.DLL in $DL" > "$R"; echo "unexpected=1" >> "$R"; return; }
  $CC $WARN $DEFS -O2 -o "$B/svtts" src/svtts_cli.c src/sv_api.c $CORE src/sv_tran.c src/sv_trtab.c &&
  $CC $WARN $DEFS -g -o "$B/stage_dump" test/stage_dump.c $CORE &&
  $CC $WARN $DEFS -g -o "$B/tran_test" test/tran_test.c src/sv_tran.c src/sv_trtab.c ||
    { echo "$cfg: build failed" >> "$R"; echo "unexpected=1" >> "$R"; return; }
  export WPORD=$WP
  unexp=0; known=0

  # pcm() uses the DLL $TTX at the sample rate $SRX (empty: 11025 Hz)
  TTX=$TT; SRX=
  pcm() { # corpus label setters...
    c=$1; lab=$2; shift 2; p=0; f=0
    while IFS= read -r line; do
      [ -z "$line" ] && continue
      rm -f "$B/o.raw" "$B/c.raw"
      timeout 300 "$EMU/tts_oracle" "$TTX" "$B/o.raw" "$line" "$@" >/dev/null 2>&1
      SRATE=$SRX RAW=$B/c.raw timeout 60 "$B/stage_dump" "$line" 15 0 0 "$@" >/dev/null 2>&1
      if cmp -s "$B/o.raw" "$B/c.raw"; then p=$((p+1)); else
        f=$((f+1))
        if grep -qxF -- "$line" test/corpus/orig_bug.txt; then known=$((known+1)); k=known; else unexp=$((unexp+1)); k=UNEXPECTED; fi
        echo "PCM $lab [$k]: $line ($(wc -c < "$B/o.raw" 2>/dev/null) vs $(wc -c < "$B/c.raw" 2>/dev/null) bytes)" >> "$F"
      fi
    done < "$c"
    echo "pcm $lab pass=$p fail=$f" >> "$R"
  }
  for c in all phon embed extra extra2 orig_bug; do pcm test/corpus/$c.txt $c; done
  for v in $VOICES; do for c in all phon embed extra extra2; do pcm test/corpus/$c.txt "$c/15=$v" 15=$v; done; done

  # 8000 Hz: patch 11025 -> 8000 in a copy of the DLL
  TTX=$B/svtts8k.dll; SRX=8000
  cp "$TT" "$TTX"
  if [ "$(od -An -tx1 -j $((P8)) -N 2 "$TTX" | tr -d ' ')" = 112b ]; then
    printf '\100\037' | dd of="$TTX" bs=1 seek=$((P8)) conv=notrunc 2>/dev/null
    for c in all phon embed extra extra2 orig_bug; do pcm test/corpus/$c.txt "8k/$c"; done
    for v in $VOICES_8K; do for c in all phon embed extra extra2; do pcm test/corpus/$c.txt "8k/$c/15=$v" 15=$v; done; done
  else
    echo "8k: no 2B11h at $P8 in $TT" >> "$R"; unexp=$((unexp+1))
  fi
  TTX=$TT; SRX=

  p=0; f=0
  while IFS= read -r line; do
    [ -z "$line" ] && continue
    rm -f "$B/ao.raw" "$B/ac.raw"
    ph=$(printf '%s\n' "$line" | "$EMU/tran_oracle" "$TR" 2>/dev/null)
    timeout 300 "$EMU/tts_oracle" "$TT" "$B/ao.raw" "$ph" >/dev/null 2>&1
    "$B/svtts" -r -o "$B/ac.raw" -- "$line" 2>/dev/null
    if cmp -s "$B/ao.raw" "$B/ac.raw"; then p=$((p+1)); else f=$((f+1)); unexp=$((unexp+1)); echo "API [UNEXPECTED]: $line" >> "$F"; fi
  done < test/corpus/english.txt
  echo "api english pass=$p fail=$f" >> "$R"

  for c in tran_big tran_edge english; do for fl in $FL; do
    rm -f "$B/tc_o.txt" "$B"/chunk_*
    split -l 250 -d -a 3 test/corpus/$c.txt "$B/chunk_"
    for x in "$B"/chunk_*; do timeout 300 "$EMU/tran_oracle" "$TR" $fl < "$x" 2>/dev/null >> "$B/tc_o.txt"; done
    rm -f "$B"/chunk_*
    timeout 300 "$B/tran_test" $fl < test/corpus/$c.txt > "$B/tc_c.txt"
    n=0; nk=0
    for h in $(diff "$B/tc_o.txt" "$B/tc_c.txt" | grep '^[0-9]'); do
      n=$((n+1)); l=${h%%[acd]*}
      if [ $c = tran_big ] && [ "$l" = "${h##*c}" ] && case " $KNOWN_TRAN " in *" $l "*) true;; *) false;; esac
      then nk=$((nk+1)); else unexp=$((unexp+1)); fi
    done
    known=$((known+nk))
    echo "tran $c flags=$fl lines=$(wc -l < "$B/tc_o.txt")/$(wc -l < "$B/tc_c.txt") differing=$n known=$nk" >> "$R"
    [ $n -gt $nk ] && { echo "TRAN $c flags=$fl [UNEXPECTED]:"; diff "$B/tc_o.txt" "$B/tc_c.txt" | head -60; } >> "$F"
  done; done
  if [ $cfg = oct ]; then
    WORK=$B TRAN_TEST=$B/tran_test DLL_OCT=$DL EMU=$EMU sh test/udict.sh > "$B/udict.txt" 2>&1 || unexp=$((unexp+1))
    grep '^udict' "$B/udict.txt" >> "$R"; grep -v '^udict' "$B/udict.txt" >> "$F"
  fi
  echo "known=$known unexpected=$unexp" >> "$R"
}

for cfg in $CFGS; do run_cfg $cfg & done
wait
st=0
for cfg in $CFGS; do
  R=$WORK/$cfg/result.txt
  echo "== $cfg"
  grep -v -e 'fail=0$' -e 'differing=0 ' "$R" | sed 's/^/   /'
  echo "   ($(grep -c -e 'fail=0$' -e 'differing=0 ' "$R") runs with no differences; details in $WORK/$cfg/fail.txt)"
  grep -q 'unexpected=0$' "$R" || st=1
done
[ $st = 0 ] && echo "all differences are the documented ones" || echo "UNEXPECTED DIFFERENCES"
exit $st
