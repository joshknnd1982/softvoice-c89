#!/usr/bin/env python3
"""Print canonical state from oracle snapshots: snapdump.py dir tag1 [tag2...]"""
import sys, os, glob, struct
sys.path.insert(0, os.path.dirname(__file__))
from snap import load, w, sw, dw
d = sys.argv[1]; tags = sys.argv[2:]
SYLTAGS = set(t[1:] for t in tags if t.startswith('S'))
FRTAGS = set(t[1:] for t in tags if t.startswith('F'))
tags2 = []
for t in tags:
    if t.startswith('F'): tags2 += [t[1:], 'F'+t[1:]]
    else: tags2.append(t.lstrip('S'))
tags = tags2
sents = sorted(set(int(os.path.basename(f).split('_')[0]) for f in glob.glob(d + '/*.bin')))
for s in sents:
    have = [t for t in tags if os.path.exists('%s/%d_%s.bin' % (d, s, t))]
    for t in tags:
        fn = '%s/%d_%s.bin' % (d, s, t.lstrip('F'))
        if not os.path.exists(fn): continue
        raw = open(fn, 'rb').read()
        dg, rs = raw[:0x10000], raw[0x10000:0x20000]
        fr = raw[0x20000:]
        if t.startswith('F'):
            N = w(dg, 0x64aa)
            nf = dw(dg, N+0xce)//32
            print('== frames %s n=%d' % (t[1:], nf))
            for i in range(nf):
                print('%4d:' % i + ''.join((' ----' if (k == 12 and os.environ.get('NOPITCH')) else ' %04x' % struct.unpack_from('<H', fr, 32*i+2*k)[0]) for k in range(16)))
            continue
        N = w(dg, 0x64aa)
        if t == '2312': print('#sent %d rc=?' % s)
        cnt = w(dg, N+0x10); cap = w(dg, N+0xe)
        A, B, C = w(dg, N+8), w(dg, N+0xa), w(dg, N+0xc)
        rb = w(dg, N+0x1a); cb = w(dg, N+0x1e)
        if t in SYLTAGS:
            ns = w(dg, N+0x9a)
            print('== syl %s nsyl=%d' % (t, ns))
            for k, off in enumerate([0x9e,0xa0,0xa2,0xa4,0xa6,0xa8,0xac,0xaa]):
                p = w(dg, N+off)
                print('s%d:' % k + ''.join(' %02x' % dg[p+i] for i in range(-1, ns+1)))
            continue
        print('== %s count=%d' % (t, cnt))
        for i in range(min(cnt+1, cap)):
            o = rb + 0x16*i
            cmd = dw(rs, o); ci = 0 if cmd == 0 else ((cmd & 0xffff) - cb)//6 + 1
            print('%3d %3d %02x %02x | %d %08x %d %d %d %08x %08x' % (i, dg[A+i], dg[B+i], dg[C+i], ci, dw(rs, o+4),
                  sw(rs, o+8), sw(rs, o+0xa), sw(rs, o+0xc), dw(rs, o+0xe), dw(rs, o+0x12)))
