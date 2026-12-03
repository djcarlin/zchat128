#!/usr/bin/env python3
"""VICE binary monitor client (API 2) used by the ZChat emulator tests."""
import os, socket, struct, subprocess, sys, time, json, zlib
from pathlib import Path
class Mon:
    """VICE binary monitor (API 2): request 02 02 len(4) id(4) cmd body; response 02 02 len(4) type err id(4)."""

    def __init__(self, port):
        end = time.time() + 60
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), timeout=5)
                break
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.2)
        self.s.settimeout(60)
        self.rid = 0
        self.hit = False            # a checkpoint-hit event (0x11) arrived since the last go()

    def _recv(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise ConnectionError("VICE closed the monitor")
            b += c
        return b

    def _frame(self):
        stx, api, blen, rtype, err, rid = struct.unpack("<BBIBBI", self._recv(12))
        return rtype, err, rid, self._recv(blen)

    def cmd(self, ctype, body=b""):
        self.rid += 1
        self.s.sendall(struct.pack("<BBIIB", 2, 2, len(body), self.rid, ctype) + body)
        while True:
            rtype, err, rid, data = self._frame()
            if rid == 0xFFFFFFFF:
                if rtype == 0x11:
                    self.hit = True
                continue
            if rid == self.rid:
                if err:
                    raise RuntimeError(f"monitor command {ctype:#x} error {err:#x}")
                return data

    def banks(self):
        d = self.cmd(0x82)
        n, o, r = struct.unpack_from("<H", d, 0)[0], 2, {}
        for _ in range(n):
            ilen = d[o]
            bid, nlen = struct.unpack_from("<HB", d, o + 1)
            r[d[o + 4:o + 4 + nlen].decode()] = bid
            o += 1 + ilen
        return r

    def read(self, addr, n, bank):
        d = self.cmd(0x01, struct.pack("<BHHBH", 0, addr, addr + n - 1, 0, bank))
        return d[2:2 + struct.unpack_from("<H", d, 0)[0]]

    def write(self, addr, data, bank):
        self.cmd(0x02, struct.pack("<BHHBH", 0, addr, addr + len(data) - 1, 0, bank) + bytes(data))

    def resource(self, name, value):
        n = name.encode()
        self.cmd(0x52, bytes([1, len(n)]) + n + bytes([4]) + struct.pack("<I", value))

    def capture_png(self,path):
        """Capture actual VICE display pixels; preserve all 25 text rows."""
        d=self.cmd(0x84,b'\x00\x00');info=struct.unpack_from('<I',d)[0]
        width,height=struct.unpack_from('<HH',d,4);pixels=d[4+info+4:]
        # VICE 3.10's response is four bytes short. Crop only the last
        # border scanline rather than synthesizing missing display data.
        assert len(pixels) in (width*height,width*height-4)
        if len(pixels)!=width*height:height-=1;pixels=pixels[:width*height]
        pal=self.cmd(0x91,b'\x00');n=struct.unpack_from('<H',pal)[0];off=2;rgb=[]
        for _ in range(n):
            size=pal[off];rgb.append(pal[off+1:off+1+size]);off+=1+size
        raw=b''.join(b'\0'+b''.join(rgb[i] for i in pixels[y*width:(y+1)*width]) for y in range(height))
        def chunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
        png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b'')
        Path(path).write_bytes(png)

    def go(self):
        self.hit = False            # before the command: a checkpoint can hit before its answer arrives
        self.cmd(0xAA)

    def stop_at(self, addr, timeout=30):
        """run until the CPU executes addr (temporary exec checkpoint); the machine is then stopped"""
        self.cmd(0x12, struct.pack("<HHBBBB", addr, addr, 1, 1, 4, 1))
        self.go()
        end = time.time() + timeout
        self.s.settimeout(timeout)
        # wait for the checkpoint-hit event itself: a plain "stopped" event can be a stale one, and returning on it
        # would leave the checkpoint armed, to stop the machine later when nobody resumes it
        while not self.hit:
            rtype, err, rid, data = self._frame()
            if rid == 0xFFFFFFFF and rtype == 0x11:
                self.hit = True
            if time.time() > end:
                raise TimeoutError(f"never reached ${addr:04X}")
        self.s.settimeout(60)
