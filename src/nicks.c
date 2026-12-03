/* nicks.c - the nicks ZChat has seen, for Tab completion and mention detection.
 *
 * One shared, bounded pool instead of per-channel nick lists: recent speakers at the front, names from
 * NAMES replies fill the spare room (as in geoChat 128).
 */
#include "zchat.h"

char nick_pool[NICK_POOL_SIZE];
unsigned int nick_pool_used;
char completion_prefix[32]; /* the word being completed */
/* Per window, one bit per nick hash seen there: who gets a QUIT/NICK line. */
unsigned char seen_nicks[MAX_WINDOWS][32];

/* Packed global recent-nick cache, like geoChat: activity at the front,
 * NAMES only fills spare room. No per-channel membership allocation. */
void pool_remove(char *p) {
    unsigned int n = strlen(p) + 1;
    memmove(p, p + n, nick_pool_used - (p - nick_pool) - n + 1);
    nick_pool_used -= n;
}

/* One bit per nick hash ever added: a clear bit proves the nick is not in
 * the pool, so a big NAMES reply skips most duplicate searches. Bits are
 * never cleared on removal (a stale bit only costs a search). */
unsigned char pool_seen[32];
void pool_add(char *name, unsigned char front) {
    char n[32], *p;
    unsigned char k = 0, h;
    while (name[k] && name[k] != ' ' && name[k] != '!' && k < 31) {
        if (!nickchar((unsigned char)name[k])) return;
        n[k] = name[k];
        ++k;
    }
    if (!k || (k == 31 && name[k] && name[k] != ' ' && name[k] != '!')) return;
    n[k] = 0;
    if (!front && nick_pool_used + k + 1 >= NICK_POOL_SIZE) return;
    if (word(n, nick)) return;
    h = nick_hash(n);
    /* NAMES only fills spare room: skip a nick whose hash bit is set rather
     * than search (it may be missing from completion until it speaks). */
    if (!front && (pool_seen[h >> 3] & (1 << (h & 7)))) return;
    if (pool_seen[h >> 3] & (1 << (h & 7))) {
        unsigned char f = FOLD((unsigned char)n[0]);
        unsigned int len;
        for (p = nick_pool; *p; p += len + 1) {
            len = strlen(p);
            if (len == k && FOLD((unsigned char)*p) == f && word(p, n)) {
                if (!front) return;
                pool_remove(p);
                break;
            }
        }
    }
    if (!front && nick_pool_used + k + 1 >= NICK_POOL_SIZE) return;
    /* (zsdcc r16639 emitted the invalid "add a,(_nick_pool_used)" for this
     * test written inline; a local avoids it.) */
    for (;;) {
        unsigned int need = nick_pool_used;
        need += k + 1;
        if (need < NICK_POOL_SIZE) break;
        for (p = nick_pool; p + strlen(p) + 1 < nick_pool + nick_pool_used; p += strlen(p) + 1) {
        }
        nick_pool_used = p - nick_pool;
        *p = 0;
    }
    if (front) {
        memmove(nick_pool + k + 1, nick_pool, nick_pool_used + 1);
        strcpy(nick_pool, n);
    } else {
        strcpy(nick_pool + nick_pool_used, n);
        nick_pool[nick_pool_used + k + 1] = 0;
    }
    nick_pool_used += k + 1;
    pool_seen[h >> 3] |= 1 << (h & 7);
}

char *pool_match(unsigned int nth) {
    char *p, *a, *b;
    for (p = nick_pool; *p; p += strlen(p) + 1) {
        if (word(p, nick)) continue;
        a = p;
        b = completion_prefix;
        while (*a && *b && fold(*a) == fold(*b)) {
            ++a;
            ++b;
        }
        if (!*b && nth-- == 0) return p;
    }
    return 0;
}

int mentions_nick(char *s) {
    char *p, *n;
    unsigned char before = 0;
    while (*s) {
        if (!before || !nickchar(before)) {
            p = s;
            n = nick;
            while (*p && *n && fold(*p) == fold(*n)) {
                ++p;
                ++n;
            }
            if (!*n && !nickchar(*p)) return 1;
        }
        before = *s++;
    }
    return 0;
}
