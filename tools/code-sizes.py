#!/usr/bin/env python3
"""Code size per module and per function, from the linker map (make writes bin/ZCHAT.map).

    python3 tools/code-sizes.py [bin/ZCHAT.map] [-n 25]

A function's size is the distance to the next function in the same output, so the last function of a
module also counts any padding after it. Good enough to see where the bytes are (docs/building.md).
"""
import re,sys,argparse,glob,os
p=argparse.ArgumentParser();p.add_argument('map',nargs='?',default='bin/ZCHAT.map');p.add_argument('-n',type=int,default=25)
a=p.parse_args()
rows=[];end=None
for l in open(a.map):
    m=re.match(r'(\S+)\s+=\s+\$([0-9A-F]+)\s*;\s*addr,\s*(\w+),\s*,\s*(\S+),\s*(\S+),',l)
    if m and m.group(5).startswith('code'):rows.append((int(m.group(2),16),m.group(1),m.group(4)))
    m=re.match(r'__tail\s+=\s+\$([0-9A-F]+)',l)
    if m:end=int(m.group(1),16)
rows.sort()
# ZChat's own modules: one per src/*.c (the map names them name_c), plus the assembly.
cmods=tuple(os.path.basename(f)[:-2]+'_c' for f in glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','src','*.c')))
own=cmods+('vdc_stream_asm',)
mods={};funcs=[]
for i,(addr,name,mod) in enumerate(rows[:-1]):mods[mod]=mods.get(mod,0)+rows[i+1][0]-addr
starts=[r for r in rows if r[1].startswith('_') and r[2] in own]
allstarts=sorted(set(r[0] for r in rows if r[1].startswith('_') or not r[2] in own))
for addr,name,mod in starts:
    nxt=[x for x in allstarts if x>addr];funcs.append(((nxt[0] if nxt else rows[-1][0])-addr,name,mod))
print('C (src/*.c):          %6d bytes'%sum(mods.get(m,0) for m in cmods))
print('assembly:             %6d bytes'%mods.get('vdc_stream_asm',0))
print('z88dk library:        %6d bytes'%sum(v for k,v in mods.items() if k not in own))
if end:print('program + data end at $%04X; CP/M BDOS starts at $EA06 -> %d bytes for the stack'%(end,0xEA06-end))
print('\nlargest library modules:')
for k,v in sorted(((k,v) for k,v in mods.items() if k not in own),key=lambda x:-x[1])[:12]:print('%6d  %s'%(v,k))
print('\nC per module:')
for m in sorted(cmods,key=lambda m:-mods.get(m,0)):print('%6d  %s.c'%(mods.get(m,0),m[:-2]))
print('\nlargest functions:')
for s,n,m in sorted(funcs,reverse=True)[:a.n]:print('%6d  %s%s'%(s,n[1:],'  (asm)' if m=='vdc_stream_asm' else ''))
