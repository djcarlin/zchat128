/* config.c - the saved profile and the /set values staged for the next /connect.
 *
 * A profile is a text file, ZCHAT.CFG by default or NAME.CFG for `ZCHAT NAME` and `/save NAME` (one
 * per network): host, port, nick, first channel, then more channels and @name=value lines. Saving
 * writes NAME.NEW, keeps the old file as NAME.BAK until the new one is in place.
 */
#include "zchat.h"

char server_host[64]; /* the profile: server for the next connect */
unsigned int server_port;
char active_host[64]; /* the connection in use */
unsigned int active_port;
char config_fields[4][64];   /* host, port, nick, first channel */
char config_channels[6][48]; /* further channels */
unsigned char config_count;
unsigned char profile_dirty; /* bits: 1 nick, 2 channels, 4 server/port changed by /set */
unsigned char connect_requested, disconnect_requested;
unsigned char timestamps = 1; /* "hh:mm " before chat lines */
char profile[9] = "ZCHAT";    /* the profile's name: profile.CFG */

/* "NAME.EXT" for the current profile. */
static char *profile_file(const char *ext) {
    static char name[13];
    strcpy(name, profile);
    strcat(name, ext);
    return name;
}

/* A profile name is a CP/M file name: 1-8 letters or digits. Stored in upper case. */
int set_profile(char *s) {
    unsigned char n = 0;
    char name[9];
    while (*s) {
        char c = *s++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (n == 8 || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
        name[n++] = c;
    }
    if (!n) return 0;
    name[n] = 0;
    strcpy(profile, name);
    return 1;
}

/* Config file I/O: direct BDOS FCB calls on the C128 (the C library's
 * stdio/fcntl layer cost ~3 KB of TPA for this one file); stdio on the host,
 * where tests/config-failure-test.c injects faults at fopen/fprintf/fclose/rename.
 * Only one config file is open at a time. */
static unsigned char cfg_bad;
#ifdef CPMIRC_HOST_TEST
static FILE *cfg_file;
static int cfg_open(const char *name) {
    cfg_file = fopen(name, "r");
    return cfg_file != NULL;
}

static int cfg_getc(void) {
    return fgetc(cfg_file);
}

static void cfg_end(void) {
    fclose(cfg_file);
}

static int cfg_create(const char *name) {
    cfg_bad = 0;
    cfg_file = fopen(name, "w");
    return cfg_file != NULL;
}

static void cfg_line(const char *s) {
    if (fprintf(cfg_file, "%s\n", s) < 0) cfg_bad = 1;
}

static int cfg_close(void) {
    return fclose(cfg_file) != 0 || cfg_bad;
}

static void cfg_delete(const char *name) {
    remove(name);
}

static int cfg_rename(const char *from, const char *to) {
    return rename(from, to) != 0;
}
#else
/* BDOS functions, FCB layout and the 0xFF error return: CP/M 3 Programmer's
 * Guide (BDOS 15 open, 16 close, 19 delete, 20 read, 21 write, 22 make,
 * 23 rename - new name at FCB+16, 26 set DMA); end of text file = ^Z. */
static unsigned char cfg_fcb[36], cfg_rec[128], cfg_pos;
static void fcb_name(unsigned char *f, const char *name) {
    unsigned char i = 1;
    f[0] = 0;
    memset(f + 1, ' ', 11); /* default drive, blank 8.3 */
    for (; *name; name++)
        if (*name == '.')
            i = 9;
        else
            f[i++] = *name;
}

static unsigned char cfg_call(unsigned char fn, const char *name) {
    memset(cfg_fcb, 0, sizeof(cfg_fcb));
    fcb_name(cfg_fcb, name);
    return bdos(fn, (int)cfg_fcb);
}

static unsigned char cfg_record(unsigned char fn) {
    bdos(CPM_SDMA, (int)cfg_rec);
    return bdos(fn, (int)cfg_fcb);
}

static int cfg_open(const char *name) {
    cfg_pos = 128;
    return cfg_call(CPM_OPN, name) != 255;
}

static int cfg_getc(void) {
    if (cfg_pos == 128) {
        if (cfg_record(CPM_READ)) return -1;
        cfg_pos = 0;
    }
    if (cfg_rec[cfg_pos] == 26) return -1;
    return cfg_rec[cfg_pos++];
}

#define cfg_end() /* a file opened only for reading needs no close */
static int cfg_create(const char *name) {
    cfg_call(CPM_DEL, name);
    cfg_pos = 0;
    cfg_bad = 0;
    return cfg_call(CPM_MAKE, name) != 255;
}

static void cfg_putc(char c) {
    cfg_rec[cfg_pos++] = c;
    if (cfg_pos == 128) {
        if (cfg_record(CPM_WRIT)) cfg_bad = 1;
        cfg_pos = 0;
    }
}

static void cfg_line(const char *s) {
    while (*s) cfg_putc(*s++);
    cfg_putc('\r');
    cfg_putc('\n');
}

static int cfg_close(void) {
    do cfg_putc(26);
    while (cfg_pos); /* pad the last record with ^Z */
    return (unsigned char)bdos(CPM_CLS, (int)cfg_fcb) == 255 || cfg_bad;
}

#define cfg_delete(name) cfg_call(CPM_DEL, name)
static int cfg_rename(const char *from, const char *to) {
    memset(cfg_fcb, 0, sizeof(cfg_fcb));
    fcb_name(cfg_fcb, from);
    fcb_name(cfg_fcb + 16, to);
    return (unsigned char)bdos(CPM_REN, (int)cfg_fcb) == 255;
}
#endif
/* One line into dest: 1 = text, 0 = empty line or end of file, -1 = longer
 * than size-1 characters. CR is ignored. */
static int config_line(char *dest, unsigned int size) {
    unsigned int n = 0;
    int c;
    while ((c = cfg_getc()) >= 0 && c != '\n') {
        if (c == '\r') continue;
        if (n + 1 >= size) return -1;
        dest[n++] = c;
    }
    dest[n] = 0;
    return n != 0;
}

int load_config(void) {
    unsigned char i;
    int result = 0;
    char entry[64];
    timestamps = 1;
    scheme = SCHEME_DEFAULT;
    if (!cfg_open(profile_file(".CFG")) &&
        !cfg_open(profile_file(".BAK")) /* a save interrupted after backup */
        && (strcmp(profile, "ZCHAT") || !cfg_open("CPMIRC.CFG")))
        return 0; /* CPMIRC.CFG: the profile before the rename to ZChat */
    config_count = 0;
    for (i = 0; i < 4; i++)
        if (config_line(config_fields[i], 64) != 1) goto done;
    while (1) {
        i = config_line(entry, sizeof(entry));
        if (i == 255) goto done;
        if (!i) break;
        if (!strcmp(entry, "@timestamps=0"))
            timestamps = 0;
        else if (!strcmp(entry, "@timestamps=1"))
            timestamps = 1;
        else if (!strncmp(entry, "@color=", 7)) { /* an unknown name keeps the default */
            i = scheme_find(entry + 7);
            if (i < SCHEMES) scheme = i;
        } else if (config_count < 6 && strlen(entry) < 48 && entry[0] == '#')
            strcpy(config_channels[config_count++], entry);
        else
            goto done;
    }
    result = 1;
done:
    cfg_end();
    return result;
}

void save_config(void) {
    unsigned char w;
    char port[8];
    capture_profile();
    if (!cfg_create(profile_file(".NEW"))) {
        snprintf(out, sizeof(out), "Cannot create %s; check disk space/write protection",
                 profile_file(".NEW"));
        message(out);
        return;
    }
    snprintf(port, sizeof(port), "%u", server_port);
    cfg_line(server_host);
    cfg_line(port);
    cfg_line(config_fields[2]);
    cfg_line(config_fields[3]);
    for (w = 0; w < config_count; w++) cfg_line(config_channels[w]);
    cfg_line(timestamps ? "@timestamps=1" : "@timestamps=0");
    {
        char line[16];
        strcpy(line, "@color=");
        strcat(line, scheme_name[scheme]);
        cfg_line(line);
    }
    if (cfg_close()) {
        cfg_delete(profile_file(".NEW"));
        message("Settings write failed; existing config retained");
        return;
    }
    /* Retain the previous successful config until the replacement is installed. */
    if (cfg_open(profile_file(".CFG"))) {
        char cfg[13];
        cfg_end();
        cfg_delete(profile_file(".BAK"));
        strcpy(cfg, profile_file(".CFG"));
        if (cfg_rename(cfg, profile_file(".BAK"))) {
            message("Cannot back up existing config");
            return;
        }
    }
    {
        char cfg[13];
        strcpy(cfg, profile_file(".CFG"));
        if (cfg_rename(profile_file(".NEW"), cfg)) {
            cfg_rename(profile_file(".BAK"), cfg);
            message("Cannot install new config; attempted restore");
            return;
        }
        if (strcmp(profile, "ZCHAT"))
            snprintf(out, sizeof(out), "Saved %s; ZCHAT %s loads it", cfg, profile);
        else
            snprintf(out, sizeof(out), "Saved %s; ZCHAT with no arguments loads it", cfg);
        message(out);
    }
}

void capture_profile(void) {
    unsigned char w, n = 0;
    if (!(profile_dirty & 1)) strcpy(config_fields[2], nick);
    if (profile_dirty & 2) return;
    for (w = 1; w < MAX_WINDOWS; w++)
        if (windows[w].occupied && windows[w].name[0] == '#' && windows[w].want_join) {
            if (!n)
                strcpy(config_fields[3], windows[w].name);
            else
                strcpy(config_channels[n - 1], windows[w].name);
            ++n;
        }
    if (n) config_count = n - 1;
}

int set_channels(char *s) {
    char list[7][48];
    unsigned char n = 0, i;
    unsigned int len;
    char *end;
    while (*s) {
        if (n == 7) return 0;
        end = strchr(s, ',');
        len = end ? (unsigned int)(end - s) : strlen(s);
        if (!len || len >= 48) return 0;
        memcpy(list[n], s, len);
        list[n][len] = 0;
        if (!validchannel(list[n])) return 0;
        for (i = 0; i < n; i++)
            if (word(list[i], list[n])) return 0;
        ++n;
        if (!end) break;
        s = end + 1;
        if (!*s) return 0;
    }
    if (!n) return 0;
    strcpy(config_fields[3], list[0]);
    config_count = n - 1;
    for (i = 1; i < n; i++) strcpy(config_channels[i - 1], list[i]);
    profile_dirty |= 2;
    return 1;
}

void show_settings(void) {
    unsigned char i;
    capture_profile();
    snprintf(out, sizeof(out), "Profile: %s.CFG (/save NAME saves as NAME.CFG)", profile);
    message(out);
    snprintf(out, sizeof(out), "Server: %s", server_host);
    message(out);
    snprintf(out, sizeof(out), "Port: %u (plaintext TCP; TLS requires a LAN gateway)", server_port);
    message(out);
    snprintf(out, sizeof(out), "Nickname: %s   Channels:", config_fields[2]);
    message(out);
    message(config_fields[3]);
    for (i = 0; i < config_count; i++) message(config_channels[i]);
    snprintf(out, sizeof(out), "Timestamps: %s (Ultimate RTC); /set timestamps on/off",
             timestamps ? "on" : "off");
    message(out);
    snprintf(out, sizeof(out), "Color: %s; /set color cyan/green/amber/gray", scheme_name[scheme]);
    message(out);
    message("/set server/port/nick/channels value; /connect applies; /save writes disk");
    if (owned) {
        snprintf(out, sizeof(out), "Live connection: %s; settings apply on /connect", endpoint);
        message(out);
    }
}

void apply_profile(void) {
    unsigned char i, w;
    strcpy(active_host, server_host);
    active_port = server_port;
    strcpy(nick, config_fields[2]);
    strcpy(channel, config_fields[3]);
    snprintf(endpoint, sizeof(endpoint), "%.15s:%u", active_host, active_port);
    windows_ready = 0;
    windows_init();
    memset(seen_nicks, 0, sizeof(seen_nicks));
    for (i = 0; i < config_count; i++) {
        w = window_find(config_channels[i], 1);
        if (w) windows[w].want_join = 1;
    }
    joined = 0;
    profile_dirty = 0;
    window_redraw();
}
