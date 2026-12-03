#define CPMIRC_HOST_TEST
#define main client_main
#include "all-modules.h"
#undef main
static unsigned int checks;
/* One 80-column row as the VDC shows it (display base R12/R13). */
static char *vrow(unsigned int r) {
    static char out[81];unsigned int i,base=((unsigned int)regs[12]<<8)|regs[13];
    for(i=0;i<80;i++) {unsigned char c=video[vdcaddr(base+r*80+i)];out[i]=c?c:' ';}
    out[80]=0;return out;
}
#define CHECK(x) do {checks++;assert(x);}while(0)
static int ends(const char *b,const char *t) {size_t lb=strlen(b),lt=strlen(t);return lb>=lt && !strcmp(b+lb-lt,t) && (lb==lt || b[lb-lt-1]==' ');}
static void reset(void) {
    bars_drawn=0;poll_count=0;clock_due=1;header_nick[0]=0;header_minute=65535U;
    nick_fallbacks=0;timestamps=1;rtc_valid=1;rtc_seconds=rtc_sample=0;names_win=0xff;names_req=0;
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
    strcpy(nick,"CPM[128]");strcpy(channel,"#test");memset(topics,0,sizeof(topics));header_force=0;
}
static void parse(const char *s) {char b[513];assert(strlen(s)<=510);strcpy(b,s);process(b);}
static void feed(const void *p,unsigned int n,unsigned int frag) {
    assert(n<=sizeof(incoming));memcpy(incoming,p,n);incominglen=n;incomingoff=0;fragment=frag;
    while(incomingoff<incominglen && running)receive();
}
/* The chat area after a 60-line burst, delivered in reads of `frag` bytes. */
static unsigned int burst_copies;
static void burst_screen(unsigned int frag,char out[24][81],unsigned int lines) {
    static char stream[20000];unsigned int n=0,i,r;
    reset();windows_init();memset(video,0,sizeof(video));used=rownext=0;memset(rows,0,sizeof(rows));
    for(i=0;i<lines;i++) {
        n+=sprintf(stream+n,":nick%u!u@h PRIVMSG #test :burst line %03u %.*s\r\n",i%7,i,(int)((i*37)%170),
            "abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij abcdefghij");
    }
    copies=0;feed(stream,n,frag);receive();   /* a final empty read ends the burst */
    burst_copies=copies;
    for(r=0;r<24;r++) strcpy(out[r],vrow(r));
}
int main(void) {
    unsigned int i,j,seed=1234;char b[1024],expected[128];
    /* Live header uses 12-hour time, preserves full width and avoids idle redraws. */
    reset();owned=0;CHECK(header_refresh());CHECK(strstr(console," ZChat 128 | CPM[128]")!=NULL);CHECK(strstr(console,"12:00 AM")!=NULL);
    consolelen=0;console[0]=0;CHECK(!header_refresh());CHECK(!consolelen);
    fake_seconds=59;CHECK(!header_refresh());fake_seconds=60;CHECK(header_refresh());CHECK(strstr(console,"12:01 AM")!=NULL);
    /* After the first BIOS draw the title row is written straight to VDC memory. */
    CHECK(bars_drawn&1);CHECK(!memcmp(vrow(0)," ZChat 128 | CPM[128]",21));CHECK(!memcmp(vrow(0)+71,"12:01 AM ",9));
    consolelen=0;console[0]=0;rtc_seconds=43200;fake_seconds=0;CHECK(header_refresh());CHECK(strstr(console,"12:00 PM")!=NULL);
    rtc_seconds=86340;CHECK(header_refresh());CHECK(strstr(console,"11:59 PM")!=NULL);
    fake_seconds=60;CHECK(header_refresh());CHECK(strstr(console,"12:00 AM")!=NULL);
    rtc_valid=0;CHECK(header_refresh());CHECK(strstr(console,"--:--")!=NULL);CHECK(!header_refresh());
    rtc_valid=1;CHECK(header_refresh());
    memset(nick,'N',23);nick[23]=0;CHECK(header_refresh());CHECK(strstr(console,"Commands: type /help | CTRL+C quits |")!=NULL);
    CHECK(strchr(console,'~')!=NULL);CHECK(!header_refresh());
    reset();owned=0;rtc_seconds=86340;memset(nick,'N',23);nick[23]=0;CHECK(header_refresh());
    {char *p=strstr(console,"\033G4");CHECK(p!=NULL);p+=3;
      CHECK(!memcmp(p," ZChat 128 | ",13));CHECK(p[80]=='\033');
      CHECK(!memcmp(p+71,"11:59 PM ",9));CHECK(strchr(p,'~')<p+80);
      CHECK(strstr(p,"  Commands: type /help")!=NULL);}
    /* The hint and clock columns stay fixed across one/two-digit hours. */
    reset();owned=0;rtc_seconds=9*3600+59*60;CHECK(header_refresh());
    {char before[81];char *p=strstr(console,"\033G4")+3;memcpy(before,p,80);before[80]=0;
      CHECK(!memcmp(before+71," 9:59 AM ",9));
      consolelen=0;console[0]=0;fake_seconds=60;CHECK(header_refresh());p=strstr(console,"\033G4")+3;
      CHECK(!memcmp(p+71,"10:00 AM ",9));CHECK(!memcmp(before,p,71));}
    /* A minute update must restore the input cursor and preserve a draft. */
    strcpy(input,"draft text");inputlen=10;input_cursor=5;fake_seconds+=60;
    keyboard();CHECK(!strcmp(input,"draft text") && input_cursor==5);
    CHECK(strstr(console,"> draft text")!=NULL);CHECK(!memcmp(vrow(INPUT_ROW),"> draft text ",13));
    reset();owned=0;rtc_sample=86398;rtc_seconds=86398;fake_seconds=3;
    CHECK(header_refresh());CHECK(strstr(console,"12:00 AM")!=NULL);
    /* Online title bar: nick and the active window's topic instead of the hints
     * (the window name is on the status bar). */
    reset();windows_init();CHECK(header_refresh());
    {char *p=strstr(console,"\033G4")+3;
      CHECK(!memcmp(p," ZChat 128 | CPM[128]  ",23));CHECK(!strstr(console,"#test"));CHECK(!memcmp(p+71,"12:00 AM ",9));
      CHECK(!strstr(console,"Commands:"));}
    consolelen=0;console[0]=0;CHECK(!header_refresh());
    parse(":srv 332 CPM[128] #test :Hello \003" "4,12red\003 world\001\002");
    CHECK(!strcmp(topics[1],"Hello red world"));
    CHECK(header_refresh());CHECK(strstr(console," ZChat 128 | CPM[128] | Hello red world ")!=NULL);
    parse(":alice!u@h TOPIC #test :New topic");CHECK(!strcmp(topics[1],"New topic"));
    CHECK(header_refresh());CHECK(strstr(console,"| CPM[128] | New topic")!=NULL);
    parse(":srv 331 CPM[128] #test :No topic is set");CHECK(!topics[1][0]);CHECK(header_refresh());
    memset(b,'T',100);b[100]=0;{char t[160];snprintf(t,sizeof(t),":srv 332 CPM[128] #test :%s",b);parse(t);}
    CHECK(strlen(topics[1])==63);consolelen=0;console[0]=0;CHECK(header_refresh());
    {char *p=strstr(console,"\033G4")+3;CHECK(p[80]=='\033');CHECK(!memcmp(p+71,"12:00 AM ",9));
      CHECK(p[68]=='~' && p[69]==' ' && p[70]==' ');}
    /* Topics follow the active window; another window's topic does not redraw. */
    {unsigned char w=window_find("#two",1);CHECK(w==2);consolelen=0;console[0]=0;
      parse(":srv 332 CPM[128] #two :Second");CHECK(!strcmp(topics[2],"Second"));CHECK(!header_refresh());
      window_switch(2);CHECK(strstr(console,"| CPM[128] | Second ")!=NULL);}
    /* Offline again: hints come back. */
    owned=0;state("Disconnected");CHECK(strstr(console,"Commands: type /help")!=NULL);
    format_status(b);CHECK(strstr(b,"not connected")!=NULL);
    state("Connecting...");format_status(b);CHECK(strstr(b,"connecting...")!=NULL && !strstr(b,"not connected"));
    state("Registering...");format_status(b);CHECK(strstr(b,"connecting...")!=NULL && !strstr(b,"not connected"));
    state("Reconnecting");format_status(b);CHECK(strstr(b,"reconnecting...")!=NULL);
    state("Disconnected");
    /* Stable 64K mode preserves the entire logical BIOS image (including
     * both fonts), never switches mode on cache hits, and reverses on exit.
     * 16K machines retain their original bytes/mode and two slots. */
    { static unsigned char before[65536];unsigned int a,modes;
      reset();for(i=0;i<65535;i++) video[i]=(i*17+(i>>8))&255;
      /* Every addressing-mode switch happens blanked (attributes off, foreground = background, no
       * cursor), and R10/R25/R26 come back. */
      regs[10]=0x60;regs[25]=0x47;regs[26]=0xd0;r25_at_r28=0;
      memcpy(before,video,65536);regs[20]=8;regs[28]=0x20;vc_init();CHECK(vc_enabled && vc_slots==2);CHECK(!memcmp(before,video,65536));
      CHECK(regs[10]==0x60 && regs[25]==0x47 && regs[26]==0xd0 && !r25_at_r28 && !vc_blank_depth);
      regs[28]=0x20;vdc64=1;memcpy(before,video,65536);vc_init();CHECK(vc_enabled && vc_slots==8);CHECK(regs[28]==0x30);
      CHECK(regs[10]==0x60 && regs[25]==0x47 && regs[26]==0xd0 && !r25_at_r28 && !vc_blank_depth);
      for(a=0;a<0x4000;a++) CHECK(video[a]==before[vc_legacy_address(a)]);
      modes=mode_writes;vc_transfer(80,0xc000);
      for(i=0;i<1680;i++) CHECK(video[0xc000+i]==before[vc_legacy_address(80+i)]);
      for(i=0;i<1680;i++) video[80+i]=0;
      vc_transfer(0xc000,80);
      for(i=0;i<1680;i++) CHECK(video[80+i]==before[vc_legacy_address(80+i)]);
      for(a=0;a<80;a++) CHECK(video[a]==before[vc_legacy_address(a)]);
      for(a=1760;a<2000;a++) CHECK(video[a]==before[vc_legacy_address(a)]);
      CHECK(regs[28]==0x30 && iff_state==1 && mode_writes==modes);
      vc_shutdown();CHECK(regs[28]==0x20 && iff_state==1);CHECK(regs[10]==0x60 && regs[25]==0x47 && regs[26]==0xd0 && !r25_at_r28 && !vc_blank_depth);
      for(a=0;a<0x4000;a++) CHECK(video[vc_legacy_address(a)]==before[vc_legacy_address(a)]);
      vc_shutdown();CHECK(regs[28]==0x20);
    }

    /* Two physical slots: preserve the requested view, evict stale/LRU views,
     * and keep fonts, attributes and all non-chat rows unchanged. */
    { static unsigned char before[65536];unsigned char w;
      reset();regs[20]=8;regs[28]=0x20;vc_init();CHECK(vc_slots==2);
      memcpy(before,video,65536);
      memset(video+80,'A',1680);vc_save(1,2,21);
      memset(video+80,'B',1680);vc_save(2,1,21);
      CHECK(vc_valid[1] && vc_valid[2]);
      vc_transfer(vc_window_address(1),80);vc_touch(1);
      for(i=0;i<1680;i++) CHECK(video[80+i]=='A');
      vc_save(1,3,21);memset(video+80,'C',1680);vc_save(3,1,21);
      CHECK(vc_valid[1] && vc_valid[3] && !vc_valid[2]);
      vc_transfer(vc_window_address(1),80);
      for(i=0;i<1680;i++) CHECK(video[80+i]=='A');
      vc_valid[1]=0;vc_save(4,3,21);CHECK(vc_valid[3] && vc_valid[4]);
      for(w=0;w<8;w++) if(vc_valid[w]) CHECK(vc_slot[w]<2);
      CHECK(!memcmp(video+0x800,before+0x800,0x800));
      CHECK(!memcmp(video+0x2000,before+0x2000,0x2000));
      CHECK(!memcmp(video,before,80));CHECK(!memcmp(video+1760,before+1760,240));
      CHECK(regs[28]==0x20 && iff_state==1);
      regs[20]=9;vc_init();CHECK(!vc_enabled); /* nonstandard attributes */
    }

    /* Same linked algorithm as Z80: sparse windows, repeated physical wraps,
     * logical 31-bit rollover, clear/reuse and chronological query merging. */
    {unsigned char w;unsigned long p,previous;int expected;unsigned int n;
      reset();history_reset();history_next=HISTORY_MASK-2000;
      for(i=0;i<9000;i++) {snprintf(b,sizeof(b),"record %u",i);history_append(i%8,b);}
      CHECK(history_used==4096);
      for(w=0;w<8;w++) {
        p=history_head[w];expected=8999-((8999-w)%8);n=0;
        while(history_valid(p)) {history_get(p,b);CHECK(atoi(b+7)==expected);expected-=8;++n;p=history_prev(p);}
        CHECK(n==512);
      }
      history_forget(1);history_append(1,"new session");CHECK(history_prev(history_head[1])==HISTORY_NONE);
      history_merge(2,3);CHECK(history_head[2]==HISTORY_NONE);p=history_head[3];previous=0;n=0;
      while(history_valid(p)) {
        CHECK(history_age(p)>previous);previous=history_age(p);history_get(p,b);
        CHECK(atoi(b+7)%8==2 || atoi(b+7)%8==3);++n;p=history_prev(p);
      }
      CHECK(n==1024);
      history_append(2,"reused query");CHECK(history_prev(history_head[2])==HISTORY_NONE);
      history_forget(2);history_merge(2,3);CHECK(history_valid(history_head[3]));
      history_reset();history_append(0,"quiet window");p=history_head[0];
      for(i=0;i<4096;i++) history_append(1,"busy channel");
      CHECK(!history_valid(p) && history_head[0]==HISTORY_NONE);
    }

    reset();CHECK(word("cpm{128}!u@host",nick));CHECK(!word("CPM[128]x!u",nick));
    CHECK(validchannel("##test-123"));CHECK(!validchannel("#"));CHECK(!validchannel("#a:b"));CHECK(!validchannel("#a,b"));
    parse(":srv 001 somebody :welcome");CHECK(!welcomed);
    parse(":srv 001 CPM{128} :welcome");CHECK(welcomed);CHECK(!strcmp(wire,"JOIN #test\r\n"));
    parse(":srv 001 CPM{128} :duplicate");CHECK(!strcmp(wire,"JOIN #test\r\n"));
    parse(":CPM[128]x!u JOIN :#test");CHECK(!joined);
    parse(":CPM[128]!u JOIN :#wrong");CHECK(!joined);
    parse(":cpm{128}!u JOIN :#TEST");CHECK(joined);
    parse(":op!u KICK #test cpm{128} :bye");CHECK(!joined);
    parse(":cpm{128}!u JOIN #test");CHECK(joined);
    parse(":cpm{128}!u PART #test :bye");CHECK(!joined);
    reset();windows_init();
    {unsigned char extra=window_find("#second",1);windows[extra].want_join=1;
        parse(":srv 001 CPM[128] :welcome");
        CHECK(strstr(wire,"JOIN #test\r\n")!=NULL);CHECK(strstr(wire,"JOIN #second\r\n")!=NULL);
        wirelen=0;wire[0]=0;windows[extra].want_join=0;welcomed=0;
        parse(":srv 001 CPM[128] :reconnect");CHECK(!strstr(wire,"JOIN #second"));}
    /* joining...: from the welcome until every auto-join channel answered (JOIN or error), or 30 s. */
    reset();windows_init();
    {unsigned char extra=window_find("#second",1),f;char bar[81];windows[extra].want_join=1;
        parse(":srv 001 CPM[128] :welcome");CHECK(!strcmp(connection,"Joining..."));
        format_status(bar);CHECK(strstr(bar,"joining...")!=NULL);
        parse(":CPM[128]!u JOIN :#test");CHECK(!strcmp(connection,"Joining..."));
        parse(":srv 473 CPM[128] #second :Cannot join channel (+i)");CHECK(!strcmp(connection,"Online"));
        format_status(bar);CHECK(!strstr(bar,"joining") && !strstr(bar,"connect"));
        /* the server never answers: give up after 30 s */
        reset();windows_init();owned=1;running=1;fake_seconds=1000;
        parse(":srv 001 CPM[128] :welcome");CHECK(!strcmp(connection,"Joining..."));
        clock_due=1;fake_seconds=1029;now_s=0;heartbeat();CHECK(!strcmp(connection,"Joining..."));
        clock_due=1;fake_seconds=1031;now_s=0;heartbeat();CHECK(!strcmp(connection,"Online"));
        /* no channels to join: straight to Online */
        reset();windows_init();windows[1].want_join=0;parse(":srv 001 CPM[128] :welcome");CHECK(!strcmp(connection,"Online"));
        /* 470 forward (Libera ##chat -> ##chat-overflow): the window follows, traffic lands there */
        reset();windows_init();f=window_find("##chat",1);windows[f].want_join=1;
        parse(":srv 001 CPM[128] :welcome");
        parse(":srv 470 CPM[128] ##chat ##chat-overflow :Forwarding to another channel");
        CHECK(!strcmp(windows[f].name,"##chat-overflow") && !window_find("##chat",0));
        history_get(history_head[f],b);CHECK(strstr(b,"*** ##chat forwarded you to ##chat-overflow")!=NULL);
        CHECK(timestamps?b[2]==':':1);   /* timestamped like other server events */
        parse(":CPM[128]!u JOIN :##chat-overflow");CHECK(windows[f].joined);
        parse(":CPM[128]!u JOIN :#test");CHECK(!strcmp(connection,"Online"));
        parse(":bob!u@h PRIVMSG ##chat-overflow :hi there");history_get(history_head[f],b);CHECK(strstr(b,"<bob> hi there")!=NULL);
        history_get(history_head[0],b);CHECK(!strstr(b,"470") && !strstr(b,"hi there"));
        /* joined by the server to a channel without a window: it gets one */
        parse(":CPM[128]!u JOIN #surprise");f=window_find("#surprise",0);CHECK(f && windows[f].joined);
        parse(":bob!u@h PRIVMSG #surprise :boo");history_get(history_head[f],b);CHECK(strstr(b,"<bob> boo")!=NULL);}
    reset();partial=1;parse("PING :abc");CHECK(pinged);CHECK(!strcmp(wire,"PONG :abc\r\n"));
    reset();memcpy(b,"PING :",6);memset(b+6,'x',504);b[510]=0;parse(b);
    CHECK(wirelen==512);CHECK(!memcmp(wire,"PONG :",6));CHECK(wire[510]==13 && wire[511]==10);
    reset();for(i=0;i<500;i++){snprintf(b,sizeof(b),"ROW %03u",i);message(b);}
    CHECK(copies==479);CHECK(writes==500);CHECK(regs[18]==0x12 && regs[19]==0x34);
    CHECK(regs[24]==3 && regs[32]==9 && regs[33]==8);CHECK(iff_state==1);
    for(i=0;i<CHAT_ROWS;i++){snprintf(b,sizeof(b),"ROW %03u",479+i);CHECK(!memcmp(video+(i+CHAT_TOP)*80,b,strlen(b)));}
    for(i=0;i<80;i++)CHECK(video[i]==0xa5);
    for(i=22*80;i<25*80;i++)CHECK(video[i]==0xa5);
    iff_state=0;message("interrupts stay disabled");CHECK(!iff_state);
    reset();message("bad\033[2J\001\377");CHECK(!memcmp(video+80,"bad?[2J??",9));
    reset();strcpy(input,"unsent draft");inputlen=strlen(input);state("Online");
    CHECK(strstr(console,"[1:#test]")!=NULL);
    CHECK(strstr(console,"0:server")!=NULL);
    CHECK(strstr(console,"[Online]")==NULL);
    CHECK(strstr(console," @ ")==NULL);
    CHECK(strstr(console,endpoint)==NULL);
    CHECK(strstr(console,nick)!=NULL);
    CHECK(strstr(console,"> unsent draft")!=NULL);
    consolelen=0;console[0]=0;
    for(i=0;i<100;i++)message("Incoming message above fixed status and input");
    CHECK(!consolelen);CHECK(!strcmp(input,"unsent draft"));
    memset(nick,'n',23);nick[23]=0;memset(channel,'c',47);channel[0]='#';channel[47]=0;
    state("Registering...");CHECK(strstr(console,"connecting...")!=NULL && !strstr(console,"not connected"));
    CHECK(strstr(console,endpoint)==NULL || !*endpoint);
    { char guarded[83];unsigned int count,active;
      for(count=2;count<=8;count++) for(active=0;active<count;active++) {
        reset();windows_init();strcpy(connection,"Reconnecting");
        memset(nick,'n',23);nick[23]=0;
        for(i=0;i<count;i++) {windows[i].occupied=1;memset(windows[i].name,'a'+i,47);windows[i].name[47]=0;windows[i].unread=(i%2)+1;}
        active_window=active;guarded[0]='L';guarded[82]='R';format_status(guarded+1);
        CHECK(guarded[0]=='L' && guarded[82]=='R' && strlen(guarded+1)==80);
        for(i=0;i<count;i++) {snprintf(b,sizeof(b),"%u:",i);CHECK(strstr(guarded+1,b)!=NULL);}
        snprintf(b,sizeof(b),"[%u:",active);CHECK(strstr(guarded+1,b)!=NULL);
        CHECK(strchr(guarded+1,'~')!=NULL);
        view_offset=1;format_status(guarded+1);CHECK(strstr(guarded+1,"[go back: ESC]")==guarded+1);
        scroll_more=1;format_status(guarded+1);CHECK(strstr(guarded+1,"[new below: ESC]")==guarded+1);
        CHECK(guarded[0]=='L' && guarded[82]=='R' && strlen(guarded+1)==80);
      }
    }
    /* 8 windows, mostly short names: unused width goes to the long ones, nothing is cut needlessly. */
    {static const char *const names[8]={"server","#c64","#cpm","#z80","al","bo","#c128","#geos"};char bar[81];
      reset();windows_init();strcpy(connection,"Disconnected");
      for(i=0;i<8;i++){windows[i].occupied=1;strcpy(windows[i].name,names[i]);}
      windows[6].unread=2;active_window=0;format_status(bar);
      CHECK(strlen(bar)==80 && strstr(bar,"[0:server] ")!=NULL && strstr(bar," 6:#c128! 7:#geos")!=NULL && !strchr(bar,'~'));}
    reset();windows_init();for(i=0;i<50;i++)message("older line");page_history(-1);
    {char bar[81];format_status(bar);CHECK(strstr(bar,"[go back: ESC]")!=NULL);
      message("new while viewing history");format_status(bar);CHECK(strstr(bar,"[new below: ESC]")!=NULL);
      page_history(0);CHECK(!scroll_more && !view_offset);}
    reset();testmode=1;parse(":srv 001 CPM[128] :hi");parse(":CPM[128]!u JOIN :#test");
    CHECK(test_sent);parse(":x!u PRIVMSG #wrong :ZCHAT-TEST-DONE");CHECK(!test_done);
    parse(":x!u PRIVMSG #test :ZCHAT-TEST-DONE extra");CHECK(!test_done);
    parse(":x!u PRIVMSG #test :ZCHAT-TEST-DONE");CHECK(test_done && running);
    parse(":srv PONG srv :cpmirc-selftest");CHECK(ponged && !running);CHECK(strstr(wire,"QUIT :CP/M self-test complete\r\n"));
    reset();parse(":srv 433 * CPM[128] :taken");CHECK(running && !joined && !strcmp(nick,"CPM[128]_"));
    CHECK(!strcmp(wire,"NICK CPM[128]_\r\n"));
    parse(":srv 433 * rejected :taken");CHECK(running && !strcmp(nick,"CPM[128]2"));
    parse(":srv 433 * rejected :taken");CHECK(running && !strcmp(nick,"CPM[128]3"));
    CHECK(nick_fallbacks==3);parse(":srv 433 * rejected :taken");CHECK(!running && fatal_error);
    reset();memset(nick,'n',23);nick[23]=0;parse(":srv 433 * rejected :taken");
    CHECK(running && strlen(nick)==23 && nick[22]=='_');
    parse(":srv 433 * rejected :taken");CHECK(running && strlen(nick)==23 && nick[22]=='2');
    parse(":srv 433 * rejected :taken");CHECK(running && strlen(nick)==23 && nick[22]=='3');
    parse(":srv 433 * rejected :taken");CHECK(!running && fatal_error);
    reset();strcpy(nick,"x");parse(":srv 433 * x :taken");CHECK(!strcmp(nick,"x_"));
    parse(":srv 433 * x_ :taken");CHECK(!strcmp(nick,"x2"));
    parse(":srv 433 * x2 :taken");CHECK(!strcmp(nick,"x3"));
    reset();parse(":srv 432 * bad :invalid");CHECK(!running && fatal_error);
    reset();testmode=1;parse(":srv 473 CPM[128] #test :invite only");CHECK(!running);
    for(i=1;i<=64;i++) {
        reset();snprintf(b,sizeof(b),"PING :fragment-%u\r\n",i);snprintf(expected,sizeof(expected),"PONG :fragment-%u\r\n",i);
        feed(b,strlen(b),i);CHECK(!strcmp(wire,expected));CHECK(linelen==0);
    }
    reset();memset(b,'x',511);strcpy(b+511,"\r\nPING :after-oversize\r\n");feed(b,strlen(b),1);
    CHECK(!strcmp(wire,"PONG :after-oversize\r\n"));CHECK(!dropping);
    reset();memcpy(b,"PING :bad\0ignored\r\nPING :valid\r\n",32);feed(b,32,3);
    CHECK(!strcmp(wire,"PONG :valid\r\n"));
    reset();feed("\r\n\n",3,1);CHECK(used==0);
    reset();force_eof=1;receive();CHECK(!running && !owned && peer_closed);
    reset();idle_error=104;receive();CHECK(!running && owned);
    reset();receive();CHECK(running && owned);
    reset();feed(":s ERROR :bye\r\nPING :must-not-answer\r\n",39,64);CHECK(!running && !wirelen);
    reset();joined=1;
    for(i=0;i<130;i++){key='x';keyboard();}CHECK(inputlen==120);
    for(i=0;i<125;i++){key=8;keyboard();}CHECK(!inputlen && !*input);
    key='o';keyboard();key='k';keyboard();key=13;keyboard();CHECK(!strcmp(wire,"PRIVMSG #test :ok\r\n"));
    reset();key='x';keyboard();key=13;keyboard();CHECK(!wirelen);
    /* Exercise the real command dispatcher, including trailing parameters. */
    {
        const char *commands[]={"/part gone fishing","/msg alice hello there","/notice bob heads up",
            "/me waves hello","/nick NEWNAME","/topic a longer topic","/topic","/names",
            "/whois alice","/away out for lunch","/away","/raw PING :manual","/quote PING :alias"};
        const char *sent[]={"PART #test :gone fishing","PRIVMSG alice :hello there","NOTICE bob :heads up",
            "PRIVMSG #test :\001ACTION waves hello\001","NICK NEWNAME","TOPIC #test :a longer topic",
            "TOPIC #test","NAMES #test","WHOIS alice","AWAY :out for lunch","AWAY","PING :manual","PING :alias"};
        for(i=0;i<sizeof(commands)/sizeof(commands[0]);i++) {
            reset();joined=1;strcpy(b,commands[i]);command_input(b);
            snprintf(expected,sizeof(expected),"%s\r\n",sent[i]);CHECK(!strcmp(wire,expected));
        }
        reset();strcpy(b,"/help");command_input(b);CHECK(!wirelen);CHECK(used>=4);
        {static const struct {unsigned long t;const char *want;} times[]={
            {47109,"Time 1:05:09 PM;"},{5,"Time 12:00:05 AM;"},{43200,"Time 12:00:00 PM;"},{86399,"Time 11:59:59 PM;"}};
         for(i=0;i<4;i++) {
            reset();fake_seconds=times[i].t;strcpy(b,"/status");command_input(b);
            /* /status: blank, time, storage, window switches, blank (newest). */
            {unsigned long q=history_head[active_window];
             history_get(q,b);CHECK(!*b);q=history_prev(q);
             history_get(q,b);CHECK(!strncmp(b,"Window switches: ",17) && strstr(b,"instant from the VDC cache"));q=history_prev(q);
             history_get(q,b);CHECK(!strncmp(b,"History: ",9) && strstr(b,"VDC screen cache"));q=history_prev(q);
             history_get(q,b);CHECK(!strncmp(b,times[i].want,strlen(times[i].want)));q=history_prev(q);
             history_get(q,b);CHECK(!*b);}}}
        /* With the Ultimate's clock, /status shows its time (as the title bar), not CP/M's. */
        reset();fake_seconds=85068UL;rtc_valid=1;rtc_seconds=17UL*3600+29*60;rtc_sample=85000UL;last_receive=85065UL;
        strcpy(b,"/status");command_input(b);
        history_get(history_prev(history_prev(history_prev(history_head[active_window]))),b);
        CHECK(!strncmp(b,"Time 5:30:08 PM; last server data 3 s ago;",42));
        rtc_valid=0;
        reset();strcpy(b,"/msg alice");command_input(b);CHECK(!wirelen);
        reset();strcpy(b,"/nick bad name");command_input(b);CHECK(!wirelen);
        reset();parse(":someone!u NICK :OTHER");CHECK(!strcmp(nick,"CPM[128]"));
        parse(":CPM[128]!u NICK :NEWNAME");CHECK(!strcmp(nick,"NEWNAME"));
        strcpy(b,"/quit finished testing");command_input(b);CHECK(!running);
        CHECK(!strcmp(wire,"QUIT :finished testing\r\n"));
    }
    reset();windows_init();windows[1].joined=joined=1;
    strcpy(b,"/join #second");command_input(b);
    CHECK(active_window==2);CHECK(!strcmp(channel,"#second"));CHECK(!joined);
    parse(":CPM[128]!u JOIN :#second");CHECK(joined && windows[2].joined);
    parse(":alice!u PRIVMSG #test :first-window-only");CHECK(windows[1].unread);
    CHECK(strstr(rows[(rownext+CHAT_ROWS-1)%CHAT_ROWS],"first-window-only")==NULL);
    strcpy(b,"/win 1");command_input(b);CHECK(joined && active_window==1);
    CHECK(!windows[1].unread);CHECK(strstr(rows[(rownext+CHAT_ROWS-1)%CHAT_ROWS],"first-window-only")!=NULL);
    parse(":CPM[128]!u PART #second :bye");CHECK(!windows[2].joined);CHECK(joined);
    parse(":alice!u PRIVMSG CPM[128] :private hello");
    CHECK(window_find("alice",0)==3 && windows[3].unread);
    window_switch(3);CHECK(joined);
    strcpy(b,"direct query reply");command_input(b);
    CHECK(strstr(wire,"PRIVMSG alice :direct query reply\r\n")!=NULL);
    strcpy(b,"/query alice reply text");command_input(b);
    CHECK(active_window==3 && joined);CHECK(strstr(wire,"PRIVMSG alice :reply text\r\n")!=NULL);
    strcpy(b,"/close");command_input(b);CHECK(active_window==0 && !windows[3].occupied);
    strcpy(b,"/query bob");command_input(b);CHECK(active_window==3);
    for(i=0;i<used;i++) CHECK(strstr(rows[i],"private hello")==NULL);
    CHECK(window_find("c",1)==4);CHECK(window_find("d",1)==5);
    CHECK(window_find("e",1)==6);CHECK(window_find("f",1)==7);CHECK(window_find("full",1)==0);
    for(i=0;i<300;i++) {snprintf(b,sizeof(b),"pool-wrap %u",i);window_message(1,b);}
    window_switch(1);CHECK(history_used>=300 && history_used<=HISTORY_LINES);
    CHECK(strstr(rows[(rownext+CHAT_ROWS-1)%CHAT_ROWS],"pool-wrap 299")!=NULL);
    reset();windows_init();
    for(i=0;i<80;i++) {snprintf(b,sizeof(b),"SCROLLBACK %03u",i);message(b);}
    page_history(-1);CHECK(view_offset==20);CHECK(strstr(rows[(rownext+20)%21],"059")!=NULL);
    message("new while scrolled");CHECK(view_offset==21);
    CHECK(strstr(rows[(rownext+20)%21],"059")!=NULL);
    page_history(0);CHECK(!view_offset);CHECK(strstr(rows[(rownext+20)%21],"new while scrolled")!=NULL);
    key='z';window_redraw();CHECK(pending_get!=pending_put);keyboard();CHECK(!strcmp(input,"z"));
    reset();joined=1;strcpy(input,"first input");inputlen=strlen(input);key=13;keyboard();
    strcpy(input,"draft");inputlen=5;key=16;keyboard();CHECK(!strcmp(input,"first input"));
    key=14;keyboard();CHECK(!strcmp(input,"draft"));
    reset();parse(":alice!u PRIVMSG #test :hello channel");
    CHECK(strstr(rows[0],"<alice> hello channel")!=NULL);
    parse(":alice!u PRIVMSG #test :\001ACTION waves\001");CHECK(strstr(rows[1],"* alice waves")!=NULL);
    parse(":alice!u PRIVMSG CPM[128] :\001VERSION\001");
    CHECK(!strcmp(wire,"NOTICE alice :\001VERSION ZChat 128 1.0 (C128 CP/M Z80)\001\r\n"));
    reset();rtc_seconds=86340;fake_seconds=120;parse(":alice!u PRIVMSG CPM[128] :\001TIME\001");
    CHECK(!strcmp(wire,"NOTICE alice :\001TIME 00:01\001\r\n"));
    reset();rtc_valid=0;parse(":alice!u PRIVMSG CPM[128] :\001TIME\001");
    CHECK(!strcmp(wire,"NOTICE alice :\001TIME unavailable\001\r\n"));
    reset();parse(":alice!u NOTICE CPM[128] :\001TIME\001");CHECK(!wirelen);
    reset();parse(":alice!u PRIVMSG #test :\001TIME\001");CHECK(!wirelen);
    reset();parse(":alice!u PRIVMSG CPM[128] :\001CLIENTINFO\001");CHECK(strstr(wire,"PING TIME VERSION")!=NULL);
    reset();parse(":alice!u PRIVMSG #test :\001VERSION\001");CHECK(!wirelen);
    parse(":alice!u NOTICE CPM[128] :\001PING 123\001");CHECK(!wirelen);
    reset();parse(":alice!u PRIVMSG CPM[128] :\001PING 123\001");
    CHECK(!strcmp(wire,"NOTICE alice :\001PING 123\001\r\n"));
    /* CTCP requests are answered without opening a query window. */
    CHECK(!window_find("alice",0));parse(":alice!u PRIVMSG CPM[128] :real message");CHECK(window_find("alice",0)!=0);
    parse(":alice!u NICK :bob");CHECK(window_find("bob",0)!=0);CHECK(!window_find("alice",0));
    reset();
    parse(":alice!u PRIVMSG CPM[128] :alice history");parse(":bob!u PRIVMSG CPM[128] :bob history");
    {unsigned char old=window_find("alice",0),dest=window_find("bob",0);window_switch(old);
        parse(":alice!u NICK :bob");CHECK(!windows[old].occupied);CHECK(active_window==dest);
        CHECK(window_find("bob",0)==dest);CHECK(!window_find("alice",0));CHECK(joined);
        CHECK(strstr(rows[0],"alice history")!=NULL);CHECK(strstr(rows[1],"bob history")!=NULL);
        parse(":bob!u PRIVMSG CPM[128] :merged reply");CHECK(strstr(rows[3],"merged reply")!=NULL);}
    reset();welcomed=1;parse(":s 433 CPM[128] NEW :taken");CHECK(running);
    reset();welcomed=1;fake_seconds=KEEPALIVE_SECONDS;heartbeat();
    CHECK(keepalive_pending && running);CHECK(!strcmp(wire,"PING :cpmirc-keepalive\r\n"));
    fake_seconds+=KEEPALIVE_GRACE-1;heartbeat();CHECK(running);
    parse(":s PONG s :cpmirc-keepalive");CHECK(!keepalive_pending);
    fake_seconds+=KEEPALIVE_SECONDS;heartbeat();CHECK(keepalive_pending);
    fake_seconds+=KEEPALIVE_GRACE;heartbeat();CHECK(!running);
    reset();windows_init();windows[1].joined=1;joined=1;
    {unsigned char other=window_find("#other",1);windows[other].want_join=1;
        parse(":s 473 CPM[128] #other :invite only");
        CHECK(joined && windows[1].joined);CHECK(!windows[other].want_join);
        parse(":s 473 CPM[128] #test :invite only");CHECK(!joined && !windows[1].joined);}
    /* Status bar follows the connection, not the active window's channel:
     * welcome -> online even while the server window is active (0.14 bug). */
    {char bar[81];reset();windows_init();owned=1;welcomed=0;window_switch(0);
      parse(":srv 001 CPM[128] :Welcome");format_status(bar);CHECK(!strstr(bar,"not connected"));
      parse(":CPM[128]!u@h JOIN #test");format_status(bar);CHECK(!strstr(bar,"not connected"));
      window_switch(1);parse(":CPM[128]!u@h PART #test");format_status(bar);CHECK(!strstr(bar,"not connected"));
      parse(":op!u@h KICK #test CPM[128] :bye");format_status(bar);CHECK(!strstr(bar,"not connected"));
      parse(":s 473 CPM[128] #test :invite only");format_status(bar);CHECK(!strstr(bar,"not connected"));
      owned=0;state("Disconnected");format_status(bar);CHECK(strstr(bar,"not connected")!=NULL);}
    reset();registered_at=86380;fake_seconds=71;heartbeat();CHECK(!running);
    CHECK(elapsed(5,86395)==10);
    reset();CHECK(validnick("CPM[128]"));CHECK(!validnick("1bad"));CHECK(!validnick("bad:name"));
    CHECK(!validnick("bad,name"));CHECK(mentions_nick("hi cpm{128}!"));CHECK(!mentions_nick("CPM[128]extra"));
    windows_init();window_switch(0);parse(":a!u PRIVMSG #test :hey CPM[128]");CHECK(windows[1].unread==2);
    reset();key='a';keyboard();key='c';keyboard();key=2;keyboard();key='b';keyboard();CHECK(!strcmp(input,"abc"));
    /* ^G deletes under the cursor; CONTROL+top arrows are start/end of line. */
    key=7;keyboard();CHECK(!strcmp(input,"ab"));key=0x8d;keyboard();CHECK(input_cursor==0);
    key=7;keyboard();CHECK(!strcmp(input,"b"));
    key=0x8e;keyboard();CHECK(input_cursor==1);key=8;keyboard();CHECK(!*input && !inputlen);
    /* Physical arrow keys (Commodore CP/M key table): CRSR ^F right, shift-CRSR ^A
     * left; top arrows ^S left, ^D right, ^E previous input, ^X next input. */
    reset();key='x';keyboard();key='y';keyboard();key='z';keyboard();CHECK(input_cursor==3);
    key=1;keyboard();CHECK(input_cursor==2);key=0x13;keyboard();CHECK(input_cursor==1);
    key=6;keyboard();CHECK(input_cursor==2);key=4;keyboard();CHECK(input_cursor==3 && !strcmp(input,"xyz"));
    key=4;keyboard();CHECK(input_cursor==3);key=0x13;keyboard();key=0x13;keyboard();key=0x13;keyboard();key=0x13;keyboard();
    CHECK(input_cursor==0);key='w';keyboard();CHECK(!strcmp(input,"wxyz") && input_cursor==1);
    owned=0;key=13;keyboard();CHECK(!*input);
    key='q';keyboard();key=5;keyboard();CHECK(!strcmp(input,"wxyz"));key=0x18;keyboard();CHECK(!strcmp(input,"q"));
    reset();for(i=0;i<120;i++){key='x';keyboard();}key=0x8d;keyboard();
    CHECK(input_cursor==0 && inputlen==120);key=21;keyboard();CHECK(!*input && !inputlen);
    reset();windows_init();windows[4].occupied=windows[6].occupied=1;
    strcpy(windows[4].name,"#four");strcpy(windows[6].name,"#six");
    strcpy(input,"unsent draft");inputlen=input_cursor=strlen(input);
    key=0x86;keyboard();CHECK(active_window==4);
    key=0x86;keyboard();CHECK(active_window==6);
    key=0x86;keyboard();CHECK(active_window==0);
    key=0x84;keyboard();CHECK(active_window==6);
    CHECK(!*input && input_cursor==0);
    window_switch(1);CHECK(!strcmp(input,"unsent draft") && input_cursor==12);
    window_switch(1);for(i=0;i<60;i++)message("scroll key test");
    key=0x80;keyboard();CHECK(view_offset==20);
    key=0x80;keyboard();CHECK(view_offset==39);
    key=0x82;keyboard();CHECK(view_offset==20);   /* F3 returns to the page F1 left */
    key=27;keyboard();CHECK(!view_offset);
    CHECK(!strcmp(input,"unsent draft") && !wirelen);
    reset();windows_init();capture_profile();
    CHECK(!strcmp(config_fields[2],nick) && !strcmp(config_fields[3],"#test"));
    CHECK(validhost("irc.libera.chat"));CHECK(validhost("192.0.2.10"));
    CHECK(!validhost("bad host"));CHECK(!validhost("bad:host"));CHECK(!validhost("a..b"));
    CHECK(!validhost("-bad"));CHECK(!validhost("bad."));
    {unsigned int p=42;CHECK(validport("65535",&p) && p==65535);
        CHECK(!validport("65536",&p) && p==65535);CHECK(!validport("0",&p));CHECK(!validport("-1",&p));CHECK(!validport("+1",&p));}
    strcpy(b,"/set server irc.libera.chat");command_input(b);
    CHECK(!strcmp(server_host,"irc.libera.chat") && !wirelen && owned);
    CHECK(!strcmp(endpoint,"192.0.2.10:6667"));
    strcpy(b,"/set port 6799");command_input(b);CHECK(server_port==6799 && !wirelen);
    strcpy(b,"/set nick NewNick");command_input(b);CHECK(!strcmp(config_fields[2],"NewNick"));CHECK(!strcmp(nick,"CPM[128]"));
    strcpy(b,"/set channels #one,#two");command_input(b);CHECK(config_count==1 && !strcmp(config_channels[0],"#two"));
    strcpy(b,"/set channels #bad,");command_input(b);CHECK(config_count==1 && !strcmp(config_fields[3],"#one"));
    strcpy(b,"/set port 65536");command_input(b);CHECK(server_port==6799);
    strcpy(b,"/set server bad;host");command_input(b);CHECK(!strcmp(server_host,"irc.libera.chat"));
    strcpy(b,"/set channels #one,#ONE");command_input(b);CHECK(config_count==1);
    strcpy(b,"/connect 127.0.0.1 6790 extra");command_input(b);CHECK(!connect_requested && owned);
    strcpy(b,"/connect 127.0.0.1 6790");command_input(b);CHECK(connect_requested && !running && owned && !strcmp(wire,"QUIT :Changing connection\r\n"));
    CHECK(!strcmp(server_host,"127.0.0.1") && server_port==6790);
    owned=0;apply_profile();CHECK(!strcmp(nick,"NewNick") && !strcmp(active_host,"127.0.0.1"));
    CHECK(active_port==6790 && windows[2].want_join && !strcmp(windows[2].name,"#two"));
    CHECK(!profile_dirty && !history_used);
    reset();windows_init();
    CHECK(set_channels("#a,#b,#c,#d,#e,#f,#g"));CHECK(config_count==6);
    CHECK(!set_channels("#a,#b,#c,#d,#e,#f,#g,#h"));CHECK(config_count==6);
    CHECK(!set_channels("#a,,#b"));CHECK(!set_channels("#a,not-channel"));
    reset();owned=0;strcpy(b,"/nick Offline");command_input(b);CHECK(!strcmp(nick,"Offline") && !wirelen);
    strcpy(b,"/disconnect");command_input(b);CHECK(disconnect_requested && !running && !wirelen);
    strcpy(b,"/quit");command_input(b);CHECK(user_quit && !wirelen);
    reset();windows_init();message("CHAT-BEFORE-HELP");
    {unsigned int before=history_used;
     view_offset=5;scroll_more=1;vc_valid[1]=1;
     strcpy(b,"/help");command_input(b);
     CHECK(history_used==before+21);              /* help is stored like any other output */
     CHECK(!view_offset && !scroll_more && !vc_valid[1]);
     CHECK(used==CHAT_ROWS);                       /* fills the chat area: no old line above it */
     {char *v=(char *)video,*c=strstr(v+CHAT_TOP*80,"CHANNELS AND PEOPLE");
      CHECK(c && (c-v)%80==39);}                     /* the right-hand column starts at column 39 */
     CHECK(!strncmp((char *)video+CHAT_TOP*80,"SERVER AND SETTINGS",19));   /* the first heading is the top chat row */
     {unsigned int r;for(r=CHAT_TOP;r<CHAT_TOP+CHAT_ROWS;r++) CHECK(!strstr(vrow(r),"ZChat 128 help"));}   /* no title: the title bar says ZChat 128 */
     CHECK(strstr((char *)video+CHAT_TOP*80,"/me action       * you do something")!=NULL);
     CHECK(strstr((char *)video+CHAT_TOP*80,"/away [text]     set or clear away")!=NULL);
     CHECK(strstr((char *)video+CHAT_TOP*80,"/save [NAME]     write the profile")!=NULL);
     CHECK(strstr((char *)video+CHAT_TOP*80,"/set color NAME  cyan/green/amber/gray /nick NAME")!=NULL);
     CHECK(strstr((char *)video+CHAT_TOP*80,"/set server      IRC server host       /query nick")!=NULL);
     CHECK(strstr((char *)video+CHAT_TOP*80,"/names           who is in the channel")!=NULL);
     history_get(history_head[1],b);CHECK(!strncmp(b,"/clear           clear this window     /quit [reason]",53));
     page_history(0);CHECK(used==CHAT_ROWS && strstr((char *)video+CHAT_TOP*80,"SERVER AND SETTINGS")!=NULL);
     message("CHAT-AFTER-HELP");CHECK(history_used==before+22);
     history_get(history_head[1],b);CHECK(!strcmp(b,"CHAT-AFTER-HELP"));}
    {FILE *f=fopen("ZCLINE.TMP","w");char field[64];CHECK(f!=NULL);
        memset(b,'a',63);b[63]=0;fprintf(f,"%s\nnext\n",b);fclose(f);CHECK(cfg_open("ZCLINE.TMP"));
        CHECK(config_line(field,64)==1 && strlen(field)==63);
        CHECK(config_line(field,64)==1 && !strcmp(field,"next"));CHECK(config_line(field,64)==0);cfg_end();
        f=fopen("ZCLINE.TMP","w");CHECK(f!=NULL);memset(b,'b',64);b[64]=0;fprintf(f,"%s\n",b);fclose(f);
        CHECK(cfg_open("ZCLINE.TMP"));CHECK(config_line(field,64)==-1);cfg_end();
        f=fopen("ZCLINE.TMP","w");CHECK(f!=NULL);memset(b,'c',47);b[47]=0;fprintf(f,"%s\r\nnext",b);fclose(f);
        CHECK(cfg_open("ZCLINE.TMP"));CHECK(config_line(field,48)==1 && strlen(field)==47);
        CHECK(config_line(field,64)==1 && !strcmp(field,"next"));cfg_end();remove("ZCLINE.TMP");}
    /* Unread-first direction, draft/cursor isolation, and Enter must not
     * save a /win command as the outgoing window's draft. */
    reset();windows_init();window_find("#two",1);window_find("#three",1);
    windows[3].unread=2;key=0x87;keyboard();CHECK(active_window==3 && !windows[3].unread);   /* SHIFT+F7 */
    key=0x84;keyboard();CHECK(active_window==2);
    windows[0].unread=1;key=0x85;keyboard();CHECK(active_window==0);   /* SHIFT+F5 */
    windows[3].unread=1;key=0x86;keyboard();CHECK(active_window==1 && windows[3].unread);   /* F7: adjacent */
    window_switch(1);strcpy(input,"draft one");inputlen=9;input_cursor=3;
    window_switch(2);CHECK(!*input);strcpy(input,"draft two");inputlen=input_cursor=9;
    window_switch(1);CHECK(!strcmp(input,"draft one") && input_cursor==3);
    window_switch(2);CHECK(!strcmp(input,"draft two") && input_cursor==9);
    strcpy(input,"/win 1");inputlen=input_cursor=6;key=13;keyboard();
    CHECK(active_window==1 && !strcmp(input,"draft one"));
    window_switch(2);CHECK(!*input);
    /* One timestamp at message creation, retained across redraw/time changes. */
    reset();windows_init();fake_seconds=23*3600+59*60;rtc_sync();CHECK(rtc_valid);
    CHECK(rtc_seconds==fake_seconds && rtc_sample==fake_seconds);
    parse(":alice!u PRIVMSG #test :hello");history_get(history_head[1],b);
    CHECK(!strcmp(b,"23:59 <alice> hello"));fake_seconds=60;window_redraw();
    history_get(history_head[1],b);CHECK(!strcmp(b,"23:59 <alice> hello"));
    strcpy(b,"/set timestamps off");command_input(b);CHECK(!timestamps);
    parse(":alice!u PRIVMSG #test :plain");history_get(history_head[1],b);CHECK(!strcmp(b,"<alice> plain"));
    strcpy(b,"/set timestamps on");command_input(b);CHECK(timestamps);
    parse(":alice!u PRIVMSG #test :midnight");history_get(history_head[1],b);CHECK(!strncmp(b,"00:01 ",6));
    reset();windows_init();window_switch(0);parse(":alice!u PRIVMSG #test :CPM[128] hello");
    CHECK(windows[1].unread==2 && active_window==0 && strchr(console,7)!=NULL);
    consolelen=0;console[0]=0;parse(":alice!u PRIVMSG #test :CPM[128]extra");CHECK(strchr(console,7)==NULL);
    window_switch(1);consolelen=0;console[0]=0;parse(":alice!u PRIVMSG #test :hi CPM{128}");CHECK(strchr(console,7)!=NULL);
    consolelen=0;console[0]=0;parse(":alice!u NOTICE #test :CPM[128]");CHECK(strchr(console,7)==NULL);
    CHECK(!rtc_decode((unsigned char *)"2026/11/28 24:00:00",19));
    CHECK(!rtc_decode((unsigned char *)"2026/11/28 12:99:00",19));
    CHECK(!rtc_decode((unsigned char *)"bad",3));
    rtc_valid=0;chat_message(1,"clock unknown");history_get(history_head[1],b);CHECK(!strcmp(b,"--:-- clock unknown"));
    rtc_valid=rtc_decode((unsigned char *)"2026/11/28 23:59:59",19);CHECK(rtc_valid);
    fake_seconds=1;rtc_sample=86399;chat_message(1,"rollover");history_get(history_head[1],b);CHECK(!strcmp(b,"00:00 rollover"));
    /* Word wrap at spaces, continuation rows indented under the text
     * ("00:00 <alice> " = 14 columns); every word arrives whole and in order. */
    {   char msg[400],r[4][81],*q;unsigned long p;int k,n=0,row;
        strcpy(msg,":alice!u PRIVMSG #test :");
        for(k=0;k<30;k++) {snprintf(b,sizeof(b),"word%02u ",k);strcat(msg,b);}
        msg[strlen(msg)-1]=0;parse(msg);
        for(k=0,p=history_head[1];k<4;k++) {history_get(p,r[k]);p=history_prev(p);}
        CHECK(!strncmp(r[3],"00:00 <alice> word00 ",21));
        for(row=3;row>=0;row--) {
            CHECK(strlen(r[row])<=79 && r[row][strlen(r[row])-1]!=' ');
            if(row<3) CHECK(!strncmp(r[row],"              word",18));
            for(q=strtok(r[row]+14," ");q;q=strtok(0," ")) {snprintf(b,sizeof(b),"word%02u",n++);CHECK(!strcmp(q,b));}
        }
        CHECK(n==30);
        /* A word longer than a row is cut at the edge, as before. */
        strcpy(msg,":alice!u PRIVMSG #test :");for(k=0;k<100;k++) strcat(msg,"x");strcat(msg," tail");parse(msg);
        history_get(history_head[1],r[0]);history_get(history_prev(history_head[1]),r[1]);
        CHECK(strlen(r[1])==79 && !strncmp(r[1]+14,"xxxxx",5));
        CHECK(!strncmp(r[0],"              xxxxx",19) && strlen(r[0])==14+35+5 && !strcmp(r[0]+49," tail"));
        /* A long nick: the indent stops at column 20. */
        strcpy(msg,":averyveryverylongnick!u PRIVMSG #test :");for(k=0;k<12;k++) strcat(msg,"abcdefg ");parse(msg);
        history_get(history_head[1],r[0]);CHECK(!strncmp(r[0],"                    abcdefg",27));
    }
    /* A private message counts as a mention: ! in the status bar and a beep. */
    reset();windows_init();window_switch(0);consolelen=0;console[0]=0;
    parse(":alice!u PRIVMSG CPM[128] :private hello");
    CHECK(windows[window_find("alice",0)].unread==2 && strchr(console,7)!=NULL);
    consolelen=0;console[0]=0;parse(":bob!u NOTICE CPM[128] :private notice");CHECK(strchr(console,7)==NULL);
    consolelen=0;console[0]=0;parse(":bob!u PRIVMSG CPM[128] :\001VERSION\001");CHECK(strchr(console,7)==NULL);
    /* Completion fed by NAMES/activity, RFC casefold, cycling, safe eviction. */
    reset();windows_init();parse(":srv 353 CPM[128] = #test :@Alice +Alfred Bob CPM[128]");
    strcpy(input,"al");inputlen=input_cursor=2;key=9;keyboard();CHECK(!strcmp(input,"Alice: "));
    key=9;keyboard();CHECK(!strcmp(input,"Alfred: "));key=9;keyboard();CHECK(!strcmp(input,"Alice: "));
    key=21;keyboard();strcpy(input,"hey bo");inputlen=input_cursor=6;key=9;keyboard();CHECK(!strcmp(input,"hey Bob "));
    parse(":Alice!u NICK :Alicia");CHECK(!strstr(nick_pool,"Alice"));
    key=21;keyboard();strcpy(input,"ALI");inputlen=input_cursor=3;key=9;keyboard();CHECK(!strcmp(input,"Alicia: "));
    key=21;keyboard();strcpy(input,"nothing");inputlen=7;input_cursor=2;key=9;keyboard();CHECK(!strcmp(input,"nothing"));
    j=nick_pool_used;pool_add("bad\033nick",1);CHECK(nick_pool_used==j);
    for(i=0;i<200;i++){snprintf(b,sizeof(b),"Nick%03u",i);pool_add(b,1);CHECK(nick_pool_used<NICK_POOL_SIZE);}
    CHECK(strstr(nick_pool,"Nick199")!=NULL);CHECK(!strcmp(nick_pool,"Nick199"));
    /* Old configuration default, new preference round-trip and all 7 channels. */
    reset();windows_init();capture_profile();timestamps=0;
    CHECK(set_channels("#a,#b,#c,#d,#e,#f,#g"));save_config();timestamps=1;config_count=0;
    CHECK(load_config() && !timestamps && config_count==6);
    {FILE *f=fopen("ZCHAT.CFG","w");CHECK(f!=NULL);fputs("127.0.0.1\n6667\nCPM128\n#old\n",f);fclose(f);}
    CHECK(load_config() && timestamps && !config_count);
    CHECK(!rename("ZCHAT.CFG","CPMIRC.CFG"));
    CHECK(load_config() && timestamps && !strcmp(config_fields[3],"#old"));
    save_config();CHECK(load_config());
    remove("CPMIRC.CFG");remove("ZCHAT.BAK");CHECK(!rename("ZCHAT.CFG","ZCHAT.BAK"));
    CHECK(load_config() && !strcmp(config_fields[3],"#old")); /* backup recovery */
    remove("ZCHAT.BAK");remove("ZCHAT.NEW");
    /* CP/M's colors: background from R26, text from the attribute of the last character before the
     * cursor; restored through the inverse of the ROM table (yellow RGBI D = color 7, blue 2 = color 6). */
    reset();regs[12]=regs[13]=0;regs[20]=0x08;regs[21]=0;regs[14]=0;regs[15]=0xa0;regs[26]=0x02;
     video[0x9f]=' ';video[0x9e]='T';video[0x89e]=0x8d;colors_save();
     consolelen=0;console[0]=0;colors_restore();CHECK(strstr(console,"\033\033\033'\033\033\0336")!=NULL);
     CHECK(regs[18]==0x12 && regs[19]==0x34);   /* the BIOS's update pointer is left alone */
    /* Color schemes: escape codes per scheme, stepping, bad names, config. */
    /* ESC ESC ESC $20+n / $30+n: the ROM's fixed 40-column color table (cyan 3, light green 13, yellow 7,
     * light gray 15 on black 0). */
    {static const char *esc[]={"\033\033\033#\033\033\0330","\033\033\033-\033\033\0330",
        "\033\033\033'\033\033\0330","\033\033\033/\033\033\0330"};
     reset();windows_init();scheme=0;
     for(i=1;i<=4;i++) {consolelen=0;console[0]=0;strcpy(b,"/set color");command_input(b);
        CHECK(scheme==i%4);CHECK(strstr(console,esc[i%4])!=NULL);CHECK(!wirelen);
        history_get(history_head[active_window],b);CHECK(!strncmp(b,"Color: ",7));}
     strcpy(b,"/set color AMBER");command_input(b);CHECK(scheme==2);
     strcpy(b,"/set colour green");command_input(b);CHECK(scheme==1);
     strcpy(b,"/set color grey");command_input(b);CHECK(scheme==3);   /* British spelling accepted, shown as gray */
     history_get(history_head[active_window],b);CHECK(!strncmp(b,"Color: gray (",13));
     strcpy(b,"/set color green");command_input(b);CHECK(scheme==1);
     strcpy(b,"/set color purple");command_input(b);CHECK(scheme==1);
     history_get(history_head[active_window],b);CHECK(!strncmp(b,"Usage: /set color ",18));
     strcpy(b,"/set colors amber");command_input(b);CHECK(scheme==1);   /* one color: no plural */
     scheme=3;save_config();scheme=0;CHECK(load_config() && scheme==3);
     {FILE *f=fopen("ZCHAT.CFG","r");char l[64];int seen=0;CHECK(f!=NULL);
      while(fgets(l,sizeof l,f)) if(!strcmp(l,"@color=gray\n")) seen=1;fclose(f);CHECK(seen);}
     scheme=0;save_config();
     {FILE *f=fopen("ZCHAT.CFG","r");char l[64];int seen=0;CHECK(f!=NULL);
      while(fgets(l,sizeof l,f)) if(!strcmp(l,"@color=cyan\n")) seen=1;fclose(f);CHECK(seen);}
     {FILE *f=fopen("ZCHAT.CFG","w");CHECK(f!=NULL);fputs("127.0.0.1\n6667\nCPM128\n#old\n@color=nonsense\n",f);fclose(f);}
     scheme=0;CHECK(load_config() && scheme==SCHEME_DEFAULT);   /* unknown name: the default, amber */
     {FILE *f=fopen("ZCHAT.CFG","w");CHECK(f!=NULL);fputs("127.0.0.1\n6667\nCPM128\n#old\n@color=grey\n",f);fclose(f);}
     scheme=0;CHECK(load_config() && scheme==3);   /* grey in the file loads; /save writes gray */
     {FILE *f=fopen("ZCHAT.CFG","w");CHECK(f!=NULL);fputs("127.0.0.1\n6667\nCPM128\n#old\n",f);fclose(f);}
     scheme=0;CHECK(load_config() && scheme==SCHEME_DEFAULT && !strcmp(scheme_name[scheme],"amber"));
     remove("ZCHAT.CFG");remove("ZCHAT.BAK");remove("ZCHAT.NEW");}
    /* No nick yet (first start without ZCHAT.CFG): /connect asks for one first. */
    reset();windows_init();owned=0;nick[0]=0;config_fields[2][0]=0;profile_dirty=0;connect_requested=0;
    strcpy(b,"/connect");command_input(b);
    CHECK(!connect_requested && strstr(rows[(rownext+CHAT_ROWS-1)%CHAT_ROWS],"Set your nick first: /set nick NAME")!=NULL);
    strcpy(b,"/set nick Newbie");command_input(b);strcpy(b,"/connect");command_input(b);
    CHECK(connect_requested && !strcmp(config_fields[2],"Newbie"));
    /* Away: 306 (marked away) shows "away" in the status bar while online, 305 clears it. */
    reset();windows_init();owned=1;strcpy(connection,"Online");
    parse(":srv 306 CPM[128] :You have been marked as being away");CHECK(away && !strncmp(vrow(STATUS_ROW),"away  ",6));
    parse(":srv 305 CPM[128] :You are no longer marked as being away");CHECK(!away && !strstr(vrow(STATUS_ROW),"away"));
    /* Profiles: ZCHAT NAME and /save NAME use NAME.CFG (1-8 letters or digits, upper case). */
    {char last[81];
#define LAST() (strcpy(last,rows[(rownext+CHAT_ROWS-1)%CHAT_ROWS]),last)
     CHECK(set_profile("efnet") && !strcmp(profile,"EFNET"));
     CHECK(!set_profile("") && !set_profile("toolongnm") && !set_profile("a.b") && !set_profile("a b") && !strcmp(profile,"EFNET"));
     CHECK(set_profile("ZCHAT"));
     remove("ZCHAT.CFG");remove("EFNET.CFG");remove("EFNET.BAK");remove("CPMIRC.CFG");
     reset();windows_init();owned=0;strcpy(config_fields[2],"Zed");profile_dirty=1;
     strcpy(b,"/save");command_input(b);CHECK(strstr(LAST(),"Saved ZCHAT.CFG; ZCHAT with no arguments loads it")!=NULL);
     strcpy(server_host,"irc.efnet.org");strcpy(b,"/set channels #c64");command_input(b);
     strcpy(b,"/save efnet");command_input(b);
     CHECK(!strcmp(profile,"EFNET") && strstr(LAST(),"Saved EFNET.CFG; ZCHAT EFNET loads it")!=NULL);
     strcpy(b,"/save bad.name");command_input(b);
     CHECK(!strcmp(profile,"EFNET") && strstr(LAST(),"Usage: /save [NAME]")!=NULL);
     strcpy(b,"/settings");command_input(b);
     {unsigned int r,seen=0;for(r=0;r<CHAT_ROWS;r++) if(strstr(rows[r],"Profile: EFNET.CFG")) seen=1;CHECK(seen);}
     config_fields[3][0]=0;CHECK(load_config() && !strcmp(config_fields[0],"irc.efnet.org") && !strcmp(config_fields[3],"#c64"));
     CHECK(set_profile("ZCHAT") && load_config() && !strcmp(config_fields[0],"192.0.2.10") && !strcmp(config_fields[3],"#test"));
     /* The pre-rename CPMIRC.CFG is only a fallback for the main profile. */
     CHECK(!rename("ZCHAT.CFG","CPMIRC.CFG") && load_config());
     CHECK(set_profile("OTHER") && !load_config());
     /* A new profile has no server or channel yet: /connect asks for them. */
     reset();server_host[0]=0;config_fields[3][0]=0;channel[0]=0;windows_init();owned=0;connect_requested=0;strcpy(config_fields[2],"Zed");
     strcpy(b,"/connect");command_input(b);CHECK(!connect_requested && strstr(LAST(),"Set the server first: /set server HOST")!=NULL);
     strcpy(b,"/set server irc.efnet.org");command_input(b);strcpy(b,"/connect");command_input(b);
     CHECK(!connect_requested && strstr(LAST(),"Set a channel first: /set channels #name")!=NULL);
     strcpy(b,"/set channels #c64");command_input(b);strcpy(b,"/connect");command_input(b);CHECK(connect_requested);
#undef LAST
     CHECK(set_profile("ZCHAT"));remove("CPMIRC.CFG");remove("EFNET.CFG");remove("EFNET.BAK");remove("ZCHAT.BAK");remove("ZCHAT.CFG");}
    /* Readable events retain channel/query routing and do not send commands. */
    reset();timestamps=0;windows_init();strcpy(input,"unsent draft");input_cursor=3;
    parse(":alice!u@host INVITE CPM[128] :#retro");
    history_get(history_head[1],b);CHECK(!strcmp(b,"*** alice invited you to #retro. Use /join #retro"));
    CHECK(active_window==1 && !wirelen && !window_find("#retro",0));
    CHECK(!strcmp(input,"unsent draft") && input_cursor==3);
    {unsigned int before=history_used;
     parse(":alice!u INVITE other :#retro");parse(":alice!u INVITE CPM[128]");
     parse(":alice!u INVITE CPM[128] :#bad name");CHECK(history_used==before);}
    {unsigned char w=window_find("#other",1);unsigned long head=history_head[1];
     parse(":op!u MODE #other +ov alice bob");history_get(history_head[w],b);
     CHECK(!strcmp(b,"*** op sets mode +ov alice bob"));CHECK(history_head[1]==head && windows[w].unread==1);
     parse(":op!u KICK #other bob :being noisy");history_get(history_head[w],b);
     CHECK(!strcmp(b,"*** op kicked bob from #other (being noisy)"));
     parse(":op!u KICK #other bob");history_get(history_head[w],b);CHECK(strstr(b,"no reason")!=NULL);}
    {unsigned char w=window_find("alice",1);unsigned long head=history_head[1];
     parse(":srv 301 CPM[128] alice :out for lunch");history_get(history_head[w],b);
     CHECK(!strcmp(b,"*** alice is away: out for lunch"));CHECK(history_head[1]==head && active_window==1);
     parse(":srv 301 CPM[128] stranger :away");history_get(history_head[1],b);
     CHECK(!strcmp(b,"*** stranger is away: away"));CHECK(!window_find("stranger",0));}
    parse(":srv 311 CPM[128] alice user host * :Alice Example");history_get(history_head[1],b);
    CHECK(!strcmp(b,"*** alice is user@host (Alice Example)"));
    parse(":srv 312 CPM[128] alice irc.lan :LAN server");history_get(history_head[1],b);
    CHECK(!strcmp(b,"*** alice uses server irc.lan (LAN server)"));
    parse(":srv 319 CPM[128] alice :@#one +#two");history_get(history_head[1],b);CHECK(strstr(b,"alice channels: @#one +#two"));
    parse(":srv 330 CPM[128] alice account :is logged in as");history_get(history_head[1],b);CHECK(strstr(b,"alice account: account"));
    parse(":srv 317 CPM[128] alice 42 123 :seconds idle");history_get(history_head[1],b);CHECK(strstr(b,"alice idle: 42 seconds"));
    parse(":srv 671 CPM[128] alice :is using TLS");history_get(history_head[1],b);CHECK(strstr(b,"alice: is using TLS"));
    {unsigned int before=history_used;
     parse(":srv 366 CPM[128] #test :End of names");parse(":srv 318 CPM[128] alice :End of WHOIS");
     parse(":srv 315 CPM[128] #test :End of WHO");CHECK(history_used==before);
     parse(":srv 311 CPM[128] alice user");parse(":srv 312 CPM[128] alice");parse(":srv 301 CPM[128]");
     parse(":op!u MODE #test");parse(":op!u KICK #test");CHECK(history_used==before);}
    {unsigned int before=history_used;   /* topic setter/time, creation time, 004/005: hidden */
     parse(":srv 333 CPM[128] #test setter 12345");parse(":srv 329 CPM[128] #test 12345");
     parse(":srv 004 CPM[128] irc.example ircd-1 iow ntk");parse(":srv 005 CPM[128] CHANTYPES=# NICKLEN=16 :are supported");
     CHECK(history_used==before);}
    /* other numerics: only the text; errors to the active window */
    parse(":srv 372 CPM[128] :- Welcome to the test network");history_get(history_head[0],b);CHECK(ends(b,"- Welcome to the test network"));
    parse(":srv 252 CPM[128] 5 :IRC Operators online");history_get(history_head[0],b);CHECK(ends(b,"5 IRC Operators online"));
    parse(":srv 401 CPM[128] missing :No such nick");history_get(history_head[1],b);CHECK(ends(b,"missing No such nick"));
    CHECK(!wirelen && active_window==1 && !strcmp(input,"unsent draft"));
    /* topic line; names summary: short list in full, long list as a count; /names shows all */
    parse(":srv 332 CPM[128] #test :Today: tests");history_get(history_head[1],b);CHECK(ends(b,"*** Topic: Today: tests"));
    {unsigned int before=history_used;
     parse(":srv 353 CPM[128] = #test :@alice +bob carol");CHECK(history_used==before);
     parse(":srv 366 CPM[128] #test :End of /NAMES list.");history_get(history_head[1],b);CHECK(ends(b,"*** Users: @alice +bob carol"));
     for(i=0;i<5;i++) {snprintf(b,sizeof(b),":srv 353 CPM[128] @ #test :@op%u u%ua u%ub u%uc u%ud",i,i,i,i,i);parse(b);}
     CHECK(history_used==before+1);
     parse(":srv 366 CPM[128] #test :End of /NAMES list.");history_get(history_head[1],b);CHECK(ends(b,"*** #test: 25 users (5 ops); /names lists them"));
     strcpy(b,"/names");command_input(b);parse(":srv 353 CPM[128] = #test :@alice +bob carol");
     history_get(history_head[1],b);CHECK(ends(b,"*** Users: @alice +bob carol"));
     parse(":srv 366 CPM[128] #test :End of /NAMES list.");history_get(history_head[1],b);CHECK(ends(b,"*** Users: @alice +bob carol") && !names_req);
     strcpy(input,"car");inputlen=input_cursor=3;key=9;keyboard();CHECK(!strcmp(input,"carol: "));key=21;keyboard();}
    /* Deterministic randomized stream boundaries; ASan/UBSan catch corruption.
     * Each case ends with an overlong discard and a known PING for resync.
     */
    for(i=0;i<2000;i++) {
        reset();for(j=0;j<400;j++){seed=seed*1103515245u+12345;b[j]=(char)(seed>>16);}
        memset(b+400,'x',511);strcpy(b+911,"\r\nPING :resync\r\n");
        feed(b,strlen(b+911)+911,1+(i%64));
        CHECK(strstr(wire,"PONG :resync\r\n")!=NULL);CHECK(linelen==0);
    }
    /* Burst drawing: full 255-byte reads defer the chat rows and catch up
     * with one scroll; the screen must equal byte-at-a-time delivery. */
    { static char a[24][81],b2[24][81];unsigned int r,lines;
      for(lines=3;lines<=60;lines+=19) {
        burst_screen(1,a,lines);unsigned int c1=burst_copies;
        burst_screen(255,b2,lines);
        for(r=1;r<22;r++) CHECK(!strcmp(a[r],b2[r]));
        CHECK(!pend_rows && !defer_draw);
        if(lines>40) CHECK(burst_copies<c1);
      } }
    /* History heads after every append, across three ring wraps and a 31-bit
     * rollover: a head is either NONE or valid, and a valid head is kept. */
    { unsigned long n,k;unsigned char w,j;unsigned long before[8];
      for(k=0;k<2;k++) {
        history_reset();if(k) history_next=HISTORY_MASK-5000;   /* second pass crosses the rollover */
        for(n=0;n<3*HISTORY_LINES+77;n++) {
          w=(unsigned char)((n*7+n/13)%8);if(n%1000<300) w=3;      /* long runs leave other heads to expire */
          memcpy(before,history_head,sizeof(before));
          history_append(w,"invariant");
          for(j=0;j<8;j++) {
            CHECK(history_head[j]==HISTORY_NONE || history_valid(history_head[j]));
            if(j!=w && history_valid(before[j])) CHECK(history_head[j]==before[j]);
          }
        }
      } }
    printf("PASS: %u assertions; 2000 randomized streams; fragments 1..64; 500-row scroll\n",checks);
    return 0;
}
