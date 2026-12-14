#!/bin/sh
# compare.sh - checks that build/svtts_cli.js (under Node.js) gives
# byte-identical output to the native svtts.exe over the test corpus.
#
#   sh wasm/compare.sh            everything (a few minutes)
#   sh wasm/compare.sh quick      a short subset
#
# NATIVE  native tool (default: svtts.exe in the repository root)
# NODE    node.exe (default: the one in the Emscripten SDK, $EMSDK or c:/emsdk)

ROOT=$(cd "$(dirname "$0")/.." && pwd)
NATIVE=${NATIVE:-$ROOT/svtts.exe}
EMSDK_DIR=${EMSDK:-c:/emsdk}
NODE=${NODE:-$(ls -d "$EMSDK_DIR"/node/*/node.exe "$EMSDK_DIR"/node/*/bin/node.exe 2>/dev/null | tail -1)}
JS=$ROOT/wasm/build/svtts_cli.js
CORPUS=$ROOT/test/corpus
QUICK=${1:-}

[ -x "$NATIVE" ] || { echo "no native tool: $NATIVE (run build_cli.bat)"; exit 2; }
[ -n "$NODE" ] && [ -x "$NODE" ] || { echo "node.exe not found (set NODE)"; exit 2; }
[ -f "$JS" ] || { echo "no $JS (run wasm/build.bat)"; exit 2; }
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) JSARG=$(cygpath -w "$JS") ;; *) JSARG=$JS ;; esac

# both tools run in a scratch directory with relative file names, so that
# the paths mean the same to node.exe and to svtts.exe
WORK=$ROOT/wasm/build/compare
rm -rf "$WORK" && mkdir -p "$WORK" && cd "$WORK" || exit 2

pass=0 fail=0

# check NAME ARGS... : run both tools on in.txt with ARGS, compare the
# output file (or stdout with -t), the messages and the exit code
check() {
    name=$1; shift
    "$NATIVE" "$@" -o n.out -f in.txt > n.txt 2> n.err; nrc=$?
    "$NODE" "$JSARG" "$@" -o w.out -f in.txt > w.txt 2> w.err; wrc=$?
    tr -d '\r' < n.txt > n.txt2; tr -d '\r' < w.txt > w.txt2
    tr -d '\r' < n.err > n.err2; tr -d '\r' < w.err > w.err2
    ok=1
    [ "$nrc" = "$wrc" ] || ok=0
    cmp -s n.txt2 w.txt2 || ok=0
    cmp -s n.err2 w.err2 || ok=0
    what=same
    if [ -f n.out ] || [ -f w.out ]; then cmp -s n.out w.out || { ok=0; what=differs; }; fi
    rm -f n.out w.out
    if [ $ok = 1 ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL [$name] $* : $(head -c 100 in.txt)"
        echo "     exit $nrc/$wrc (native/wasm), output file $what"
    fi
}

# lines FILE NAME ARGS... : check every line of FILE with each ARGS set
# (the sets are separated by "/")
lines() {
    file=$1 name=$2; shift 2
    n=0
    while IFS= read -r line || [ -n "$line" ]; do
        line=$(printf '%s' "$line" | tr -d '\r')
        [ -z "$line" ] && continue
        n=$((n + 1))
        [ -n "$QUICK" ] && [ $n -gt 5 ] && break
        printf '%s\n' "$line" > in.txt
        set_args "$@"
    done < "$file"
}

# run check once per "/"-separated argument set
set_args() {
    args=
    for a in "$@" /; do
        if [ "$a" = / ]; then
            # shellcheck disable=SC2086
            check "$name" $args
            args=
        else
            args="$args $a"
        fi
    done
}

TEXT_SETS="-v 0 / -v 13 / -v 1 -rate 250 -pitch 180 / -v 9 -mode 1 / -v 5 -voicing 2 -f0style 3 / -v 11 -f0range 300 -perturb 200"
PHON_SETS="-p -v 0 / -p -v 13 / -p -v 4 -rate 90 -vfactor 150"

# shellcheck disable=SC2086
{
lines "$CORPUS/english.txt"  english  $TEXT_SETS
lines "$CORPUS/extra.txt"    extra    $TEXT_SETS
lines "$CORPUS/orig_bug.txt" orig_bug $TEXT_SETS
lines "$CORPUS/phon.txt"     phon     $PHON_SETS
lines "$CORPUS/all.txt"      all      $PHON_SETS
lines "$CORPUS/embed.txt"    embed    $PHON_SETS
lines "$CORPUS/tran_edge.txt" tran_edge -t
}

# the whole translator corpus in one piece
if [ -z "$QUICK" ]; then
    cp "$CORPUS/tran_big.txt" in.txt
    check tran_big -t
fi

cd "$ROOT" && rm -rf "$WORK"
echo "pass=$pass fail=$fail"
[ $fail = 0 ]
