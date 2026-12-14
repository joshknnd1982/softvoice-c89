#!/usr/bin/env python3
"""Oracle snapshot readers (used by snapdump.py); run alone: snap.py snapshot.bin
prints the current sentence record (pointer at DS:64AA) and its phoneme arrays."""
import struct, sys
NAMES = {0:'_',1:'.',2:'?',3:',',4:'-',5:'(',6:')',7:':',9:'IY',11:'IH',13:'EH',15:'AE',17:'AA',18:'AH',19:'AO',21:'UH',23:'AX',24:'IX',25:'ER',27:'QX',29:'RX',30:'LX',31:'EY',33:'AY',35:'OY',37:'AW',39:'OW',41:'UW',53:'WH',54:'R',55:'L',56:'W',57:'Y',60:'M',61:'N',62:'NX',63:'DX',64:'Q',65:'S',66:'SH',67:'F',68:'TH',69:'Z',70:'ZH',71:'V',72:'DH',73:'CH',74:'J',75:'/H',77:'B',78:'D',79:'G',81:'P',82:'T',84:'K',86:'UL',87:'UM',88:'UN',89:'IL',90:'IM',91:'IN',92:'OH',93:'/C',27:'QX',255:'END'}
def load(fn):
    d = open(fn,'rb').read()
    return d[:0x10000], d[0x10000:]
def w(b,o): return struct.unpack_from('<H',b,o)[0]
def sw(b,o): return struct.unpack_from('<h',b,o)[0]
def dw(b,o): return struct.unpack_from('<I',b,o)[0]
def sdw(b,o): return struct.unpack_from('<i',b,o)[0]
if __name__ == '__main__':
    dg, rs = load(sys.argv[1])
    N = w(dg, 0x64aa)
    print('N=%04x'%N)
    for o in range(0, 0x28e, 16):
        print('  +%03x: '%o + ' '.join('%04x'%w(dg,N+o+k) for k in range(0,16,2) if o+k < 0x28e))
    cnt = w(dg,N+0x10); cap = w(dg, N+0xe)
    A, B, C = w(dg,N+8), w(dg,N+0xa), w(dg,N+0xc)
    print('count', cnt, 'cap', cap)
    for i in range(cnt+1):
        a = dg[A+i]; b = dg[B+i]; c = dg[C+i]
        r = rs[w(dg,N+0x1a)+0x16*i: w(dg,N+0x1a)+0x16*(i+1)] if rs else b''
        rec = ' '.join('%04x'%struct.unpack_from('<H',r,k)[0] for k in range(0,0x16,2)) if r else ''
        print('%3d %-4s %3d b=%02x c=%02x | %s' % (i, NAMES.get(a,'?%d'%a), a, b, c, rec))
