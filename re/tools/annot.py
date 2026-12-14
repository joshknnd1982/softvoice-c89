#!/usr/bin/env python3
"""Annotate a disassembly range with symbolic names for SVTTS globals.
usage: annot.py START END   (hex addresses, seg1)
Reads the dis.py listing of SVTTS.DLL seg1 from a hard-coded path."""
import re, sys
TR = {'F0': 0x659c, 'F1': 0x65d8, 'F2': 0x6614, 'F3': 0x6650, 'B1': 0x64ac, 'B2': 0x64e8, 'B3': 0x6524,
      'AV': 0x668c, 'AF': 0x66c8, 'AH': 0x6704, 'AK': 0x6740, 'K1': 0x677c, 'Q1': 0x642c, 'TL': 0x6468,
      'DI': 0x6560, 'MH': 0x67f4, 'MW': 0x67b8}
FLD = {0: 'name', 2: 'buf', 4: 'c_st', 8: 'c_en', 0xc: 'p_st', 0x10: 'p_en', 0x14: 'n_st', 0x18: 'n_en',
       0x1c: 'lbnd', 0x20: 'rbnd', 0x24: 'p24', 0x28: 'p28', 0x2c: 'p2c', 0x30: 'p30', 0x34: 'p34', 0x38: 'p38'}
G = {}
for n, b in TR.items():
    for o, f in FLD.items():
        G[b+o] = '%s.%s' % (n, f)
        G[b+o+2] = '%s.%s_hi' % (n, f)
SH = {0x63fa: 'F0', 0x63f8: 'F1', 0x63f6: 'F2', 0x63f4: 'F3', 0x6408: 'B1', 0x6406: 'B2', 0x6404: 'B3', 0x63fc: 'AV',
      0x63fe: 'AF', 0x6402: 'AH', 0x6400: 'AK', 0x640c: 'K1', 0x6412: 'Q1', 0x6414: 'TL', 0x640a: 'DI', 0x6410: 'MH', 0x640e: 'MW'}
for a, n in SH.items(): G[a] = 'bufp_' + n
W = {'pp': (0x64a6, 0x68b6, 0x68f8, 0x68ca, None, None, 0x6890),
     'prev': (0x6892, 0x6850, 0x684e, 0x688c, 0x68ba, 0x68c4, 0x64a8),
     'cur': (0x641a, 0x6420, 0x6424, 0x68f0, 0x6894, 0x689a, 0x68fa),
     'next': (0x68f1, 0x6836, 0x6834, 0x6888, 0x68a8, 0x68c0, 0x6416),
     'nn': (0x686a, 0x6854, 0x686e, 0x68fc, None, None, 0x68f2)}
for w, (code, feat, f10, st, nfr, fl, cls) in W.items():
    G[code] = w + '.code'
    G[feat] = w + '.feat'; G[feat+1] = w + '.feat.b1'; G[feat+2] = w + '.feat_hi'; G[feat+3] = w + '.feat.b3'
    G[f10] = w + '.f10'
    G[st] = w + '.stress'
    if nfr: G[nfr] = w + '.nfr'
    if fl: G[fl] = w + '.flags'; G[fl+1] = w + '.flags.b1'; G[fl+2] = w + '.flags_hi'; G[fl+3] = w + '.flags.b3'
    if cls: G[cls] = w + '.cls'
G.update({0x6300: 'SEG3', 0x6302: 'SEG3b', 0x68a6: 'gsrc', 0x6900: 'gsrc_prev', 0x684c: 'burst_n', 0x641e: 'burst_v',
          0x68c8: 'g68c8', 0x68bc: 'pitch0', 0x689e: 'sy9e', 0x6426: 'sya0', 0x68f4: 'sya2', 0x6904: 'sya8'})
asm = open('/home/claude/work/tts1.asm').read().splitlines()
s, e = int(sys.argv[1], 16), int(sys.argv[2], 16)
out = []
for l in asm:
    m = re.match(r'([0-9A-F]{4})  ', l)
    if not m: continue
    a = int(m.group(1), 16)
    if not (s <= a < e): continue
    ins = l[23:].strip()
    if ins in ('nop', 'push cs'): continue
    def rep(mm):
        v = int(mm.group(1), 16)
        return '[' + G[v] + ']' if v in G else mm.group(0)
    ins = re.sub(r'\[0x([0-9a-f]{4})\]', rep, ins)
    def rep2(mm):
        v = int(mm.group(2), 16)
        return '[%s+%s]' % (mm.group(1), '0x%x' % v) if v not in G else '[%s+%s]' % (mm.group(1), G[v])
    out.append('%04X %s' % (a, ins))
for i in range(0, len(out), 4):
    print(' | '.join(out[i:i+4]))
