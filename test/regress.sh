#!/bin/sh
# cmp.sh on every line of test/corpus/all.txt; usage: regress.sh stage tags...
ST=$1; shift
pass=0; fail=0
while IFS= read -r line; do
  [ -z "$line" ] && continue
  r=$(./test/cmp.sh "$line" $ST "$@" | head -1)
  if [ "$r" = "${r#MATCH}" ]; then fail=$((fail+1)); echo "FAIL: $line"; else pass=$((pass+1)); fi
done < ./test/corpus/all.txt
echo "pass=$pass fail=$fail"
