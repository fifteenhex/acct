/*
 * t_diw.c -- the display window's edges, found with a sprite.
 *
 * Only what is shown collides: a playfield pixel outside the window is
 * not displayed and CLXDAT does not see it. So a solid playfield fetched
 * well beyond the window and a one-pixel sprite moved across an edge
 * finds the edge, in the sprite's own coordinates -- which the HRM gives
 * as the window's: DIWSTRT and DIWSTOP's horizontal fields are lores
 * pixels, "the same as sprite positions" -- but a real A4000 (Alice $33,
 * Lisa, 10 Dec 2026) has the first pixel of the window met by a sprite
 * at DIWSTRT's HSTART LESS ONE, and the last at DIWSTOP's less two, on
 * both parities: a sprite is shown one lores pixel right of the window
 * position with the same number. That is what is expected here; the
 * window's
 * first line is DIWSTRT's and its last DIWSTOP's less one, where
 * DIWSTOP's line has a ninth bit that is the complement of its eighth.
 *
 * On ECS and AGA, DIWHIGH gives each edge its ninth bit (and the lines
 * their tenth and eleventh); with it, a window can start right of $100.
 *
 * Sprites in the border (ECS BRDSPRT) are shown outside the window, and
 * whether two of them collide there with and without it is measured.
 */
#include <string.h>
#include "acct.h"

#define PLANE_BYTES 16384

static uint8_t  *plane;
static uint16_t *spr, *spr2, *nullspr, *list;

/* Sprite 0, one pixel at x on lines [v0, v1). */
static void sprite_at(uint16_t *s, unsigned x, unsigned v0, unsigned v1, uint16_t data)
{
    s[0] = (uint16_t)((v0 << 8) | ((x >> 1) & 0xFF));
    s[1] = (uint16_t)((v1 << 8) | (x & 1) | ((v0 >> 6) & 4) | ((v1 >> 7) & 2));
    unsigned n = v1 - v0;
    for (unsigned i = 0; i < n; i++) {
        s[2 + 2 * i] = data;
        s[3 + 2 * i] = 0;
    }
    s[2 + 2 * n] = 0;
    s[3 + 2 * n] = 0;
}

static uint16_t clx_frame(void)
{
    wait_frame();
    (void)rd16(CLXDAT);
    wait_frame();
    return rd16(CLXDAT);
}

/* A solid one-plane lores playfield from DDFSTRT $18 to $D8, the window
 * given, and the copper pointing the sprites. */
static void screen(uint16_t diwstrt, uint16_t diwstop)
{
    uint16_t *p = list;
    uint32_t a = (uint32_t)plane;
    *p++ = BPL1PT; *p++ = (uint16_t)(a >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)a;
    for (int s = 0; s < 8; s++) {
        uint32_t sa = (uint32_t)(s == 0 ? spr : s == 2 ? spr2 : nullspr);
        *p++ = (uint16_t)(SPR0PT + 4 * s);     *p++ = (uint16_t)(sa >> 16);
        *p++ = (uint16_t)(SPR0PT + 4 * s + 2); *p++ = (uint16_t)sa;
    }
    *p++ = 0xFFFF; *p++ = 0xFFFE;
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    if (mach.aga)
        wr16(FMODE, 0);
    wr16(DIWSTRT, diwstrt);
    wr16(DIWSTOP, diwstop);
    wr16(DDFSTRT, 0x18);
    wr16(DDFSTOP, 0xD8);
    wr16(BPLCON0, 0x1200);
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0x0024);
    wr16(BPL1MOD, 0);
    wr16(CLXCON, 0x0041);
    wrptr(COP1LC, list);
    wait_frame();
    wr16(DMACON, DMAF_SETCLR | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
}

static void screen_off(void)
{
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    wr16(BPLCON0, 0x0200);
    wr16(BPLCON3, 0x0C00);
    wr16(DIWSTRT, 0x2C81);              /* and DIWHIGH off again */
    wr16(DIWSTOP, 0x2CC1);
}

/* The first (dir +1) or last (dir -1) sprite x from `from` that collides
 * with the playfield on lines [v0, v1), or -1. */
static int edge(int from, int dir, int span, unsigned v0, unsigned v1)
{
    for (int i = 0; i <= span; i++) {
        int x = from + dir * i;
        sprite_at(spr, (unsigned)x, v0, v1, 0x8000);
        if (clx_frame() & 0x0002)
            return x;
    }
    return -1;
}

static int hit_line(unsigned x, unsigned v)
{
    sprite_at(spr, x, v, v + 1, 0x8000);
    return !!(clx_frame() & 0x0002);
}

void t_diw(void)
{
    chip_reset();
    plane = chip_alloc(PLANE_BYTES);
    spr = chip_alloc(2 * (4 + 2 * 8));
    spr2 = chip_alloc(2 * (4 + 2 * 8));
    nullspr = chip_alloc(16);
    list = chip_alloc(256);
    if (!list) {
        fail("diw", "no chip RAM");
        return;
    }
    memset(plane, 0xFF, PLANE_BYTES);
    sprite_at(spr2, 0, 0, 0, 0);

    /* ---- the horizontal edges, both parities ---- */
    static const struct { uint8_t start, stop; } h[] = { { 0x81, 0xB1 }, { 0x82, 0xB2 } };
    for (unsigned i = 0; i < 2; i++) {
        screen((uint16_t)(0x5000 | h[i].start), (uint16_t)(0x7000 | h[i].stop));
        int first = edge(h[i].start - 8, 1, 16, 0x58, 0x5C);
        int last = edge(0x100 + h[i].stop + 8, -1, 16, 0x58, 0x5C);
        screen_off();
        check(first == h[i].start - 1, i ? "diw.hstart.even" : "diw.hstart.odd",
              "DIWSTRT H $%02x: the first sprite position that collides is $%03x, $%03x expected",
              h[i].start, (unsigned)first, h[i].start - 1);
        check(last == 0x100 + h[i].stop - 2, i ? "diw.hstop.even" : "diw.hstop.odd",
              "DIWSTOP H $%02x: the last sprite position that collides is $%03x, $%03x expected",
              h[i].stop, (unsigned)last, 0x100 + h[i].stop - 2);
    }

    /* ---- the vertical edges. DIWSTOP's line has a ninth bit, the
     * complement of its eighth (HRM), so $A0 is line $A0 and $00 is
     * line $100 (and not $120 or later: NTSC has 263 lines) ---- */
    screen(0x5081, 0xA0C1);
    int v4f = hit_line(0xA0, 0x4F), v50 = hit_line(0xA0, 0x50);
    int v9f = hit_line(0xA0, 0x9F), va0 = hit_line(0xA0, 0xA0);
    screen_off();
    check(!v4f && v50, "diw.vstart", "DIWSTRT V $50: line $4F %s, line $50 %s; only $50 expected",
          v4f ? "collides" : "does not", v50 ? "does" : "does not");
    check(v9f && !va0, "diw.vstop", "DIWSTOP V $A0: line $9F %s, line $A0 %s; only $9F expected",
          v9f ? "collides" : "does not", va0 ? "does" : "does not");
    screen(0x5081, 0x00C1);
    int vff = hit_line(0xA0, 0xFF), v100 = hit_line(0xA0, 0x100);
    screen_off();
    check(vff && !v100, "diw.vstop.v8", "DIWSTOP V $00 is line $100: line $FF %s, line $100 %s; "
          "only $FF expected", vff ? "collides" : "does not", v100 ? "does" : "does not");

    if (!mach.ecs_agnus || mach.denise_id == 0xFF)
        return;

    /* ---- DIWHIGH: a window from $181 to $1B0 ---- */
    screen(0x5081, 0x70B1);
    wr16(DIWHIGH, (uint16_t)((1 << 13) | (1 << 5)));    /* both H8 set, V8..V10 clear */
    int first = edge(0x180 - 8, 1, 16, 0x58, 0x5C);
    int last = edge(0x1B0 + 8, -1, 16, 0x58, 0x5C);
    /* and writing DIWSTRT turns it off again: back to $81 */
    wr16(DIWSTRT, 0x5081);
    int back = edge(0x80 - 8, 1, 16, 0x58, 0x5C);
    screen_off();
    check(first == 0x180 && last == 0x1AF, "diw.diwhigh",
          "DIWHIGH H8 set on both edges: the window is $%03x..$%03x, $180..$1AF expected",
          (unsigned)first, (unsigned)last);
    check(back == 0x80, "diw.diwhigh.off",
          "after a DIWSTRT write the window starts at $%03x again, $080 expected", (unsigned)back);

    /* ---- sprites in the border: sprite 0 and sprite 2 on the same pixel,
     * left of the window ---- */
    for (int brd = 0; brd < 2; brd++) {
        screen(0x5081, 0x70C1);
        wr16(BPLCON0, 0x1201);           /* ECSENA, for BPLCON3 */
        wr16(BPLCON3, (uint16_t)(0x0C00 | (brd ? 0x0002 : 0)));
        sprite_at(spr, 0x60, 0x58, 0x5C, 0x8000);
        sprite_at(spr2, 0x60, 0x58, 0x5C, 0x8000);
        uint16_t c = clx_frame();
        sprite_at(spr2, 0, 0, 0, 0);
        screen_off();
        meas(brd ? "diw.brdsprt.on" : "diw.brdsprt.off",
             "sprites 0 and 2 on one pixel left of the window, BRDSPRT %s: %s (CLXDAT $%04x)",
             brd ? "set" : "clear", (c & 0x0200) ? "they collide" : "no collision", c);
    }
}
