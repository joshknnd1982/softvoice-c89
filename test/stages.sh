#!/bin/sh
# usage: stages.sh "PHONEMES" ["setters"]  - report first differing stage
TAGS="2312 232b 2334 233d S2356 S237f S2388 2391 239a 23a0 F23c4 F23db F23e4 F23ed F23f6 F23ff"
./test/cmpv.sh "$1" "$2" $TAGS > /dev/null
# drop hunks that are only record dumps missing from the harness at frame tags
python3 - <<'P'
import re
ref=open('/tmp/ref.txt').read().split('\n'); mine=open('/tmp/mine.txt').read().split('\n')
def secs(lines):
    out={};cur=None;sent=0
    for l in lines:
        if l.startswith('#sent'): sent+=1; continue
        if l.startswith('== '):
            k=(sent,' '.join(l.split()[:3]))
            cur=k; out[cur]=[l]; continue
        if cur: out[cur].append(l)
    return out
a=secs(ref); b=secs(mine)
for k in a:
    if k not in b: continue
    if a[k]!=b[k]:
        print('first diff', k)
        n=0
        for i,(x,y) in enumerate(zip(a[k],b[k])):
            if x!=y:
                print(' ref ',x); print(' mine',y); n+=1
            if n>6: break
            if i>400: break
        break
else: print('stages match')
P
