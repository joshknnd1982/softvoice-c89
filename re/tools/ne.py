#!/usr/bin/env python3
"""Minimal NE (Win16) executable parser."""
import struct, sys

class NE:
    def __init__(self, path):
        self.data = d = open(path, 'rb').read()
        self.ne = ne = struct.unpack_from('<I', d, 0x3c)[0]
        assert d[ne:ne+2] == b'NE'
        h = struct.unpack_from('<2sBBHHIHHHHHHHHHHHHHHHHHHHBB', d, ne)
        (_, self.linkver, self.linkrev, self.enttab_off, self.enttab_len, self.crc,
         self.flags, self.autodata, self.heap, self.stack, self.ip, self.cs, self.sp, self.ss,
         self.nseg, self.nmod, self.nonres_len, self.segtab, self.restab, self.resnames,
         self.modref, self.impnames, nonres_off_lo, nonres_off_hi, self.movable, self.align, self.nres,
         ) = h[:27]
        self.nonres_off = struct.unpack_from('<I', d, ne+0x2c)[0]
        self.align = struct.unpack_from('<H', d, ne+0x32)[0]
        sh = 1 << self.align
        self.segs = []
        for i in range(self.nseg):
            off, ln, fl, mn = struct.unpack_from('<HHHH', d, ne+self.segtab+8*i)
            ln = ln or 0x10000
            mn = mn or 0x10000
            foff = off*sh
            segdata = bytearray(d[foff:foff+ln]) if off else bytearray(ln)
            relocs = []
            if fl & 0x100 and off:
                p = foff+ln
                n = struct.unpack_from('<H', d, p)[0]; p += 2
                for k in range(n):
                    atype, rtype, offs, a, b = struct.unpack_from('<BBHHH', d, p+8*k)
                    relocs.append((atype, rtype, offs, a, b))
            self.segs.append(dict(idx=i+1, foff=foff, len=ln, flags=fl, minalloc=mn,
                                  data=segdata, relocs=relocs))
        # module refs
        self.mods = []
        for i in range(self.nmod):
            o = struct.unpack_from('<H', d, ne+self.modref+2*i)[0]
            self.mods.append(self.pstr(ne+self.impnames+o))
        # names
        self.names = {}
        self._names(ne+self.resnames)
        self._names(self.nonres_off)
        # entries
        self.entries = {}
        p = ne+self.enttab_off; ordn = 1
        while True:
            cnt = d[p]; p += 1
            if cnt == 0: break
            ind = d[p]; p += 1
            for k in range(cnt):
                if ind == 0:
                    pass
                elif ind == 0xff:
                    fl, _, seg, off = struct.unpack_from('<BHBH', d, p); p += 6
                    self.entries[ordn] = (seg, off)
                else:
                    fl, off = struct.unpack_from('<BH', d, p); p += 3
                    self.entries[ordn] = (ind, off)
                ordn += 1

    def pstr(self, p):
        n = self.data[p]
        return self.data[p+1:p+1+n].decode('latin1')

    def _names(self, p):
        first = True
        while True:
            n = self.data[p]
            if n == 0: break
            s = self.data[p+1:p+1+n].decode('latin1')
            o = struct.unpack_from('<H', self.data, p+1+n)[0]
            if not first or o:
                self.names[o] = s
            first = False
            p += 3+n

    def impname(self, off):
        return self.pstr(self.ne+self.impnames+off)

    def describe_reloc(self, r):
        atype, rtype, offs, a, b = r
        kind = rtype & 3
        add = ' ADD' if rtype & 4 else ''
        if kind == 0:
            if a == 0xff:
                tgt = 'movable seg? ent %d' % b
            else:
                tgt = 'seg%d:%04x' % (a, b)
        elif kind == 1:
            tgt = '%s.%d' % (self.mods[a-1], b)
        elif kind == 2:
            tgt = '%s.%s' % (self.mods[a-1], self.impname(b))
        else:
            tgt = 'OSFIXUP %d %d' % (a, b)
        return 'src%d off=%04x -> %s%s' % (atype, offs, tgt, add)

if __name__ == '__main__':
    n = NE(sys.argv[1])
    print('mods', n.mods, 'autodata', n.autodata, 'cs:ip', n.cs, hex(n.ip), 'flags', hex(n.flags))
    for s in n.segs:
        print('seg %d foff=%x len=%x flags=%x min=%x nrel=%d' % (s['idx'], s['foff'], s['len'], s['flags'], s['minalloc'], len(s['relocs'])))
    for o, (seg, off) in sorted(n.entries.items()):
        print('ord %3d %d:%04x %s' % (o, seg, off, n.names.get(o, '')))
    if len(sys.argv) > 2:
        for s in n.segs:
            for r in s['relocs']:
                print('seg%d' % s['idx'], n.describe_reloc(r))
