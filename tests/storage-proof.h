/* Compiled only with -DSTORAGE_PROOF: exercise real BIOS, REU and VDC. */
static unsigned int proof_failures,proof_progress;
static unsigned char proof_done;
static void proof_check(unsigned char yes) {if(!yes) ++proof_failures;}
static int storage_proof(void) {
    char a[80],b[80],saved[80],check[80];unsigned int i,j,slot,expected;
    unsigned char reg[9],p;
    if(!storage_init()) {proof_done=1;for(;;) ;}
    /* Verify the BIOS-reserved low eight banks survive the capacity probe
     * and thousands of application transfers. */
    if(reu_enabled) for(i=0;i<9;i++) reg[i]=inp(0xdf02+i);
    for(i=0;i<80;i++) saved[i]=((volatile unsigned char *)0xfe00)[i];
    if(reu_enabled) {
        for(p=0;p<8;p++) {
            reu_transfer(p,0x8000,rows[p],80,0);
            for(i=0;i<80;i++) a[i]=p+i;
            reu_transfer(p,0x8000,a,80,1);
        }
    }
    for(i=0;i<4200;i++) {
        snprintf(a,sizeof(a),"LINE %05u",i);history_append(i%8,a);
        proof_progress=i;if(!(i&31)) collect_key();
    }
    for(i=104;i<4200;i++) {
        snprintf(a,sizeof(a),"LINE %05u",i);history_get(i,b);
        proof_check(!strcmp(a,b));
        proof_check(history_prev(i)==(i>=112?(unsigned long)i-8:HISTORY_NONE));
        proof_progress=5000+i;if(!(i&31)) collect_key();
    }
    {unsigned long pos,age;unsigned int n;
     history_merge(1,2);pos=history_head[2];age=0;n=0;
     while(history_valid(pos)) {proof_check(history_age(pos)>age);age=history_age(pos);++n;pos=history_prev(pos);collect_key();}
     proof_check(n==1024);proof_check(history_head[1]==HISTORY_NONE);
     history_forget(1);history_append(1,"new query");proof_check(history_prev(history_head[1])==HISTORY_NONE);
     history_reset();history_next=HISTORY_MASK-10;
     for(i=0;i<30;i++) history_append(0,"rollover");
     pos=history_head[0];n=0;while(history_valid(pos)) {++n;pos=history_prev(pos);}
     proof_check(n==30);
    }
    if(reu_enabled) for(p=0;p<8;p++) {
        reu_transfer(p,0x8000,b,80,0);for(i=0;i<80;i++) proof_check((unsigned char)b[i]==(unsigned char)(p+i));
        reu_transfer(p,0x8000,rows[p],80,1);
    }
    for(i=0;i<80;i++) proof_check(((volatile unsigned char *)0xfe00)[i]==(unsigned char)saved[i]);
    if(reu_enabled) for(i=0;i<9;i++) proof_check(inp(0xdf02+i)==reg[i]);
    /* Fill the live message band, cache it, erase it, restore and compare
     * every byte, across BIOS-page and DMA block boundaries. */
    if(vc_enabled) {
        unsigned int base=((unsigned int)invdc(12)<<8)|invdc(13);
        for(i=0;i<CHAT_ROWS;i++) {for(j=0;j<80;j++) a[j]='A'+(i+j)%26;buftomemvdc((unsigned char*)a,base+80+i*80,80);}
        vc_transfer(base+80,vc_base);
        memset(a,' ',80);for(i=0;i<CHAT_ROWS;i++) buftomemvdc((unsigned char*)a,base+80+i*80,80);
        vc_transfer(vc_base,base+80);
        for(i=0;i<CHAT_ROWS;i++) for(j=0;j<80;j++) proof_check(vc_peek(base+80+i*80+j)=='A'+(i+j)%26);
    }
    proof_done=1;
    puts(proof_failures?"MEMORY PROOF FAIL":"MEMORY PROOF PASS");
    for(;;) ; /* Keep evidence intact; runner closes the fresh emulator. */
}
