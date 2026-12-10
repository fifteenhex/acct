/*
 * t_sprite.c -- sprites and the display, measured through CLXDAT.
 *
 * Everything here is a frame with a few set pixels and a sprite moved
 * over them; CLXDAT says whether they met. The standard lores display
 * is used (DIWSTRT $2C81, DDFSTRT $38 to $D0: forty bytes a line, so a
 * plane's rows are forty bytes apart and line L of the window is row
 * L - $2C). Collision bits (HRM, CLXDAT): 0 odd planes against even
 * planes, 1 odd planes against sprite 0, 5 even planes against sprite 0,
 * 9 sprite 0 against sprite 2.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

#define ROWS     256
#define STRIDE   40
#define TOP      0x2C

static uint8_t  *pl[8];
static uint16_t *spr[8], *list;
static unsigned  spr_words = 1;         /* the sprite fetch width in words */
/* the sprite x that meets lores column 0 of the standard window: the HRM
 * says $81, the window's own HSTART; a real A4000 says $80. Measured
 * first, so the tests below ask about sprites and not about this. */
static int       x0 = 0x81;

static void px(int plane, int row, int col)
{
    pl[plane][row * STRIDE + col / 8] |= (uint8_t)(0x80 >> (col % 8));
}

static void clear_planes(void)
{
    for (int i = 0; i < 8; i++)
        memset(pl[i], 0, ROWS * STRIDE);
}

/* Sprite n at x (lores, the beam's), lines vs..ve-1, the same data word on
 * every line (the top word of each DATA fetch; the rest of a wide fetch
 * gets `rest`). AGA's wide fetches put the control words in the first word
 * of each fetch. */
static void sprite(int n, unsigned x, unsigned vs, unsigned ve, uint16_t data, uint16_t rest)
{
    uint16_t *s = spr[n];
    unsigned w = spr_words, i = 0;
    memset(s, 0, (2 + 2 * 16 + 2) * 4 * 2);
    s[i] = (uint16_t)(((vs & 0xFF) << 8) | ((x >> 1) & 0xFF)); i += w;
    s[i] = (uint16_t)(((ve & 0xFF) << 8) | (((vs >> 8) & 1) << 2) | (((ve >> 8) & 1) << 1) | (x & 1)); i += w;
    for (unsigned l = vs; l < ve && l < vs + 16; l++) {
        s[i] = data;
        for (unsigned k = 1; k < w; k++) s[i + k] = rest;
        i += w;
        for (unsigned k = 0; k < w; k++) s[i + k] = 0;      /* DATB */
        i += w;
    }
    /* then a pair of zero control words: the end */
}

static void off(int n)
{
    memset(spr[n], 0, 8 * 4);
}

static void show(uint16_t bplcon0, int nplanes, uint16_t clxcon)
{
    uint16_t *p = list;
    for (int i = 0; i < nplanes; i++) {
        uint32_t a = (uint32_t)pl[i];
        *p++ = (uint16_t)(BPL1PT + 4 * i);     *p++ = (uint16_t)(a >> 16);
        *p++ = (uint16_t)(BPL1PT + 4 * i + 2); *p++ = (uint16_t)a;
    }
    for (int s = 0; s < 8; s++) {
        uint32_t a = (uint32_t)spr[s];
        *p++ = (uint16_t)(SPR0PT + 4 * s);     *p++ = (uint16_t)(a >> 16);
        *p++ = (uint16_t)(SPR0PT + 4 * s + 2); *p++ = (uint16_t)a;
    }
    *p++ = 0xFFFF; *p++ = 0xFFFE;
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    wr16(DIWSTRT, (TOP << 8) | 0x81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, 0x38);
    wr16(DDFSTOP, 0xD0);
    wr16(BPLCON0, bplcon0);
    wr16(BPL1MOD, 0);
    wr16(BPL2MOD, 0);
    wr16(CLXCON, clxcon);
    wrptr(COP1LC, list);
    wait_frame();
    wr16(DMACON, DMAF_SETCLR | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
}

static void hide(void)
{
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    wr16(BPLCON0, 0x0200);
    wr16(BPLCON1, 0);
    wr16(BPLCON3, 0x0C00);
    if (mach.aga)
        wr16(FMODE, 0);
    spr_words = 1;
}

/* CLXDAT for one whole frame of what is set up now. */
static uint16_t frame_clx(void)
{
    wait_frame();
    (void)rd16(CLXDAT);
    wait_frame();
    return rd16(CLXDAT) & 0x7FFF;
}

void t_sprite(void)
{
    chip_reset();
    for (int i = 0; i < 8; i++)
        pl[i] = chip_alloc(ROWS * STRIDE);
    for (int i = 0; i < 8; i++)
        spr[i] = chip_alloc((2 + 2 * 16 + 2) * 4 * 2);
    list = chip_alloc(512);
    if (!list) {
        fail("sprite", "no chip RAM");
        return;
    }
    for (int i = 0; i < 8; i++) off(i);
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0x0024);
    wr16(COLOR00 + 2, 0xFFF);
    wr16(COLOR00 + 34, 0xF00);

    /* ---- where a sprite meets column 100 of the window ---- */
    clear_planes();
    px(0, 0x50 - TOP, 100);
    show(0x1200, 1, 0x0041);
    x0 = 0x81;
    for (int d = -4; d <= 4; d++) {
        sprite(0, (unsigned)(0x81 + 100 + d), 0x50, 0x51, 0x8000, 0);
        if (frame_clx() & 0x0002) {
            x0 = 0x81 + d;
            break;
        }
    }
    hide();
    meas("sprite.x0", "a sprite at x $%03x meets column 100 of a window from $81: column 0 is "
         "sprite x $%03x (the HRM: $081)", (unsigned)x0 + 100, (unsigned)x0);

    /* ---- VSTART and VSTOP ----
     * One playfield pixel on line $50; a one-line sprite over its column
     * at VSTART from $4E to $52. The sprite's first line is VSTART and its
     * last VSTOP - 1. */
    clear_planes();
    px(0, 0x50 - TOP, 100);
    show(0x1200, 1, 0x0041);
    int first = -1, hits = 0;
    for (unsigned v = 0x4E; v <= 0x52; v++) {
        sprite(0, x0 + 100, v, v + 1, 0x8000, 0);
        if (frame_clx() & 0x0002) { hits++; if (first < 0) first = (int)v; }
    }
    check(hits == 1 && first == 0x50, "sprite.vstart",
          "a one-line sprite meets a pixel on line $50 at VSTART $%02x (%d hit%s); $50 expected",
          first < 0 ? 0 : first, hits, hits == 1 ? "" : "s");
    sprite(0, x0 + 100, 0x4D, 0x50, 0x8000, 0);
    int stop_excl = !(frame_clx() & 0x0002);
    sprite(0, x0 + 100, 0x4D, 0x51, 0x8000, 0);
    int stop_incl = (frame_clx() & 0x0002) != 0;
    check(stop_excl && stop_incl, "sprite.vstop",
          "VSTOP $50 stops before line $50 (%s), VSTOP $51 covers it (%s)",
          stop_excl ? "yes" : "no", stop_incl ? "yes" : "no");

    /* ---- VSTART against the beam ----
     * The same with the playfield tied to the beam by the copper: BPL1PT is
     * pointed at a row holding the pixel at line $50, before that line's
     * fetch, and at an empty row a line later. So the pixel is on line $50
     * whatever the window does, and the VSTART that meets it says when a
     * sprite appears. */
    {
        clear_planes();
        px(0, 200, 100);                    /* row 200 holds the pixel */
        show(0x1200, 1, 0x0041);
        uint32_t a = (uint32_t)(pl[0] + 200 * STRIDE), e = (uint32_t)(pl[0] + 220 * STRIDE);
        uint16_t *p = list;
        for (int s2 = 0; s2 < 8; s2++) {
            uint32_t sa = (uint32_t)spr[s2];
            *p++ = (uint16_t)(SPR0PT + 4 * s2);     *p++ = (uint16_t)(sa >> 16);
            *p++ = (uint16_t)(SPR0PT + 4 * s2 + 2); *p++ = (uint16_t)sa;
        }
        uint32_t z = (uint32_t)pl[0];
        *p++ = BPL1PT; *p++ = (uint16_t)(z >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)z;
        *p++ = 0x5005; *p++ = 0xFFFE;
        *p++ = BPL1PT; *p++ = (uint16_t)(a >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)a;
        *p++ = 0x5105; *p++ = 0xFFFE;
        *p++ = BPL1PT; *p++ = (uint16_t)(e >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)e;
        *p++ = 0xFFFF; *p++ = 0xFFFE;
        int f2 = -1, h2 = 0;
        for (unsigned v = 0x4E; v <= 0x52; v++) {
            sprite(0, x0 + 100, v, v + 1, 0x8000, 0);
            if (frame_clx() & 0x0002) { h2++; if (f2 < 0) f2 = (int)v; }
        }
        check(h2 == 1 && f2 == 0x50, "sprite.vstart.beam",
              "a pixel fetched on line $50 (copper-placed) meets a one-line sprite at VSTART $%02x "
              "(%d hit%s); $50 expected", f2 < 0 ? 0 : f2, h2, h2 == 1 ? "" : "s");
        hide();
    }

    /* ---- the window's edges ----
     * A pixel in every row of column 100; a one-line sprite over it on the
     * lines either side of the window's top ($2C) and bottom ($12B). */
    clear_planes();
    for (int r = 0; r < ROWS; r++) px(0, r, 100);
    show(0x1200, 1, 0x0041);
    sprite(0, x0 + 100, TOP - 1, TOP, 0x8000, 0);
    int above = (frame_clx() & 0x0002) != 0;
    sprite(0, x0 + 100, TOP, TOP + 1, 0x8000, 0);
    int at_top = (frame_clx() & 0x0002) != 0;
    check(!above && at_top, "display.diw.top",
          "line $2B (above the window) %s, line $2C (its first) %s; only the second expected",
          above ? "collides" : "does not", at_top ? "collides" : "does not");
    /* the left edge: a window starting 50 pixels in hides column 40 */
    wr16(DIWSTRT, (TOP << 8) | (0x81 + 50));  /* window */
    clear_planes();
    for (int r = 0; r < ROWS; r++) { px(0, r, 40); px(0, r, 60); }
    sprite(0, x0 + 40, 0x60, 0x61, 0x8000, 0);
    int c40 = (frame_clx() & 0x0002) != 0;
    sprite(0, x0 + 60, 0x60, 0x61, 0x8000, 0);
    int c60 = (frame_clx() & 0x0002) != 0;
    check(!c40 && c60, "display.diw.left",
          "with the window from $%02x, column 40 %s and column 60 %s; only 60 expected",
          0x81 + 50, c40 ? "collides" : "does not", c60 ? "collides" : "does not");
    hide();

    /* ---- the modulo ----
     * BPL1MOD = 40: line $41 is row 2 in memory, not row 1. A pixel in
     * row 2 at column 120 and a decoy in row 1 at column 130. */
    clear_planes();
    px(0, 2, 120);
    px(0, 1, 130);
    show(0x1200, 1, 0x0041);
    wr16(BPL1MOD, STRIDE);
    sprite(0, x0 + 120, TOP + 1, TOP + 2, 0x8000, 0);
    int right = (frame_clx() & 0x0002) != 0;
    sprite(0, x0 + 130, TOP + 1, TOP + 2, 0x8000, 0);
    int decoy = (frame_clx() & 0x0002) != 0;
    check(right && !decoy, "display.modulo",
          "with BPL1MOD 40 the second line shows row 2 (%s), not row 1 (%s)",
          right ? "yes" : "no", decoy ? "it does" : "no");
    hide();

    /* ---- sprite against sprite ----
     * Sprites 0 and 2, one pixel each, on the same line: bit 9 only when
     * the two pixels are on the same position. */
    /* one empty plane: a line's sprites are shown from its first BPL1DAT */
    clear_planes();
    show(0x1200, 1, 0x0000);
    int ss_ok = 1;
    for (int d = -2; d <= 2; d++) {
        sprite(0, 0x100, 0x60, 0x61, 0x8000, 0);
        sprite(2, (unsigned)(0x100 + d), 0x60, 0x61, 0x8000, 0);
        int h = (frame_clx() & 0x0200) != 0;
        ss_ok &= h == (d == 0);
    }
    off(2);
    check(ss_ok, "sprite.sprite", "sprites 0 and 2 collide only on the same position");

    /* ---- one sprite twice on a line ----
     * A sprite fetched for line $60 at column 61, and the copper moving
     * its SPRxPOS to column 199 after it has been shown: the beam meets
     * the new HSTART and the data shows again (the trick every game with
     * more than eight sprites a line uses). A playfield pixel at column
     * 199 only, so the second showing is what collides. */
    {
        clear_planes();
        px(0, 0x60 - TOP, 199);
        show(0x1200, 1, 0x0041);
        sprite(0, x0 + 61, 0x60, 0x61, 0x8000, 0);
        int alone = (frame_clx() & 0x0002) != 0;
        uint16_t *p = list;
        for (int s2 = 0; s2 < 8; s2++) {
            uint32_t sa = (uint32_t)spr[s2];
            *p++ = (uint16_t)(SPR0PT + 4 * s2);     *p++ = (uint16_t)(sa >> 16);
            *p++ = (uint16_t)(SPR0PT + 4 * s2 + 2); *p++ = (uint16_t)sa;
        }
        uint32_t z = (uint32_t)pl[0];
        *p++ = BPL1PT; *p++ = (uint16_t)(z >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)z;
        *p++ = 0x6071; *p++ = 0xFFFE;                     /* WAIT line $60, clock $70 */
        *p++ = SPR0POS; *p++ = (uint16_t)((0x60 << 8) | ((x0 + 199) >> 1));
        *p++ = 0xFFFF; *p++ = 0xFFFE;
        int twice = (frame_clx() & 0x0002) != 0;
        hide();
        check(!alone && twice, "sprite.reuse",
              "column 199 met by a sprite at column 61 %s, and %s once the copper moved it there mid-line",
              alone ? "already" : "not", twice ? "met" : "still not");
    }

    /* ---- one sprite twice down the screen ----
     * After its last line the sprite DMA fetches the next pair of
     * control words, so a list can hold a second sprite: lines $60..$61,
     * then from line $63 (HRM: the next VSTART at least a line after the
     * last VSTOP, whose line fetches the new control words). A pixel on
     * every line of one column, and one of the second sprite's four data
     * words set at a time: each collides if that word is shown (with
     * none set, nothing may). Whether a second VSTART on the first one's
     * VSTOP line ($62) starts at all, and with which words, is measured. */
    {
        clear_planes();
        for (int r = 0; r < ROWS; r++) px(0, r, 100);
        show(0x1200, 1, 0x0041);
        int got[2][5];
        for (int k = 0; k < 2; k++) {
            unsigned v2 = k ? 0x62 : 0x63;
            for (int l = 0; l < 5; l++) {
                uint16_t *q = spr[0];
                unsigned x = (unsigned)x0 + 100;
                memset(q, 0, (2 + 2 * 16 + 2) * 4 * 2);
                *q++ = (uint16_t)((0x60 << 8) | (x >> 1)); *q++ = (uint16_t)((0x62 << 8) | (x & 1));
                *q++ = 0; *q++ = 0;                     /* line $60: nothing */
                *q++ = 0; *q++ = 0;                     /* line $61: nothing */
                *q++ = (uint16_t)((v2 << 8) | (x >> 1)); *q++ = (uint16_t)(((v2 + 4) << 8) | (x & 1));
                for (unsigned v = v2; v < v2 + 4; v++) {
                    *q++ = (v == 0x62u + (unsigned)l) ? 0x8000 : 0; *q++ = 0;
                }
                got[k][l] = (frame_clx() & 0x0002) != 0;
            }
        }
        /* got[k][l]: the data word for line $62 + l was set, and it collided */
        int ok = !got[0][0] && got[0][1] && got[0][2] && got[0][3] && got[0][4];
        check(ok, "sprite.vreuse",
              "a second sprite in the list at VSTART $63 after VSTOP $62: no word set %s, "
              "each of its four words shown %d%d%d%d (1111 expected)", got[0][0] ? "collides" : "nothing",
              got[0][1], got[0][2], got[0][3], got[0][4]);
        meas("sprite.vreuse.adjacent",
             "the second sprite at VSTART $62, the first one's VSTOP: each of its four words shown %d%d%d%d",
             got[1][0], got[1][1], got[1][2], got[1][3]);
        off(0);
        hide();
    }

    /* ---- a sprite written by the CPU ----
     * With sprite DMA off, writing SPRxDATA arms a sprite and writing
     * SPRxCTL disarms it (HRM, "Manual mode"); armed, it shows on every
     * line at its HSTART with the data last written. A pixel in every row
     * of column 100 and the sprite written there. */
    {
        clear_planes();
        for (int r = 0; r < ROWS; r++) px(0, r, 100);
        off(0);
        show(0x1200, 1, 0x0041);
        wr16(DMACON, DMAF_SPRITE);
        unsigned x = (unsigned)x0 + 100;
        wr16(SPR0POS, (uint16_t)((0x60 << 8) | (x >> 1)));
        wr16(SPR0CTL, (uint16_t)((0x61 << 8) | (x & 1)));
        wr16(SPR0POS + 6, 0x0000);              /* DATB */
        wr16(SPR0POS + 4, 0x8000);              /* DATA: armed */
        int armed = (frame_clx() & 0x0002) != 0;
        wr16(SPR0CTL, (uint16_t)((0x61 << 8) | (x & 1)));   /* disarmed */
        int disarmed = (frame_clx() & 0x0002) != 0;
        wr16(SPR0POS + 4, 0x0000);
        hide();
        check(armed && !disarmed, "sprite.cpu",
              "sprite DMA off: after a DATA write the sprite %s, after a CTL write it %s",
              armed ? "shows" : "does not show", disarmed ? "still shows" : "is gone");
    }

    /* ---- ENSP1: sprite 1 joins sprite 0's group ---- */
    clear_planes();
    for (int r = 0; r < ROWS; r++) px(0, r, 100);
    off(0);
    sprite(1, x0 + 100, 0x60, 0x61, 0x8000, 0);
    show(0x1200, 1, 0x0041);
    int s1_off = (frame_clx() & 0x0002) != 0;
    wr16(CLXCON, 0x1041);
    int s1_on = (frame_clx() & 0x0002) != 0;
    off(1);
    check(!s1_off && s1_on, "sprite.ensp",
          "sprite 1 over the playfield: in bit 1 without ENSP1 %s, with %s; with only expected",
          s1_off ? "yes" : "no", s1_on ? "yes" : "no");

    /* ---- matching on zero ----
     * ENBP1 with MVBP1 clear: the match is where plane 1 is 0, so a
     * sprite on the set pixel does not collide and one beside it does. */
    clear_planes();
    for (int r = 0; r < ROWS; r++) px(0, r, 100);
    show(0x1200, 1, 0x0040);
    sprite(0, x0 + 100, 0x60, 0x61, 0x8000, 0);
    int on_px = (frame_clx() & 0x0002) != 0;
    sprite(0, x0 + 104, 0x60, 0x61, 0x8000, 0);
    int beside = (frame_clx() & 0x0002) != 0;
    check(!on_px && beside, "display.match0",
          "matching plane 1 on 0: on the set pixel %s, beside it %s; only beside expected",
          on_px ? "collides" : "does not", beside ? "collides" : "does not");
    hide();

    /* ---- the playfields against each other, and PF2's scroll ----
     * Two planes. Plane 1's pixel and plane 2's on the same column give
     * bit 0; four columns apart they do not. Then plane 2 alone, found
     * with the sprite (bit 5), with BPLCON1's PF2 field at 0 and at 3. */
    clear_planes();
    for (int r = 0; r < ROWS; r++) { px(0, r, 100); px(1, r, 100); }
    show(0x2200, 2, 0x00C3);
    int same = (frame_clx() & 0x0001) != 0;
    clear_planes();
    for (int r = 0; r < ROWS; r++) { px(0, r, 100); px(1, r, 104); }
    int apart = (frame_clx() & 0x0001) != 0;
    check(same && !apart, "display.pf.pf",
          "odd against even planes: on the same column %s, four apart %s",
          same ? "collide" : "do not", apart ? "collide" : "do not");
    clear_planes();
    for (int r = 0; r < ROWS; r++) px(1, r, 100);
    wr16(CLXCON, 0x0082);           /* plane 2 enabled, matching on 1 */
    int at[2] = { -1, -1 };
    for (int k = 0; k < 2; k++) {
        wr16(BPLCON1, k ? 0x0030 : 0x0000);
        for (int d = -2; d <= 6 && at[k] < 0; d++) {
            sprite(0, (unsigned)(x0 + 100 + d), 0x60, 0x61, 0x8000, 0);
            if (frame_clx() & 0x0020) at[k] = d;
        }
    }
    check(at[0] >= 0 && at[1] >= 0 && at[1] - at[0] == 3, "display.pf2.scroll",
          "BPLCON1 PF2 scroll 3 moved plane 2 %+d (from %+d to %+d), +3 expected",
          at[1] - at[0], at[0], at[1]);
    hide();

    if (!mach.aga)
        return;

    /* ---- AGA: CLXCON2 brings planes 7 and 8 into the comparison ----
     * Eight planes, a pixel in plane 7 only (index 64) at column 100.
     * CLXCON matches plane 1 on 0; CLXCON2 adds plane 7 matching on 1
     * (ENBP7 bit 6, MVBP7 bit 0), so only the pixel itself is a match.
     * Without CLXCON2 plane 7 is ignored and the column beside matches
     * too. */
    {
        clear_planes();
        for (int r = 0; r < ROWS; r++) px(6, r, 100);
        show(0x0210, 8, 0x0040);             /* 8 planes; ENBP1, MVBP1 = 0 */
        wr16(CLXCON2, 0x0041);
        sprite(0, x0 + 100, 0x60, 0x61, 0x8000, 0);
        int on7 = (frame_clx() & 0x0002) != 0;
        sprite(0, x0 + 104, 0x60, 0x61, 0x8000, 0);
        int beside7 = (frame_clx() & 0x0002) != 0;
        wr16(CLXCON, 0x0040);                /* clears CLXCON2 */
        int beside_off = (frame_clx() & 0x0002) != 0;
        off(0);
        hide();
        check(on7 && !beside7, "aga.clxcon2",
              "plane 7 matched through CLXCON2: on the pixel %s, beside it %s (only on the pixel expected)",
              on7 ? "collides" : "does not", beside7 ? "collides" : "does not");
        /* The AGA notes have a CLXCON write clear CLXCON2; WinUAE keeps
         * it. Measured. */
        meas("aga.clxcon2.cleared", "after a CLXCON write, beside the pixel %s (%s)",
             beside_off ? "collides" : "does not",
             beside_off ? "CLXCON2 was cleared" : "CLXCON2 was kept");
    }

    /* ---- AGA: the sprite fetch width ----
     * FMODE bits 3..2 make a sprite 16, 32 or 64 pixels wide; all ones,
     * it covers that many positions of a one-pixel column. */
    {
        static const struct { uint16_t fmode; unsigned words; int want; } w[] = {
            { 0x0000, 1, 16 }, { 0x0004, 2, 32 }, { 0x000C, 4, 64 } };
        char got[64] = "";
        int ok = 1;
        clear_planes();
        for (int r = 0; r < ROWS; r++) px(0, r, 150);
        for (int k = 0; k < 3; k++) {
            spr_words = w[k].words;
            show(0x1200, 1, 0x0041);
            wr16(FMODE, w[k].fmode);
            int n = 0;
            for (int d = 0; d < 80; d += 1) {
                sprite(0, (unsigned)(x0 + 150 - d), 0x60, 0x61, 0xFFFF, 0xFFFF);
                if (frame_clx() & 0x0002) n++;
                else if (n) break;
            }
            ok &= n == w[k].want;
            char t[16];
            snprintf(t, sizeof t, " %d", n);
            strcat(got, t);
            hide();
        }
        check(ok, "sprite.aga.width", "FMODE sprite widths cover%s positions; 16 32 64 expected", got);
    }

    /* ---- AGA: the sprites' resolution ----
     * BPLCON3 SPRES (bits 7..6): lores, hires and super-hires sprite
     * pixels; sixteen of them cover 16, 8 and 4 lores positions. */
    {
        char got[64] = "";
        int ok = 1;
        static const struct { uint16_t spres; int want; } r[] = {
            { 0x0040, 16 }, { 0x0080, 8 }, { 0x00C0, 4 } };
        clear_planes();
        for (int rr = 0; rr < ROWS; rr++) px(0, rr, 150);
        for (int k = 0; k < 3; k++) {
            show(0x1201, 1, 0x0041);        /* ECSENA, for BPLCON3 */
            wr16(BPLCON3, (uint16_t)(0x0C00 | r[k].spres));
            int n = 0;
            for (int d = 0; d < 24; d++) {
                sprite(0, (unsigned)(x0 + 150 - d), 0x60, 0x61, 0xFFFF, 0);
                if (frame_clx() & 0x0002) n++;
                else if (n) break;
            }
            ok &= n >= r[k].want - 1 && n <= r[k].want + 1;
            char t[16];
            snprintf(t, sizeof t, " %d", n);
            strcat(got, t);
            hide();
        }
        check(ok, "sprite.aga.spres", "SPRES lores/hires/super-hires sprites cover%s positions; "
              "16 8 4 expected (+-1)", got);
    }

    /* ---- AGA: CLXCON2, planes 7 and 8 ----
     * Eight planes with only plane 7 set at a column: with CLXCON2's ENBP7
     * and MVBP7 it collides with the sprite (an odd plane, bit 1); without,
     * plane 7 is not looked at and the match is everywhere. */
    {
        clear_planes();
        for (int r = 0; r < ROWS; r++) px(6, r, 100);
        show(0x0210, 8, 0x0000);            /* eight planes */
        wr16(CLXCON, 0x0000);
        wr16(CLXCON2, 0x0041);              /* ENBP7, MVBP7 */
        sprite(0, x0 + 100, 0x60, 0x61, 0x8000, 0);
        int on = (frame_clx() & 0x0002) != 0;
        sprite(0, x0 + 104, 0x60, 0x61, 0x8000, 0);
        int beside = (frame_clx() & 0x0002) != 0;
        check(on && !beside, "display.clxcon2",
              "plane 7 matched through CLXCON2: on its pixel %s, beside it %s",
              on ? "collides" : "does not", beside ? "collides" : "does not");
        wr16(CLXCON2, 0);
        hide();
    }
}
