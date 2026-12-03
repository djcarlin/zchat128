#!/usr/bin/env python3
"""C128 standard 1581 CP/M filesystem. Geometry: CXDISK dpb$1581/c1581$adj.
159 logical tracks of 5120 bytes; skip side 0 of physical track 40 (the 1581's own header and BAM).
2K blocks, 128 directory entries, 16-bit allocation pointers, EXM=0.

    d81.py IMAGE p FILE     put FILE (replacing a file of the same name), user 0
    d81.py IMAGE t NAME     write NAME's contents to stdout
    d81.py IMAGE g NAME     get NAME into the current directory (lower-case name)
    d81.py IMAGE e NAME     erase NAME
    d81.py IMAGE n          empty CP/M directory (on a fresh image: c1541 -format "name,id" d81 IMAGE)
"""
import pathlib,sys,struct
p=pathlib.Path(sys.argv[1]);b=bytearray(p.read_bytes());assert len(b)==819200
cut=39*10240
logical=bytearray(b[:cut]+b[cut+5120:])
def key(n):
 a,_,e=n.upper().partition('.');return a.ljust(8).encode()+e.ljust(3).encode()
def entries():return [(o,logical[o:o+32]) for o in range(0,4096,32) if logical[o]<16]
cmd=sys.argv[2]
if cmd=='p':
 f=pathlib.Path(sys.argv[3]);k=key(f.name);data=f.read_bytes()
 for o,e in entries():
  if e[0]==0 and bytes(x&127 for x in e[1:12])==k:logical[o]=229
 used={0,1}
 for o,e in entries():used.update(v for v in struct.unpack('<8H',e[16:32]) if v)
 free=iter(v for v in range(2,397) if v not in used)
 slots=iter(o for o in range(0,4096,32) if logical[o]==229)
 for ex,start in enumerate(range(0,len(data),16384)):
  chunk=data[start:start+16384];e=bytearray(32);e[1:12]=k;e[12]=ex&31;e[14]=ex>>5;e[15]=(len(chunk)+127)//128
  for i,j in enumerate(range(0,len(chunk),2048)):
   v=next(free);struct.pack_into('<H',e,16+i*2,v);part=chunk[j:j+2048];logical[v*2048:(v+1)*2048]=part.ljust(2048,b'\x1a')
  o=next(slots);logical[o:o+32]=e
elif cmd in ('t','g'):
 k=key(sys.argv[3]);parts=[]
 for o,e in entries():
  if e[0]==0 and bytes(x&127 for x in e[1:12])==k:
   raw=b''.join(logical[v*2048:(v+1)*2048] for v in struct.unpack('<8H',e[16:32]) if v);parts.append((e[12]+32*e[14],raw[:e[15]*128]))
 assert parts,'file not found'
 data=b''.join(x[1] for x in sorted(parts))
 if cmd=='t':sys.stdout.buffer.write(data)
 else:pathlib.Path(sys.argv[3].lower()).write_bytes(data)
elif cmd=='e':
 k=key(sys.argv[3])
 for o,e in entries():
  if e[0]==0 and bytes(x&127 for x in e[1:12])==k:logical[o]=229
elif cmd=='n':
 logical[0:4096]=b'\xe5'*4096
elif cmd!='c':raise ValueError(cmd)
if cmd in ('p','e','n'):
 b[:cut]=logical[:cut];b[cut+5120:]=logical[cut:];p.write_bytes(b)
