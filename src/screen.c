/* screen.c - the 80-column screen: chat rows, title bar, status bar, input line and colors.
 *
 * Layout: row 0 title bar, rows 1-21 the active window's chat, row 22 status bar, row 23 input line.
 * Rows are written straight to VDC memory (about 6 ms a row); CP/M's console is only used for the
 * cursor, colors and the first drawing of the reverse-video bars.
 */
#include "zchat.h"

char rows[CHAT_ROWS][80];              /* the chat rows on screen, as a ring */
unsigned int rownext, used;            /* next ring slot, rows in use */
unsigned char header_force;            /* redraw the title bar on the next check */
unsigned char scheme = SCHEME_DEFAULT; /* color scheme */

/* Color schemes. ESC ESC ESC $50+n sets the character color, $60+n the
 * background; n is a C128 color number that the ROM converts to the VDC's
 * RGBI color (BIOS source u2-cxrom80.asm set$color$80, u2-cxromk.asm
 * color$convert$tbl): 3 cyan -> light cyan, 13 light green, 7 yellow ->
 * light yellow, 15 light gray, 0 black. */
const char *const scheme_name[SCHEMES] = {"cyan", "green", "amber", "gray"};
static const unsigned char scheme_fg[SCHEMES] = {3, 13, 7, 15}, scheme_bg[SCHEMES] = {0, 0, 0, 0};
/* Scheme number for a name (any case), SCHEMES if unknown. Shown and saved as
 * "gray"; the British "grey" is accepted when typed or found in ZCHAT.CFG. */
unsigned char scheme_find(char *s) {
    unsigned char i;
    if (word(s, "grey")) return 3;
    for (i = 0; i < SCHEMES && !word(s, (char *)scheme_name[i]); i++);
    return i;
}

/* Direct console output avoids BDOS function 2's console input checks.
 * Function 6 with E=FF is reserved for nonblocking input; UI bytes are ASCII. */
void ch(unsigned char c) {
    bdos(CPM_DCIO, c);
}

void pos(unsigned char r, unsigned char c) {
    ch(27);
    ch('=');
    ch(r + 32);
    ch(c + 32);
}

void text(char *s) {
    while (*s) ch(*s++);
}

void erase(void) {
    ch(27);
    ch('T');
}

/* Write one full 80-column screen row straight to VDC memory (characters
 * only; the row keeps its attributes). Same transaction as a chat row:
 * live display base from R12/R13, BIOS update pointer R18/R19 preserved,
 * interrupts off. CP/M's console (BDOS -> BIOS terminal emulation) costs
 * about 2 ms per character; this is about 6 ms per row (measured in VICE). */
static void vdc_row(unsigned char r, char *s) {
    unsigned int base;
    unsigned char iff, hi, lo;
    iff = z80_get_int_state();
    intrinsic_di();
    base = (((unsigned int)invdc(12) << 8) | invdc(13)) + (unsigned int)r * 80;
    hi = invdc(18);
    lo = invdc(19);
    outvdc(18, base >> 8);
    outvdc(19, base & 255);
    vdc_stream80((unsigned char *)s);
    outvdc(18, hi);
    outvdc(19, lo);
    z80_set_int_state(iff);
#ifdef CPMIRC_HOST_TEST
    /* Host tests also see bar and input rows in the console log, in the
     * format the BIOS path writes (tests check the VDC rows as well). */
    if (r == 0 || r == STATUS_ROW) {
        unsigned char i;
        text("\033G4");
        for (i = 0; i < 80; i++) ch(s[i]);
        text("\033G0");
    } else if (r == INPUT_ROW) {
        unsigned char i;
        for (i = 0; i < 80; i++) ch(s[i]);
    }
#endif
}

/* Bit 0 title row, bit 1 status row: drawn once through the BIOS (ESC G4
 * sets their reverse attributes); after that only characters change. */
unsigned char bars_drawn;
/* One scratch row shared by the title bar, status bar, input line and chat
 * row writers. They never overlap (each fills it and writes it out before
 * calling anything that draws), and keeping four 80-byte arrays off the
 * deepest call chain saves stack, which is what limits ZChat's memory. */
static char rowbuf[81];
void prompt(void) {
    unsigned int start, n = 0;
    char *row = rowbuf;
    if (input_cursor > inputlen) input_cursor = inputlen;
    start = input_cursor > 76 ? input_cursor - 76 : 0;
    memset(row, ' ', 80);
    row[0] = '>';
    while (input[start + n] && n < 76) {
        row[2 + n] = input[start + n];
        ++n;
    }
    vdc_row(INPUT_ROW, row);
    pos(INPUT_ROW, 2 + input_cursor - start);
}

static void scroll_by(unsigned char k);
static void scroll(void) {
    scroll_by(1);
}

/* Move the chat area up k rows with the VDC's block copy (k < CHAT_ROWS). */
static void scroll_by(unsigned char k) {
    unsigned char iff, hi, lo, mode, sh, sl;
    unsigned int base;
    /* VDC forward block copy: destination one row above source, 20 rows.
     * Source: z88dk copymemvdc.c, VDC registers 18/19,24,30,32/33.
     * Wait through invdc before restoring registers after the last block.
     * Attributes stay unchanged: this version uses the BIOS's uniform color.
     */
    iff = z80_get_int_state();
    intrinsic_di();
    base = ((unsigned int)invdc(12) << 8) | invdc(13);
    hi = invdc(18);
    lo = invdc(19);
    mode = invdc(24);
    sh = invdc(32);
    sl = invdc(33);
    copymemvdc(base + (CHAT_TOP + k) * 80, base + CHAT_TOP * 80, (unsigned int)(CHAT_ROWS - k) * 80);
    outvdc(24, mode);
    outvdc(32, sh);
    outvdc(33, sl);
    outvdc(18, hi);
    outvdc(19, lo);
    z80_set_int_state(iff);
}

/* Chat row r (0-based) from a NUL-terminated string, padded to 80. */
static void paint_row(unsigned char r, char *s) {
    memset(rowbuf, ' ', 80);
    memcpy(rowbuf, s, strlen(s));
    vdc_row(CHAT_TOP + r, rowbuf);
}

void redraw(void) {
    /* Append-only window: after an optional chip-side scroll, only the new
     * bottom row needs writing. Avoid rescanning/copying all 20 cached rows.
     */
    paint_row(used - 1, rows[(rownext + CHAT_ROWS - 1) % CHAT_ROWS]);
}

/* One already-filtered row (at most 79 characters). */
/* Burst drawing: while a network read came back full (more is waiting),
 * new rows of the active window only go into rows[]; the screen catches up
 * in one go (one block copy for the scroll, then the new rows). */
unsigned char defer_draw, pend_rows, pend_scroll;
static unsigned long flush_s; /* clock value of the last catch-up */
void flush_draw(void) {
    unsigned char k;
    if (!pend_rows) return;
    flush_s = recent_seconds();
    if (pend_scroll && pend_scroll < CHAT_ROWS) scroll_by(pend_scroll);
    for (k = 0; k < pend_rows; k++)
        paint_row(used - pend_rows + k, rows[(rownext + CHAT_ROWS * 2 - pend_rows + k) % CHAT_ROWS]);
    pend_rows = pend_scroll = 0;
}

void display_row(char *clean) {
    rows_mapped = 0;
    if (used == CHAT_ROWS) {
        if (!defer_draw)
            scroll();
        else if (pend_scroll < CHAT_ROWS)
            ++pend_scroll;
    }
    strcpy(rows[rownext], clean);
    rownext = (rownext + 1) % CHAT_ROWS;
    if (used < CHAT_ROWS) ++used;
    if (!defer_draw)
        redraw();
    else {
        /* rows[] holds the last 21 rows, so a long burst needs at most one
         * full repaint; show progress about once a second. */
        if (pend_rows < CHAT_ROWS) ++pend_rows;
        if (pend_rows == CHAT_ROWS && recent_seconds() != flush_s) flush_draw();
    }
}

static void barpart(char *bar, unsigned int *n, char *s, unsigned int max, unsigned int end) {
    while (*s && max-- && *n < end) {
        unsigned char c = *s++;
        bar[(*n)++] = (c >= 32 && c <= 126) ? c : '?';
    }
}

/* All occupied windows must remain visible. Budget fixed punctuation and
 * notification markers first, then share the remaining name columns. */
static void bar_name(char *bar, unsigned int *n, char *name, unsigned int width) {
    unsigned int start = *n, len = strlen(name);
    barpart(bar, n, name, width, 80);
    if (len > width && *n > start) bar[*n - 1] = '~';
}

/* Cache only the displayed nick/minute: no VDC writes on an unchanged poll. */
char header_nick[24];
unsigned int header_minute = 65535U;
unsigned char header_refresh(void) {
    char *bar = rowbuf, right[64], tm[12];
    unsigned int minute = 65535U, h, n = 0, width;
    if (rtc_valid)
        minute = (unsigned int)(((rtc_seconds + elapsed(recent_seconds(), rtc_sample)) % 86400UL) / 60);
    if (minute == header_minute && !strcmp(header_nick, nick) && !header_force) return 0;
    header_minute = minute;
    strcpy(header_nick, nick);
    header_force = 0;
    if (rtc_valid) {
        h = minute / 60;
        snprintf(tm, sizeof(tm), "%2u:%02u %s", h % 12 ? h % 12 : 12, minute % 60, h < 12 ? "AM" : "PM");
    } else
        strcpy(tm, "   --:--");
    /* Online: active window and its topic. Offline: the command hints. */
    if (owned)
        snprintf(right, sizeof(right), "%s ", tm);
    else
        snprintf(right, sizeof(right), "Commands: type /help | CTRL+C quits | %s ", tm);
    memset(bar, ' ', 80);
    bar[80] = 0;
    width = 80 - strlen(right);
    barpart(bar, &n, " ZChat 128 | ", 13, width);
    /* Keep two blank columns between identity and hints, even for long nicks. */
    if (width > n + 2) bar_name(bar, &n, nick, width - n - 2);
    if (owned && topics[active_window][0] && width > n + 6) {
        barpart(bar, &n, " | ", 3, width);
        bar_name(bar, &n, topics[active_window], width - n - 2);
    }
    memcpy(bar + width, right, strlen(right));
    if (bars_drawn & 1)
        vdc_row(0, bar);
    else {
        pos(0, 0);
        text("\033G4");
        text(bar);
        text("\033G0");
        bars_drawn |= 1;
    }
    return 1;
}

static void format_status(char *bar) {
    char prefix[81];
    unsigned int n = 0, count = 0, marks = 0, i, width, fixed, prefix_width, target, avail, extra;
    unsigned char lens[MAX_WINDOWS];
    windows_init();
    memset(bar, ' ', 80);
    bar[80] = 0;
    if (view_offset)
        strcpy(prefix, scroll_more ? "[new below: ESC]" : "[go back: ESC]");
    else if (!strcmp(connection, "Online"))
        strcpy(prefix, away ? "away" : "");
    else if (strstr(connection, "Reconnect"))
        strcpy(prefix, "reconnecting...");
    /* opening the TCP connection, or waiting for the server's welcome (001) */
    else if (!strcmp(connection, "Connecting...") || !strcmp(connection, "Registering..."))
        strcpy(prefix, "connecting...");
    else if (!strcmp(connection, "Joining..."))
        strcpy(prefix, "joining..."); /* until the auto-join channels answer */
    else
        strcpy(prefix, "not connected");
    for (i = 0; i < MAX_WINDOWS; i++)
        if (windows[i].occupied) {
            ++count;
            if (windows[i].unread) ++marks;
        }
    target = count > 6 ? 4 : count > 3 ? 6 : 12;
    prefix_width = 80 - 2 - (2 * count + (count ? count - 1 : 0) + 2 + marks + target * count);
    if (prefix_width > 26) prefix_width = 26;
    if (view_offset) prefix_width = strlen(prefix);
    if (*prefix) {
        bar_name(bar, &n, prefix, prefix_width);
        barpart(bar, &n, "  ", 2, 80);
    } else
        n = 1;
    /* n + 2 columns per number/colon + spaces + active brackets + marks. */
    fixed = n + 2 * count + (count ? count - 1 : 0) + 2 + marks;
    /* Widest common limit that still fits: short names leave their unused
     * share to the long ones; the columns left over after that lengthen the
     * first long names by one more. */
    avail = 80 - fixed;
    width = 47;
    extra = 0;
    for (i = 0; i < MAX_WINDOWS; i++) lens[i] = windows[i].occupied ? strlen(windows[i].name) : 0;
    if (count)
        for (;;) {
            target = 0;
            for (i = 0; i < MAX_WINDOWS; i++) target += lens[i] < width ? lens[i] : width;
            if (target <= avail || width == 1) {
                extra = target < avail ? avail - target : 0;
                break;
            }
            --width;
        }
    for (i = 0; i < MAX_WINDOWS; i++)
        if (windows[i].occupied) {
            if (bar[n - 1] != ' ') barpart(bar, &n, " ", 1, 80);
            if (i == active_window) barpart(bar, &n, "[", 1, 80);
            bar[n++] = '0' + i;
            bar[n++] = ':';
            if (lens[i] > width && extra) {
                --extra;
                bar_name(bar, &n, windows[i].name, width + 1);
            } else
                bar_name(bar, &n, windows[i].name, width);
            if (windows[i].unread) bar[n++] = windows[i].unread == 2 ? '!' : '*';
            if (i == active_window) barpart(bar, &n, "]", 1, 80);
        }
}

void statusbar(void) {
    char *bar = rowbuf;
    header_refresh();
    format_status(bar);
    /* CXEM ESC G4/G0: reverse bar, then restore normal input attributes. */
    if (bars_drawn & 2)
        vdc_row(STATUS_ROW, bar);
    else {
        pos(STATUS_ROW, 0);
        text("\033G4");
        text(bar);
        text("\033G0");
        bars_drawn |= 2;
    }
    prompt();
}

void state(char *s) {
    strncpy(connection, s, sizeof(connection) - 1);
    connection[sizeof(connection) - 1] = 0;
    header_force = 1;
    statusbar();
    if (strlen(s) >= sizeof(connection)) message(s);
}

/* Send the scheme's colors; the next clear screen paints every cell. */
void colors_apply(void) {
    static char e[] = "\033\033\033 \033\033\0330\033G0";
    e[3] = 0x20 + scheme_fg[scheme];
    e[7] = 0x30 + scheme_bg[scheme];
    text(e);
}

/* CP/M's own colors, read at start-up and set again on exit, so CP/M comes back as it was. The
 * background is R26 bits 3-0; the text color is the attribute of the last character before the cursor
 * (the ZCHAT command just typed). Both are RGBI values. The color escapes ESC ESC ESC $20+n (text) and
 * $30+n (background) take a 40-column color number n that the CP/M ROM turns into RGBI with its fixed
 * table (CXROMK.ASM color$convert$tbl), so the RGBI values are turned back with the inverse table.
 * (The $50/$60 escapes use the user's KEYFIG color table instead, which could differ.) */
static const unsigned char rgbi_to_color[16] = {0, 12, 6, 14, 5, 13, 11, 3, 2, 10, 8, 4, 9, 7, 15, 1};
static unsigned char cpm_text = 15, cpm_background;

static unsigned char vdc_read(unsigned int a) {
    unsigned char iff = z80_get_int_state(), hi, lo, c;
    intrinsic_di();
    hi = invdc(18);
    lo = invdc(19);
    outvdc(18, a >> 8);
    outvdc(19, a & 255);
    c = invdc(31);
    outvdc(18, hi);
    outvdc(19, lo);
    z80_set_int_state(iff);
    return c;
}

void colors_save(void) {
    unsigned int screen = ((unsigned int)invdc(12) << 8) | invdc(13);
    unsigned int attr = ((unsigned int)invdc(20) << 8) | invdc(21);
    unsigned int a = ((unsigned int)invdc(14) << 8) | invdc(15), n = 0;
    cpm_background = invdc(26) & 15;
    while (a > screen && a - screen <= 2000 && n++ < 160)
        if (vdc_read(--a) != ' ') {
            cpm_text = vdc_read(attr + (a - screen)) & 15;
            break;
        }
}

void colors_restore(void) {
    static char e[] = "\033\033\033 \033\033\0330\033G0";
    e[3] = 0x20 + rgbi_to_color[cpm_text];
    e[7] = 0x30 + rgbi_to_color[cpm_background];
    text(e);
}

void colors_redraw(void) {
    colors_apply();
    ch(26);
    bars_drawn = 0;
    header_force = 1;
    header_refresh();
    statusbar();
    window_redraw();
    prompt();
}
