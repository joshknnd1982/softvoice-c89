#!/usr/bin/env python3
"""List functions (call targets/exports) of a disassembly with coverage stats.
usage: funcs.py file.asm cov.txt"""
import re, sys
asm = open(sys.argv[1]).read().splitlines()
cov = {}
if len(sys.argv) > 2:
    for l in open(sys.argv[2]):
        a, c = l.split(); cov[int(a, 16)] = cov.get(int(a, 16), 0) + int(c)
starts = {}
addrs = []
for l in asm:
    m = re.match(r'([0-9A-F]{4})  ', l)
    if m: addrs.append(int(m.group(1), 16))
    m2 = re.search(r'\bcall (?:near )?0x([0-9a-f]+)\s*$', l)
    if m2: starts.setdefault(int(m2.group(1), 16), 'sub')
    m3 = re.match(r';========== (\S+)', l)
    if m3: pending = m3.group(1)
    elif m and 'pending' in dir() and pending:
        starts[int(m.group(1), 16)] = pending; pending = None
ss = sorted(starts)
callers = {}
cur = None
for l in asm:
    m = re.match(r'([0-9A-F]{4})  ', l)
    if not m: continue
    a = int(m.group(1), 16)
    m2 = re.search(r'\bcall (?:near )?0x([0-9a-f]+)\s*$', l)
    if m2:
        callers.setdefault(int(m2.group(1), 16), set()).add(a)
for i, s in enumerate(ss):
    e = ss[i+1] if i+1 < len(ss) else 0x10000
    n = sum(1 for a in addrs if s <= a < e)
    hit = sum(1 for a in addrs if s <= a < e and a in cov)
    tot = sum(c for a, c in cov.items() if s <= a < e)
    print('%04X-%04X %-18s insns=%4d hit=%4d count=%10d callers=%d' % (s, e, starts[s], n, hit, tot, len(callers.get(s, ()))))
