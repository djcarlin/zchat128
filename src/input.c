/* input.c - the keyboard and the input line: editing keys, input history, Tab completion, and the
 * BIOS key settings ZChat needs while it runs.
 */
#include "zchat.h"

char input[121]; /* the input line */
unsigned int inputlen, input_cursor;
unsigned char clock_due = 1; /* check the clock on this keyboard poll */
static unsigned char poll_count;
static unsigned char pending_keys[128]; /* keys read during a network burst */
unsigned char pending_get, pending_put;
static char input_history[4][121]; /* the last four lines sent (Up/Down) */
static unsigned char input_next, input_count;
char saved_draft[121]; /* the unsent line while browsing input history */
unsigned char input_back;
unsigned int completion_nth;           /* which match Tab shows next */
static unsigned char completion_start; /* where the completed word starts */

void collect_key(void) {
    int c;
    unsigned char next = (pending_put + 1) % 128;
    if (next == pending_get) return;
    c = bdos(CPM_DCIO, 255) & 255;
    if (c) {
        pending_keys[pending_put] = c;
        pending_put = next;
    }
}

/* Commodore CXEQU parm$block: stat$enable FD22, bit 7 requests raw
 * keyboard codes. CXKEY not$special bypasses function-string expansion.
 * Common memory is visible in both CP/M banks. Restore only our bit.
 * Source: Commodore's CXEQU and CXKEY BIOS sources, verified on the 1987 BIOS in VICE. */
#ifndef CPMIRC_HOST_TEST
/* The editing keys below need the stock 28 May 87 key codes, but KEYFIG,
 * BIOS-R6 (which tells users to set their own layout with KEYFIG) or a
 * ZPM3 setup may define them differently. So for the session ZChat sets
 * those table entries to the stock values and puts the user's own entries
 * back on exit. Letters, digits and symbols are not touched; for G only the
 * CONTROL code (^G) is set.
 * Key table: CXKYCODE.ASM, 4 codes per matrix position (normal, upper
 * case, shift, control); CXEQU parm$block key$tbl = FD09 (common) points
 * to it in bank 0; CXKEY scan$keys reads it on every key. It is reached
 * with the BIOS's own inter-bank copy, XMOVE (29: C=source bank, B=dest
 * bank) then MOVE (25: DE=source, HL=dest, BC=count), via BDOS 50; CXIO
 * inter$bank$move stages through @buffer FE00, which is saved and restored.
 * Values match the live 1987 table, read in VICE.
 * Sanity check first: RETURN (position 1) must read 0D 0D 0D 0D, otherwise
 * the pointer is not a Commodore key table and nothing is changed. */
/* src/vdc-stream.asm: L=1 save the entries and set the stock codes, L=0 put
 * them back. In assembly because the same thing in C was 581 bytes. */
extern void editing_keys(unsigned char set) __z88dk_fastcall;
static unsigned char saved_keyboard_mode;
void keyboard_mode(unsigned char enable) {
    volatile unsigned char *mode = (volatile unsigned char *)0xfd22;
    if (enable) {
        saved_keyboard_mode = *mode & 128;
        *mode |= 128;
        editing_keys(1);
    } else {
        editing_keys(0);
        *mode = (*mode & 127) | saved_keyboard_mode;
    }
}
#else
void keyboard_mode(unsigned char enable) {
    (void)enable;
}
#endif
static void complete_input(void) {
    char *match;
    unsigned int n;
    if (input_cursor != inputlen) return;
    if (!completion_nth) {
        completion_start = inputlen;
        while (completion_start && input[completion_start - 1] != ' ') --completion_start;
        n = inputlen - completion_start;
        if (!n || n >= sizeof(completion_prefix)) return;
        strcpy(completion_prefix, input + completion_start);
    }
    match = pool_match(completion_nth);
    if (!match) {
        completion_nth = 0;
        match = pool_match(0);
        if (!match) return;
    }
    n = strlen(match) + (completion_start ? 1 : 2);
    if (completion_start + n > 120) return;
    strcpy(input + completion_start, match);
    strcat(input, completion_start ? " " : ": ");
    input_cursor = inputlen = strlen(input);
    ++completion_nth;
    prompt();
}

static unsigned char key_once(void);
/* Handle every key typed so far (bounded), not one key per network poll. */
void keyboard(void) {
    unsigned char n = 32;
    /* The clock costs a BDOS call and 32-bit maths: check it every 8th poll. */
    clock_due = !(poll_count++ & 7);
    if (clock_due) now_s = seconds_now();
    if ((clock_due || header_force) && header_refresh()) prompt();
    /* Stop after RETURN: a command may change the connection state. Do not
     * test `running` here: it is 0 offline and while waiting to reconnect. */
    while (n-- && key_once() == 1) {
    }
}

/* Keys from Commodore's CP/M 3.0 key table (CXKYCODE.ASM, checked against
 * the live table): CRSR left/right sends ^F, shifted ^A; CRSR up/down sends
 * ^W both ways; the separate arrow keys send ^E up, ^X down, ^S left, ^D
 * right, and with CONTROL 8Dh/8Eh for left/right. */
static unsigned char key_once(void) {
    int c;
    char submitted[121];
    if (pending_get != pending_put) {
        c = pending_keys[pending_get];
        pending_get = (pending_get + 1) % 128;
    } else
        c = bdos(CPM_DCIO, 255) & 255;
    if (!c) return 0;
    defer_draw = 0;
    flush_draw(); /* the screen is current before any key acts */
    /* Map the physical keys to ZChat's actions; 0x100+ are internal codes. */
    if (c == 0x13 || c == 1)
        c = 2; /* top left arrow, shift-CRSR: cursor left */
    else if (c == 4)
        c = 6; /* top right arrow: cursor right */
    else if (c == 0x8d)
        c = 0x101; /* CONTROL + top left: start of line */
    else if (c == 0x8e)
        c = 0x102; /* CONTROL + top right: end of line */
    else if (c == 5)
        c = 16; /* top up arrow: previous input */
    else if (c == 0x18)
        c = 14; /* top down arrow: next input */
    else if (c == 7)
        c = 0x103; /* ^G: delete the character under the cursor */
    if (c == 9) {
        complete_input();
        return 1;
    }
    completion_nth = 0;
    /* Raw codes verified against the loaded Commodore BIOS key table:
     * F1/F3/F5/F7 = 80/82/84/86 hex. No PETSCII/GEOS code assumption. */
    if (c == 0x80 || c == 0x82) {
        page_history(c == 0x80 ? -1 : 1);
        return 1;
    }
    /* F5/F7 = 84h/86h, SHIFT+F5/F7 = 85h/87h (CXKYCODE; set by editing_keys) */
    if (c >= 0x84 && c <= 0x87) {
        window_next(c < 0x86 ? -1 : 1, c & 1);
        return 1;
    }
    if (c == 27) {
        page_history(0);
        return 1;
    }
    if (c == 16 || c == 14) {
        if (c == 16 && input_back < input_count) {
            if (!input_back) strcpy(saved_draft, input);
            ++input_back;
        } else if (c == 14 && input_back)
            --input_back;
        else
            return 1;
        strcpy(input, input_back ? input_history[(input_next + 4 - input_back) % 4] : saved_draft);
        inputlen = strlen(input);
        input_cursor = inputlen;
        prompt();
        return 1;
    }
    if (c == 3) {
        user_quit = 1;
        if (owned) sendline("QUIT :Leaving");
        running = 0;
        return 2;
    }
    if (c == 2 || c == 6 || c == 0x101 || c == 0x102 || c == 21 || c == 0x103) {
        if (c == 2 && input_cursor)
            --input_cursor;
        else if (c == 6 && input_cursor < inputlen)
            ++input_cursor;
        else if (c == 0x101)
            input_cursor = 0;
        else if (c == 0x102)
            input_cursor = inputlen;
        else if (c == 21)
            input_cursor = inputlen = 0, input[0] = 0;
        else if (c == 0x103 && input_cursor < inputlen) {
            memmove(input + input_cursor, input + input_cursor + 1, inputlen - input_cursor);
            --inputlen;
        }
        prompt();
        return 1;
    }
    if (c == 8 || c == 127) {
        if (input_cursor) {
            unsigned int old = inputlen, atend = input_cursor == inputlen;
            memmove(input + input_cursor - 1, input + input_cursor, inputlen - input_cursor + 1);
            --input_cursor;
            --inputlen;
            if (atend && old <= 76) {
                ch(8);
                ch(' ');
                ch(8);
            } else
                prompt();
        }
        return 1;
    }
    if (c == 13) {
        if (!inputlen) return 1;
        strcpy(input_history[input_next], input);
        input_next = (input_next + 1) % 4;
        if (input_count < 4) ++input_count;
        input_back = 0;
        saved_draft[0] = 0;
        strcpy(submitted, input);
        input_cursor = inputlen = 0;
        input[0] = 0;
        command_input(submitted);
        prompt();
        return 2;
    } else if (c >= 32 && c <= 126 && inputlen < 120) {
        unsigned char atend = input_cursor == inputlen;
        memmove(input + input_cursor + 1, input + input_cursor, inputlen - input_cursor + 1);
        input[input_cursor++] = c;
        ++inputlen;
        if (atend && inputlen <= 76)
            ch(c);
        else
            prompt();
    }
    return 1;
}
