#!/bin/sh
# usage: regress_sec.sh stage section tags...
ST=$1; SEC="$2"; shift 2
pass=0; fail=0
while IFS= read -r line; do
  [ -z "$line" ] && continue
  r=$(./test/cmpsec.sh "$line" $ST "$SEC" "$@" | head -1)
  case "$r" in MATCH*|EMPTY) pass=$((pass+1));; *) fail=$((fail+1)); echo "FAIL: $line";; esac
done < ${CORPUS:-./test/corpus/all.txt}
echo "pass=$pass fail=$fail"
