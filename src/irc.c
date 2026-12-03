/* irc.c - the IRC session: sending lines, reading the socket, registration, keepalive, joins,
 * nick fallbacks and the protocol state that messages.c does not show.
 */
#include "zchat.h"

char nick[24], channel[48];        /* our nick; the active window's name */
char endpoint[22], connection[16]; /* "host:port"; connection state shown in the status bar */
char line[513], out[513];          /* the line being received; a shared formatting buffer */
unsigned int linelen;
unsigned char socket_id, owned, running = 1, dropping, testmode;
unsigned char welcomed, joined, pinged, ponged, messaged, test_sent, test_done, peer_closed;
unsigned char nick_fallbacks;
unsigned char away; /* the server says we are marked away (306), until 305 */

#ifndef KEEPALIVE_SECONDS
#define KEEPALIVE_SECONDS 180
#endif
#ifndef KEEPALIVE_GRACE
#define KEEPALIVE_GRACE 90
#endif
unsigned char user_quit, fatal_error, keepalive_pending;
unsigned long last_receive, keepalive_sent, registered_at;
static unsigned long join_started;
unsigned char join_pending; /* bit per window: auto-join sent, no JOIN or error back yet */
int sendline(char *s) {
    unsigned int off = 0, n, len = strlen(s);
    if (!owned) {
        message("Offline; waiting to reconnect");
        return 0;
    }
    if (len > 510) return 0;
    while (off < len + 2) {
        n = len + 2 - off;
        if (n > 120) n = 120;
        cmd[0] = 3;
        cmd[1] = 0x11;
        cmd[2] = socket_id;
        {
            unsigned int j;
            for (j = 0; j < n; ++j) {
                unsigned int k = off + j;
                cmd[j + 3] = k < len ? s[k] : (k == len ? 13 : 10);
            }
        }
        if (!exchange(n + 3) || !code('0') || nr != 2 || !count() || count() > n) {
            state("Network write failed");
            running = 0;
            return 0;
        }
        off += count();
    }
    return 1;
}

/* "joining..." lasts until every auto-join channel has answered (JOIN or a
 * join error) or JOIN_SECONDS have passed. */
#define JOIN_SECONDS 30
static void join_done(unsigned char w) {
    if (!(join_pending & (1 << w))) return;
    join_pending &= ~(1 << w);
    if (!join_pending) state("Online");
}

void heartbeat(void) {
    unsigned long now;
    if (!owned || !running || testmode || !clock_due) return;
    now = recent_seconds();
    if (!welcomed && elapsed(now, registered_at) >= 90) {
        state("Registration timeout");
        running = 0;
        return;
    }
    if (join_pending && elapsed(now, join_started) >= JOIN_SECONDS) {
        join_pending = 0;
        state("Online");
    }
    if (keepalive_pending && elapsed(now, keepalive_sent) >= KEEPALIVE_GRACE) {
        state("Keepalive timeout");
        running = 0;
        return;
    }
    if (welcomed && !keepalive_pending && elapsed(now, last_receive) >= KEEPALIVE_SECONDS) {
        if (sendline("PING :cpmirc-keepalive")) {
            keepalive_pending = 1;
            keepalive_sent = now;
        }
    }
}

static void process(char *s) {
    char *command = s, *args, *end;
    last_receive = recent_seconds();
    if (*command == ':') {
        command = strchr(command, ' ');
        if (!command) return;
        ++command;
    }
    end = strchr(command, ' ');
    if (end) {
        *end = 0;
        args = end + 1;
    } else
        args = command + strlen(command);
    if (!strcmp(command, "PING")) {
        strcpy(out, "PONG ");
        strncat(out, args, 505);
        if (sendline(out)) pinged = 1;
    } else if (!strcmp(command, "PONG")) {
        char *token = strchr(args, ':');
        if (token && !strcmp(token + 1, "cpmirc-selftest")) ponged = 1;
        if (token && !strcmp(token + 1, "cpmirc-keepalive")) keepalive_pending = 0;
    } else if (!strcmp(command, "001")) {
        if (!welcomed && word(args, nick)) {
            unsigned char w;
            windows_init();
            welcomed = 1;
            join_pending = 0;
            join_started = recent_seconds();
            for (w = 1; w < MAX_WINDOWS && running; w++)
                if (windows[w].occupied && windows[w].want_join) {
                    snprintf(out, sizeof(out), "JOIN %s", windows[w].name);
                    sendline(out);
                    join_pending |= 1 << w;
                }
            state(join_pending ? "Joining..." : "Online");
        }
    } else if (!strcmp(command, "JOIN")) {
        if (*s == ':' && word(s + 1, nick)) {
            unsigned char w = window_find(args + (*args == ':'), 0);
            /* Joined to a channel we have no window for (a server-side forward
             * or join): give it one, so its messages do not land in the server window. */
            if (!w) w = window_find(args + (*args == ':'), 1);
            if (w) {
                windows[w].joined = 1;
                join_done(w);
                statusbar();
            }
        }
        /* First milestone: confirm our own JOIN, rather than any user's JOIN. */
        if (*s == ':' && word(s + 1, nick) && word(args + (*args == ':'), channel)) joined = 1;
    } else if (!strcmp(command, "PRIVMSG")) {
        messaged = 1;
        if (testmode && word(args, channel)) {
            char *body = strchr(args, ' ');
            if (body && !strcmp(body, " :ZCHAT-TEST-DONE")) test_done = 1;
        }
    } else if (!strcmp(command, "NICK")) {
        if (*s == ':' && word(s + 1, nick)) {
            char *newnick = args + (*args == ':');
            if (*newnick && strlen(newnick) < sizeof(nick) && !strchr(newnick, ' ')) {
                strcpy(nick, newnick);
                header_force = 1;
                statusbar();
            }
        }
    } else if (!strcmp(command, "PART")) {
        if (*s == ':' && word(s + 1, nick)) {
            char target[48];
            unsigned int i = 0;
            unsigned char w;
            while (args[i] && args[i] != ' ' && i < 47) {
                target[i] = args[i];
                ++i;
            }
            target[i] = 0;
            w = window_find(target, 0);
            if (w) windows[w].joined = 0;
        }
        if (*s == ':' && word(s + 1, nick) && word(args, channel)) {
            joined = 0;
            windows[active_window].joined = 0;
        }
    } else if (!strcmp(command, "KICK")) {
        char *who = strchr(args, ' ');
        if (who && word(who + 1, nick)) {
            char target[48];
            unsigned int i = 0;
            unsigned char w;
            while (args[i] && args[i] != ' ' && i < 47) {
                target[i] = args[i];
                ++i;
            }
            target[i] = 0;
            w = window_find(target, 0);
            if (w) windows[w].joined = 0;
        }
        if (word(args, channel) && who && word(who + 1, nick)) {
            joined = 0;
            windows[active_window].joined = 0;
        }
    } else if (!strcmp(command, "433") && !welcomed && nick_fallbacks < 3) {
        /* Three alternatives, one suffix byte; truncate only a full-length base. */
        unsigned int len = strlen(nick);
        if (!nick_fallbacks) {
            if (len >= sizeof(nick) - 1) --len;
            nick[len] = '_';
            nick[len + 1] = 0;
        } else
            nick[len - 1] = (char)('1' + nick_fallbacks);
        ++nick_fallbacks;
        snprintf(out, sizeof(out), "NICK %s", nick);
        sendline(out);
        state("Nickname taken; trying alternate");
    } else if (!strcmp(command, "433") || !strcmp(command, "432")) {
        state("Nickname rejected; choose another nickname");
        if (!welcomed) {
            fatal_error = 1;
            running = 0;
        }
    } else if (!strcmp(command, "403") || !strcmp(command, "405") || !strcmp(command, "471") ||
               !strcmp(command, "473") || !strcmp(command, "474") || !strcmp(command, "475") ||
               !strcmp(command, "476") || !strcmp(command, "477") || !strcmp(command, "489")) {
        char *target = strchr(args, ' ');
        unsigned char w = 0;
        if (target) {
            char name[48];
            unsigned int i = 0;
            ++target;
            while (target[i] && target[i] != ' ' && i < 47) {
                name[i] = target[i];
                ++i;
            }
            name[i] = 0;
            w = window_find(name, 0);
            if (w) {
                windows[w].joined = 0;
                windows[w].want_join = 0;
                join_done(w);
            }
        }
        if (w == active_window) joined = 0;
        window_message(w, "Channel join rejected; use /join #channel");
        if (testmode) running = 0;
    } else if (!strcmp(command, "470")) {
        /* ERR_LINKCHANNEL "<nick> <from> <to> :Forwarding to another channel"
         * (channel mode +f, e.g. Libera's ##chat sends unidentified users to
         * ##chat-overflow). The server joins us to <to>; move <from>'s window
         * there so the JOIN that follows and the channel's traffic land in it. */
        char from[48], to[48];
        unsigned char w, dest;
        take_word(take_word(take_word(args, from), from), to);
        w = window_find(from, 0);
        dest = *to ? window_find(to, 0) : 0;
        if (w && *to && !dest) {
            strcpy(windows[w].name, to);
            vc_valid[w] = 0;
            if (w == active_window) {
                strcpy(channel, to);
                header_force = 1;
            }
        } else if (w && dest) {
            windows[w].want_join = 0;
            join_done(w);
        }
        snprintf(out, sizeof(out), "*** %s forwarded you to %s", from, to);
        chat_message(dest ? dest : w, out);
        statusbar();
    } else if (!strcmp(command, "306") || !strcmp(command, "305")) {
        away = command[2] == '6'; /* RPL_NOWAWAY / RPL_UNAWAY, the replies to /away */
        statusbar();
    } else if (!strcmp(command, "ERROR")) {
        state("Server ERROR");
        running = 0;
    }
    if (end) *end = ' ';
    route_message(s, command, args);
    if (testmode && running && joined && !test_sent) {
        test_sent = 1;
        strcpy(out, "PRIVMSG ");
        strcat(out, channel);
        strcat(out, " :hello from CP/M Z80");
        sendline(out);
        if (running) sendline("PING :cpmirc-selftest");
    }
    if (testmode && running && welcomed && joined && ponged && test_done && test_sent) {
        sendline("QUIT :CP/M self-test complete");
        running = 0;
    }
}

void receive(void) {
    unsigned int n, i;
    unsigned char *data = received; /* net.c buffer; up to 255 bytes per READ */
    cmd[0] = 3;
    cmd[1] = 0x10;
    cmd[2] = socket_id;
    cmd[3] = 255;
    cmd[4] = 0;
    if (!exchange(5)) {
        running = 0;
        return;
    }
    if (code('2')) {
        char *err = strrchr(status, ':');
        if (err && atoi(err + 1) == 11) {
            defer_draw = 0;
            flush_draw();
            return;
        } /* idle: screen catches up */
    }
    if (code('1')) {
        owned = 0;
        peer_closed = 1;
        state("Disconnected by server");
        running = 0;
        return;
    }
    if (!code('0') || nr < 2 || count() > 255 || count() + 2 != nr) {
        state("Network read failed");
        running = 0;
        return;
    }
    n = count();
    memcpy(data, reply + 2, n);
    defer_draw = 1;
    /* Split at LF with memchr/memcpy (assembly in the library) instead of a
     * C loop per byte. Rules as before: CR is skipped anywhere, NUL or a
     * line over 510 bytes discards the line; the byte loop handles those. */
    i = 0;
    while (i < n) {
        unsigned char *seg = data + i, *nl = memchr(seg, 10, n - i);
        unsigned int len = nl ? (unsigned int)(nl - seg) : n - i;
        if (!dropping) {
            unsigned int k = len;
            if (nl && k && seg[k - 1] == 13) --k;
            if (linelen + k <= 510 && !memchr(seg, 13, k) && !memchr(seg, 0, k)) {
                memcpy(line + linelen, seg, k);
                linelen += k;
            } else {
                unsigned int j;
                for (j = 0; j < len; ++j) {
                    unsigned char c = seg[j];
                    if (c != 13 && !dropping) {
                        if (!c || linelen >= 510)
                            dropping = 1;
                        else
                            line[linelen++] = c;
                    }
                }
            }
        }
        i += len;
        if (nl) {
            ++i;
            if (!dropping && linelen) {
                line[linelen] = 0;
                process(line);
            } else if (dropping)
                message("[Discarded oversized/invalid IRC line]");
            linelen = 0;
            dropping = 0;
            /* Handle keys typed during a burst between lines, not after it. */
            collect_key();
            if (pending_get != pending_put && running) keyboard();
            if (!running) break;
        }
    }
    /* A short read means the burst is over: draw what it brought. */
    if (n < 255 || !running) {
        defer_draw = 0;
        flush_draw();
    }
}

/* Send before reusing the shared formatting buffer for local display. */
void say(char *target, char *body, unsigned char kind) {
    unsigned char w;
    snprintf(out, sizeof(out),
             kind == 2 ? "NOTICE %s :%s" : (kind == 1 ? "PRIVMSG %s :\001ACTION %s\001" : "PRIVMSG %s :%s"),
             target, body);
    if (!sendline(out)) return;
    w = window_find(target, kind != 2 && target[0] != '#');
    if (w && target[0] != '#') windows[w].joined = 1;
    snprintf(out, sizeof(out), kind == 1 ? "* %s %s" : (kind == 2 ? "-%s- %s" : "<%s> %s"), nick, body);
    chat_message(w, out);
}
