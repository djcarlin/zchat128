#!/usr/bin/env python3
import argparse,pathlib,shutil,subprocess,tempfile,re
p=argparse.ArgumentParser()
p.add_argument('system');p.add_argument('submit');p.add_argument('output')
p.add_argument('--ctools',default='ctools');p.add_argument('--host',default='127.0.0.1')
mode=p.add_mutually_exclusive_group()
mode.add_argument('--test',action='store_true')
mode.add_argument('--setup',action='store_true',help='boot bare ZCHAT into saved settings or first-time offline setup')
p.add_argument('--runs',type=int,choices=range(1,4),default=1,help='repeat bounded TEST at boot, 1..3')
p.add_argument('--com',help='alternate build; filename must be ZCHAT.COM')
p.add_argument('--port',type=int,default=6667)
p.add_argument('--nick',default='cpm128');p.add_argument('--channel',default='#cpmtest')
a=p.parse_args()
if pathlib.Path(a.system).suffix.lower()!='.d81' or pathlib.Path(a.output).suffix.lower()!='.d81':p.error('D81 images are required')
a.ctools=str(pathlib.Path(__file__).with_name('d81.py').resolve())
if not re.fullmatch(r'[A-Za-z0-9](?:[A-Za-z0-9.-]{0,61}[A-Za-z0-9])?',a.host) or '..' in a.host:
    p.error('host must be a hostname or IPv4 address, at most 63 characters')
if a.runs>1 and not a.test:p.error('--runs requires --test')
if not (0<a.port<65536) or not (1<=len(a.nick)<24) or not (1<len(a.channel)<48) or not a.channel.startswith('#'):
    p.error('invalid port, nick or channel')
if any(ord(c)<33 or ord(c)>126 or c in ',:' for c in a.nick+a.channel):p.error('invalid field character')
root=pathlib.Path(__file__).resolve().parent.parent
out=pathlib.Path(a.output).resolve();shutil.copyfile(a.system,out)
def tool(*args):subprocess.run([a.ctools,str(out),*args],check=True)
com=pathlib.Path(a.com).resolve() if a.com else root/'ZCHAT.COM'
if com.name.upper()!='ZCHAT.COM':p.error('--com filename must be ZCHAT.COM')
tool('e','HELP.HLP');tool('p',str(com));tool('p',str(pathlib.Path(a.submit).resolve()))
with tempfile.TemporaryDirectory() as tmp:
    f=pathlib.Path(tmp)/'PROFILE.SUB'
    command='ZCHAT\r\n' if a.setup else f'ZCHAT {a.host} {a.port} {a.nick} {a.channel}'+(' TEST' if a.test else '')+'\r\n'
    f.write_bytes((command*a.runs).encode()+b'\x1a')
    tool('p',str(f))
tool('c')
