#!/usr/bin/env python3
"""Build an "SVXF" user dictionary for SvLoadUserDictionary (SVTRAN.DLL of
October 1995) / sv_load_user_dictionary() (SV_OCT95 builds).

usage: mkudict.py words.txt out.dic

words.txt: one entry per line, "word phonemes", e.g.
    softvoice   SAO5FTVOYS
    =NASA       NAE5SAX
A leading "=" makes the entry case-sensitive (it is compared with the text
as given instead of the upper-cased copy).  An entry is used for a whole
word, or for the start of a word when a non-letter follows ("softvoice's").
Lines starting with "#" are comments.

File layout: "SVXF", little-endian dwords (5 unused, entry count, data
size, 28 section offsets: A..Z, digits, others), data.  A section is a
list of records [L][K][F] + K characters + L-K phoneme characters, F bit 1
= entry, bit 0 = case-sensitive, ended by a record 00 00 00 00.  The
letter sections must be sorted: the search stops at the first entry that
sorts after the text.
"""
import struct, sys

def section(word):
    c = word[0].upper()
    if 'A' <= c <= 'Z':
        return ord(c) - ord('A')
    return 26 if c.isdigit() else 27

def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    secs = [[] for _ in range(28)]
    for ln, line in enumerate(open(sys.argv[1], encoding='latin-1'), 1):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        exact = line.startswith('=')
        if exact:
            line = line[1:]
        parts = line.split(None, 1)
        if len(parts) != 2:
            sys.exit('%s:%d: expected "word phonemes"' % (sys.argv[1], ln))
        word, ph = parts[0], parts[1].strip()
        if not exact:
            word = word.upper()
        w, p = word.encode('latin-1'), ph.encode('latin-1')
        if len(w) + len(p) > 255:
            sys.exit('%s:%d: entry too long' % (sys.argv[1], ln))
        secs[section(word)].append((word.upper(), w, p, 3 if exact else 2))
    data = bytearray()
    offs = []
    count = 0
    for s in secs:
        offs.append(len(data))
        for _, w, p, f in sorted(s, key=lambda e: e[0]):
            data += bytes([len(w) + len(p), len(w), f]) + w + p
            count += 1
        data += b'\0\0\0\0'
    if len(data) >= 0xffff:
        sys.exit('dictionary too large (64K)')
    hdr = b'SVXF' + b'\0' * 20 + struct.pack('<II', count, len(data)) + \
        b''.join(struct.pack('<I', o) for o in offs)
    open(sys.argv[2], 'wb').write(hdr + bytes(data))

main()
