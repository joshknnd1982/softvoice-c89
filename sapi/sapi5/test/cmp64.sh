#!/bin/sh
# cmp64.sh - the 64-bit engine (x64\svtts5.dll through sapi5test64.exe)
# against the 32-bit one (svtts5.dll through sapi5test.exe), in direct mode:
# the WAV and the printed events must be identical.
#
#   sh cmp64.sh          (from sapi\sapi5\test, after build.bat all)
cd "$(dirname "$0")" || exit 2
CORPUS=../../../test/corpus
[ -x sapi5test.exe ] && [ -x sapi5test64.exe ] || { echo "run build.bat all first"; exit 2; }
WORK=cmp64.tmp
rm -rf "$WORK" && mkdir "$WORK" || exit 2
pass=0 fail=0

# run ARGS... : both programs, the same arguments; compare
run() {
    ./sapi5test.exe "$@" -o "$WORK/a.wav" > "$WORK/a.txt" 2>&1; ra=$?
    ./sapi5test64.exe "$@" -o "$WORK/b.wav" > "$WORK/b.txt" 2>&1; rb=$?
    # the time Speak took differs from run to run
    sed 's/ in [0-9]* ms,/,/' "$WORK/a.txt" > "$WORK/a2.txt"
    sed 's/ in [0-9]* ms,/,/' "$WORK/b.txt" > "$WORK/b2.txt"
    # (and both must have spoken: two identical failures are no pass)
    if [ $ra = $rb ] && grep -q '^Speak: ' "$WORK/a2.txt" && grep -q '^Speak: ' "$WORK/b2.txt" &&
       cmp -s "$WORK/a2.txt" "$WORK/b2.txt" && cmp -s "$WORK/a.wav" "$WORK/b.wav"; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL $*"
        diff "$WORK/a2.txt" "$WORK/b2.txt" | head -5
    fi
}

# the default demo (XML: emphasis, rate, pitch, volume, silence, spell,
# pron, bookmark) with every voice, with and without phoneme events
v=0
while [ $v -lt 20 ]; do
    run -voice $v
    run -voice $v -phones -quiet
    v=$((v + 1))
done
run -voice 0 -punc
run -voice 13 -rate 20000 6 -volume 60000 30
run -voice 0 -skip 30000 1
run -voice 0 -skip 30000 -1
run -voice 1 -abort 50000
run -voice 0 -baserate 5 -basevolume 50

# corpus lines as plain text and as XML
for f in english.txt extra.txt orig_bug.txt tran_edge.txt; do
    while IFS= read -r line || [ -n "$line" ]; do
        line=$(printf '%s' "$line" | tr -d '\r')
        [ -z "$line" ] && continue
        printf '%s' "$line" > "$WORK/in.txt"
        run -voice 0 -noxml -quiet -f "$WORK/in.txt"
        [ "$f" = english.txt ] && run -voice 13 -phones -quiet -f "$WORK/in.txt"
    done < "$CORPUS/$f"
done

rm -rf "$WORK"
echo "pass=$pass fail=$fail"
[ $fail = 0 ]
