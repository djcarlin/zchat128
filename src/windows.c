/* windows.c - the chat windows (server, channels, private chats), their history and paging.
 *
 * Window 0 is the server window; 1-7 are channels and queries. Every line shown in a window is
 * stored in the REU history (history.c) and, if the window is active, drawn on screen.
 */
#include "zchat.h"

struct chat_window windows[MAX_WINDOWS];
unsigned char active_window = 1, windows_ready, scroll_more;
char topics[MAX_WINDOWS][64];  /* per-window topic for the title bar, control codes removed */
char drafts[MAX_WINDOWS][121]; /* each window's unsent input */
unsigned char draft_cursor[MAX_WINDOWS];

unsigned int view_offset;
#define PAGE_STEP (CHAT_ROWS - 1)
#define PAGE_STACK 16
static unsigned long row_ptr[CHAT_ROWS], view_bottom, view_older, page_bottom[PAGE_STACK];
static unsigned char view_window, page_back[PAGE_STACK], page_depth;
unsigned char rows_mapped; /* row_ptr[] matches the rows on screen */
/* filter79(): copy up to flt_max (1..79) characters flt_src -> flt_dst, '?'
 * for anything outside 32..126, NUL-terminate, advance flt_src. Assembly on
 * the C128. */
char *flt_src, *flt_dst;
unsigned char flt_max = 79;
#ifdef CPMIRC_HOST_TEST
void filter79(void) {
    unsigned char n = 0, c;
    while ((c = *flt_src) && n < flt_max) {
        ++flt_src;
        flt_dst[n++] = (c >= 32 && c <= 126) ? c : '?';
    }
    flt_dst[n] = 0;
}
#endif
void topic_set(unsigned char w, char *s) {
    unsigned char n = 0, c;
    if (w >= MAX_WINDOWS) return;
    while ((c = *s++) && n < sizeof(topics[0]) - 1) {
        if (c == 3) { /* mIRC color: ^C[fg[,bg]], one or two digits each */
            if (*s >= '0' && *s <= '9') {
                ++s;
                if (*s >= '0' && *s <= '9') ++s;
            }
            if (*s == ',' && s[1] >= '0' && s[1] <= '9') {
                s += 2;
                if (*s >= '0' && *s <= '9') ++s;
            }
            continue;
        }
        if (c < 32) continue;
        topics[w][n++] = c <= 126 ? c : '?';
    }
    topics[w][n] = 0;
    if (w == active_window) header_force = 1;
}

void windows_init(void) {
    if (windows_ready) return;
    memset(windows, 0, sizeof(windows));
    memset(topics, 0, sizeof(topics));
    header_force = 1;
    memset(drafts, 0, sizeof(drafts));
    memset(draft_cursor, 0, sizeof(draft_cursor));
    nick_pool[0] = 0;
    nick_pool_used = completion_nth = 0;
    memset(pool_seen, 0, sizeof(pool_seen));
    windows[0].occupied = windows[1].occupied = 1;
    strcpy(windows[0].name, "server");
    strcpy(windows[1].name, channel);
    windows[1].want_join = 1;
    active_window = 1;
    history_reset();
    view_offset = scroll_more = 0;
    windows_ready = 1;
}

unsigned char window_find(char *name, unsigned char create) {
    unsigned char i, free_slot = 0;
    windows_init();
    for (i = 1; i < MAX_WINDOWS; i++) {
        if (windows[i].occupied && word(windows[i].name, name)) return i;
        if (!windows[i].occupied && !free_slot) free_slot = i;
    }
    if (create && free_slot && strlen(name) < 48) {
        drafts[free_slot][0] = draft_cursor[free_slot] = 0;
        vc_valid[free_slot] = 0;
        memset(&windows[free_slot], 0, sizeof(windows[free_slot]));
        topics[free_slot][0] = 0;
        strcpy(windows[free_slot].name, name);
        windows[free_slot].occupied = 1;
        return free_slot;
    }
    return 0;
}

/* Store and show a message, split into 79-column rows. A prefix (the
 * timestamp, printable) starts the first row, as if prepended to s.
 * Word wrap, irssi style: a row that would end inside a word ends at the
 * last space instead, and continuation rows are indented to where the text
 * starts, after "hh:mm <nick> " (or "* ", "*** "), at most column 20 so a
 * long nick still leaves 59 columns. A word longer than a whole row (a long
 * URL) is still cut at the edge. filter79 copies 1:1, so dest column i is
 * start[i-k]. Rows are wrapped once here; the REU keeps them as shown. */
#define WRAP_INDENT_MAX 20
void window_message_p(unsigned char w, char *prefix, char *s) {
    char dest[80], *start;
    unsigned char k = 0, ind, j;
    windows_init();
    if (prefix) {
        k = strlen(prefix);
        memcpy(dest, prefix, k);
    }
    start = strchr(s, ' ');
    ind = k;
    if (start) ind = (start - s < WRAP_INDENT_MAX - k) ? k + (start - s) + 1 : WRAP_INDENT_MAX;
    do {
        start = s;
        flt_src = s;
        flt_dst = dest + k;
        flt_max = 79 - k;
        filter79();
        s = flt_src;
        if (*s && *s != ' ') { /* the row ends inside a word */
            j = k + (s - start);
            while (j > ind && dest[j] != ' ') --j;
            if (j > ind) { /* a space after the indent: cut there */
                s = start + (j - k) + 1;
                while (j > ind && dest[j] == ' ') dest[j--] = 0;
            }
        }
        while (*s == ' ') ++s; /* no row starts with a space */
        history_append(w, dest);
        vc_valid[w] = 0;
        if (w == active_window) {
            if (view_offset) {
                scroll_more = 1;
                if (view_offset < HISTORY_LINES - 1) ++view_offset;
            } else
                display_row(dest);
        }
        memset(dest, ' ', ind);
        k = ind; /* continuation rows: hanging indent */
    } while (*s);
    if (w == active_window && view_offset) statusbar();
    if (w != active_window && !windows[w].unread) {
        windows[w].unread = 1;
        statusbar();
    }
}

void window_message(unsigned char w, char *s) {
    window_message_p(w, 0, s);
}

/* Stamp once at receipt/send time, before wrapping; stored REU text retains
 * its timestamp when redrawn. Help, settings and local diagnostics stay plain. */
/* "hh:mm " rebuilt only when the clock value changes (32-bit division and
 * snprintf on every line were a measurable part of a burst). */
void chat_message(unsigned char w, char *s) {
    unsigned long now;
    if (!timestamps) {
        window_message(w, s);
        return;
    }
    now = recent_seconds();
    if (!rtc_valid)
        strcpy(stamp, "--:-- ");
    else if (now != stamp_key) {
        unsigned long t = (rtc_seconds + elapsed(now, rtc_sample)) % 86400UL;
        unsigned int h = (unsigned int)(t / 3600), mi = (unsigned int)((t / 60) % 60);
        stamp[0] = '0' + h / 10;
        stamp[1] = '0' + h % 10;
        stamp[3] = '0' + mi / 10;
        stamp[4] = '0' + mi % 10;
        stamp[2] = ':';
    }
    stamp_key = rtc_valid ? now : 0xffffffffUL;
    window_message_p(w, stamp, s); /* no 522-byte copy on the stack */
}

void message(char *s) {
    window_message(active_window, s);
}

/* Paging (F1/F3/ESC). Every REU read goes through the BIOS and the 8502
 * (about 12 ms in VICE), and history links only point back in time. So
 * walking from the newest line on every page key cost 80-180 reads (1.5-2.3 s,
 * worse the further back) and the keyboard felt dead. Instead remember which
 * history line each visible row is (row_ptr), the line above the top row
 * (view_older) and, for F3, the bottom rows of the pages left behind.
 * F1 then reads only the 20 new lines, F3 and ESC the 21 they show. */
static void paint_rows(unsigned char count) {
    unsigned char i;
    for (i = 0; i < CHAT_ROWS; i++) {
        used = i + 1;
        rownext = (i + 1) % CHAT_ROWS;
        redraw();
        collect_key();
    }
    used = count;
    rownext = count % CHAT_ROWS;
    rows_mapped = 1;
    statusbar();
}

/* Redraw the active window from history, bottom row = view_bottom when
 * scrolled back, else the newest line. */
void window_redraw(void) {
    unsigned int count = 0;
    unsigned long p;
    char slot[85];
    pend_rows = pend_scroll = 0; /* everything is redrawn below */
    if (view_offset && (view_window != active_window || !history_valid(view_bottom)))
        view_offset = scroll_more = 0;
    if (!view_offset) {
        page_depth = 0;
        view_bottom = history_head[active_window];
        view_window = active_window;
    }
    p = view_bottom;
    /* Read text and link in one 85-byte transfer per row and fill rows
     * newest-first from the bottom. */
    memset(rows, 0, sizeof(rows));
    while (history_valid(p) && count < CHAT_ROWS) {
        history_xfer(p, 0, slot, 85, 0);
        memcpy(rows[CHAT_ROWS - 1 - count], slot, 80);
        rows[CHAT_ROWS - 1 - count][79] = 0;
        row_ptr[CHAT_ROWS - 1 - count] = p;
        ++count;
        p = history_prev_from(p, (unsigned char *)slot + 80);
        collect_key();
    }
    view_older = p;
    if (count < CHAT_ROWS) {
        memmove(rows[0], rows[CHAT_ROWS - count], (unsigned int)count * 80);
        memmove(row_ptr, row_ptr + CHAT_ROWS - count, (unsigned int)count * sizeof(row_ptr[0]));
        memset(rows[count], 0, (unsigned int)(CHAT_ROWS - count) * 80);
    }
    paint_rows(count);
}

void window_switch(unsigned char w) {
    flush_draw();
    windows_init();
    if (w >= MAX_WINDOWS || !windows[w].occupied) {
        message("No such window; /windows lists windows");
        return;
    }
    if (w == active_window) {
        windows[w].unread = 0;
        statusbar();
        return;
    }
    if (windows[active_window].occupied) {
        strcpy(drafts[active_window], input);
        draft_cursor[active_window] = input_cursor;
    }
    strcpy(input, drafts[w]);
    inputlen = strlen(input);
    input_cursor = draft_cursor[w];
    input_back = 0;
    saved_draft[0] = 0;
    completion_nth = 0;
    if (vc_enabled && !view_offset) vc_save(active_window, w, used);
    active_window = w;
    windows[w].unread = 0;
    view_offset = scroll_more = 0;
    header_force = 1;
    strcpy(channel, windows[w].name);
    joined = windows[w].joined;
    if (vc_enabled && vc_valid[w]) {
        vc_transfer(vc_window_address(w), (((unsigned int)invdc(12) << 8) | invdc(13)) + CHAT_TOP * 80);
        used = vc_used[w];
        rownext = used % CHAT_ROWS;
        vc_touch(w);
        ++vc_hits;
        statusbar();
    } else {
        ++vc_misses;
        window_redraw();
    }
}

/* F5/F7: the previous/next open window. SHIFT+F5/F7 (unread_first):
 * the nearest window in that direction with unread messages, else the
 * next open one. Never switch automatically on arrival. */
void window_next(int direction, unsigned char unread_first) {
    unsigned char i, w = active_window;
    windows_init();
    if (unread_first)
        for (i = 0; i < MAX_WINDOWS - 1; i++) {
            w = (w + MAX_WINDOWS + direction) % MAX_WINDOWS;
            if (windows[w].occupied && windows[w].unread) {
                window_switch(w);
                return;
            }
        }
    w = active_window;
    for (i = 0; i < MAX_WINDOWS; i++) {
        w = (w + MAX_WINDOWS + direction) % MAX_WINDOWS;
        if (windows[w].occupied) {
            window_switch(w);
            return;
        }
    }
}

void page_history(int direction) {
    unsigned char k = 0, i;
    unsigned int n;
    unsigned long p, saved[CHAT_ROWS];
    char slot[85];
    if (direction < 0) {
        /* Live rows (or rows changed since) are not mapped to history yet. */
        if (!view_offset || !rows_mapped) window_redraw();
        if (used < CHAT_ROWS || !history_valid(view_older)) return; /* nothing older */
        memcpy(saved, row_ptr, sizeof(saved));
        /* The top row becomes the bottom row; read up to 20 older lines above it. */
        memcpy(rows[PAGE_STEP], rows[0], 80);
        row_ptr[PAGE_STEP] = row_ptr[0];
        p = view_older;
        while (k < PAGE_STEP && history_valid(p)) {
            i = PAGE_STEP - 1 - k;
            history_xfer(p, 0, slot, 85, 0);
            memcpy(rows[i], slot, 80);
            rows[i][79] = 0;
            row_ptr[i] = p;
            ++k;
            p = history_prev_from(p, (unsigned char *)slot + 80);
            collect_key();
        }
        if (page_depth == PAGE_STACK) { /* keep the newest pages; F3 walks for older ones */
            memmove(page_bottom, page_bottom + 1, (PAGE_STACK - 1) * sizeof(page_bottom[0]));
            memmove(page_back, page_back + 1, PAGE_STACK - 1);
            --page_depth;
        }
        page_bottom[page_depth] = saved[PAGE_STEP];
        page_back[page_depth++] = k;
        view_offset += k;
        if (k < PAGE_STEP) {
            view_bottom = saved[PAGE_STEP - k];
            window_redraw();
            return;
        } /* oldest page: fill it */
        view_older = p;
        view_bottom = row_ptr[PAGE_STEP];
        paint_rows(CHAT_ROWS);
        return;
    }
    if (direction > 0) {
        if (!view_offset) return;
        if (page_depth) {
            --page_depth;
            view_bottom = page_bottom[page_depth];
            k = page_back[page_depth];
            view_offset = view_offset > k ? view_offset - k : 0;
        } else {
            view_offset = view_offset > PAGE_STEP ? view_offset - PAGE_STEP : 0;
            for (p = history_head[active_window], n = 0; n < view_offset && history_valid(p); n++) {
                p = history_prev(p);
                collect_key();
            }
            view_bottom = p;
        }
    } else
        view_offset = 0;
    if (!view_offset) scroll_more = 0;
    window_redraw();
}
