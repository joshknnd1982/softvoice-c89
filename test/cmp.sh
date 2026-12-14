#!/bin/sh
# usage: cmp.sh "PHONEMES" stage tags...
T="$1"; ST=$2; shift 2
rm -rf /tmp/snap; mkdir -p /tmp/snap
SNAP=/tmp/snap ${EMU:-re/emu}/tts_oracle ${DLLDIR:-dll_apr95}/Svtts.dll /tmp/a.raw "$T" 2>/dev/null
python3 re/tools/snapdump.py /tmp/snap "$@" > /tmp/ref.txt
./test/stage_dump "$T" $ST | grep -v "^#rc" > /tmp/mine.txt
if diff /tmp/ref.txt /tmp/mine.txt > /tmp/diff.txt; then echo "MATCH ($(wc -l < /tmp/ref.txt) lines)"; else echo "DIFF"; head -30 /tmp/diff.txt; fi
