/* Fault injection at stdio boundaries; real files in a disposable directory. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <assert.h>
static int fault,rename_calls;
static FILE *fault_open(const char *p,const char *m) {if(fault==1 && !strcmp(p,"ZCHAT.NEW") && *m=='w')return NULL;return fopen(p,m);}
static int fault_print(FILE *f,const char *fmt,...) {int n;va_list a;if(fault==2)return -1;va_start(a,fmt);n=vfprintf(f,fmt,a);va_end(a);return n;}
static int fault_close(FILE *f) {int n=fclose(f);return fault==3?-1:n;}
static int fault_rename(const char *a,const char *b) {++rename_calls;if((fault==4 && rename_calls==1)||(fault==5 && rename_calls==2))return -1;return rename(a,b);}
#define fopen fault_open
#define fprintf fault_print
#define fclose fault_close
#define rename fault_rename
#define CPMIRC_HOST_TEST
#define main client_main
#include "all-modules.h"
#undef main
#undef fopen
#undef fprintf
#undef fclose
#undef rename
static void put(const char *p,const char *s){FILE*f=fopen(p,"w");assert(f);fputs(s,f);assert(!fclose(f));}
static void old_config(void){FILE*f=fopen("ZCHAT.CFG","r");char b[128];assert(f);assert(fgets(b,sizeof b,f));assert(!strcmp(b,"oldhost\n"));fclose(f);}
int main(void){int i;static const char old[]="oldhost\n6667\nOLD\n#old\n";
 strcpy(server_host,"newhost");server_port=6668;strcpy(config_fields[2],"NEW");strcpy(config_fields[3],"#new");timestamps=1;
 for(i=1;i<=5;i++) {fault=0;remove("ZCHAT.CFG");remove("ZCHAT.BAK");remove("ZCHAT.NEW");put("ZCHAT.CFG",old);fault=i;rename_calls=0;save_config();fault=0;old_config();}
 /* Power loss before replacement: stale NEW cannot supersede old CFG/BAK. */
 put("ZCHAT.NEW","partial\n");assert(load_config());assert(!strcmp(config_fields[0],"oldhost"));
 remove("ZCHAT.BAK");assert(!rename("ZCHAT.CFG","ZCHAT.BAK"));assert(load_config());assert(!strcmp(config_fields[0],"oldhost"));
 /* Saving after backup-only recovery must not delete the sole old copy. */
 strcpy(server_host,"newhost");server_port=6668;strcpy(config_fields[2],"NEW");strcpy(config_fields[3],"#new");fault=0;rename_calls=0;save_config();
 {FILE *f=fopen("ZCHAT.BAK","r");char b[64];assert(f && fgets(b,sizeof b,f));assert(!strcmp(b,"oldhost\n"));fclose(f);}
 remove("ZCHAT.BAK");put("ZCHAT.CFG","host\n6667\n");assert(!load_config());
 put("ZCHAT.CFG","abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz\n6667\nnick\n#x\n");assert(!load_config());
 remove("ZCHAT.CFG");remove("ZCHAT.NEW");puts("PASS: create/write/close/backup/install failures preserve previous config; two interrupted-save states recover; truncated/overlong config rejected");return 0;}
