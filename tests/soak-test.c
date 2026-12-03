#define CPMIRC_HOST_TEST
#define main client_main
#include "all-modules.h"
#undef main
static void reset(void) {
    nick_fallbacks=0;timestamps=1;rtc_valid=1;rtc_seconds=rtc_sample=0;
    user_quit=fatal_error=keepalive_pending=0;profile_dirty=connect_requested=disconnect_requested=0;
    strcpy(server_host,"192.0.2.10");server_port=6667;config_count=0;strcpy(config_fields[3],"#test");fake_seconds=last_receive=keepalive_sent=registered_at=0;
    pending_get=pending_put=input_next=input_count=input_back=0;view_offset=scroll_more=0;saved_draft[0]=0;
    memset(seen_nicks,0,sizeof(seen_nicks));
    vc_enabled=reu_enabled=vdc64=0;vc_hits=vc_misses=0;vc_invalidate();
    windows_ready=0;active_window=1;memset(windows,0,sizeof(windows));
    memset(rows,0,sizeof(rows));memset(video,0xa5,sizeof(video));
    memset(regs,0,sizeof(regs));regs[18]=0x12;regs[19]=0x34;regs[24]=3;regs[32]=9;regs[33]=8;
    input_cursor=0;
    input[0]=line[0]=0;inputlen=linelen=rownext=used=0;
    welcomed=joined=pinged=ponged=messaged=test_sent=test_done=peer_closed=dropping=0;
    running=owned=transport_ok=1;testmode=0;wirelen=0;wire[0]=0;
    incomingoff=incominglen=0;fragment=64;idle_error=11;force_eof=0;
    iff_state=1;copies=writes=key=0;partial=120;socket_id=6;
    consolelen=0;console[0]=0;strcpy(endpoint,"192.0.2.10:6667");connection[0]=0;
    strcpy(nick,"CPM[128]");strcpy(channel,"#test");
}
static void parse(const char *s) {char b[513];assert(strlen(s)<=510);strcpy(b,s);process(b);}
static void feed(const void *p,unsigned int n,unsigned int frag) {
    assert(n<=sizeof(incoming));memcpy(incoming,p,n);incominglen=n;incomingoff=0;fragment=frag;
    while(incomingoff<incominglen && running)receive();
}

int main(void) {
 unsigned long i,p;unsigned char w;char b[513],want[80];unsigned int n;
 reset();history_reset();
 for(i=0;i<200000UL;i++) {snprintf(b,sizeof b,"record %lu",i);history_append(i%8,b);}
 for(w=0;w<8;w++) {p=history_head[w];i=199999UL-((199999UL-w)%8);n=0;
  while(history_valid(p)){history_get(p,b);snprintf(want,sizeof want,"record %lu",i);assert(!strcmp(b,want));i-=8;++n;p=history_prev(p);}assert(n==512);}
 reset();windows_init();
 for(w=2;w<8;w++){snprintf(b,sizeof b,"#soak%u",w);assert(window_find(b,1)==w);windows[w].joined=1;}
 for(i=0;i<50000UL;i++) {
  consolelen=wirelen=0;console[0]=wire[0]=0;fake_seconds=i%86400UL;
  w=1+i%7;
  snprintf(b,sizeof b,":user%lu!u@fixture PRIVMSG %s :traffic %lu",i%100,windows[w].name,i);parse(b);
  assert(running && history_used<=4096 && active_window<8);
  if(!(i%127)){parse("PING :soak-alive");assert(strstr(wire,"PONG :soak-alive\r\n"));window_switch(w);}
  if(!(i%1000)) {
   char old[48];strcpy(old,windows[7].name);window_switch(7);strcpy(b,"/close");command_input(b);
   assert(!windows[7].occupied);assert(window_find(old,1)==7);assert(history_head[7]==HISTORY_NONE);windows[7].joined=1;
  }
 }
 for(w=1;w<8;w++){assert(windows[w].occupied);assert(history_valid(history_head[w]));}
 puts("PASS: 200000 linked REU-model writes (48 wraps), 50000 parsed messages across seven chat windows plus server, 394 PING responses, 50 close/reuse cycles, switching; ASan/UBSan. Host simulation, not Z80 timing.");
 return 0;
}
