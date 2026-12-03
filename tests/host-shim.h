/* Test doubles for hardware only; main.c's parser, stream reader and UI run unchanged. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#define CPM_WCON 2
#define CPM_DCIO 6
#define DATA 0xdf1d
#define con_line(s) puts(s)
static unsigned char cmd[128],reply[258],received[256];
static char status[257];
static unsigned int nr;
static int transport_ok=1;
static unsigned char regs[64],video[65536],iff_state=1;
static unsigned int copies,writes,key,partial=120;
static char console[65536];
static unsigned int consolelen;
static char wire[65536];
static unsigned int wirelen;
static unsigned char incoming[65536];
static unsigned int incominglen,incomingoff,fragment=64;
static int idle_error=11,force_eof;
static unsigned char vdc64;
static unsigned int mode_writes,r25_at_r28;   /* R25 bit 6 (attributes) seen at R28 writes: 0 = blanked */
static unsigned int vdcaddr(unsigned int a) {
    if(regs[28]&16) return vdc64?a:((a&0x7e00)>>1)|(a&255);
    return vdc64?((a&0x80ff)|((a&0x3f00)<<1)|(a&0x100)):(a&0x3fff);
}
static unsigned char invdc(unsigned int r) {
    unsigned int a=((unsigned int)regs[18]<<8)|regs[19];unsigned char c;
    if(r!=31) return regs[r];c=video[vdcaddr(a++)];regs[18]=a>>8;regs[19]=a;return c;
}
static void outvdc(unsigned int r,unsigned int v) {
    if(r==28) {++mode_writes;r25_at_r28|=regs[25]&0x40;}
    unsigned int a=((unsigned int)regs[18]<<8)|regs[19];
    if(r==31) {video[vdcaddr(a++)]=v;regs[18]=a>>8;regs[19]=a;}else regs[r]=v;
}
static unsigned char z80_get_int_state(void) {return iff_state;}
static void intrinsic_di(void) {iff_state=0;}
static void z80_set_int_state(unsigned char s) {iff_state=s;}
static void buftomemvdc(unsigned char *p,unsigned int dst,unsigned int n) {
    assert(!iff_state);assert(dst+n<=65536);memcpy(video+dst,p,n);writes++;
}
static void vdc_stream80(unsigned char *p) {
    unsigned int i;assert(!iff_state);
    for(i=0;i<80;i++) outvdc(31,p[i]);
    writes++;
}
static void copymemvdc(unsigned int src,unsigned int dst,unsigned int n) {
    assert(!iff_state);assert(src+n<=65536 && dst+n<=65536);
    {unsigned int i;for(i=0;i<n;i++) video[vdcaddr(dst+i)]=video[vdcaddr(src+i)];}copies++;
    regs[18]=77;regs[19]=88;regs[24]|=128;regs[32]=99;regs[33]=11;
}
static int bdos(int f,int c) {
    if(f==CPM_DCIO && c==255){int v=key;key=0;return v;}
    assert(consolelen+1<sizeof(console));console[consolelen++]=c;console[consolelen]=0;
    return c;
}
static int inp(unsigned int p) {(void)p;return 0x49;}
static int code(char c) {return status[0]=='0' && status[1]==c;}
static unsigned int count(void) {return reply[0]|((unsigned int)reply[1]<<8);}
static int exchange(unsigned int n) {
    unsigned int amount,i;
    strcpy(status,"00,OK");nr=2;reply[0]=reply[1]=0;
    if(cmd[0]==1 && cmd[1]==0x26) {memcpy(reply,"2026/11/28 23:59:00",19);nr=19;return 1;}
    if(cmd[1]==0x11) {
        assert(n>=3 && n<=128);amount=n-3;if(amount>partial)amount=partial;
        assert(wirelen+amount<sizeof(wire));memcpy(wire+wirelen,cmd+3,amount);
        wirelen+=amount;wire[wirelen]=0;reply[0]=amount;return 1;
    }
    if(cmd[1]==0x10) {
        if(incomingoff==incominglen) {
            if(force_eof)strcpy(status,"01,CONNECTION CLOSED BY HOST");
            else snprintf(status,sizeof(status),"02,NO DATA: %d",idle_error);
            return 1;
        }
        amount=incominglen-incomingoff;if(amount>cmd[3])amount=cmd[3];if(amount>fragment)amount=fragment;
        reply[0]=amount;nr=amount+2;
        for(i=0;i<amount;i++)reply[2+i]=incoming[incomingoff++];
        return 1;
    }
    if(cmd[1]==7) {reply[0]=6;nr=1;}
    return 1;
}
