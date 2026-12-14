#!/bin/sh
# usage: cmpv.sh "PHONEMES" "setters" tags...   - stage compare with voice setters
T="$1"; V="$2"; shift 2
rm -rf /tmp/snap; mkdir -p /tmp/snap
SNAP=/tmp/snap ${EMU:-re/emu}/tts_oracle ${DLLDIR:-dll_apr95}/Svtts.dll /tmp/a.raw "$T" $V 2>/dev/null
python3 re/tools/snapdump.py /tmp/snap "$@" > /tmp/ref.txt
./test/stage_dump "$T" 14 0 0 $V | grep -v "^#rc" > /tmp/mine.txt
if diff /tmp/ref.txt /tmp/mine.txt > /tmp/diff.txt; then echo "MATCH ($(wc -l < /tmp/ref.txt) lines)"; else echo "DIFF"; head -${N:-20} /tmp/diff.txt; fi
