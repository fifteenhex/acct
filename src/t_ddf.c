/*
 * t_ddf.c -- how many words a line fetches, for a DDFSTRT/DDFSTOP pair.
 *
 * With the modulos at 0, a line starts in memory exactly where the line
 * before ended, so one set pixel placed beyond the first line's fetch
 * shows on the second line at a column that says how many words the
 * first line took: a pixel at byte B shows on line 1 at pixel (B - 2W)*8
 * of the resolution, W the words a plane a line. The sprite finds that
 * column (CLXDAT, as in t_collide), and W follows.
 *
 * The same with BPL1MOD set checks the modulo.
 *
 * The standard screens' counts are documented (lores $38..$D0 is 20,
 * hires $3C..$D4 is 40, the AGA Workbench's 64-bit hires $38..$D8 is 44);
 * a DDFSTOP in the middle of a fetch block is a measurement -- WinUAE
 * gives the block holding DDFSTOP and one more.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

#define TOP 0x2C

static uint8_t  *plane;
static uint16_t *spr, *nullspr, *list;

static uint16_t clx_frame(void)
{
    wait_frame();
    (void)rd16(CLXDAT);
    wait_frame();
    return rd16(CLXDAT);
}

static void sprite_at(unsigned x, unsigned line)
{
    spr[0] = (uint16_t)((line << 8) | ((x >> 1) & 0xFF));
    spr[1] = (uint16_t)(((line + 1) << 8) | (x & 1));
    spr[2] = 0x8000; spr[3] = 0;
    spr[4] = 0; spr[5] = 0;
}

/* The words a plane a line, or -1 if the pixel was not found. `shift` is
 * playfield pixels a lores pixel: 0 lores, 1 hires, 2 super-hires. */
static int words(uint16_t bplcon0, uint16_t fmode, uint16_t ddfs, uint16_t ddfe,
                 unsigned shift, int expect, int mod)
{
    const unsigned B = (unsigned)(2 * expect + 12 + mod);   /* the pixel's byte */
    memset(plane, 0, 4096);
    plane[2] = 0x80;
    plane[B] = 0x80;
    uint16_t *p = list;
    uint32_t a = (uint32_t)plane;
    *p++ = BPL1PT; *p++ = (uint16_t)(a >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)a;
    for (int s = 0; s < 8; s++) {
        uint32_t sa = (uint32_t)(s ? nullspr : spr);
        *p++ = (uint16_t)(SPR0PT + 4 * s);     *p++ = (uint16_t)(sa >> 16);
        *p++ = (uint16_t)(SPR0PT + 4 * s + 2); *p++ = (uint16_t)sa;
    }
    *p++ = 0xFFFF; *p++ = 0xFFFE;
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    if (mach.aga) wr16(FMODE, fmode);
    wr16(DIWSTRT, (TOP << 8) | 0x81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, ddfs);
    wr16(DDFSTOP, ddfe);
    wr16(BPLCON0, bplcon0);
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0x0024);
    wr16(BPL1MOD, (uint16_t)mod);
    wr16(BPL2MOD, (uint16_t)mod);
    wr16(CLXCON, 0x0041);
    wrptr(COP1LC, list);
    wait_frame();
    wr16(DMACON, DMAF_SETCLR | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);

    /* Where each line shows its pixel, in lores sprite positions: a pixel
     * at byte 2 (column 16) on line 0 and the one at byte B on line 1.
     * Only the difference is used, so where a mode puts its playfield
     * against the window does not enter into it. */
    int at[2] = { -1, -1 };
    for (int l = 0; l < 2; l++) {
        for (int x = 0x81 - 16; x < 0x1C1 && at[l] < 0; x += 8) {
            sprite_at((unsigned)x, (unsigned)(TOP + l));
            spr[2] = 0xFF00;
            if (!(clx_frame() & 0x0002))
                continue;
            for (int f = x; f < x + 8; f++) {
                sprite_at((unsigned)f, (unsigned)(TOP + l));
                if (clx_frame() & 0x0002) { at[l] = f; break; }
            }
        }
    }
    wr16(DMACON, DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
    wr16(BPLCON0, 0x0200);
    if (mach.aga) wr16(FMODE, 0);
    if (at[0] < 0 || at[1] < 0)
        return -1;
    wr16(BPL1MOD, 0);
    wr16(BPL2MOD, 0);
    /* line 1's pixel is at (B - 2W - mod) * 8 playfield pixels, line 0's
     * at 16 */
    long d = (long)(at[1] - at[0]) << shift;
    return (int)((((long)B - mod) * 8 - 16 - d) / 16);
}

void t_ddf(void)
{
    chip_reset();
    plane = chip_alloc(4096);
    spr = chip_alloc(16);
    nullspr = chip_alloc(16);
    list = chip_alloc(256);
    if (!list) {
        fail("ddf", "no chip RAM");
        return;
    }
    static const struct {
        const char *name; uint16_t con0, fmode, ds, de; unsigned shift; int expect, documented;
    } c[] = {
        { "lores.38.d0",      0x1200, 0, 0x38, 0xD0, 0, 20, 1 },
        { "hires.3c.d4",      0x9200, 0, 0x3C, 0xD4, 1, 40, 1 },
        { "hires.38.d8",      0x9200, 0, 0x38, 0xD8, 1, 42, 0 },
        { "lores.38.cc",      0x1200, 0, 0x38, 0xCC, 0, 20, 0 },
        { "hires.38.cc",      0x9200, 0, 0x38, 0xCC, 1, 40, 0 },
        { "hires.38.c4",      0x9200, 0, 0x38, 0xC4, 1, 38, 0 },
    };
    for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
        int w = words(c[i].con0, c[i].fmode, c[i].ds, c[i].de, c[i].shift, c[i].expect, 0);
        char nm[48];
        snprintf(nm, sizeof nm, "ddf.words.%s", c[i].name);
        if (c[i].documented)
            check(w == c[i].expect, nm, "DDF $%02x..$%02x fetches %d words a plane a line, %d expected",
                  c[i].ds, c[i].de, w, c[i].expect);
        else
            meas(nm, "DDF $%02x..$%02x fetches %d words a plane a line (WinUAE: %d)",
                 c[i].ds, c[i].de, w, c[i].expect);
    }
    /* The modulo is added at the end of each line's fetch (HRM, "Bitplane
     * modulos"), so the second line starts that many bytes further on --
     * or back, for a negative one -- and the count comes out the same. */
    static const int mods[] = { 8, -8 };
    for (unsigned i = 0; i < 2; i++) {
        int w = words(0x1200, 0, 0x38, 0xD0, 0, 20, mods[i]);
        check(w == 20, mods[i] > 0 ? "ddf.mod.plus" : "ddf.mod.minus",
              "BPL1MOD %+d: the second line starts %d bytes on, so %d words, 20 expected",
              mods[i], 40 + mods[i], w);
    }
    if (mach.aga) {
        int w = words(0x9200, 0x0003, 0x38, 0xD8, 1, 44, 0);
        check(w == 44, "ddf.words.hires.fm3.38.d8",
              "the AGA Workbench's 64-bit hires $38..$D8 fetches %d words a plane, 44 expected", w);
    }
}
