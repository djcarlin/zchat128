/* util.c - IRC text helpers: RFC 1459 case folding, words, and the checks for nicks, channels,
 * host names and ports.
 */
#include "zchat.h"

unsigned char fold(unsigned char c) {
    return FOLD(c);
}

unsigned char nick_hash(char *s) {
    unsigned char h = 0;
    while (*s && *s != '!' && *s != ' ') {
        h = (h * 33) ^ fold(*s++);
    }
    return h;
}

/* RFC 1459 case folding, bounded to a single IRC word. */
int word(char *p, char *expected) {
    unsigned char a, b;
    while ((b = *expected) && (a = *p) && a != ' ' && a != '!') {
        if (FOLD(a) != FOLD(b)) return 0;
        ++p;
        ++expected;
    }
    return !*expected && (!*p || *p == ' ' || *p == '!');
}

int nickchar(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
           (c >= '[' && c <= '`') || (c >= '{' && c <= '}');
}

int validnick(char *s) {
    unsigned int n = 0;
    if (!*s || (*s >= '0' && *s <= '9') || *s == '-') return 0;
    while (*s) {
        if (!nickchar(*s++)) return 0;
        ++n;
    }
    return n > 0 && n < 24;
}

int validchannel(char *s) {
    unsigned int n = 0;
    if (*s != '#') return 0;
    while (*s) {
        if (*s < 33 || *s > 126 || *s == ',' || *s == ':') return 0;
        ++s;
        ++n;
    }
    return n > 1 && n < sizeof(channel);
}

/* A single saved profile, staged separately from the live connection. */
int validhost(char *s) {
    unsigned int n = 0;
    unsigned char c;
    if (!*s || *s == '.' || *s == '-') return 0;
    while ((c = *s++)) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
              c == '-'))
            return 0;
        if (c == '.' && *s == '.') return 0;
        if (++n > 63) return 0;
    }
    return n && s[-2] != '.' && s[-2] != '-';
}

int validport(char *s, unsigned int *dest) {
    char *end;
    unsigned long n;
    if (!*s || *s < '0' || *s > '9') return 0;
    n = strtoul(s, &end, 10);
    if (*end || !n || n > 65535UL) return 0;
    *dest = (unsigned int)n;
    return 1;
}

/* Copy the next space-separated word (at most 47 characters) to dst. */
char *take_word(char *p, char *dst) {
    unsigned char i = 0;
    while (*p == ' ') ++p;
    while (*p && *p != ' ') {
        if (i < 47) dst[i++] = *p;
        ++p;
    }
    dst[i] = 0;
    return p;
}
