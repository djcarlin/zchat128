/* history.c - the 4,096-line chat history in the REU.
 *
 * Each line is a 128-byte slot in REU banks 8-15: 80 bytes of text and a 5-byte header linking to the
 * same window's previous line. Transfers go through the CP/M BIOS (FAST8502 commands 10/11).
 */
#include "zchat.h"

/* Commodore 1987 BIOS only. CXIO USERF 4 -> FAST8502 commands 10/11.
 * FE00 is the common BIOS sector buffer; preserve it around each transfer.
 * main() switches the VIC-II display off for the session (vic_blank): with
 * the display on, a DMA in progress when a badline takes the bus fails on a
 * real C128 + Ultimate II+ (see the README, "Why the 40-column screen goes dark").
 * CXRAMDSK reserves at most REU banks 0..7 for M:. We use 8..15 only.
 * No Z80-side DMA command, MMU writes or cartridge setting changes.
 */
unsigned char reu_enabled;
#ifndef CPMIRC_HOST_TEST
static void reu_transfer(unsigned char bank, unsigned int address, char *buf, unsigned char n,
                         unsigned char write) {
    unsigned char saved[85], reg[9], pb[8], i; /* up to one text+header slot */
    volatile unsigned char *stage = (volatile unsigned char *)0xfe00;
    /* memcpy is LDIR: much faster than byte loops through a volatile pointer. */
    memcpy(saved, (char *)stage, n);
    if (write) memcpy((char *)stage, buf, n);
    for (i = 0; i < 9; i++) reg[i] = inp(0xdf02 + i);
    outp(0xdf09, 0);
    outp(0xdf0a, 0);
    outp(0xdf02, 0);
    outp(0xdf03, 0xfe);
    outp(0xdf04, address & 255);
    outp(0xdf05, address >> 8);
    outp(0xdf06, bank);
    outp(0xdf07, n);
    outp(0xdf08, 0);
    memset(pb, 0, 8);
    pb[0] = 30;
    pb[1] = 4;
    pb[6] = write ? 11 : 10;
    bdos(50, (int)pb);
    if (!write) memcpy(buf, (char *)stage, n);
    memcpy((char *)stage, saved, n);
    for (i = 0; i < 9; i++) outp(0xdf02 + i, reg[i]);
}

static unsigned char reu_probe(void) {
    char saved[16], check, pattern;
    unsigned char i, ok = 1;
    /* Never disturb a pending interrupt or a nonstandard VIC DMA bank. */
    if ((inp(0xdf09) & 0x80) || (inp(0xd506) & 0xc0) || (inp(0xdf00) & 0x10) == 0) return 0;
    for (i = 0; i < 16; i++) reu_transfer(i, 0, saved + i, 1, 0);
    for (i = 0; i < 16; i++) {
        pattern = 0x40 + i;
        reu_transfer(i, 0, &pattern, 1, 1);
    }
    for (i = 0; i < 16; i++) {
        reu_transfer(i, 0, &check, 1, 0);
        if (check != 0x40 + i) ok = 0;
    }
    /* Aliased banks held identical saved data, so restoring all is safe. */
    for (i = 0; i < 16; i++) reu_transfer(i, 0, saved + i, 1, 1);
    return ok;
}
#else
/* Host backing store models only the REU hardware, not a second algorithm. */
static unsigned char host_reu[524288];
static unsigned char reu_probe(void) {
    return 1;
}

static void reu_transfer(unsigned char bank, unsigned int address, char *buf, unsigned char n,
                         unsigned char write) {
    unsigned long offset = ((unsigned long)(bank - 8) << 16) + address;
    assert(bank >= 8 && bank < 16 && n <= 85 && offset + n <= sizeof(host_reu));
    if (write)
        memcpy(host_reu + offset, buf, n);
    else
        memcpy(buf, host_reu + offset, n);
}
#endif
unsigned int history_used;         /* lines stored, up to HISTORY_LINES */
static unsigned long history_next; /* sequence number of the next line */
unsigned long history_head[8];     /* each window's newest line */
/* Explicit little-endian header at slot+80: previous sequence[4], owner[1].
 * 31-bit sequences wrap modulo 2^31, a multiple of the 4,096-slot ring.
 * NONE lies outside the sequence space. No C structure ABI is stored. */
static unsigned long history_age(unsigned long p) {
    return (history_next - p) & HISTORY_MASK;
}

unsigned char history_valid(unsigned long p) {
    unsigned long age = history_age(p);
    return p != HISTORY_NONE && age && age <= history_used;
}

void history_xfer(unsigned long p, unsigned char offset, char *buf, unsigned char n, unsigned char write) {
    unsigned int slot = (unsigned int)(p & 4095);
    reu_transfer(8 + (slot >> 9), ((slot & 511) << 7) + offset, buf, n, write);
}

static unsigned long history_decode(unsigned char *b) {
    return (unsigned long)b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) |
           ((unsigned long)b[3] << 24);
}

static void history_encode(unsigned char *b, unsigned long p) {
    b[0] = p;
    b[1] = p >> 8;
    b[2] = p >> 16;
    b[3] = p >> 24;
}

void history_reset(void) {
    unsigned char i;
    history_next = history_used = 0;
    for (i = 0; i < 8; i++) history_head[i] = HISTORY_NONE;
    memset(vc_valid, 0, 8);
}

/* Link from a slot header already read into b (5 bytes at slot+80). */
unsigned long history_prev_from(unsigned long p, unsigned char *b) {
    unsigned long prev = history_decode(b);
    return history_valid(prev) && history_age(prev) > history_age(p) ? prev : HISTORY_NONE;
}

unsigned long history_prev(unsigned long p) {
    unsigned char b[5];
    if (!history_valid(p)) return HISTORY_NONE;
    history_xfer(p, 80, (char *)b, 5, 0);
    return history_prev_from(p, b);
}

static void history_get(unsigned long p, char *s) {
    if (!history_valid(p)) {
        s[0] = 0;
        return;
    }
    history_xfer(p, 0, s, 80, 0);
    s[79] = 0;
}

void history_append(unsigned char w, char *s) {
    unsigned char b[5], i, full = history_used == HISTORY_LINES;
    unsigned long prev = history_head[w], oldest;
    char text[85];
    if (full) {
        history_xfer(history_next, 80, (char *)b, 5, 0);
        if (b[4] < 8) vc_valid[b[4]] = 0;
    }
    /* The line this append overwrites: the only one that can expire. */
    oldest = (history_next - HISTORY_LINES) & HISTORY_MASK;
    if (!history_valid(prev)) prev = HISTORY_NONE;
    /* Text and header are contiguous in the 128-byte slot: one DMA. */
    memset(text, 0, 85);
    strncpy(text, s, 79);
    history_encode((unsigned char *)text + 80, prev);
    text[84] = w;
    history_xfer(history_next, 0, text, 85, 1);
    history_head[w] = history_next;
    history_next = (history_next + 1) & HISTORY_MASK;
    if (history_used < HISTORY_LINES) ++history_used;
    /* Detach a head that pointed at the overwritten (oldest) line. Before
     * the ring is full nothing expires; equality also holds across the
     * 31-bit rollover. (Was: history_valid() on all 8 heads, 32-bit maths.) */
    if (full)
        for (i = 0; i < 8; i++)
            if (history_head[i] == oldest) history_head[i] = HISTORY_NONE;
    vc_valid[w] = 0;
}

void history_forget(unsigned char w) {
    history_head[w] = HISTORY_NONE;
    vc_valid[w] = 0;
}

static void history_link(unsigned long p, unsigned long prev, unsigned char w) {
    unsigned char b[5];
    history_encode(b, prev);
    b[4] = w;
    history_xfer(p, 80, (char *)b, 5, 1);
}

void history_merge(unsigned char old, unsigned char dest) {
    unsigned long a = history_head[old], b = history_head[dest], p, previous = HISTORY_NONE,
                  first = HISTORY_NONE;
    /* Merge descending sequence chains, retaining chronological query history. */
    while (history_valid(a) || history_valid(b)) {
        if (!history_valid(b) || (history_valid(a) && history_age(a) < history_age(b))) {
            p = a;
            a = history_prev(a);
        } else {
            p = b;
            b = history_prev(b);
        }
        if (first == HISTORY_NONE) first = p;
        if (previous != HISTORY_NONE) history_link(previous, p, dest);
        previous = p;
        collect_key();
    }
    if (previous != HISTORY_NONE) history_link(previous, HISTORY_NONE, dest);
    history_head[dest] = first;
    history_forget(old);
    vc_valid[dest] = 0;
}

int storage_init(void) {
    reu_enabled = reu_probe();
    if (!reu_enabled) return 0;
    history_reset();
    vc_init();
    return 1;
}

#ifdef STORAGE_PROOF
#include "../tests/storage-proof.h"
#endif
