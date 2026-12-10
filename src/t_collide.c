/*
 * t_collide.c -- where the playfield is, found with a sprite.
 *
 * CLXDAT is the one thing a program can read that depends on where
 * pixels are shown: it says whether a sprite pixel and a playfield
 * pixel were shown at the same place. So a playfield with one set pixel
 * and a sprite moved across it finds the sprite position the pixel is
 * at -- the playfield's horizontal position, measured in the chip.
 *
 * The sprite's position is the beam's (HSTART, in lores pixels), so this
 * measures what DDFSTRT, BPLCON1 and AGA's fetch modes do to the
 * playfield. The absolute offset is reported as a measurement (the
 * reference is a real machine); the differences the HRM gives -- a
 * BPLCON1 scroll moves the playfield right by that many pixels, DDFSTRT
 * eight colour clocks earlier moves it sixteen lores pixels left, hires
 * at DDFSTRT $3C sits where lores at $38 does -- are checked.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

#define PLANE_BYTES (64 * 300)
#define COLUMN      100          /* the set pixel, in lores pixels */
#define SPR_LINES   4
#define VSTART      0x40             /* inside the window, off its first line */
#define SOLID       0xFFFF           /* struct pf's w: every pixel set */
#define PREFIX(n)   (0x8000u | (n))  /* struct pf's w: the first n bytes set */
#define IS_SPAN(w)  ((w) & 0x8000u)  /* SOLID or PREFIX: report where it starts and ends */

static uint8_t  *plane;
static uint16_t *spr, *nullspr, *list;

static void set_sprite(unsigned x, uint16_t data)
{
    unsigned vstop = VSTART + SPR_LINES;
    spr[0] = (uint16_t)((VSTART << 8) | ((x >> 1) & 0xFF));
    spr[1] = (uint16_t)((vstop << 8) | (x & 1));
    for (int i = 0; i < SPR_LINES; i++) {
        spr[2 + 2 * i] = data;
        spr[3 + 2 * i] = 0;
    }
    spr[2 + 2 * SPR_LINES] = 0;
    spr[3 + 2 * SPR_LINES] = 0;
}

/* Every CLXDAT bit seen during a search, for the report when nothing
 * matched. */
static uint16_t seen;

/* Whether a frame with the sprite at x collides. */
static int hit(unsigned x, uint16_t data)
{
    set_sprite(x, data);
    wait_frame();
    (void)rd16(CLXDAT);              /* reading clears it */
    wait_frame();
    uint16_t c = rd16(CLXDAT);
    seen |= c & 0x7FFF;
    return !!(c & 0x0002);           /* odd bitplanes vs sprite 0 */
}

struct pf {
    const char *name;
    uint16_t bplcon0, fmode, ddfstrt, ddfstop, bplcon1;
    unsigned shift;                  /* playfield pixels a lores pixel: 0, 1, 2 */
    unsigned dx, w;                  /* the set pixels: from dx on, w of them (0: 1;
                                        SOLID: the whole plane) */
};

/* The playfield's offset: the sprite x the pixel collides at, less where
 * the standard display puts lores pixel COLUMN ($81 + COLUMN). Returns
 * 1000 if no position collides. */
static int locate(const struct pf *c)
{
    uint32_t pa = (uint32_t)plane;
    uint16_t *p = list;
    *p++ = BPL1PT;     *p++ = (uint16_t)(pa >> 16);
    *p++ = BPL1PT + 2; *p++ = (uint16_t)pa;
    for (int s = 0; s < 8; s++) {
        uint32_t sa = (uint32_t)(s ? nullspr : spr);
        *p++ = (uint16_t)(SPR0PT + 4 * s);     *p++ = (uint16_t)(sa >> 16);
        *p++ = (uint16_t)(SPR0PT + 4 * s + 2); *p++ = (uint16_t)sa;
    }
    /* every line the sprite covers starts again at the plane's first
     * row, before its fetch begins, so each shows the pixel whatever a
     * line's fetch comes to in this mode */
    for (int y = VSTART; y < VSTART + SPR_LINES; y++) {
        *p++ = (uint16_t)((y << 8) | 0x05); *p++ = 0xFFFE;    /* WAIT y, $04 */
        *p++ = BPL1PT;     *p++ = (uint16_t)(pa >> 16);
        *p++ = BPL1PT + 2; *p++ = (uint16_t)pa;
    }
    *p++ = 0xFFFF; *p++ = 0xFFFE;

    /* the pixel: column COLUMN of the plane's first row, in this
     * resolution's pixels */
    memset(plane, 0, PLANE_BYTES);
    unsigned col = (COLUMN << c->shift) + c->dx;
    if (c->w == SOLID)
        memset(plane, 0xFF, PLANE_BYTES);
    else if (IS_SPAN(c->w))
        memset(plane, 0xFF, c->w & 0x7FFF);
    else
        for (unsigned k = 0; k < (c->w ? c->w : 1); k++, col++)
            plane[col / 8] |= (uint8_t)(0x80 >> (col % 8));

    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    if (mach.aga)
        wr16(FMODE, c->fmode);
    wr16(DIWSTRT, (VSTART << 8) | 0x81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, c->ddfstrt);
    wr16(DDFSTOP, c->ddfstop);
    wr16(BPLCON0, c->bplcon0);
    wr16(BPLCON1, c->bplcon1);
    wr16(BPLCON2, 0x0024);
    wr16(BPL1MOD, 0);
    wr16(CLXCON, 0x0041);            /* plane 1 enabled, matching on 1 */
    wr16(COLOR00 + 2, 0xFFF);
    wr16(COLOR00 + 34, 0xF00);
    wrptr(COP1LC, list);
    wait_frame();
    wr16(DMACON, DMAF_SETCLR | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);

    int base = 0x81 + COLUMN, found = 1000;
    seen = 0;
    /* coarse: a sixteen-pixel sprite every sixteen pixels; then each of
     * the sixteen positions the first hit covers -- x to x + 15 -- with
     * one lores pixel's worth of sprite. On a super-hires screen a
     * sprite's pixels are hires (SPRES 00, the ECS default), so that is
     * two of them: one covers only half a position, and a playfield
     * pixel in the other half collides at none. */
    const uint16_t fine = c->shift == 2 ? 0xC000 : 0x8000;
    /* THE COARSE STEP IS THE SPRITE'S WIDTH: sixteen lores pixels, but
     * on a super-hires screen a sprite's pixels are hires and sixteen of
     * them are eight lores pixels. Stepping sixteen there searched half
     * the line -- which is why a real A4000's super-hires FMODE 3 pixel,
     * at $0E4, "collided nowhere" for four runs. */
    const int step = c->shift == 2 ? 8 : 16;
    for (int x = base - 224; x <= base + 224 && found == 1000; x += step) {
        if (!hit((unsigned)x, 0xFFFF))
            continue;
        for (int f = x; f < x + step; f++)
            if (hit((unsigned)f, fine)) {
                found = f - base;
                break;
            }
    }
    /* a solid plane: where it ENDS as well, the same way from the right */
    int last = 1000;
    if (IS_SPAN(c->w) && found != 1000)
        for (int x = base + 224; x >= base - 224 && last == 1000; x -= step) {
            if (!hit((unsigned)x, 0xFFFF))
                continue;
            for (int f = x + step - 1; f >= x; f--)
                if (hit((unsigned)f, fine)) {
                    last = f - base;
                    break;
                }
        }
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    wr16(BPLCON0, 0x0200);
    if (mach.aga)
        wr16(FMODE, 0);
    char name[48];
    snprintf(name, sizeof name, "collide.%s", c->name);
    if (found == 1000)
        fail(name, "no sprite position collides with the playfield pixel (CLXDAT bits seen $%04x)",
             seen);
    else if (IS_SPAN(c->w))
        meas(name, "the set pixels collide from sprite x $%03x to $%03x (%d lores pixels)",
             (unsigned)(base + found), (unsigned)(base + last), last - found + 1);
    else
        meas(name, "playfield pixel %u is at sprite x $%03x: offset %+d", COLUMN,
             (unsigned)(base + found), found);
    return found;
}

void t_collide(void)
{
    chip_reset();
    plane = chip_alloc(PLANE_BYTES);
    spr = chip_alloc(4 * (SPR_LINES + 2) * 2);
    nullspr = chip_alloc(16);
    list = chip_alloc(256);
    if (!list) {
        fail("collide", "no chip RAM");
        return;
    }

    static const struct pf lores = { "lores", 0x1200, 0, 0x38, 0xD0, 0x0000, 0, 0, 0 };
    static const struct pf lores_s5 = { "lores.scroll5", 0x1200, 0, 0x38, 0xD0, 0x0005, 0, 0, 0 };
    static const struct pf lores_30 = { "lores.ddf30", 0x1200, 0, 0x30, 0xD0, 0x0000, 0, 0, 0 };
    static const struct pf hires = { "hires", 0x9200, 0, 0x3C, 0xD4, 0x0000, 1, 0, 0 };

    int o_lo = locate(&lores);
    int o_s5 = locate(&lores_s5);
    int o_30 = locate(&lores_30);
    int o_hi = locate(&hires);
    if (o_lo != 1000 && o_s5 != 1000)
        check(o_s5 - o_lo == 5, "collide.scroll", "BPLCON1 PF1 scroll 5 moved the playfield %+d, +5 expected",
              o_s5 - o_lo);
    if (o_lo != 1000 && o_30 != 1000)
        check(o_30 - o_lo == -16, "collide.ddfstrt",
              "DDFSTRT $30 against $38 moved the playfield %+d, -16 expected", o_30 - o_lo);
    if (o_lo != 1000 && o_hi != 1000)
        check(o_hi == o_lo, "collide.hires", "hires at DDFSTRT $3C is at %+d, lores at $38 at %+d: the same expected",
              o_hi, o_lo);

    if (!mach.aga)
        return;
    /* AGA's fetch modes: how far each puts the playfield is what the
     * reference machine says. */
    static const struct pf aga[] = {
        { "lores.fm1",        0x1200, 1, 0x38, 0xD0, 0x0000, 0, 0, 0 },
        { "lores.fm3",        0x1200, 3, 0x38, 0xD0, 0x0000, 0, 0, 0 },
        { "hires.fm3",        0x9200, 3, 0x38, 0xD0, 0x0000, 1, 0, 0 },
        { "lores.fm1.ddf28",  0x1200, 1, 0x28, 0xC0, 0x0000, 0, 0, 0 },
        { "lores.fm3.scroll16", 0x1200, 3, 0x38, 0xD0, 0x0400, 0, 0, 0 },
        { "shres.fm3",        0x1240, 3, 0x38, 0xD0, 0x0000, 2, 0, 0 },
        /* a real A4000 found no position for the one above: the next
         * super-hires pixel, and a lores pixel's worth of them, say
         * whether that is which pixel or how wide */
        { "shres.fm3.odd",    0x1240, 3, 0x38, 0xD0, 0x0000, 2, 1, 0 },
        { "shres.fm3.wide",   0x1240, 3, 0x38, 0xD0, 0x0000, 2, 0, 4 },
        /* and the real A4000 found none for either of those: a solid
         * plane says whether a super-hires playfield collides at all,
         * and FMODE 0 whether it is the fetch mode */
        { "shres.fm3.solid",  0x1240, 3, 0x38, 0xD0, 0x0000, 2, 0, SOLID },
        { "shres.fm0",        0x1240, 0, 0x38, 0xD0, 0x0000, 2, 0, 0 },
        { "shres.fm0.solid",  0x1240, 0, 0x38, 0xD0, 0x0000, 2, 0, SOLID },
        { "lores.fm3.solid",  0x1200, 3, 0x38, 0xD0, 0x0000, 0, 0, SOLID },
        /* the first 400 super-hires pixels set: where that ends is where
         * pixel 399 is shown, which the one-pixel search could not find */
        { "shres.fm3.first400", 0x1240, 3, 0x38, 0xD0, 0x0000, 2, 0, PREFIX(50) },
        { "shres.fm0.first400", 0x1240, 0, 0x38, 0xD0, 0x0000, 2, 0, PREFIX(50) },
    };
    int o[14];
    for (int i = 0; i < 14; i++)
        o[i] = locate(&aga[i]);
    if (o[1] != 1000 && o[4] != 1000)
        check(o[4] - o[1] == 16, "collide.fm3.scroll",
              "AGA PF1H bit 6 (BPLCON1 $0400) moved an FMODE 3 playfield %+d, +16 expected",
              o[4] - o[1]);
    /* Against lores FMODE 0, what a real A4000 (Lisa) showed: a wide
     * fetch puts the playfield exactly where a one-word fetch does, in
     * every resolution, and super-hires sits twelve lores pixels left. */
    static const struct { int i, d; const char *name; } rel[] = {
        { 0, 0, "collide.fm1" }, { 1, 0, "collide.fm3" }, { 2, 0, "collide.hires.fm3" },
        { 5, 0, "collide.shres.fm3.rel" }, { 9, -12, "collide.shres.fm0.rel" },
    };
    if (o_lo != 1000)
        for (unsigned k = 0; k < sizeof rel / sizeof rel[0]; k++)
            if (o[rel[k].i] != 1000)
                check(o[rel[k].i] - o_lo == rel[k].d, rel[k].name,
                      "%s is at %+d against lores FMODE 0, %+d expected (a real A4000)",
                      aga[rel[k].i].name, o[rel[k].i] - o_lo, rel[k].d);
}
