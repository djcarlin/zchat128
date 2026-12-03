#!/usr/bin/env python3
"""ZChat 128 self-test: numbered checks of the real ZCHAT.COM in x128. Needs an x128 with Ultimate Command
Interface emulation (-ultimateuci); stock VICE 3.10 does not have it.

usage: zctest.py X128 SYSTEM.D81 SUBMIT.COM OUTDIR   (SYSTEM.D81: the CP/M 3.0 28 May 1987 1581 system disk) [--com ZCHAT.COM] [--vdc 16|64] [--reu 0|1024] [--showcase PNG]

--showcase PNG: instead of the checks, stage the README screenshot (a conversation in #c128, an unread channel,
a private message) and draw the screen from VDC RAM into PNG at 640x400 (make screenshot).

Boots stock CP/M 3.0 from a D81 that runs "ZCHAT 127.0.0.1 PORT zctest #zchat", plays the IRC server
itself (scripted, in this process; nothing leaves the machine), types through the CP/M BIOS key queue using physical key-matrix
positions (so arrow keys, F-keys and CONTROL combinations go through Commodore's own key table), and
checks the 80-column screen (VDC memory) and ZChat's variables (by name, from ZCHAT.map).

Every check runs even if an earlier one failed. Output: one line per check, then "PASS n/n" or
"FAIL k of n" with the failed numbers; OUTDIR/result.json; OUTDIR/fail-NN.png at each failure.
Exit code 0 only when every check passed. Runs at real speed (the UCI's real timing): about 15 minutes.
"""
import importlib.util,json,os,pathlib,re,socket,struct,subprocess,sys,threading,time,argparse,zlib
root=pathlib.Path(__file__).resolve().parent.parent
spec=importlib.util.spec_from_file_location('vp',root/'tools/vicemon.py')
vp=importlib.util.module_from_spec(spec);spec.loader.exec_module(vp)
ap=argparse.ArgumentParser();ap.add_argument('x128');ap.add_argument('system');ap.add_argument('submit');ap.add_argument('out')
ap.add_argument('--com',default=str(root/'bin/ZCHAT.COM'));ap.add_argument('--vdc',type=int,choices=(16,64),default=64)
ap.add_argument('--reu',type=int,default=1024);ap.add_argument('--only',help='comma list of check numbers to report (all still run)')
ap.add_argument('--showcase',metavar='PNG',help='stage the README screenshot instead of the test, save it here (640x400)')
ap.add_argument('--startup-frames',metavar='DIR',help='save VICE frames while ZChat starts (the last 120 before it connects), then stop')
ap.add_argument('--showcase-help',metavar='PNG',help='with --showcase: then switch to green, type /help and save that screen here too')
A=ap.parse_args()
OUT=pathlib.Path(A.out).resolve();OUT.mkdir(parents=True,exist_ok=True)
COM=pathlib.Path(A.com).resolve()
MAP=COM.with_suffix('.map').read_text() if COM.with_suffix('.map').exists() or not A.startup_frames else ''   # frames need no symbols
SYM={n:int(v,16) for n,v in re.findall(r'^([A-Za-z_][A-Za-z_0-9]*)\s*= \$([0-9A-Fa-f]+) ; addr',MAP,re.M)}
PORT=int(os.environ.get('TEST_PORT','6801'));MON=int(os.environ.get('MONITOR_PORT','29921'))
NICK='ZCTEST';CHAN='#ZCHAT'   # as typed in PROFILE.SUB; CP/M upper-cases the command line
VERSION=re.search(rb'VERSION ZChat 128 ([0-9.]+)',COM.read_bytes()).group(1).decode()

# ---- the IRC server ------------------------------------------------------------------------------------
class Server:
    def __init__(self):
        self.ls=socket.socket();self.ls.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
        self.ls.bind(('127.0.0.1',PORT));self.ls.listen(2);self.ls.settimeout(1)
        self.conn=None;self.lines=[];self.conns=0;self.nick=None;self.registered=False;self.user=False
        self.reject_nicks=0 if A.showcase else 1   # first NICK of the first connection gets 433
        self.topics={CHAN.lower():'ZChat test channel | topic text for the title bar',
                     '#c128':'Commodore 128 fans - 80 columns or bust','#c64':'All things Commodore 64'}
        self.names={CHAN.lower():'@op alice bob bobby carol','#c128':'@c128bot Alice Bob Carol Dave Eve Gina',
                    '#c64':'@c64bot Alice Bob Jiffy Raster'}
        self.lock=threading.Lock();self.stop=False
        threading.Thread(target=self.accept_loop,daemon=True).start()
    def accept_loop(self):
        while not self.stop:
            try:c,_=self.ls.accept()
            except socket.timeout:continue
            except OSError:return
            with self.lock:
                if self.conn:
                    try:self.conn.close()
                    except OSError:pass
                self.conn=c;self.conns+=1;self.registered=False;self.user=False;self.nick=None
            threading.Thread(target=self.reader,args=(c,),daemon=True).start()
    def send(self,s):
        with self.lock:c=self.conn
        if c:
            try:c.sendall((s+'\r\n').encode('latin1'))
            except OSError:pass
    def drop(self):
        with self.lock:
            c=self.conn;self.conn=None
        if c:
            try:c.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            c.close()
    def reader(self,c):
        f=c.makefile('rb')
        while True:
            try:raw=f.readline(600)
            except OSError:return
            if not raw:return
            s=raw.decode('latin1').rstrip('\r\n')
            with self.lock:self.lines.append(s)
            self.handle(s)
    def handle(self,s):
        cmd=s.split(' ')[0].upper();arg=s[len(cmd)+1:]
        if cmd not in ('NICK','USER'):return self.handle2(cmd,arg)
        if cmd=='NICK':
            new=arg.lstrip(':')
            if not self.registered and self.reject_nicks>0:
                self.reject_nicks-=1;self.send(':srv 433 * %s :Nickname is already in use'%new);return
            if self.registered:self.send(':%s!u@h NICK :%s'%(self.nick,new))
            self.nick=new
            if self.user and not self.registered:self.welcome()
        elif cmd=='USER':
            self.user=True
            if self.nick and not self.registered:self.welcome()
    def welcome(self):
        if True:
            self.registered=True;n=self.nick
            self.send(':srv 001 %s :Welcome to the ZChat test network %s'%(n,n))
            self.send(':srv 375 %s :- srv Message of the Day -'%n)
            if A.showcase:
                for t in ('- Welcome to the retro test network','- Be excellent to each other'):self.send(':srv 372 %s :%s'%(n,t))
            else:
                for i in range(25):self.send(':srv 372 %s :- MOTD line %02d of the self-test message of the day, long enough to wrap the eighty column screen once'%(n,i))
            self.send(':srv 376 %s :End of /MOTD command.'%n)
    def handle2(self,cmd,arg):
        if cmd=='JOIN':
            for ch in arg.split(','):
                if ch.lower()=='#full':   # channel mode +f, as Libera's ##chat: forwarded to the overflow channel
                    self.send(':srv 470 %s %s #full-overflow :Forwarding to another channel'%(self.nick,ch));ch='#full-overflow'
                self.send(':%s!u@h JOIN %s'%(self.nick,ch))
                if ch.lower() in self.topics:self.send(':srv 332 %s %s :%s'%(self.nick,ch,self.topics[ch.lower()]));self.send(':srv 333 %s %s alice 1700000000'%(self.nick,ch))
                self.send(':srv 353 %s = %s :%s %s'%(self.nick,ch,self.nick,self.names.get(ch.lower(),'alice')))
                self.send(':srv 366 %s %s :End of /NAMES list.'%(self.nick,ch))
        elif cmd=='PART':self.send(':%s!u@h PART %s'%(self.nick,arg.split(' ')[0]))
        elif cmd=='TOPIC':
            ch,_,t=arg.partition(' ');self.send(':%s!u@h TOPIC %s %s'%(self.nick,ch,t))
        elif cmd=='NAMES':self.send(':srv 353 %s = %s :%s alice bob bobby'%(self.nick,arg,self.nick));self.send(':srv 366 %s %s :End of /NAMES list.'%(self.nick,arg))
        elif cmd=='WHOIS':self.send(':srv 311 %s %s ~u host.example * :Whois Test User'%(self.nick,arg));self.send(':srv 318 %s %s :End of /WHOIS list.'%(self.nick,arg))
        elif cmd=='AWAY':self.send(':srv 306 %s :You have been marked as being away'%self.nick if arg else ':srv 305 %s :You are no longer marked as being away'%self.nick)
        elif cmd=='PING':self.send(':srv PONG srv %s'%arg)
        elif cmd=='QUIT':
            time.sleep(.2);self.drop()
    def count(self):
        with self.lock:return len(self.lines)
    def since(self,n):
        with self.lock:return list(self.lines[n:])

srv=Server()

# ---- disk and VICE -------------------------------------------------------------------------------------
subprocess.run(['python3',str(root/'tools/disk.py'),A.system,A.submit,str(OUT/'zctest.d81'),'--com',str(COM),
                '--host','127.0.0.1','--port',str(PORT),'--nick',NICK,'--channel',CHAN]+(['--setup'] if A.showcase else []),check=True)
if A.showcase:
    (OUT/'zchat.cfg').write_bytes(('127.0.0.1\r\n%d\r\nC128user\r\n#c128\r\n#c64\r\n'%PORT).encode()+b'\x1a')
    subprocess.run(['python3',str(root/'tools/d81.py'),str(OUT/'zctest.d81'),'p',str(OUT/'zchat.cfg')],check=True)
flags=['-default']+(['-reu','-reusize',str(A.reu)] if A.reu else [])+(['-VDC64KB'] if A.vdc==64 else ['-VDC16KB'])
# Drive 9 (B:): the release disk bin/zchat128.d81 (make disk), a copy; one session runs ZChat from it.
DISK9=COM.parent/'zchat128.d81';DRIVE9=[]
if DISK9.exists():
    import shutil;shutil.copy(DISK9,OUT/'zchat128.d81');DRIVE9=['-drive9type','1581','-9',str(OUT/'zchat128.d81')]
vice=subprocess.Popen([A.x128,*flags,'-80col','-minimized','-sounddev','dummy','-ultimateuci','-binarymonitor',
    '-binarymonitoraddress','ip4://127.0.0.1:%d'%MON,'+warp','-drive8type','1581','-8',str(OUT/'zctest.d81')]+DRIVE9,
    stdout=open(OUT/'vice.log','w'),stderr=subprocess.STDOUT)
m=vp.Mon(MON);m.go()
B=None
def banks():
    global B
    if B is None:B=m.banks()
    return B
def rd(addr,n,bank=None):
    b=banks()[bank] if bank else banks()['ram00' if addr>=0xe000 else 'ram01']   # common RAM reads via ram00
    d=m.read(addr,n,b);m.go();return d
def var(name,n=1):return int.from_bytes(rd(SYM['_'+name],n),'little')
def cstr(name,n=128):return rd(SYM['_'+name],n).split(b'\0')[0].decode('latin1')
def screen():
    d=m.read(0,2000,banks()['vdc']);m.go()
    return [''.join(chr(c&127) if 32<=(c&127)<127 else ' ' for c in d[r*80:r*80+80]) for r in range(25)]
def chat():return '\n'.join(screen()[1:22])
def title():return screen()[0]
def bar():return screen()[22]
def inputrow():return screen()[23]

# ---- checks --------------------------------------------------------------------------------------------
results=[];fails=[]
def check(ok,code,why):
    ok=bool(ok);results.append({'n':code,'ok':ok,'what':why})
    print('%s %3d %s'%('ok  ' if ok else 'FAIL',code,why),flush=True)
    if not ok:
        fails.append(code)
        try:m.capture_png(OUT/('fail-%03d.png'%code));m.go()
        except Exception as e:print('   (no screenshot:',e,')')
        (OUT/('fail-%03d.txt'%code)).write_text('\n'.join(screen()))
    return ok
def wait(pred,timeout,code,why):
    end=time.monotonic()+timeout;ok=False
    while True:
        try:ok=pred()
        except Exception:ok=False
        if ok or time.monotonic()>end:break
        time.sleep(.2)
    return check(ok,code,why)
def wait_line(pattern,start,timeout,code,why):
    rx=re.compile(pattern,re.I)
    return wait(lambda:any(rx.search(s) for s in srv.since(start)),timeout,code,why)

# ---- keyboard: physical keys into the BIOS queue (CXKEY: $FD61 pointer, ring $FD63..$FD72) ------------
KEYTBL=None
def keytable():
    global KEYTBL
    if KEYTBL is None:
        t=struct.unpack('<H',rd(0xfd09,2,'ram00'))[0];KEYTBL=rd(t,352,'ram00')
    return KEYTBL
CRSR_LR,CRSR_UD,UP,DOWN,LEFT,RIGHT,INSDEL,RETURN=2,7,83,84,85,86,0,1
F1,F3,F5,F7,ESC,TAB=4,5,6,3,72,67
NORMAL,SHIFT,CONTROL=0,2,3
def press(k,col=NORMAL):
    end=time.monotonic()+20
    while True:
        ptr=struct.unpack('<H',rd(0xfd61,2,'ram00'))[0]
        if not 0xfd63<=ptr<0xfd73:raise RuntimeError('bad key queue pointer %04x'%ptr)
        if rd(ptr,1,'ram00')==b'\xff':break
        if time.monotonic()>end:
            pcs=[]
            for _ in range(8):
                d=m.cmd(0x31,b'\x00');k=struct.unpack_from('<H',d)[0];o=2;r={}
                for _ in range(k):r[d[o+1]]=struct.unpack_from('<H',d,o+2)[0];o+=1+d[o]
                pcs.append(r);m.go();time.sleep(.3)
            (OUT/'stuck.json').write_text(json.dumps({'queue_ptr':ptr,'regs':pcs})+'\n')
            raise TimeoutError('BIOS key queue did not drain (registers in stuck.json)')
        time.sleep(.03)
    b=banks()['ram00'];m.write(ptr,bytes([k,col]),b);m.write(0xfd61,struct.pack('<H',0xfd63+(ptr-0xfd63+2)%16),b);m.go()
def keyfor(c):
    t=keytable()
    cols=(3,2,1,0) if c<32 else (0,2,1,3)
    for col in cols:
        for k in range(88):
            if k in (58,) :continue            # the CONTROL key itself
            if t[k*4+col]==c:return k,col
    raise KeyError(hex(c))
def typ(s,settle=.06):
    for ch in s:press(*keyfor(ord(ch)));time.sleep(settle)
def enter(s,pause=1.0):typ(s);press(RETURN);time.sleep(pause)
def drain(timeout=15):
    """wait until ZChat has taken every queued key"""
    end=time.monotonic()+timeout
    while time.monotonic()<end:
        ptr=struct.unpack('<H',rd(0xfd61,2,'ram00'))[0];q=rd(0xfd63,16,'ram00')
        if all(q[i]==0xff for i in range(0,16,2)) and var('pending_get')==var('pending_put'):return True
        time.sleep(.1)
    return False
def inp():return cstr('input',121)
def windows():
    # struct chat_window { char name[48]; unsigned char occupied,joined,unread,want_join; } x 8
    d=rd(SYM['_windows'],8*52);out=[]
    for i in range(8):
        r=d[i*52:(i+1)*52]
        if r[48]:out.append({'n':i,'name':r[:48].split(b'\0')[0].decode('latin1'),'unread':r[50]})
    return out
def cursor():return var('input_cursor',2)
def clear_input():press(*keyfor(0x15));drain()

# ---- README screenshot (--showcase) -------------------------------------------------------------------
# RGBI colors of the 8563 VDC (C128 Programmer's Reference Guide, 80-column color codes), as VICE shows them.
RGBI=[(0,0,0),(85,85,85),(0,0,170),(85,85,255),(0,170,0),(85,255,85),(0,170,170),(85,255,255),
      (170,0,0),(255,85,85),(170,0,170),(255,85,255),(170,85,0),(255,255,85),(170,170,170),(255,255,255)]
def vdc_png(path):
    """The 80x25 text screen drawn from VDC RAM with the C128's own font and attributes, every scanline doubled
    (a monitor shows 640x200 with tall pixels): VICE's own screenshot is 856x240 and looks squashed. Layout as
    CP/M sets it and ZChat keeps it (64K VDC, linear addressing): screen $0000, attributes $0800, font $2000,
    16 bytes per character, 8 scanlines."""
    v=m.read(0,0x4000,banks()['vdc']);m.go()
    cur=2+cursor()
    rows=[]
    for y in range(200):
        r,line=divmod(y,8);out=bytearray()
        for c in range(80):
            ch=v[r*80+c];at=v[0x800+r*80+c]
            bits=v[0x2000+((256 if at&0x80 else 0)+ch)*16+line]
            if at&0x40:bits^=0xff                                 # reverse
            if at&0x20 and line==7:bits=0xff                      # underline
            if r==23 and c==cur:bits^=0xff                        # ZChat's input cursor (a hardware cursor, not in RAM)
            fg=RGBI[at&15];bg=RGBI[0]
            for b in range(8):out+=bytes(fg if bits&(0x80>>b) else bg)
        rows+=[bytes(out),bytes(out)]
    raw=b''.join(b'\0'+r for r in rows)
    def chunk(t,b):return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b)&0xffffffff)
    pathlib.Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',640,400,8,2,0,0,0))
        +chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
def showcase():
    """A staged scene for the README: #c128 mid-conversation with a mention, an action, joins, a nick change and
    a quit; an unread message in #c64 and a private message waiting."""
    wait(lambda:srv.conns>=1,240,1,'ZChat started from ZCHAT.CFG and connected')
    wait(lambda:var('welcomed')==1 and 'joining' not in bar(),60,2,'online, channels joined')
    me='C128user'
    def say(s,t=.8):srv.send(s);time.sleep(t)
    def me_say(s):enter(s,pause=1.2)
    w=[x['n'] for x in windows() if x['name'].lower()=='#c128'][0]
    enter('/win %d'%w)
    say(':Sprite!s@retro.net JOIN #c128')
    say(':Jiffy!j@retro.net JOIN #c128')
    say(':Sprite!s@retro.net PRIVMSG #c128 :anyone else on IRC from CP/M?')
    me_say('right here - ZChat 128, running on the Z80')
    say(':Sprite!s@retro.net PRIVMSG #c128 :\x01ACTION boots CP/M from the 1581 and grins\x01')
    say(':Basic7!b@retro.net JOIN #c128')
    say(':Basic7!b@retro.net PRIVMSG #c128 :%s: how fast is switching between channels?'%me)
    me_say('instant: the spare 48K of a 64K VDC keeps every window')
    say(':Jiffy!j@retro.net PRIVMSG #c128 :nice! and the scrollback?')
    me_say('4096 lines in the REU, F1/F3 to page through them')
    say(':Basic7!b@retro.net NICK Basic8')
    say(':Raster!r@retro.net JOIN #c128')
    say(':Raster!r@retro.net PRIVMSG #c128 :and the clock is the Ultimate\'s real-time clock?')
    me_say('yes, and Tab completes nicks')
    say(':Sprite!s@retro.net PRIVMSG #c128 :what does it need?')
    me_say('CP/M 3.0 on the 80-column screen, plus an Ultimate II+ cartridge with its REU and network turned on')   # wraps
    say(':Sprite!s@retro.net PRIVMSG #c128 :sold. downloading it now')
    say(':Jiffy!j@retro.net QUIT :Quit: off to load a game from tape')
    say(':Raster!r@retro.net PRIVMSG #c64 :meanwhile in #c64 ...')                    # an unread window: *
    say(':Nova!n@retro.net PRIVMSG %s :hi! saw your post about ZChat 128'%me)         # a private chat: !
    time.sleep(3);drain()
    vdc_png(A.showcase);print('showcase:',A.showcase,flush=True)
    if A.showcase_help:     # the one-page help over the same scene
        enter('/set color green');time.sleep(2)   # shows off a second color scheme
        enter('/help');wait(lambda:'CHANNELS AND PEOPLE' in chat(),20,3,'/help shown');time.sleep(2);drain()
        vdc_png(A.showcase_help);print('showcase:',A.showcase_help,flush=True)

# Stack use: once ZChat runs, fill the free memory between the end of its data (__tail) and the stack
# pointer (less 48 bytes) with $A5; at the end of the session count how many bytes above __tail were never
# written. The stack grows down from below the BDOS ($EA06) towards __tail.
WM=None
def chunks(start,end):
    """(address, length) pieces of at most 256 bytes that do not cross $E000 (bank 1 below, common RAM above)."""
    a=start
    while a<end:
        n=min(256,end-a,(0xe000-a) if a<0xe000 else 256);yield a,n;a+=n
def stack_fill():
    global WM
    d=m.cmd(0x83,b'\x00');k=struct.unpack_from('<H',d)[0];o=2;names={}
    for _ in range(k):
        sz=d[o];names[d[o+4:o+4+d[o+3]].decode()]=d[o+1];o+=1+sz
    for _ in range(200):
        d=m.cmd(0x31,b'\x00');k=struct.unpack_from('<H',d)[0];o=2;regs={}
        for _ in range(k):regs[d[o+1]]=struct.unpack_from('<H',d,o+2)[0];o+=1+d[o]
        sp=regs[names['SP']]
        if 0xd000<sp<0xea06:break
        m.go();time.sleep(.05)
    else:m.go();return
    tail=int(re.search(r'^__tail\s*=\s*\$([0-9A-Fa-f]+)',MAP,re.M).group(1),16)
    for a,n in chunks(tail,sp-48):m.write(a,b'\xa5'*n,banks()['ram00' if a>=0xe000 else 'ram01'])   # $E000 up: common RAM
    m.go();WM=(tail,sp)
def stack_check(code):
    if not WM:check(False,code,'stack use: could not sample the stack pointer');return
    tail,sp=WM;data=b''.join(rd(a,n) for a,n in chunks(tail,sp-48));free=0
    for x in data:
        if x!=0xa5:break
        free+=1
    runs=[];i=0
    while i<len(data):
        if data[i]!=0xa5:
            j=i
            while j<len(data) and data[j]!=0xa5:j+=1
            runs.append((tail+i,j-i));i=j
        else:i+=1
    deep=next((tail+i for i in range(len(data)) if data[i]!=0xa5 and all(x!=0xa5 for x in data[i:i+16])),None)
    print('stack: SP at fill %04X; written areas (address, length): %s'%(sp,' '.join('%04X+%d'%r for r in runs[:12])),flush=True)
    check(free>=1024,code,'stack: %d of the %d bytes between the program and the BDOS never used (at least 1024)'%(free,0xEA06-tail))

def main():
    # 1-9 start-up and registration
    wait(lambda:srv.conns>=1,240,1,'ZChat started and opened a TCP connection')
    stack_fill()
    wait(lambda:'ZChat 128 |' in title(),30,2,'title bar drawn')
    check(var('reu_enabled')==(1 if A.reu>=1024 else 0),3,'REU history %s'%('enabled' if A.reu>=1024 else 'off (main RAM)'))
    check(var('vc_enabled')==1 and var('vc_slots')==(8 if A.vdc==64 else 2),4,'VDC window cache: %d windows'%(8 if A.vdc==64 else 2))
    d011=rd(0xd011,1,'io')[0];check(not d011&0x10,5,'VIC-II display off while ZChat runs (D011=%02X)'%d011)
    check(rd(0xfd22,1,'ram00')[0]&0x80,6,'CP/M raw key mode on (function keys as codes)')
    wait_line(r'^NICK ZCTEST_$',0,30,7,'nick in use (433): retried as ZCTEST_')
    wait(lambda:var('welcomed')==1,30,9,'registered (001)')
    # 10-19 channel join, title and status bars
    wait_line(r'^JOIN #ZCHAT$',0,30,10,'JOIN sent for the configured channel')
    wait(lambda:'[1:#ZCHAT]' in bar(),30,11,'status bar shows the channel window as active')
    wait(lambda:'joining' not in bar() and 'connect' not in bar(),30,134,'status bar: "joining..." cleared once the channel joined')
    wait(lambda:'*** Topic: ZChat test channel' in chat() and '*** Users: ZCTEST_ @op alice' in chat(),10,135,'join shows "*** Topic:" and "*** Users:" lines')
    check(':srv ' not in chat() and ' 353 ' not in chat(),136,'no raw server lines in the channel window')
    wait(lambda:'ZChat test channel | topic text for the title~' in title(),30,12,'title bar shows the topic, shortened with ~')
    check('#ZCHAT' not in title(),13,'title bar no longer repeats the channel name')
    check('ZCTEST_' in title(),14,'title bar shows our nick')
    check('not connected' not in bar(),15,'status bar does not say "not connected" when online')
    check(re.search(r'\d{1,2}:\d\d [AP]M',title()),16,'title bar clock')
    enter('/win 0');wait(lambda:'[0:server]' in bar(),10,17,'/win 0 switches to the server window')
    wait(lambda:'End of /MOTD command.' in chat() and 'MOTD line 24' in chat(),10,8,'MOTD shown in the server window')
    check('not connected' not in bar(),18,'server window: still online on the status bar (0.14 bug)')
    enter('/win 1');wait(lambda:'[1:#ZCHAT]' in bar(),10,19,'/win 1 back to the channel')
    # 20-39 messages in and out
    n=srv.count();enter('hello from the self-test')
    wait_line(r'^PRIVMSG #ZCHAT :hello from the self-test$',n,10,20,'typed line sent as PRIVMSG')
    wait(lambda:re.search(r'(^|\n)\d\d:\d\d <ZCTEST_> hello from the self-test',chat()),10,21,'own message shown with timestamp')
    srv.send(':alice!u@h PRIVMSG #ZCHAT :hi zctest_ welcome back')
    wait(lambda:'<alice> hi zctest_ welcome back' in chat(),10,22,'incoming channel message shown')
    srv.send(':alice!u@h PRIVMSG #ZCHAT :\x01ACTION waves\x01')
    wait(lambda:'* alice waves' in chat(),10,23,'CTCP ACTION shown as * nick text')
    srv.send(':alice!u@h NOTICE #zchat :a notice line')
    wait(lambda:'-alice- a notice line' in chat(),10,24,'NOTICE shown as -nick- text')
    srv.send(':alice!u@h PRIVMSG #ZCHAT :\x02bold\x0f and \x034,5color\x03 and \x1bESC')
    wait(lambda:'?bold? and ?4,5color? and ?ESC' in chat(),10,25,'control codes shown as ? (never sent to the terminal)')
    long=' '.join('word%02d'%i for i in range(30))+' end-of-long'
    srv.send(':bob!u@h PRIVMSG #ZCHAT :'+long)
    # Word wrap at spaces; continuation rows are indented under the text,
    # after "hh:mm <bob> " (12 columns), irssi style.
    wait(lambda:'word29 end-of-long' in chat(),10,26,'long message word-wrapped over several rows')
    rows=screen();i=max([k for k in range(1,22) if 'end-of-long' in rows[k]] or [0])
    check(i>=4 and re.match(r'\d\d:\d\d <bob> word00 word01',rows[i-3]) and all(rows[k].startswith(' '*12+'word') for k in (i-2,i-1,i))
          and ' '.join(r.strip() for r in rows[i-3:i+1]).split(' ',2)[2]==long,27,'wrapped rows are consecutive, indented, words whole')
    n=srv.count();srv.send(':alice!u@h PRIVMSG zctest_ :\x01VERSION\x01')
    wait_line(r'^NOTICE alice :\x01VERSION ZChat 128 %s \(C128 CP/M Z80\)\x01$'%re.escape(VERSION),n,10,28,'CTCP VERSION reply ('+VERSION+')')
    n=srv.count();srv.send(':alice!u@h PRIVMSG zctest_ :\x01PING 12345\x01')
    wait_line(r'^NOTICE alice :\x01PING 12345\x01$',n,10,29,'CTCP PING echoed')
    n=srv.count();srv.send(':alice!u@h PRIVMSG zctest_ :\x01TIME\x01')
    wait_line(r'^NOTICE alice :\x01TIME \d\d:\d\d\x01$',n,10,30,'CTCP TIME answered')
    n=srv.count();srv.send(':alice!u@h PRIVMSG zctest_ :\x01CLIENTINFO\x01')
    wait_line(r'^NOTICE alice :\x01CLIENTINFO ACTION CLIENTINFO PING TIME VERSION\x01$',n,10,31,'CTCP CLIENTINFO answered')
    time.sleep(1);check(not any(w['name'].lower()=='alice' for w in windows()),32,'CTCP requests do not open a query window (0.14 opened an empty one)')
    srv.send(':carol!u@h TOPIC #ZCHAT :A brand new topic set by carol')
    wait(lambda:'A brand new topic set by carol' in title(),10,33,'TOPIC change updates the title bar')
    wait(lambda:'carol set topic: A brand new topic' in chat(),10,34,'TOPIC change shown in the channel')
    srv.send(':dave!u@h JOIN #ZCHAT');wait(lambda:'*** dave joined #ZCHAT' in chat(),10,35,'JOIN of another user shown')
    srv.send(':dave!u@h PART #ZCHAT :bye');wait(lambda:'*** dave left #ZCHAT (bye)' in chat(),10,36,'PART shown')
    srv.send(':bob!u@h NICK :robert');wait(lambda:'*** bob is now robert' in chat(),10,37,'NICK change of a channel member shown')
    srv.send(':carol!u@h QUIT :gone');wait(lambda:'*** carol quit (gone)' in chat(),10,38,'QUIT of a channel member shown')
    srv.send(':op!u@h MODE #ZCHAT +o alice');wait(lambda:'*** op sets mode +o alice' in chat(),10,39,'MODE shown')
    # 40-59 editing keys (physical keys through Commodore's key table)
    clear_input();typ('abc');drain()
    check(inp()=='abc' and cursor()==3,40,'typing goes to the input line')
    press(CRSR_LR,SHIFT);drain();check(cursor()==2,41,'SHIFT+CRSR left/right moves left (was: start of line)')
    typ('X');drain();check(inp()=='abXc',42,'insert in the middle of the line')
    press(CRSR_LR);drain();check(cursor()==4,43,'CRSR left/right moves right')
    press(LEFT);press(LEFT);drain();check(cursor()==2,44,'top left-arrow key moves left (was: nothing)')
    press(RIGHT);drain();check(cursor()==3 and inp()=='abXc',45,'top right-arrow key moves right (was: delete)')
    press(LEFT,CONTROL);drain();check(cursor()==0,46,'CONTROL+left arrow: start of line')
    press(RIGHT,CONTROL);drain();check(cursor()==4,47,'CONTROL+right arrow: end of line')
    press(INSDEL);drain();check(inp()=='abX',48,'INST/DEL deletes left')
    press(LEFT);press(LEFT);press(*keyfor(7));drain();check(inp()=='aX' and cursor()==1,49,'CONTROL+G deletes under the cursor')
    press(*keyfor(0x15));drain();check(inp()=='' and cursor()==0,50,'CONTROL+U clears the line')
    check('> ' in inputrow() and inputrow().strip()=='>',51,'input row shows an empty prompt')
    for t in ('first line','second line'):enter('/raw PRIVMSG #ZCHAT :'+t,pause=.6)
    drain();typ('draft');drain()
    press(UP);drain();check(inp()=='/raw PRIVMSG #ZCHAT :second line',52,'top up-arrow recalls the previous input')
    press(UP);drain();check(inp()=='/raw PRIVMSG #ZCHAT :first line',53,'up again: the one before')
    press(DOWN);press(DOWN);drain();check(inp()=='draft',54,'top down-arrow back to the unsent draft')
    press(*keyfor(16));drain();check(inp().endswith('second line'),55,'CONTROL+P previous input still works')
    clear_input();typ('x'*130);drain();check(len(inp())==120,56,'input is limited to 120 characters')
    check(inputrow().startswith('> ') and inputrow().rstrip().endswith('x'),57,'long input scrolls on the input row')
    clear_input();typ('bo');press(TAB);drain();check(inp() in ('bobby: ','bob: '),58,'TAB completes a nick from NAMES ('+inp()+')')
    press(TAB);drain();check(inp() in ('bobby: ','bob: ','robert: ') ,59,'TAB again cycles the matches ('+inp()+')')
    clear_input()
    # 60-74 windows
    n=srv.count();enter('/join #two');wait_line(r'^JOIN #two$',n,10,60,'/join sends JOIN')
    wait(lambda:'[2:#two]' in bar() or re.search(r'\[\d:#two\]',bar()),10,61,'/join opens and switches to the new window')
    w_two=int(re.search(r'\[(\d):#two\]',bar()).group(1)) if re.search(r'\[(\d):#two\]',bar()) else 2
    enter('/win 1');srv.send(':alice!u@h PRIVMSG #two :background line one')
    wait(lambda:'%d:#two*'%w_two in bar(),10,62,'background message marks the window * (unread)')
    check('background line one' not in chat(),63,'background message is not drawn in the active window')
    srv.send(':alice!u@h PRIVMSG #two :zctest_: are you there?')
    wait(lambda:'%d:#two!'%w_two in bar(),10,64,'mention in a background window marks it !')
    typ('kept draft');drain();press(F7,SHIFT);time.sleep(.5);drain()
    wait(lambda:'[%d:#two]'%w_two in bar(),10,65,'SHIFT+F7 jumps to the window with unread messages first')
    check('are you there?' in chat(),66,'the unread window shows its messages')
    check(inp()=='',67,'each window has its own input draft')
    enter('/win 1');drain();check(inp()=='kept draft',68,'draft restored on return')
    clear_input()
    n=srv.count();enter('/query bob hi there');wait_line(r'^PRIVMSG bob :hi there$',n,10,69,'/query nick text sends the message')
    wait(lambda:re.search(r'\[\d:bob\]',bar()),10,70,'/query opens the query window')
    srv.send(':bob!u@h PRIVMSG zctest_ :reply in private');wait(lambda:'<bob> reply in private' in chat(),10,71,'private reply shown in the query window')
    n=srv.count();enter('/msg alice direct');wait_line(r'^PRIVMSG alice :direct$',n,10,72,'/msg sends PRIVMSG')
    n=srv.count();enter('/notice alice psst');wait_line(r'^NOTICE alice :psst$',n,10,73,'/notice sends NOTICE')
    enter('/close');wait(lambda:not re.search(r'\d:bob',bar()),10,74,'/close closes the query window')
    # 130-132 forwarded join (470, as Libera's ##chat -> ##chat-overflow)
    enter('/join #full');wait(lambda:any(w['name'].lower()=='#full-overflow' for w in windows()),10,130,'470 forward: the window follows to #full-overflow')
    check(not any(w['name'].lower()=='#full' for w in windows()),131,'no window is left for the full channel')
    wait(lambda:'forwarded you to #full-overflow' in chat() and '470' not in chat(),10,132,'forward explained in the channel window, not shown raw')
    enter('/close');enter('/win 1');wait(lambda:'[1:#ZCHAT]' in bar(),10,133,'back to the channel after closing the overflow window')
    # 75-84 scrollback
    enter('/win 1')
    for i in range(45):srv.send(':alice!u@h PRIVMSG #ZCHAT :scroll line %02d'%i)
    wait(lambda:'scroll line 44' in chat(),60,75,'45 lines arrive in the active window')
    # 0.16 draws bursts in one go: the visible rows must still be the newest lines, in order.
    seen=[int(x) for x in re.findall(r'scroll line (\d\d)',chat())]
    check(len(seen)>=19 and seen==list(range(seen[0],45)),82,'after a burst the screen shows the newest lines in order (%s..%s)'%(seen[:1],seen[-1:]))
    press(F1);wait(lambda:var('view_offset',2)>0 and '[go back: ESC]' in bar(),10,76,'F1 pages back; status bar says [go back: ESC]')
    check('scroll line 44' not in chat(),77,'paged view no longer shows the newest line')
    srv.send(':alice!u@h PRIVMSG #ZCHAT :arrived while scrolled back')
    wait(lambda:'new below' in bar(),10,78,'new message while scrolled back is flagged')
    press(F3);press(ESC);wait(lambda:var('view_offset',2)==0 and 'arrived while scrolled back' in chat(),10,79,'ESC returns to the newest messages')
    wait(lambda:'new below' not in bar() and '[go back: ESC]' not in bar(),5,80,'status bar flag cleared')
    enter('/clear');wait(lambda:'arrived while' not in chat(),10,81,'/clear clears the window')
    # 85-99 commands
    enter('/help');wait(lambda:'SERVER AND SETTINGS' in chat() and 'leave (or CTRL+C)' in chat(),10,85,'/help shows the one-page help')
    check('CHANNELS AND PEOPLE' in chat() and 'EDITING' in chat(),86,'help has its headed sections')
    m.capture_png(OUT/'help.png');m.go()
    n=srv.count();enter('/topic Topic from the test');wait_line(r'^TOPIC #ZCHAT :Topic from the test$',n,10,87,'/topic sends TOPIC')
    wait(lambda:'Topic from the test' in title(),10,88,'our own topic shows in the title bar')
    n=srv.count();enter('/names');wait_line(r'^NAMES #ZCHAT$',n,10,89,'/names sends NAMES')
    n=srv.count();enter('/whois alice');wait_line(r'^WHOIS alice$',n,10,90,'/whois sends WHOIS')
    wait(lambda:'alice is ~u@host.example (Whois Test User)' in chat(),10,91,'WHOIS reply shown')
    n=srv.count();enter('/away lunch');wait_line(r'^AWAY :lunch$',n,10,92,'/away sends AWAY')
    wait(lambda:bar().startswith('away '),10,149,'status bar shows "away" after the 306 reply')
    enter('/away');wait(lambda:'away' not in bar(),10,150,'/away alone: "away" cleared after 305')
    n=srv.count();enter('/me tests');wait_line(r'^PRIVMSG #ZCHAT :\x01ACTION tests\x01$',n,10,93,'/me sends a CTCP ACTION')
    n=srv.count();enter('/raw PRIVMSG #ZCHAT :raw line');wait_line(r'^PRIVMSG #ZCHAT :raw line$',n,10,94,'/raw sends a line as is')
    n=srv.count();enter('/nick zcnew');wait_line(r'^NICK zcnew$',n,10,95,'/nick sends NICK')
    wait(lambda:'zcnew' in title(),10,96,'title bar follows our new nick')
    enter('/status');wait(lambda:'History:' in chat() and 'VDC cache' in chat(),10,97,'/status shows storage and cache')
    enter('/set color green');wait(lambda:'Color: green' in chat(),10,137,'/set color green switches the color scheme')
    check(var('scheme')==1 and 'ZChat 128' in title() and screen()[23].startswith('>') and '/set color' not in screen()[23],138,'screen redrawn in the new scheme (title bar, input line)')
    m.capture_png(OUT/'colors-green.png');m.go()
    enter('/set color amber');wait(lambda:'Color: amber' in chat() and var('scheme')==2,10,139,'/set color amber switches back to the default')
    enter('/set channels #zchat,#two');enter('/save')
    wait(lambda:'Saved ZCHAT.CFG' in chat(),15,98,'/save writes ZCHAT.CFG')
    enter('/settings');wait(lambda:'zcnew' in chat() and '127.0.0.1' in chat(),10,99,'/settings lists the profile')
    # 100-109 speed and responsiveness
    w_two=int(re.search(r'(\d):#two',bar()).group(1))
    names=['user%c%03d'%(97+l,k) for l in range(5) for k in range(40)]
    t0=time.monotonic()
    for l in range(5):srv.send(':srv 353 zcnew = #two :'+' '.join(names[l*40:(l+1)*40]))
    srv.send(':srv 366 zcnew #two :End of /NAMES list.');n=srv.count();srv.send(':srv PING :names-done')
    ok=wait_line(r'names-done',n,60,100,'200-nick NAMES reply handled')
    check(ok and time.monotonic()-t0<30,101,'big NAMES reply in under 30 s (0.14: about 95 s) - took %.1f s'%(time.monotonic()-t0))
    clear_input()
    # Typing while another window receives a big NAMES reply (new nicks) and chat: the 0.14 lag case.
    for l in range(5):srv.send(':srv 353 zcnew = #two :'+' '.join('nick%c%03d'%(97+l,k) for k in range(40)))
    for i in range(60):srv.send(':bot!u@h PRIVMSG #two :background burst line %02d with some ordinary chat text'%i)
    time.sleep(.5);t0=time.monotonic();typ('responsive',settle=.15);press_end=time.monotonic()
    ok=wait(lambda:inp()=='responsive',30,102,'keys typed during a background burst all arrive')
    lag=time.monotonic()-press_end
    check(ok and lag<4,103,'typing lag during a burst under 4 s (took %.1f s after the last key)'%lag)
    clear_input()
    n=srv.count();srv.send(':srv PING :burst-done');wait_line(r'burst-done',n,90,104,'burst finished')
    # 110-119 connection handling
    # Reconnect while the server window is active: the JOIN reply arrives for a window that is not shown
    # (how 0.14 was left saying "not connected").
    enter('/win 0');c1=srv.conns;n0=srv.count();srv.drop()
    wait(lambda:'reconnecting' in bar(),30,110,'dropped connection: status bar says reconnecting')
    wait(lambda:srv.conns>=c1+1,60,111,'reconnects by itself')
    wait(lambda:'not connected' not in bar() and 'reconnecting' not in bar() and var('welcomed')==1,60,112,'online again after the reconnect, with the server window active')
    wait_line(r'^JOIN #ZCHAT$',n0,30,113,'rejoins its channels')
    n=srv.count();c0=srv.conns;enter('/disconnect');wait_line(r'^QUIT',n,10,114,'/disconnect sends QUIT')
    wait(lambda:'not connected' in bar(),15,115,'status bar: not connected after /disconnect')
    time.sleep(15);check(srv.conns==c0,116,'no automatic reconnect after /disconnect')
    enter('/connect');wait(lambda:srv.conns>c0,30,117,'/connect connects again')
    wait(lambda:var('welcomed')==1 and 'not connected' not in bar(),60,118,'online after /connect')
    stack_check(151)
    # 120-129 quitting and restoring CP/M
    n=srv.count();enter('/quit see you',pause=3)
    wait_line(r'^QUIT :see you$',n,10,120,'/quit sends QUIT with the reason')
    wait(lambda:any('Disconnected' in r for r in screen()),20,121,'ZChat exits to CP/M')
    # BIOS-R6 starts with the 40-column display off (D011=$08): expect the display-enable bit ZChat found at start
    time.sleep(1);d011=rd(0xd011,1,'io')[0];d011_start=var('saved_d011')
    check(not (d011^d011_start)&0x10,122,'VIC-II display restored on exit (D011=%02X, %02X at start)'%(d011,d011_start))
    check(not rd(0xfd22,1,'ram00')[0]&0x80,123,'CP/M key mode restored on exit')
    # second start: bare ZCHAT loads ZCHAT.CFG
    srv.reject_nicks=0;c0=srv.conns;n=srv.count()
    time.sleep(2);typ('zchat');press(RETURN)
    wait(lambda:srv.conns>c0,120,124,'bare ZCHAT starts and connects from ZCHAT.CFG')
    wait_line(r'^NICK zcnew$',n,30,125,'saved nick used')
    wait_line(r'^JOIN #two$',n,60,126,'saved channel list joined')
    # 140-148 profiles: /save NAME, ZCHAT NAME, and a new profile
    enter('/set channels #prof');enter('/save test2')
    wait(lambda:'Saved TEST2.CFG' in chat(),15,140,'/save test2 writes TEST2.CFG')
    n=srv.count();enter('/quit',pause=3);wait_line(r'^QUIT',n,10,127,'second session quits')
    wait(lambda:any('Disconnected' in r for r in screen()),20,128,'back at CP/M')
    c0=srv.conns;n=srv.count();time.sleep(2);typ('b:zchat test2' if DRIVE9 else 'zchat test2');press(RETURN)
    wait(lambda:srv.conns>c0,120,141,'%sZCHAT TEST2 starts and connects from TEST2.CFG'%('B:' if DRIVE9 else ''))
    wait_line(r'^JOIN #prof$',n,60,142,"the TEST2 profile's channel joined")
    n=srv.count();enter('/quit',pause=3);wait_line(r'^QUIT',n,10,143,'TEST2 session quits')
    wait(lambda:any('Disconnected' in r for r in screen()),20,144,'back at CP/M')
    c0=srv.conns;time.sleep(2);typ('zchat fresh');press(RETURN)
    wait(lambda:'New profile FRESH' in chat(),120,145,'ZCHAT FRESH starts a new profile, offline')
    time.sleep(3);check('zcnew' in title() and srv.conns==c0,146,"the new profile has the main profile's nick and does not connect")
    enter('/quit',pause=3);wait(lambda:any('Disconnected' in r for r in screen()),20,147,'back at CP/M')

def startup_frames():
    """VICE's own rendering (it shows what the VDC registers do, unlike vdc_png) about every 30 ms until
    ZChat opens its connection; only the last 120 frames are kept."""
    d=pathlib.Path(A.startup_frames);d.mkdir(parents=True,exist_ok=True);k=0
    end=time.monotonic()+240
    while srv.conns<1 and time.monotonic()<end:
        m.capture_png(d/('f%05d.png'%k));m.go()
        old=d/('f%05d.png'%(k-120))
        if old.exists():old.unlink()
        k+=1;time.sleep(.03)
    print('frames: %d captured, kept the last 120 in %s'%(k,d),flush=True)
    # then /quit, captured until CP/M has its screen back
    time.sleep(8);q=d/'quit';q.mkdir(exist_ok=True)
    m.go();typ('/quit');press(RETURN);k=0;end=time.monotonic()+30
    while time.monotonic()<end:
        m.capture_png(q/('q%05d.png'%k));m.go();k+=1;time.sleep(.03)
        if k>40 and any('Disconnected' in r for r in screen()):break
    for _ in range(15):m.capture_png(q/('q%05d.png'%k));m.go();k+=1;time.sleep(.03)
    print('quit frames: %d in %s'%(k,q),flush=True)

try:
    startup_frames() if A.startup_frames else showcase() if A.showcase else main()
except Exception as e:
    import traceback;traceback.print_exc();check(False,999,'test script error: %r'%e)
finally:
    srv.stop=True
    try:m.capture_png(OUT/'final.png');m.cmd(0xbb)
    except Exception:pass
    try:vice.wait(15)
    except Exception:vice.kill()
if A.showcase or A.startup_frames:sys.exit(0 if not fails else 1)
cfg=None
try:
    subprocess.run([str(root/'tools/d81.py'),str(OUT/'zctest.d81'),'g','ZCHAT.CFG'],cwd=OUT,check=True)
    cfg=(OUT/'zchat.cfg').read_bytes().split(b'\x1a')[0].decode().splitlines()
except Exception as e:cfg=None
check(cfg is not None and cfg[:3]==['127.0.0.1',str(PORT),'zcnew'] and '#two' in cfg,129,'ZCHAT.CFG on disk: %s'%cfg)
cfg=None
try:
    subprocess.run([str(root/'tools/d81.py'),str(OUT/'zctest.d81'),'g','TEST2.CFG'],cwd=OUT,check=True)
    cfg=(OUT/'test2.cfg').read_bytes().split(b'\x1a')[0].decode().splitlines()
except Exception as e:cfg=None
check(cfg is not None and cfg[:3]==['127.0.0.1',str(PORT),'zcnew'] and cfg[3]=='#prof',148,'TEST2.CFG on disk: %s'%cfg)
(OUT/'result.json').write_text(json.dumps({'version':VERSION,'vdc':A.vdc,'reu':A.reu,'checks':results,'failed':fails,'wire':srv.lines},indent=2)+'\n')
total=len(results)
print(('PASS %d/%d'%(total,total)) if not fails else ('FAIL %d of %d: %s'%(len(fails),total,' '.join(map(str,fails)))))
sys.exit(0 if not fails else 1)
