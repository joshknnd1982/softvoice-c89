#!/bin/sh
# compare translator against the oracle; usage: tran_cmp.sh corpus [flags]
C=$1; F=${2:-0}
rm -f /tmp/tc_o.txt; split -l 250 -d -a 3 "$C" /tmp/tc_chunk_
for f in /tmp/tc_chunk_*; do timeout 300 ${EMU:-re/emu}/tran_oracle ${DLLDIR:-dll_apr95}/Svtran.dll $F < $f >> /tmp/tc_o.txt; done
rm -f /tmp/tc_chunk_*
timeout 120 ./test/tran_test $F < "$C" > /tmp/tc_c.txt
echo "lines: $(wc -l < /tmp/tc_o.txt) / $(wc -l < /tmp/tc_c.txt)   differing: $(diff /tmp/tc_o.txt /tmp/tc_c.txt | grep -c '^<')"
