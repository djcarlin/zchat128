/* vdccache.c - the VDC window cache: copies of each window's chat rows in spare VDC memory, so
 * switching windows is one block copy instead of 21 REU reads. With a 64K VDC every window has a
 * slot; with 16K, two do.
 */
#include "zchat.h"

unsigned char vc_enabled, vc_valid[8], vc_used[8], vc_slots;
unsigned int vc_hits, vc_misses;

static unsigned char vc_slot[8], vc_age[8];
static unsigned int vc_base;
static unsigned char vc_r28, vc_original_r28, vc_linearized;
/* VICE vdc-mem.c vdc_16k_to_64k_map: physical 4464 address for a
 * CP/M logical address while R28 bit 4 is clear. */
static unsigned int vc_legacy_address(unsigned int a) {
    return (a & 0x80ff) | ((a & 0x3f00) << 1) | (a & 0x100);
}

static void vc_invalidate(void) {
    memset(vc_valid, 0, 8);
}

/* Hide the 80-column picture while VDC memory is rearranged and until ZChat's first screen is drawn.
 * Switching R28 bit 4 (16K/64K addressing) and moving CP/M's screen, attributes and fonts would show a
 * screenful of garbage for a moment, and CP/M's old screen would show in the new colors before the clear.
 * Blanking: attributes off (R25 bit 6), so every character takes the foreground color in R26 bits 7-4,
 * set equal to the background (bits 3-0); and no cursor (R10 bits 6-5 = 01). The display timing is not
 * touched, so the monitor keeps a steady, plain picture. (R6 = 0 rows was tried first; the real 8563 still
 * showed a glitch.) The BIOS rewrites R26 with the new background color when ZChat sets its colors; the
 * schemes all use black, so the screen stays blank. Calls nest; the outermost vc_unblank shows the screen.
 * Source: C128 Programmer's Reference Guide, 8563 registers R10(6-5), R25(6), R26. */
static unsigned char vc_blank_depth, vc_saved_r10, vc_saved_r25, vc_saved_r26;
void vc_blank(void) {
    if (vc_blank_depth++) return;
    vc_saved_r10 = invdc(10);
    vc_saved_r25 = invdc(25);
    vc_saved_r26 = invdc(26);
    outvdc(10, (vc_saved_r10 & 0x9f) | 0x20);                /* no cursor */
    outvdc(26, (vc_saved_r26 & 0x0f) | (vc_saved_r26 << 4)); /* foreground = background */
    outvdc(25, vc_saved_r25 & 0xbf);                         /* attributes off */
}

void vc_unblank(void) {
    if (!vc_blank_depth || --vc_blank_depth) return;
    outvdc(26, (vc_saved_r26 & 0xf0) | (invdc(26) & 0x0f)); /* keep a background set meanwhile */
    outvdc(25, vc_saved_r25);
    outvdc(10, vc_saved_r10);
}

static void vc_copy(unsigned int src, unsigned int dst, unsigned int n) {
    unsigned char iff = z80_get_int_state(), h, l, m, sh, sl;
    intrinsic_di();
    h = invdc(18);
    l = invdc(19);
    m = invdc(24);
    sh = invdc(32);
    sl = invdc(33);
    copymemvdc(src, dst, n);
    outvdc(24, m);
    outvdc(32, sh);
    outvdc(33, sl);
    outvdc(18, h);
    outvdc(19, l);
    z80_set_int_state(iff);
}

/* Stage all 16K before overwriting any destination: the two layouts
 * overlap. Upper 16K staging is disposable cache RAM, never BIOS memory.
 * Called with IRQs off and 64K addressing selected. */
static void vc_relayout(unsigned char restore) {
    unsigned int a;
    for (a = 0; a < 0x4000; a += 256) vc_copy(restore ? a : vc_legacy_address(a), 0x8000 + a, 256);
    for (a = 0; a < 0x4000; a += 256) vc_copy(0x8000 + a, restore ? vc_legacy_address(a) : a, 256);
}

void vc_shutdown(void) {
    unsigned char iff, h, l;
    if (!vc_linearized) return;
    iff = z80_get_int_state();
    intrinsic_di();
    h = invdc(18);
    l = invdc(19);
    vc_blank(); /* no garbage on screen while CP/M's layout is put back */
    vc_relayout(1);
    outvdc(28, vc_original_r28);
    vc_unblank();
    outvdc(18, h);
    outvdc(19, l);
    vc_linearized = 0;
    z80_set_int_state(iff);
}

static unsigned char vc_peek(unsigned int a) {
    outvdc(18, a >> 8);
    outvdc(19, a & 255);
    return invdc(31);
}

static void vc_poke(unsigned int a, unsigned char c) {
    outvdc(18, a >> 8);
    outvdc(19, a & 255);
    outvdc(31, c);
}

void vc_init(void) {
    unsigned char saved[256], i = 0, ok = 1, iff = z80_get_int_state(), h, l;
    unsigned int base, attr, font;
    intrinsic_di();
    h = invdc(18);
    l = invdc(19);
    vc_original_r28 = vc_r28 = invdc(28);
    vc_linearized = 0;
    /* CP/M's display, attribute and two 4K fonts must remain below 16K.
     * Relayout all logical RAM together so BIOS addresses and fonts stay valid. */
    base = ((unsigned int)invdc(12) << 8) | invdc(13);
    attr = ((unsigned int)invdc(20) << 8) | invdc(21);
    font = (vc_r28 & 0xe0) << 8;
    if (base + 2000 > 0x4000 || attr + 2000 > 0x4000 || font + 8192 > 0x4000) ok = 0;
    if (ok) {
        vc_blank(); /* hide the probe and the relayout below */
        outvdc(28, vc_r28 | 16);
        do {
            saved[i] = vc_peek(((unsigned int)i << 8) | 127);
        } while (++i);
        do {
            vc_poke(((unsigned int)i << 8) | 127, i);
        } while (++i);
        do {
            if (vc_peek(((unsigned int)i << 8) | 127) != i) ok = 0;
        } while (++i);
        do {
            vc_poke(((unsigned int)i << 8) | 127, saved[i]);
        } while (++i);
        if (ok && !(vc_r28 & 16)) {
            vc_relayout(0);
            vc_linearized = 1;
            vc_r28 |= 16;
        }
        outvdc(28, vc_r28);
        vc_unblank();
    }
    outvdc(18, h);
    outvdc(19, l);
    z80_set_int_state(iff);
    /* One addressing mode throughout the session; restore the BIOS on exit. */
    vc_slots = ok ? 8 : 0;
    vc_base = 0x8000;
    /* Standard BIOS leaves $1000-$1FFF between attributes and both fonts.
     * Only use it when live registers confirm that exact safe layout. */
    if (!ok && !(vc_r28 & 16) && base == 0 && attr == 0x0800 && font == 0x2000) {
        vc_slots = 2;
        vc_base = 0x1000;
    }
    vc_enabled = vc_slots != 0;
    vc_invalidate();
}

void vc_transfer(unsigned int src, unsigned int dst) {
    unsigned int left = CHAT_ROWS * 80, n;
    unsigned char iff = z80_get_int_state();
    intrinsic_di();
    while (left) {
        n = 256 - (src & 255);
        if (n > 256 - (dst & 255)) n = 256 - (dst & 255);
        if (n > left) n = left;
        vc_copy(src, dst, n);
        src += n;
        dst += n;
        left -= n;
    }
    z80_set_int_state(iff);
}

/* Per-window validity remains the single invalidation authority. */
unsigned int vc_window_address(unsigned char w) {
    return vc_base + (unsigned int)vc_slot[w] * CHAT_ROWS * 80;
}

void vc_touch(unsigned char w) {
    unsigned char i;
    for (i = 0; i < 8; i++)
        if (vc_age[i] < 255) ++vc_age[i];
    vc_age[w] = 0;
}

void vc_save(unsigned char w, unsigned char target, unsigned char lines) {
    unsigned char i, victim = 255, slot;
    unsigned int live = (((unsigned int)invdc(12) << 8) | invdc(13)) + CHAT_TOP * 80;
    if (vc_slots == 8)
        slot = w;
    else if (vc_valid[w])
        slot = vc_slot[w];
    else {
        /* Prefer an unused physical slot; otherwise evict the oldest view.
         * Protect the requested window until it has been restored. */
        for (slot = 0; slot < vc_slots; slot++) {
            for (i = 0; i < 8; i++)
                if (vc_valid[i] && vc_slot[i] == slot) break;
            if (i == 8) break;
        }
        if (slot == vc_slots) {
            for (i = 0; i < 8; i++)
                if (vc_valid[i] && i != target && (victim == 255 || vc_age[i] > vc_age[victim])) victim = i;
            if (victim == 255) return;
            slot = vc_slot[victim];
            vc_valid[victim] = 0;
        }
    }
    vc_slot[w] = slot;
    vc_transfer(live, vc_window_address(w));
    vc_valid[w] = 1;
    vc_used[w] = lines;
    vc_touch(w);
}
