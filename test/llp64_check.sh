#!/bin/bash
# Simulate a platform with 32-bit long (Windows, 32-bit Unix) on a 64-bit
# Linux host: the sources are copied with `long` -> `int` and L suffixes
# removed, built with UBSan/ASan, and the output compared with the normal
# build.  usage: test/llp64_check.sh corpus [svtts options, e.g. -p -v 4]
C=$1; shift
D=$(mktemp -d)
for f in src/*.c src/*.h; do
  sed -E 's/\blong\b/int/g; s/\b(0[xX][0-9A-Fa-f]+|[0-9]+)([uU]?)[lL]\b/\1\2/g' "$f" > "$D/$(basename "$f")"
done
gcc -std=c89 -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=all -o "$D/sv32" "$D"/svtts_cli.c "$D"/sv_*.c || exit 1
bad=0; n=0
while IFS= read -r line; do
  [ -z "$line" ] && continue; n=$((n+1))
  "$D/sv32" "$@" -r -o "$D/b.raw" -- "$line" 2>"$D/ub.txt"
  if grep -q "runtime error\|ERROR" "$D/ub.txt"; then bad=$((bad+1)); head -3 "$D/ub.txt"; continue; fi
  ./svtts "$@" -r -o "$D/a.raw" -- "$line" 2>/dev/null
  cmp -s "$D/a.raw" "$D/b.raw" || { bad=$((bad+1)); echo "DIFF: $line"; }
done < "$C"
rm -rf "$D"
echo "n=$n bad=$bad"
