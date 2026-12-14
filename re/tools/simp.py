#!/usr/bin/env python3
"""Collapse MS C inline string idioms in a coverage listing: simp.py file start end"""
import sys
lines=[l.rstrip('\n') for l in open(sys.argv[1])]
lo,hi=int(sys.argv[2],16),int(sys.argv[3],16)
rows=[]
for l in lines:
    p=l.split()
    if len(p)<3: continue
    try: a=int(p[1],16)
    except: continue
    if len(p[1])!=4 or not(lo<=a<hi): continue
    rows.append((p[0],p[1],l[31:].strip()))
CAT=['mov cx,0xffff','xor ax,ax','repne scasb','not cx','sub di,cx','mov bx,cx','xchg di,si','mov cx,0xffff','repne scasb','dec di','mov cx,bx','shr cx,1','rep movsw','adc cx,cx','rep movsb']
CAT2=CAT[:1]+CAT[2:]  # without xor ax,ax
CPY=['mov cx,0xffff','xor ax,ax','repne scasb','not cx','mov ax,di','mov di,si','mov si,ax' ]
out=[];i=0
def match(pat):
    return [r[2] for r in rows[i:i+len(pat)]]==pat
while i<len(rows):
    if match(CAT): out.append((rows[i][0],rows[i][1],'STRCAT(si <- di)')); i+=len(CAT); continue
    if match(CAT2): out.append((rows[i][0],rows[i][1],'STRCAT(si <- di)')); i+=len(CAT2); continue
    if match(['mov cx,0xffff','xor ax,ax','repne scasb','not cx','dec cx']): out.append((rows[i][0],rows[i][1],'cx=STRLEN(es:di)')); i+=5; continue
    if match(['cmp byte [es:di],0x5c']) : pass
    out.append(rows[i]); i+=1
for c,a,t in out: print('%6s %s %s'%(c,a,t))
