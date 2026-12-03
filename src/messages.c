/* messages.c - how incoming IRC lines are shown: chat, actions, notices, joins, parts, nick
 * changes, WHOIS replies, NAMES summaries and other numerics, each in the right window.
 */
#include "zchat.h"

/* Names on join (353 ... 366): counted, then one line per channel, as irssi
 * does: the names themselves when there are at most NAMES_LIST, else
 * "#chan: N users (K ops)". /names shows every 353 line. */
#define NAMES_LIST 18
static unsigned char names_win = 0xff;
unsigned char names_req; /* /names asked: show every reply line */
static unsigned int names_count, names_ops, names_len;
static char names_chan[48], names_text[200];
static void names_flush(void) {
    if (names_win == 0xff) return;
    if (names_count <= NAMES_LIST && names_len)
        snprintf(out, sizeof(out), "*** Users: %s", names_text);
    else
        snprintf(out, sizeof(out), "*** %s: %u users (%u ops); /names lists them", names_chan, names_count,
                 names_ops);
    chat_message(names_win, out);
    names_win = 0xff;
}

static void names_add(unsigned char w, char *chan, char *p) {
    unsigned char to = w ? w : active_window, h;
    unsigned int i;
    char *body;
    if (names_win != to || strcmp(names_chan, chan)) {
        names_flush();
        names_win = to;
        strncpy(names_chan, chan, 47);
        names_chan[47] = 0;
        names_count = names_ops = names_len = 0;
        names_text[0] = 0;
    }
    if (names_req) {
        snprintf(out, sizeof(out), "*** Users: %s", p);
        chat_message(to, out);
    }
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (*p == '@') ++names_ops;
        body = p;
        while (*p && *p != ' ') ++p;
        i = (unsigned int)(p - body);
        ++names_count;
        if (names_len + i + 1 < sizeof(names_text)) {
            if (names_len) names_text[names_len++] = ' ';
            memcpy(names_text + names_len, body, i);
            names_len += i;
            names_text[names_len] = 0;
        }
        while (*body == '@' || *body == '+' || *body == '%' || *body == '&' || *body == '~') ++body;
        if (body < p) {
            pool_add(body, 0);
            h = nick_hash(body);
            seen_nicks[w][h >> 3] |= 1 << (h & 7);
        }
    }
}

/* A numeric's text without ":server NNN ournick"; errors (4xx/5xx) to the
 * active window. */
static void numeric_text(unsigned char w, char *cmdword, char **params, unsigned int n) {
    unsigned int i, k = 0, len;
    for (i = n > 1 ? 1 : 0; i < n; i++) {
        len = strlen(params[i]);
        if (k + len + 2 >= sizeof(out)) break;
        if (k) out[k++] = ' ';
        memcpy(out + k, params[i], len);
        k += len;
    }
    out[k] = 0;
    if (!w && (*cmdword == '4' || *cmdword == '5')) w = active_window;
    if (k) chat_message(w, out);
}

void route_message(char *s, char *command, char *args) {
    char sender[48], *p, *body, *params[15], *cmdword;
    unsigned int i = 0, n = 0, slen = strlen(s);
    unsigned char w = 0, h;
    windows_init();
    /* Split the line in place (it is the receive buffer, not used after
     * this): splitting only turns separating spaces into NULs, and RAW()
     * turns them back before a line is shown as received. Saves a 513-byte
     * buffer and a copy per line. */
#define RAW()                                                                                                \
    {                                                                                                        \
        char *q = s, *e = s + slen;                                                                          \
        while (q < e && (q = memchr(q, 0, e - q))) *q++ = ' ';                                               \
    }
    p = s;
    sender[0] = 0;
    if (*p == ':') {
        ++p;
        while (*p && *p != ' ') {
            if (i < 47 && *p != '!') sender[i++] = *p;
            if (*p == '!') break;
            ++p;
        }
        sender[i] = 0;
        p = strchr(s, ' ');
        if (!p) return;
        ++p;
    }
    cmdword = p;
    while (*p && *p != ' ') ++p;
    if (*p) *p++ = 0;
    while (*p && n < 15) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (*p == ':') {
            params[n++] = p + 1;
            break;
        }
        params[n++] = p;
        while (*p && *p != ' ') ++p;
        if (*p) *p++ = 0;
    }
    if (!strcmp(cmdword, "PING") || !strcmp(cmdword, "PONG")) return;
    if ((!strcmp(cmdword, "PRIVMSG") || !strcmp(cmdword, "NOTICE")) && n >= 2) {
        unsigned char notice = !strcmp(cmdword, "NOTICE");
        /* A CTCP request (VERSION, PING...) is answered, not shown: it must
         * not open a query window. ACTION is a message and does. */
        unsigned char ctcp = params[1][0] == 1 && strncmp(params[1] + 1, "ACTION ", 7);
        if (word(params[0], nick)) {
            w = window_find(sender, !notice && !ctcp);
            if (w) windows[w].joined = 1;
        } else
            w = window_find(params[0], 0);
        pool_add(sender, 1);
        h = nick_hash(sender);
        seen_nicks[w][h >> 3] |= 1 << (h & 7);
        body = params[1];
        if (*body == 1) {
            unsigned int len = strlen(body);
            if (len < 2 || body[len - 1] != 1) return;
            body[len - 1] = 0;
            ++body;
            if (!strncmp(body, "ACTION ", 7))
                snprintf(out, sizeof(out), "* %s %s", sender, body + 7);
            else if (!notice && word(params[0], nick) &&
                     (!strcmp(body, "VERSION") || !strcmp(body, "CLIENTINFO") || !strcmp(body, "TIME") ||
                      !strncmp(body, "PING ", 5))) {
                if (!strcmp(body, "VERSION"))
                    body = "VERSION ZChat 128 1.0 (C128 CP/M Z80)";
                else if (!strcmp(body, "CLIENTINFO"))
                    body = "CLIENTINFO ACTION CLIENTINFO PING TIME VERSION";
                else if (!strcmp(body, "TIME")) {
                    if (rtc_valid) {
                        unsigned long t = (rtc_seconds + elapsed(seconds_now(), rtc_sample)) % 86400UL;
                        snprintf(out, sizeof(out), "NOTICE %s :\001TIME %02u:%02u\001", sender,
                                 (unsigned int)(t / 3600), (unsigned int)(t % 3600 / 60));
                    } else
                        snprintf(out, sizeof(out), "NOTICE %s :\001TIME unavailable\001", sender);
                    sendline(out);
                    return;
                }
                snprintf(out, sizeof(out), "NOTICE %s :\001%s\001", sender, body);
                sendline(out);
                return;
            } else {
                snprintf(out, sizeof(out), "-%s- CTCP %s", sender, body);
            }
        } else { /* "<nick> text" or "-nick- text" without snprintf */
            out[0] = notice ? '-' : '<';
            strcpy(out + 1, sender);
            strcat(out, notice ? "- " : "> ");
            strncat(out, body, sizeof(out) - strlen(out) - 1);
        }
        chat_message(w, out);
        /* BIOS BEL, not SID register pokes; one alert per mentioning message.
         * Notices/CTCP metadata are not ordinary mention notifications.
         * A private message is addressed to us, so it counts as a mention
         * (! and a beep), as in irssi and geoChat 128. */
        if (!notice && (params[1][0] != 1 || !strncmp(body, "ACTION ", 7)) &&
            (word(params[0], nick) || mentions_nick(body))) {
            ch(7);
            if (w != active_window) {
                windows[w].unread = 2;
                statusbar();
            }
        }
        return;
    }
    if (!strcmp(cmdword, "INVITE")) {
        if (n >= 2 && word(params[0], nick) && params[1][0] == '#' && strlen(params[1]) > 1 &&
            strlen(params[1]) < 48 && !strchr(params[1], ' ') && !strchr(params[1], ',')) {
            snprintf(out, sizeof(out), "*** %s invited you to %s. Use /join %s", sender, params[1],
                     params[1]);
            chat_message(active_window, out);
        }
        return;
    }
    /* Quiet terminators only: retain topic metadata, creation times and errors. */
    if (!strcmp(cmdword, "366")) {
        names_flush();
        names_req = 0;
        return;
    }
    /* Quiet: list ends, topic setter/time and channel creation time, the
     * server's version/capability lines (004, 005), and 470 (shown by process()). */
    if (!strcmp(cmdword, "318") || !strcmp(cmdword, "315") || !strcmp(cmdword, "470") ||
        !strcmp(cmdword, "333") || !strcmp(cmdword, "329") || !strcmp(cmdword, "004") ||
        !strcmp(cmdword, "005"))
        return;
    if (!strcmp(cmdword, "301")) {
        if (n >= 3) {
            w = window_find(params[1], 0);
            if (!w) w = active_window;
            snprintf(out, sizeof(out), "*** %s is away: %s", params[1], params[2]);
            chat_message(w, out);
        }
        return;
    }
    if (!strcmp(cmdword, "311") || !strcmp(cmdword, "312") || !strcmp(cmdword, "319") ||
        !strcmp(cmdword, "330") || !strcmp(cmdword, "317") || !strcmp(cmdword, "671")) {
        if (n < 3) return;
        if (!strcmp(cmdword, "311")) {
            if (n < 6) return;
            snprintf(out, sizeof(out), "*** %s is %s@%s (%s)", params[1], params[2], params[3], params[5]);
        } else if (!strcmp(cmdword, "312")) {
            if (n < 4) return;
            snprintf(out, sizeof(out), "*** %s uses server %s (%s)", params[1], params[2], params[3]);
        } else if (!strcmp(cmdword, "319"))
            snprintf(out, sizeof(out), "*** %s channels: %s", params[1], params[2]);
        else if (!strcmp(cmdword, "330"))
            snprintf(out, sizeof(out), "*** %s account: %s", params[1], params[2]);
        else if (!strcmp(cmdword, "317"))
            snprintf(out, sizeof(out), "*** %s idle: %s seconds", params[1], params[2]);
        else
            snprintf(out, sizeof(out), "*** %s: %s", params[1], params[2]);
        chat_message(active_window, out);
        return;
    }
    if ((!strcmp(cmdword, "JOIN") || !strcmp(cmdword, "PART") || !strcmp(cmdword, "KICK") ||
         !strcmp(cmdword, "TOPIC") || !strcmp(cmdword, "MODE")) &&
        n) {
        if (!strcmp(cmdword, "JOIN")) pool_add(sender, 1);
        w = window_find(params[0], 0);
        h = nick_hash(sender);
        seen_nicks[w][h >> 3] |= 1 << (h & 7);
        if (!strcmp(cmdword, "JOIN"))
            snprintf(out, sizeof(out), "*** %s joined %s", sender, params[0]);
        else if (!strcmp(cmdword, "PART"))
            snprintf(out, sizeof(out), "*** %s left %s (%s)", sender, params[0], n > 1 ? params[1] : "");
        else if (!strcmp(cmdword, "TOPIC") && n > 1) {
            if (w) topic_set(w, params[1]);
            snprintf(out, sizeof(out), "*** %s set topic: %s", sender, params[1]);
        } else if (!strcmp(cmdword, "KICK")) {
            if (n < 2) return;
            snprintf(out, sizeof(out), "*** %s kicked %s from %s (%s)", sender, params[1], params[0],
                     n > 2 ? params[2] : "no reason");
        } else if (!strcmp(cmdword, "MODE")) {
            if (n < 2) return;
            snprintf(out, sizeof(out), "*** %s sets mode %s", sender, params[1]);
            for (i = 2; i < n; i++) {
                unsigned int len = strlen(out);
                snprintf(out + len, sizeof(out) - len, " %s", params[i]);
            }
        } else {
            RAW();
            chat_message(w, s);
            return;
        }
        chat_message(w, out);
        return;
    }
    if ((!strcmp(cmdword, "QUIT") || !strcmp(cmdword, "NICK")) && n) {
        if (!strcmp(cmdword, "NICK")) {
            char *q;
            for (q = nick_pool; *q; q += strlen(q) + 1)
                if (word(q, sender)) {
                    pool_remove(q);
                    break;
                }
            pool_add(params[0], 1);
        }
        h = nick_hash(sender);
        /* A renamed peer may already have a query window. Merge its history
         * into that slot so future replies cannot select two duplicate names. */
        if (!strcmp(cmdword, "NICK") && validnick(params[0])) {
            unsigned char old = window_find(sender, 0), dest = window_find(params[0], 0);
            if (old && dest && old != dest && windows[old].name[0] != '#') {
                unsigned int k;
                vc_valid[old] = vc_valid[dest] = 0;
                history_merge(old, dest);
                for (k = 0; k < 32; k++) seen_nicks[dest][k] |= seen_nicks[old][k];
                if (windows[old].unread > windows[dest].unread) windows[dest].unread = windows[old].unread;
                windows[dest].joined = 1;
                windows[old].occupied = 0;
                if (active_window == old) {
                    strcpy(drafts[dest], input);
                    draft_cursor[dest] = input_cursor;
                    completion_nth = 0;
                    active_window = dest;
                    header_force = 1;
                    strcpy(channel, windows[dest].name);
                    joined = 1;
                    window_redraw();
                }
            }
        }
        snprintf(out, sizeof(out), !strcmp(cmdword, "NICK") ? "*** %s is now %s" : "*** %s quit (%s)", sender,
                 params[0]);
        for (w = 1; w < MAX_WINDOWS; w++)
            if (windows[w].occupied &&
                ((seen_nicks[w][h >> 3] & (1 << (h & 7))) || word(windows[w].name, sender))) {
                if (!strcmp(cmdword, "NICK") && word(windows[w].name, sender) && validnick(params[0])) {
                    strcpy(windows[w].name, params[0]);
                    if (w == active_window) {
                        strcpy(channel, params[0]);
                        header_force = 1;
                    }
                }
                if (!strcmp(cmdword, "NICK")) {
                    unsigned char nh = nick_hash(params[0]);
                    seen_nicks[w][nh >> 3] |= 1 << (nh & 7);
                }
                chat_message(w, out);
            }
        statusbar();
        return;
    }
    /* Channel numerics carry our nick first and the channel in a later field. */
    for (i = 1; i < n; i++)
        if (params[i][0] == '#') {
            w = window_find(params[i], 0);
            break;
        }
    if (w && !strcmp(cmdword, "332") && n >= 3) {
        topic_set(w, params[n - 1]);
        snprintf(out, sizeof(out), "*** Topic: %s", params[n - 1]);
        chat_message(w, out);
        return;
    }
    if (w && !strcmp(cmdword, "331")) topic_set(w, "");
    if (!strcmp(cmdword, "353") && n >= 4) {
        names_add(w, params[n - 2], params[n - 1]);
        return;
    }
    /* Other numerics: just the text, without ":server NNN ournick". */
    if (cmdword[0] >= '0' && cmdword[0] <= '9' && cmdword[1] && cmdword[2] && !cmdword[3]) {
        numeric_text(w, cmdword, params, n);
        return;
    }
    RAW();
    chat_message(w, s);
    (void)command;
    (void)args;
}
