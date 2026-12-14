#!/bin/sh
# usage: cmpsec.sh "PHONEMES" stage section-prefix [snap tags...]
T="$1"; ST=$2; SEC="$3"; shift 3
rm -rf /tmp/snap; mkdir -p /tmp/snap
SNAP=/tmp/snap timeout 30 ${EMU:-re/emu}/tts_oracle ${DLLDIR:-dll_apr95}/Svtts.dll /tmp/a.raw "$T" 2>/dev/null
filt() { awk -v s="$SEC" '/^== /{keep = (index($0, s) == 1)} /^#/{keep=0} keep'; }
python3 re/tools/snapdump.py /tmp/snap "$@" | filt > /tmp/ref.txt
timeout 10 ./test/stage_dump "$T" $ST | filt > /tmp/mine.txt
if [ ! -s /tmp/ref.txt ]; then echo "EMPTY"; exit; fi
if diff /tmp/ref.txt /tmp/mine.txt > /tmp/diff.txt; then echo "MATCH ($(wc -l < /tmp/ref.txt) lines)"; else echo "DIFF"; head -${DL:-20} /tmp/diff.txt; fi
