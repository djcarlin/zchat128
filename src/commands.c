/* commands.c - what happens when you press RETURN: a /command or a message to the active window. */
#include "zchat.h"

/* Commands operate on bounded keyboard input. */
void command_input(char *s) {
    char *a, *body;
    if (*s != '/') {
        if (!joined) {
            message("Not joined; use /join #channel before sending");
            return;
        }
        say(channel, s, 0);
        return;
    }
    a = strchr(s, ' ');
    if (a) {
        *a++ = 0;
        while (*a == ' ') ++a;
    } else
        a = s + strlen(s);
    if (word(s, "/help")) {
        /* Help goes into the window's history like any other output, so
         * paging back shows it in place. 21 rows = CHAT_ROWS: the help fills
         * the chat area exactly, so no old chat line shows above it. Each column is a
         * command field of 17 characters and a description; the right-hand column starts
         * at column 39 (host-test checks). */
        static const char *const help_text[] = {
            "SERVER AND SETTINGS                    CHANNELS AND PEOPLE",
            "/connect [host]  connect now           /join #chan      join or switch",
            "/disconnect      go offline            /part [reason]   leave this channel",
            "/settings        show the profile      /names           who is in the channel",
            "/set nick NAME   your nick             /topic [text]    show or set the topic",
            "/set server      IRC server host       /query nick      private chat window",
            "/set port N      server port           /msg nick text   private msg; /notice",
            "/set channels    #a,#b to join         /whois nick      who someone is",
            "/set timestamps  on or off             /me action       * you do something",
            "/set color NAME  cyan/green/amber/gray /nick NAME       change your nick",
            "/save [NAME]     write the profile     /away [text]     set or clear away",
            "",
            "WINDOWS AND HISTORY                    EDITING AND MORE",
            "F5/F7            previous/next window  Tab              complete a nickname",
            "SHIFT+F5/F7      next unread window    Up/Down          previous/next input",
            "/win 0-7         go to a window        Left/Right       move the cursor",
            "/windows         list the windows      CTRL+Left/Right  start/end of line",
            "/close           close this window     CTRL+G / CTRL+U  delete char / line",
            "F1/F3            page back/forward     /raw LINE        send IRC as is",
            "Esc              back to newest        /status          clock and memory",
            "/clear           clear this window     /quit [reason]   leave (or CTRL+C)",
        };
        unsigned char i;
        windows_init();
        if (view_offset) {
            view_offset = scroll_more = 0;
            window_redraw();
        }
        for (i = 0; i < sizeof(help_text) / sizeof(help_text[0]); i++)
            window_message_p(active_window, 0, (char *)help_text[i]);
        return;
    }
    windows_init();
    if (word(s, "/back")) {
        page_history(-1);
        return;
    }
    if (word(s, "/forward")) {
        page_history(1);
        return;
    }
    if (word(s, "/last")) {
        page_history(0);
        return;
    }
    if (word(s, "/clear")) {
        history_forget(active_window);
        vc_valid[active_window] = 0;
        view_offset = scroll_more = 0;
        window_redraw();
        return;
    }
    if (word(s, "/settings") || (word(s, "/server") && !*a) || (word(s, "/set") && !*a)) {
        show_settings();
        return;
    }
    if (word(s, "/set")) {
        unsigned int port;
        if (word(a, "color") || word(a, "colour")) {
            /* No name: step to the next scheme. */
            unsigned char i = (scheme + 1) % SCHEMES;
            body = strchr(a, ' ');
            if (body) {
                while (*body == ' ') ++body;
                i = scheme_find(body);
                if (i == SCHEMES) {
                    message("Usage: /set color [cyan/green/amber/gray]");
                    return;
                }
            }
            scheme = i;
            colors_redraw();
            snprintf(out, sizeof(out), "Color: %s (cyan, green, amber, gray); /save keeps it",
                     scheme_name[i]);
            message(out);
            return;
        }
        body = strchr(a, ' ');
        if (!body) {
            message("Usage: /set server/port/nick/channels/color value");
            return;
        }
        *body++ = 0;
        while (*body == ' ') ++body;
        capture_profile();
        if (word(a, "server") && validhost(body)) {
            strcpy(server_host, body);
            profile_dirty |= 4;
        } else if (word(a, "timestamps") && (word(body, "on") || word(body, "off")))
            timestamps = word(body, "on");
        else if (word(a, "port") && validport(body, &port)) {
            server_port = port;
            profile_dirty |= 4;
        } else if (word(a, "nick") && validnick(body)) {
            strcpy(config_fields[2], body);
            profile_dirty |= 1;
        } else if ((word(a, "channels") || word(a, "channel")) && set_channels(body)) {
        } else {
            message("Invalid setting/value; /help lists limits. Existing values retained.");
            return;
        }
        message("Setting updated. /connect applies connection values; /save writes disk.");
        return;
    }
    if (word(s, "/connect") || word(s, "/server") || word(s, "/reconnect")) {
        char host[64];
        unsigned int port = server_port;
        capture_profile();
        if (!config_fields[2][0]) {
            message("Set your nick first: /set nick NAME");
            return;
        }
        if (*a) {
            body = strchr(a, ' ');
            if (body) {
                *body++ = 0;
                while (*body == ' ') ++body;
            }
            if (!validhost(a) || (body && !validport(body, &port))) {
                message("Usage: /connect [hostname [port]]; plaintext TCP only");
                return;
            }
            strcpy(host, a);
            strcpy(server_host, host);
            server_port = port;
        }
        if (!server_host[0]) {
            message("Set the server first: /set server HOST");
            return;
        }
        if (!config_fields[3][0]) {
            message("Set a channel first: /set channels #name");
            return;
        }
        if (owned) sendline("QUIT :Changing connection");
        connect_requested = 1;
        disconnect_requested = 0;
        running = 0;
        return;
    }
    if (word(s, "/disconnect")) {
        if (owned) sendline("QUIT :Disconnecting");
        disconnect_requested = 1;
        connect_requested = 0;
        running = 0;
        return;
    }
    if (word(s, "/save")) { /* /save NAME: save as NAME.CFG, which becomes the profile */
        if (*a && !set_profile(a)) {
            message("Usage: /save [NAME]; NAME is 1-8 letters or digits");
            return;
        }
        save_config();
        return;
    }
    if (!owned && word(s, "/nick")) {
        if (!validnick(a)) {
            message("Usage: /nick name");
            return;
        }
        strcpy(nick, a);
        strcpy(config_fields[2], a);
        profile_dirty |= 1;
        statusbar();
        return;
    }
    if (word(s, "/status")) {
        /* Same clock as the title bar: the Ultimate's real-time clock, read at
         * start-up and advanced with CP/M's clock (BDOS 105). CP/M's own time of
         * day is not set at boot, so it is only the fallback without the RTC. */
        /* "N s ago" stays on CP/M's clock, which last_receive also uses. */
        unsigned long now = seconds_now(),
                      t = rtc_valid ? (rtc_seconds + elapsed(now, rtc_sample)) % 86400UL : now;
        unsigned int h = (unsigned int)(t / 3600);
        message(""); /* a blank line above and below sets the report apart from the chat */
        snprintf(out, sizeof(out), "Time %u:%02u:%02u %s; last server data %lu s ago; history %u/%u lines",
                 h % 12 ? h % 12 : 12, (unsigned int)(t % 3600 / 60), (unsigned int)(t % 60),
                 h < 12 ? "AM" : "PM", elapsed(now, last_receive), history_used, HISTORY_LINES);
        message(out);
        snprintf(out, sizeof(out), "History: %s; %s", reu_enabled ? "REU banks 8-15" : "main RAM",
                 vc_slots == 8   ? "64K VDC screen cache for 8 windows"
                 : vc_slots == 2 ? "16K VDC screen cache for 2 windows"
                                 : "VDC screen cache off");
        message(out);
        snprintf(out, sizeof(out), "Window switches: %u instant from the VDC cache, %u redrawn from the REU",
                 vc_hits, vc_misses);
        message(out);
        message("");
        return;
    }
    if (word(s, "/windows")) {
        unsigned char i;
        for (i = 0; i < MAX_WINDOWS; i++)
            if (windows[i].occupied) {
                snprintf(out, sizeof(out), "%u: %s%s", (unsigned int)i, windows[i].name,
                         windows[i].unread ? " [unread]" : "");
                message(out);
            }
        return;
    }
    if (word(s, "/win")) {
        if (strlen(a) != 1 || *a < '0' || *a > '7') {
            message("Usage: /win 0..7");
            return;
        }
        window_switch(*a - '0');
        return;
    }
    if (word(s, "/query")) {
        unsigned char w;
        body = strchr(a, ' ');
        if (body) {
            *body++ = 0;
            while (*body == ' ') ++body;
        }
        if (!validnick(a)) {
            message("Usage: /query nick [text]");
            return;
        }
        w = window_find(a, 1);
        if (!w) {
            message("All 8 windows in use; /close one first");
            return;
        }
        windows[w].joined = 1;
        window_switch(w);
        if (body && *body) say(a, body, 0);
        return;
    }
    if (word(s, "/close")) {
        unsigned char w = active_window;
        if (!w) return;
        if (windows[w].name[0] == '#' && windows[w].joined) {
            snprintf(out, sizeof(out), "PART %s :Closing window", windows[w].name);
            if (!sendline(out)) return;
        }
        windows[w].occupied = 0;
        history_forget(w);
        window_switch(0);
        return;
    }
    if (word(s, "/quit")) {
        user_quit = 1;
        snprintf(out, sizeof(out), "QUIT :%s", *a ? a : "Leaving");
        if (owned) sendline(out);
        running = 0;
        return;
    }
    if (!owned) {
        message("Not connected; /set configures, /connect starts a session");
        return;
    }
    if (word(s, "/join") && validchannel(a)) {
        unsigned char w = window_find(a, 1);
        if (!w) {
            message("All 8 windows in use; /close one first");
            return;
        }
        windows[w].want_join = 1;
        window_switch(w);
        joined = 0;
        snprintf(out, sizeof(out), "JOIN %s", a);
    } else if (word(s, "/part")) {
        if (channel[0] != '#') {
            message("Active window is not a channel");
            return;
        }
        if (!joined) {
            message("Not joined to this channel; /join #channel");
            return;
        }
        windows[active_window].want_join = 0;
        snprintf(out, sizeof(out), "PART %s :%s", channel, *a ? a : "Leaving");
    } else if (word(s, "/msg") || word(s, "/notice")) {
        body = strchr(a, ' ');
        if (!body || body == a) {
            message("Usage: /msg or /notice target text");
            return;
        }
        *body++ = 0;
        while (*body == ' ') ++body;
        if (!*body || (!validnick(a) && !validchannel(a))) {
            message("Invalid target or empty text");
            return;
        }
        say(a, body, word(s, "/notice") ? 2 : 0);
        return;
    } else if (word(s, "/me") && *a) {
        if (!joined) {
            message("Not joined to this channel; /join #channel");
            return;
        }
        say(channel, a, 1);
        return;
    } else if (word(s, "/nick") || word(s, "/whois")) {
        if (!validnick(a)) {
            message("Usage: /nick name or /whois nick");
            return;
        }
        snprintf(out, sizeof(out), "%s %s", word(s, "/nick") ? "NICK" : "WHOIS", a);
    } else if (word(s, "/topic")) {
        if (channel[0] != '#') {
            message("Active window is not a channel");
            return;
        }
        snprintf(out, sizeof(out), *a ? "TOPIC %s :%s" : "TOPIC %s", channel, a);
    } else if (word(s, "/names")) {
        if (channel[0] != '#') {
            message("Active window is not a channel");
            return;
        }
        names_req = 1;
        snprintf(out, sizeof(out), "NAMES %s", channel);
    } else if (word(s, "/away")) {
        snprintf(out, sizeof(out), *a ? "AWAY :%s" : "AWAY", a);
    } else if ((word(s, "/raw") || word(s, "/quote")) && *a) {
        strcpy(out, a);
    } else {
        message("Unknown command or invalid arguments; /help lists commands");
        return;
    }
    sendline(out);
}
