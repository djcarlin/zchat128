/* clock.c - time of day.
 *
 * CP/M's clock (BDOS 105) counts seconds, but CP/M does not set the time of day at boot. So the wall
 * time comes from the Ultimate's real-time clock, read at start-up and on every connect, and runs on
 * locally between samples with CP/M's clock (as geoChat 128 does).
 */
#include "zchat.h"

unsigned char rtc_valid;               /* rtc_seconds is the real time of day */
unsigned long rtc_seconds, rtc_sample; /* time of day at the RTC read, and CP/M's clock then */

#ifdef CPMIRC_HOST_TEST
static unsigned long fake_seconds;
unsigned long seconds_now(void) {
    return fake_seconds;
}
#else
/* Seconds within the day from BDOS 105 (Get Date and Time): fills date (2
 * bytes), hour, minute (BCD) and returns seconds (BCD) in A. Replaces the
 * library clock() (z88dk target/cpm/time/clock.asm), which ends with a call
 * to the sccz80 helper l_long_add; that helper keeps its return address in IX
 * (pop ix ... jp (ix)), so clock() returns with IX changed and zsdcc code,
 * whose frame pointer is IX, crashes (traced in x128). Source: CP/M 3
 * Programmer's Guide, BDOS 105. */
static unsigned char bcd(unsigned char b) {
    return (b >> 4) * 10 + (b & 15);
}

unsigned long seconds_now(void) {
    static unsigned char dat[4];
    unsigned char sec = bdos(105, (int)dat) & 255;
    return (unsigned long)((unsigned int)bcd(dat[2]) * 60 + bcd(dat[3])) * 60 + bcd(sec);
}
#endif
/* The clock costs a BDOS call and 32-bit maths. Per-line uses (keepalive
 * timer, timestamps) take the value read at most 8 polls ago. */
unsigned long now_s;
char stamp[7] = "--:-- ";               /* "hh:mm " (24-hour, as geoChat 128) */
unsigned long stamp_key = 0xffffffffUL; /* clock value stamp[] was built for */
#ifdef CPMIRC_HOST_TEST
unsigned long recent_seconds(void) {
    return seconds_now();
}
#else
unsigned long recent_seconds(void) {
    if (!now_s) now_s = seconds_now();
    return now_s;
}
#endif
unsigned long elapsed(unsigned long now, unsigned long before) {
    return now >= before ? now - before : now + 86400UL - before;
}

/* Ultimate DOS target 1, GET_TIME 26h, format 0: yyyy/mm/dd hh:mm:ss.
 * Like geoChat irc_clock/net_time, read at startup/connect and run locally
 * between samples. CP/M time supplies elapsed seconds, not the wall time. */
static unsigned char decimal2(unsigned char *p) {
    return (p[0] - '0') * 10 + p[1] - '0';
}

static unsigned char rtc_decode(unsigned char *p, unsigned int n) {
    unsigned char i, h, m, sec;
    if (n < 19 || p[4] != '/' || p[7] != '/' || p[10] != ' ' || p[13] != ':' || p[16] != ':') return 0;
    for (i = 0; i < 19; i++)
        if (i != 4 && i != 7 && i != 10 && i != 13 && i != 16 && (p[i] < '0' || p[i] > '9')) return 0;
    h = decimal2(p + 11);
    m = decimal2(p + 14);
    sec = decimal2(p + 17);
    if (h > 23 || m > 59 || sec > 59 || decimal2(p + 5) < 1 || decimal2(p + 5) > 12 || decimal2(p + 8) < 1 ||
        decimal2(p + 8) > 31)
        return 0;
    rtc_seconds = (unsigned long)h * 3600 + (unsigned int)m * 60 + sec;
    now_s = rtc_sample = seconds_now();
    stamp_key = 0xffffffffUL;
    return 1;
}

void rtc_sync(void) {
    cmd[0] = 1;
    cmd[1] = 0x26;
    cmd[2] = 0;
    rtc_valid = exchange(3) && code('0') && rtc_decode(reply, nr);
}
