/* net.c - the Ultimate Command Interface (UCI): the cartridge's network stack.
 *
 * The UCI is four I/O registers at $DF1C-$DF1F. A command is written byte by byte to DATA, pushed with
 * CTRL, and the reply comes back as data bytes plus a status string ("00,OK", "02,NO DATA" ...).
 * ZChat uses the network target (TCP open/read/write/close) and the DOS target's clock.
 * Interface: the Ultimate Command Interface documentation and firmware source. Uses 16-bit Z80 I/O
 * (z88dk inp/outp) only, never memory pointers or 8502 MMU writes. Not built for the host tests:
 * tests/host-shim.h stands in for it.
 */
#include "zchat.h"
#ifndef CPMIRC_HOST_TEST

/* Print a line with BDOS 2 (console output). Used instead of puts(), which
 * links z88dk's file-write layer (~1 KB) into the program. */
void con_line(const char *s) {
    while (*s) bdos(CPM_WCON, *s++);
    bdos(CPM_WCON, '\r');
    bdos(CPM_WCON, '\n');
}

#define CTRL 0xdf1c
#define RESP 0xdf1e
#define STAT 0xdf1f
#define MAX_REPLY 258
#define WAIT_POLLS 2000000UL
unsigned char cmd[128], received[256];
unsigned char reply[MAX_REPLY]; /* global: read by uci_drain in vdc-stream.asm */
extern unsigned int uci_drain(void);
char status[257];
unsigned int nr;
int transport_ok = 1;

/* Poll budget is finite, not a calibrated wall-clock timeout. An OPEN to an
 * unreachable host may take 31 seconds on II+ 3.15a. Do not abort/retry it:
 * old firmware can leave a late-opened socket inaccessible after ABORT. */
static int wait_mask(unsigned char mask, unsigned char value) {
    unsigned long n = WAIT_POLLS;
    while (n--)
        if ((inp(CTRL) & mask) == value) return 1;
    transport_ok = 0;
    con_line("UCI timeout: stop here; cartridge may still be busy.");
    return 0;
}

int exchange(unsigned int n) {
    unsigned int i, ns = 0, drained = 0;
    unsigned char v;
    if (!transport_ok || !wait_mask(0x3f, 0)) return 0;
    for (i = 0; i < n; ++i) outp(DATA, cmd[i]);
    outp(CTRL, 1);                        /* PUSH only, no status RMW */
    if (!wait_mask(0x20, 0x20)) return 0; /* DATA_MORE or DATA_LAST */
    /* uci_drain (assembly): same loop, bytes while CTRL bit 7, at most 896,
     * the first MAX_REPLY kept in reply[]. */
    drained = uci_drain();
    nr = drained < MAX_REPLY ? drained : MAX_REPLY;
    while ((inp(CTRL) & 0x40) && ns < 256) status[ns++] = inp(STAT);
    status[ns] = 0;
    v = inp(CTRL);
    outp(CTRL, 2); /* DATA_ACC */
    if (!wait_mask(0x3f, 0)) return 0;
    /* Requests here are <=64 bytes: a multipart/oversized reply is invalid. */
    if ((v & 0x10) || drained > MAX_REPLY || ns < 2) {
        con_line("Invalid UCI reply");
        transport_ok = 0;
        return 0;
    }
    return 1;
}

int code(char digit) {
    return status[0] == '0' && status[1] == digit;
}

unsigned int count(void) {
    return reply[0] | ((unsigned int)reply[1] << 8);
}
#endif
