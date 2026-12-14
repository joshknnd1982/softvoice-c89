#!/usr/bin/env python3
"""Disassemble an NE segment with ndisasm, annotating relocations and exports.
usage: dis.py file.dll SEGNO"""
import sys, subprocess, tempfile, os, re
sys.path.insert(0, os.path.dirname(__file__))
from ne import NE

path, segno = sys.argv[1], int(sys.argv[2])
n = NE(path)
s = n.segs[segno-1]
data = bytes(s['data'])
rel = {}
for r in s['relocs']:
    rel[r[2]] = n.describe_reloc(r)
    # chained relocations (non-additive): follow chain
    atype, rtype, offs, a, b = r
    if not (rtype & 4):
        p = offs; seen = 0
        while True:
            nxt = data[p] | (data[p+1] << 8)
            rel[p] = n.describe_reloc(r)
            if nxt == 0xffff or seen > 5000: break
            p = nxt; seen += 1
labels = {}
for o, (sg, off) in n.entries.items():
    if sg == segno:
        labels[off] = n.names.get(o, 'ord%d' % o)
with tempfile.NamedTemporaryFile(delete=False) as f:
    f.write(data); tmp = f.name
JT = {'svtts.dll': [(0x414a, 22), (0x6798, 9), (0x778a, 9)],
      'svtran.dll': [(0x0d54, 15), (0x1420, 15), (0x1c58, 23)]}.get(os.path.basename(path).lower(), [])
syncs = set(labels)
skipargs = []
for (t, nent) in JT:
    skipargs += ['-k', '%d,%d' % (t, 2*nent)]
    for i in range(nent):
        syncs.add(data[t+2*i] | (data[t+2*i+1] << 8))
        labels.setdefault(data[t+2*i] | (data[t+2*i+1] << 8), 'case_%04x_%d' % (t, i))
for it in range(6):
    args = []
    for x in sorted(syncs): args += ['-s', hex(x)]
    out = subprocess.run(['ndisasm', '-b16'] + skipargs + args + [tmp], capture_output=True, text=True).stdout
    new = set(syncs)
    for m in re.finditer(r'\b(?:call|jmp|j[a-z]+|loop\w*)\s+(?:near |short )?0x([0-9a-f]+)\s*$', out, re.M):
        v = int(m.group(1), 16)
        if v < len(data) and not any(t <= v < t+2*n for (t, n) in JT): new.add(v)
    if new == syncs: break
    syncs = new
os.unlink(tmp)
for line in out.splitlines():
    m = re.match(r'([0-9A-F]{8})\s+([0-9A-F]+)\s+(.*)', line)
    if not m:
        print(line); continue
    addr = int(m.group(1), 16); nb = len(m.group(2))//2
    if addr in labels:
        print('\n;========== %s ==========' % labels[addr])
    note = ''
    for k in range(addr, addr+nb):
        if k in rel:
            note = '   ; RELOC ' + rel[k]; break
    print('%04X  %-16s %s%s' % (addr, m.group(2)[:16], m.group(3), note))
