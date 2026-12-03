#!/usr/bin/env python3
"""Scripted LAN-only IRC test peer; never contacts an external service."""
import argparse,json,socket,socketserver,struct,time
class Peer(socketserver.StreamRequestHandler):
    def handle(self):
        self.request.settimeout(a.timeout)
        event={'peer':self.client_address[0],'time':time.time(),'scenario':a.scenario,'lines':[],'pass':False}
        nick=None; user=False; joined=False; pong=False; msg=False; sent_done=False
        def send(s):
            data=(s+'\r\n').encode('ascii')
            # Deliberately split IRC lines across TCP reads.
            for i in range(0,len(data),a.fragment):
                self.request.sendall(data[i:i+a.fragment]);time.sleep(a.delay)
        try:
            while True:
                raw=self.rfile.readline(513)
                if not raw:
                    event['client_closed']=True
                    event['pass']=bool(
                        (a.scenario=='nick-in-use' and user and not joined) or
                        (a.scenario=='join-denied' and user and joined and not msg) or
                        (a.scenario=='no-completion' and user and joined and pong and msg))
                    break
                if len(raw)>512 or not raw.endswith(b'\r\n'): raise ValueError('invalid IRC line')
                line=raw[:-2].decode('ascii');event['lines'].append(line)
                if a.trace:
                    print(json.dumps({'event':'client_line','peer':self.client_address[0],'line':line}),flush=True)
                if line.startswith('NICK '): nick=line[5:]
                elif line.startswith('USER '):
                    user=True
                    if not nick: raise ValueError('USER before NICK')
                    if a.scenario=='nick-in-use':
                        send(f':lan.test 433 * {nick} :Nickname is already in use');continue
                    if a.scenario in ('eof','reset'):
                        self.request.sendall(b':lan.test NOTICE * :partial line without terminator')
                        if a.scenario=='eof': self.request.shutdown(socket.SHUT_WR)
                        else: self.request.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('ii',1,0))
                        event['pass']=True;event['fault_injected']=a.scenario;break
                    send(f':lan.test 001 {nick} :Welcome to the controlled CP/M test')
                elif line.upper()=='JOIN #CPMTEST':
                    if not user: raise ValueError('JOIN before registration')
                    joined=True
                    if a.scenario=='join-denied':
                        send(f':lan.test 473 {nick} #cpmtest :Invite only');continue
                    if a.scenario in ('adversarial','features'):
                        self.request.sendall(b'\r\n\n:brokenprefix\r\n'+b'x'*511+b'\r\n'+b'PING :bad\0ignore\r\n')
                        send(':other!local@lan JOIN :#cpmtest')
                        send(f':{nick}!test@lan JOIN :#wrong')
                        send(':tester!local@lan PRIVMSG #wrong :ZCHAT-TEST-DONE')
                        send(':tester!local@lan PRIVMSG #cpmtest :controls \x1b[2J\x01\x7f')
                    send(f':{nick}!test@lan JOIN :#cpmtest')
                    burst=[f':tester!local@lan PRIVMSG #cpmtest :SCROLL {i:03d} abcdefghijklmnopqrstuvwxyz' for i in range(a.burst)]
                    if a.scenario=='coalesced': self.request.sendall(('\r\n'.join(burst)+'\r\n').encode())
                    else:
                        for row in burst:send(row)
                    if a.scenario=='features':
                        send(f':alice!local@lan PRIVMSG {nick} :PRIVATE-ALICE')
                        send(f':alice!local@lan PRIVMSG {nick} :\x01VERSION\x01')
                        send(f':bob!local@lan PRIVMSG {nick} :PRIVATE-BOB')
                        send(':alice!local@lan NICK :bob')
                        send(f':bob!local@lan PRIVMSG {nick} :MERGED-QUERY-REPLY')
                        send(':tester!local@lan PRIVMSG #cpmtest :\x01ACTION tests the CP/M client\x01')
                    if a.scenario=='long-ping':send('PING :'+('x'*504))
                    send('PING :cpm-token-123')
                elif line.startswith('PING '):send(':lan.test PONG lan.test '+line[5:])
                elif line=='PONG :cpm-token-123': pong=True
                elif line=='PONG :'+('x'*504):event['long_pong']=True
                elif line.upper()=='PRIVMSG #CPMTEST :HELLO FROM CP/M Z80': msg=True
                elif line=='NOTICE alice :\x01VERSION ZCHAT 0.9 (C128 CP/M Z80)\x01':event['ctcp_version']=True
                elif line.startswith('QUIT '):
                    event['pass']=bool(user and joined and pong and msg and sent_done and
                        (a.scenario!='long-ping' or event.get('long_pong')) and
                        (a.scenario!='features' or event.get('ctcp_version')))
                    event['client_closed']=self.request.recv(1)==b''
                    break
                if pong and msg and not sent_done and a.scenario!='no-completion':
                    send(':tester!local@lan PRIVMSG #cpmtest :ZCHAT-TEST-DONE')
                    sent_done=True
        except Exception as e: event['error']=str(e)
        finally:
            event['duration_seconds']=round(time.time()-event['time'],4)
            print(json.dumps(event),flush=True)
class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address=True
    daemon_threads=True
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--bind',default='127.0.0.1');p.add_argument('--port',type=int,default=6667)
p.add_argument('--scenario',default='basic',choices=['basic','adversarial','nick-in-use','join-denied','eof','reset','no-completion','long-ping','coalesced','features'])
p.add_argument('--fragment',type=int,default=7,choices=range(1,513),metavar='1..512')
p.add_argument('--delay',type=float,default=.03)
p.add_argument('--timeout',type=float,default=90)
p.add_argument('--trace',action='store_true',help='log each local client command immediately')
p.add_argument('--burst',type=int,default=0,choices=range(1001),metavar='0..1000',
               help='extra messages to exercise wrapping and scrolling')
a=p.parse_args()
with Server((a.bind,a.port),Peer) as s:
    print(json.dumps({'listening':s.server_address}),flush=True)
    try:s.serve_forever()
    except KeyboardInterrupt:pass
