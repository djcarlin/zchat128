/* zchat.h - what the ZChat 128 modules share: screen layout, limits, and each module's public state
 * and functions. Start here to find your way around:
 *
 *   main.c       start-up, the connect/reconnect loop, shutdown
 *   irc.c        the IRC session: send, receive, registration, keepalive, joins
 *   messages.c   how incoming lines are shown, in which window
 *   commands.c   /commands and typed messages
 *   input.c      keyboard, input line editing, input history, Tab completion
 *   windows.c    chat windows, word wrap, paging through history
 *   screen.c     chat rows, title and status bars, input line, colors
 *   history.c    the 4,096-line history in the REU
 *   vdccache.c   window cache in spare VDC memory (instant window switching)
 *   nicks.c      nicks seen, for completion and mentions
 *   config.c     profiles (ZCHAT.CFG, NAME.CFG) and /set
 *   clock.c      time of day from the Ultimate's real-time clock
 *   util.c       IRC case folding and validity checks
 *   net.c        the Ultimate Command Interface (TCP)
 *   vdc-stream.asm  the speed-critical loops in Z80 assembly
 *
 * The host tests (tests/) build every module as one program with CPMIRC_HOST_TEST defined;
 * tests/host-shim.h stands in for the hardware and the network there.
 */
#ifndef ZCHAT_H
#define ZCHAT_H

#ifdef CPMIRC_HOST_TEST
#include "../tests/host-shim.h"
#else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cpm.h>
#include <c128/vdc.h>
#include <arch/z80.h>
#include <intrinsic.h>
#include <time.h>
#endif

/* ---- Screen layout (80 x 25; CP/M keeps row 24) ---- */
#define CHAT_TOP 1   /* first chat row */
#define CHAT_ROWS 21 /* rows 1-21 */
#define STATUS_ROW 22
#define INPUT_ROW 23

/* ---- Limits ---- */
#define MAX_WINDOWS 8      /* window 0 is the server window */
#define NICK_POOL_SIZE 768 /* bytes of remembered nicks */
#define HISTORY_LINES 4096 /* REU history, shared by all windows */
#define HISTORY_NONE 0xffffffffUL
#define HISTORY_MASK 0x7fffffffUL

/* RFC 1459 case folding: A-Z and [\]^ fold to a-z and {|}~. */
#define FOLD(c) ((unsigned char)((c) >= 'A' && (c) <= '^' ? (c) | 32 : (c)))

/* ---- net.c: Ultimate Command Interface (on the host: tests/host-shim.h) ---- */
#ifndef CPMIRC_HOST_TEST
#define DATA 0xdf1d /* UCI data register; reads $49 ('I') when the interface is enabled */
extern unsigned char cmd[128], received[256], reply[];
extern char status[257];
extern unsigned int nr;
extern int transport_ok;
int exchange(unsigned int n);
int code(char digit);
unsigned int count(void);
void con_line(const char *s);
/* src/vdc-stream.asm */
extern void vdc_stream80(unsigned char *p) __z88dk_fastcall;
#endif
void filter79(void); /* assembly on the C128, C in windows.c for the host */
extern char *flt_src, *flt_dst;
extern unsigned char flt_max;

/* ---- clock.c ---- */
extern unsigned char rtc_valid;
extern unsigned long rtc_seconds, rtc_sample, now_s, stamp_key;
extern char stamp[7];
unsigned long seconds_now(void);
unsigned long recent_seconds(void);
unsigned long elapsed(unsigned long now, unsigned long before);
void rtc_sync(void);

/* ---- util.c ---- */
unsigned char fold(unsigned char c);
unsigned char nick_hash(char *s);
int word(char *p, char *expected);
int nickchar(unsigned char c);
int validnick(char *s);
int validchannel(char *s);
int validhost(char *s);
int validport(char *s, unsigned int *dest);
char *take_word(char *p, char *dst);

/* ---- nicks.c ---- */
extern char nick_pool[NICK_POOL_SIZE], completion_prefix[32];
extern unsigned int nick_pool_used;
extern unsigned char pool_seen[32], seen_nicks[MAX_WINDOWS][32];
void pool_add(char *name, unsigned char front);
void pool_remove(char *p);
char *pool_match(unsigned int nth);
int mentions_nick(char *s);

/* ---- config.c ---- */
extern char server_host[64], active_host[64], config_fields[4][64], config_channels[6][48];
extern unsigned int server_port, active_port;
extern unsigned char config_count, profile_dirty, connect_requested, disconnect_requested, timestamps;
extern char profile[9]; /* NAME of NAME.CFG */
int set_profile(char *s);
int load_config(void);
void save_config(void);
void capture_profile(void);
int set_channels(char *s);
void show_settings(void);
void apply_profile(void);

/* ---- screen.c ---- */
#define SCHEMES 4
#define SCHEME_DEFAULT 2 /* amber */
extern const char *const scheme_name[SCHEMES];
extern unsigned char scheme;
extern char rows[CHAT_ROWS][80], header_nick[24];
extern unsigned int rownext, used, header_minute;
extern unsigned char header_force, bars_drawn, defer_draw, pend_rows, pend_scroll;
unsigned char scheme_find(char *s);
void ch(unsigned char c);
void pos(unsigned char r, unsigned char c);
void text(char *s);
void erase(void);
void prompt(void);
void redraw(void);
void flush_draw(void);
void display_row(char *clean);
unsigned char header_refresh(void);
void statusbar(void);
void state(char *s);
void colors_apply(void);
void colors_save(void);
void colors_restore(void);
void colors_redraw(void);

/* ---- windows.c ---- */
struct chat_window {
    char name[48];
    unsigned char occupied, joined, unread, want_join; /* unread: 1 new lines, 2 a mention */
};
extern struct chat_window windows[MAX_WINDOWS];
extern unsigned char active_window, windows_ready, scroll_more, rows_mapped;
extern char topics[MAX_WINDOWS][64], drafts[MAX_WINDOWS][121];
extern unsigned char draft_cursor[MAX_WINDOWS];
extern unsigned int view_offset;
void topic_set(unsigned char w, char *s);
void windows_init(void);
unsigned char window_find(char *name, unsigned char create);
void window_message_p(unsigned char w, char *prefix, char *s);
void window_message(unsigned char w, char *s);
void chat_message(unsigned char w, char *s);
void message(char *s);
void window_redraw(void);
void window_switch(unsigned char w);
void window_next(int direction, unsigned char unread_first);
void page_history(int direction);

/* ---- messages.c ---- */
extern unsigned char names_req;
void route_message(char *s, char *command, char *args);

/* ---- irc.c ---- */
extern char nick[24], channel[48], endpoint[22], connection[16], line[513], out[513];
extern unsigned int linelen;
extern unsigned char socket_id, owned, running, dropping, testmode;
extern unsigned char welcomed, joined, pinged, ponged, messaged, test_sent, test_done, peer_closed;
extern unsigned char away, nick_fallbacks, user_quit, fatal_error, keepalive_pending, join_pending;
extern unsigned long last_receive, keepalive_sent, registered_at;
int sendline(char *s);
void heartbeat(void);
void receive(void);
void say(char *target, char *body, unsigned char kind);

/* ---- commands.c ---- */
void command_input(char *s);

/* ---- input.c ---- */
extern char input[121], saved_draft[121];
extern unsigned int inputlen, input_cursor, completion_nth;
extern unsigned char clock_due, pending_get, pending_put, input_back;
void collect_key(void);
void keyboard_mode(unsigned char enable);
void keyboard(void);

/* ---- history.c ---- */
extern unsigned char reu_enabled;
extern unsigned int history_used;
extern unsigned long history_head[8];
unsigned char history_valid(unsigned long p);
void history_xfer(unsigned long p, unsigned char offset, char *buf, unsigned char n, unsigned char write);
void history_reset(void);
unsigned long history_prev_from(unsigned long p, unsigned char *b);
unsigned long history_prev(unsigned long p);
void history_append(unsigned char w, char *s);
void history_forget(unsigned char w);
void history_merge(unsigned char old, unsigned char dest);
int storage_init(void);

/* ---- vdccache.c ---- */
extern unsigned char vc_enabled, vc_valid[8], vc_used[8], vc_slots;
extern unsigned int vc_hits, vc_misses;
void vc_init(void);
void vc_blank(void);
void vc_unblank(void);
void vc_shutdown(void);
void vc_transfer(unsigned int src, unsigned int dst);
unsigned int vc_window_address(unsigned char w);
void vc_touch(unsigned char w);
void vc_save(unsigned char w, unsigned char target, unsigned char lines);

#endif
