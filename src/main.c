/* ZChat 128 - IRC for CP/M 3.0 on the Commodore 128. MIT License.
 *
 * main.c - start-up, the connect/reconnect loop, and shutdown.
 * Screen control: Commodore CXEM.ASM ADM31, ESC = row+32 col+32. BIOS row 24 is left untouched.
 * Control characters from the network are filtered before display.
 */
#include "zchat.h"

#ifndef CPMIRC_HOST_TEST
/* VIC-II display off (D011 bit 4, DEN) for the whole session; restored on
 * every exit. DO NOT REMOVE: without it ZChat freezes or corrupts memory on
 * some real machines (the 0.13 freezes), while VICE and other C128s run fine.
 * ZChat only uses the 80-column VDC. With the 40-column display on, an REU
 * DMA that is running when a VIC-II badline takes the bus hangs or corrupts
 * memory on some C128 + Ultimate II+ combinations (seen on fw 3.15a; of three
 * C128s tested, one always failed, one sometimes, one never; the cause is
 * not settled). With the display off there are no badlines.
 * Commodore's SCREEN40 OFF and GEOS 128 in 80-column mode do the same.
 * DEN is sampled at raster line $30, so wait for a fresh frame before the
 * first REU access. Bounded loops. D011/D012: VIC-II register documentation.
 * More in the README, "Why the 40-column screen goes dark". */
static unsigned char saved_d011;
static unsigned char raster_hi(void) {
    return inp(0xd011) & 0x80;
}

static void vic_blank(void) {
    unsigned int n;
    saved_d011 = inp(0xd011);
    outp(0xd011, saved_d011 & 0xef);
    for (n = 0; n < 60000 && !raster_hi(); n++);
    for (n = 0; n < 60000 && raster_hi(); n++);
    for (n = 0; n < 60000 && inp(0xd012) < 0x40; n++);
}

static int zchat_main(int argc, char **argv);
int main(int argc, char **argv) {
    int r;
    vic_blank();                /* must run before any REU access; see vic_blank() */
    r = zchat_main(argc, argv); /* every return path of the client comes back here */
    outp(0xd011, saved_d011);
    return r;
}

static int zchat_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
#ifdef STORAGE_PROOF
    return storage_proof();
#endif
    unsigned int port = 6667, idle = 0;
    unsigned char i, offline = 0;
    int closed = 0;
    unsigned char retries = 0, valid = 0;
    if (argc <= 2) {
        /* ZCHAT loads ZCHAT.CFG; ZCHAT NAME loads the profile NAME.CFG. */
        if (argc == 2 && !set_profile(argv[1])) {
            con_line("ZCHAT [PROFILE]  or  ZCHAT hostname port nick #channel");
            con_line("PROFILE: 1-8 letters or digits, the name of PROFILE.CFG");
            return 1;
        }
        if (load_config()) {
            valid = validhost(config_fields[0]) && validport(config_fields[1], &port) &&
                    validnick(config_fields[2]) && validchannel(config_fields[3]);
            for (i = 0; i < config_count; i++)
                if (!validchannel(config_channels[i])) valid = 0;
            if (valid) {
                strcpy(server_host, config_fields[0]);
                server_port = port;
            }
        }
        if (!valid && !strcmp(profile, "ZCHAT")) {
            strcpy(server_host, "irc.libera.chat");
            server_port = 6667;
            /* No (valid) ZCHAT.CFG: geoChat 128's defaults. No nick: each user
             * sets their own, and /connect waits for it. */
            config_fields[2][0] = 0;
            strcpy(config_fields[3], "#c64friends");
            config_count = 0;
            offline = 1;
        } else if (!valid) {
            /* A new profile, for another network: no server or channels (the
             * user sets those), but the main profile's nick, color and
             * timestamps, as most people use one nick everywhere. */
            char name[9];
            strcpy(name, profile);
            strcpy(profile, "ZCHAT");
            valid = load_config() && validnick(config_fields[2]);
            strcpy(profile, name);
            if (!valid) config_fields[2][0] = 0;
            server_host[0] = 0;
            server_port = 6667;
            config_fields[3][0] = 0;
            config_count = 0;
            offline = 1;
        }
    } else {
        if (argc < 5 || argc > 6 || !validhost(argv[1]) || !validport(argv[2], &port) ||
            !validnick(argv[3]) || !validchannel(argv[4]) || (argc == 6 && strcmp(argv[5], "TEST"))) {
            con_line("ZCHAT [PROFILE]  or  ZCHAT hostname port nick #channel");
            return 1;
        }
        strcpy(server_host, argv[1]);
        server_port = port;
        strcpy(config_fields[2], argv[3]);
        strcpy(config_fields[3], argv[4]);
        config_count = 0;
        testmode = argc == 6;
    }
    colors_save(); /* CP/M's colors, set again on exit */
    vc_blank();    /* nothing on screen until ZChat's first screen is drawn (see vc_blank) */
    if (!storage_init()) {
        vc_unblank();
        con_line("ZCHAT requires an enabled REU of at least 1 MB.");
        con_line("Enable REU in the Ultimate menu, then restart ZCHAT.");
        con_line("ZChat keeps its history in REU banks 8-15.");
        return 1;
    }
    colors_apply();
    ch(26);
    bars_drawn = 0;
    header_nick[0] = 0;
    header_minute = 65535U;
    apply_profile();
    snprintf(out, sizeof(out), "Storage: REU 4096 lines; %s",
             vc_slots == 8   ? "64K VDC screen cache for 8 windows"
             : vc_slots == 2 ? "16K VDC screen cache for 2 windows"
                             : "VDC screen cache off");
    message(out);
    vc_unblank(); /* the first screen is complete: show it */
    if ((inp(DATA) & 127) != 0x49) {
        message("No Ultimate Command Interface: enable it in the Ultimate menu, then restart ZCHAT.");
        vc_shutdown(); /* give CP/M its own VDC layout and colors back */
        colors_restore();
        return 1;
    }
    rtc_sync();
    keyboard_mode(1);
    for (;;) {
        unsigned char w;
        if (offline) {
            state("Disconnected");
            message("Configure with /settings and /set; /connect starts; /help lists commands.");
            if (!server_host[0]) {
                snprintf(out, sizeof(out),
                         "New profile %s: /set server HOST,%s /set channels #a,#b, then /save", profile,
                         config_fields[2][0] ? "" : " /set nick NAME,");
                message(out);
            } else if (!config_fields[2][0])
                message("First time? /set nick NAME, then /connect joins #c64friends on Libera.");
            while (!connect_requested && !user_quit) keyboard();
            if (user_quit) break;
        }
        if (connect_requested) {
            capture_profile();
            apply_profile();
            connect_requested = disconnect_requested = offline = 0;
            retries = 0;
            fatal_error = 0;
        }
        running = 1;
        nick_fallbacks = 0;
        welcomed = joined = keepalive_pending = join_pending = away = 0;
        linelen = dropping = 0;
        closed = 0;
        for (w = 1; w < MAX_WINDOWS; w++) windows[w].joined = windows[w].name[0] != '#';
        joined = windows[active_window].joined;
        rtc_sync();
        if (!transport_ok) {
            fatal_error = 1;
            break;
        }
        state("Connecting...");
        cmd[0] = 3;
        cmd[1] = 7;
        cmd[2] = active_port;
        cmd[3] = active_port >> 8;
        strcpy((char *)cmd + 4, active_host);
        if (!exchange(5 + strlen(active_host)) || !code('0') || nr != 1) {
            message("OPEN failed");
            running = 0;
        } else {
            socket_id = reply[0];
            owned = 1;
            peer_closed = 0;
            last_receive = registered_at = now_s = seconds_now();
            strcpy(out, "NICK ");
            strcat(out, nick);
            sendline(out);
            if (running) {
                strcpy(out, "USER ");
                strcat(out, nick);
                strcat(out, " 0 * :ZChat 128 - Commodore 128 - CP/M - Z80");
                sendline(out);
            }
            if (running) state("Registering...");
            while (running) {
                keyboard();
                if (running) receive();
                if (running) heartbeat();
                if (testmode && ++idle > 600) {
                    message("Self-test poll budget exhausted");
                    running = 0;
                }
            }
        }
        if (owned && transport_ok) {
            cmd[0] = 3;
            cmd[1] = 9;
            cmd[2] = socket_id;
            if (exchange(3)) {
                closed = code('0');
                if (closed) owned = 0;
            }
        }
        if (welcomed) retries = 0; /* A recovered session starts a fresh retry sequence. */
        if (testmode || user_quit || !transport_ok || owned) break;
        if (fatal_error || disconnect_requested) {
            offline = 1;
            fatal_error = disconnect_requested = 0;
        }
        if (offline || connect_requested) continue;
        {
            unsigned int delay = retries == 0 ? 10 : (retries == 1 ? 30 : 60);
            unsigned long since = seconds_now();
            if (retries < 2) ++retries;
            state("Reconnecting");
            snprintf(out, sizeof(out),
                     "Connection lost; retry in %u seconds. /disconnect stops; /quit exits.", delay);
            message(out);
            while (!user_quit && !connect_requested && !disconnect_requested &&
                   elapsed(seconds_now(), since) < delay)
                keyboard();
            if (user_quit) break;
            if (disconnect_requested) {
                offline = 1;
                disconnect_requested = 0;
            }
        }
    }
    /* Back to CP/M: nothing on screen while the VDC layout and CP/M's colors are put back and the
     * screen is cleared in them (see vc_blank). */
    vc_blank();
    keyboard_mode(0);
    vc_shutdown();
    colors_restore();
    ch(26);
    if (testmode)
        text(test_done && welcomed && joined && ponged && messaged && test_sent && closed
                 ? "PASS: IRC register/join/ping/message/close"
                 : "FAIL: IRC self-test");
    else
        text(closed ? "Disconnected; socket closed."
                    : (peer_closed ? "Disconnected by server; socket released." : "Disconnected."));
    ch(13);
    ch(10);
    vc_unblank();
    return testmode && !(test_done && welcomed && joined && ponged && messaged && test_sent && closed);
}
