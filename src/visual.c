/*
 * visual.c -- screens for what no register reads back.
 *
 * Each screen is described on the console before the screens start, with
 * what it should look like; the left mouse button moves to the next one,
 * the right ends them.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

#define PLANE_BYTES (64 * 300)

struct screen {
    const char *name;
    const char *expect;
    int aga_only;
    void (*setup)(uint16_t *list);
};

/* ---- 1: a load between two pixel strobes ------------------------------------
 *
 * Eight planes, dual playfield, lores, FMODE 1, DDFSTRT $28 -- Oscar's
 * title. Both playfields solid; the top half has playfield 1 in front
 * and no scroll, the bottom half playfield 2 in front scrolled by 21
 * pixels. A chip that loads its shifters between pixel strobes and shows
 * the empty shifter meanwhile draws a thin line every 32 pixels.
 */
static void oscar(uint16_t *list)
{
    uint8_t *one = chip_alloc(PLANE_BYTES);
    uint8_t *none = chip_alloc(PLANE_BYTES);
    memset(one, 0xFF, PLANE_BYTES);
    uint16_t *p = list;
    for (int pl = 0; pl < 8; pl++) {
        uint32_t a = (uint32_t)(pl < 2 ? one : none);
        *p++ = (uint16_t)(BPL1PT + 4 * pl);     *p++ = (uint16_t)(a >> 16);
        *p++ = (uint16_t)(BPL1PT + 4 * pl + 2); *p++ = (uint16_t)a;
    }
    const uint16_t l[] = {
        CMOVE(BPLCON1, 0x0000), CMOVE(BPLCON2, 0x0024),
        CWAIT(0xAC, 0x07),
        CMOVE(BPLCON1, 0x4050), CMOVE(BPLCON2, 0x0064),
        CEND };
    memcpy(p, l, sizeof l);
    wr16(FMODE, 0x0001);
    wr16(DIWSTRT, 0x2C81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, 0x0028);
    wr16(DDFSTOP, 0x00C0);
    wr16(BPLCON0, 0x0611);           /* DPF, 8 planes, ECSENA */
    wr16(BPLCON3, 0x0C00);           /* playfield 2 from colour 8 */
    wr16(BPL1MOD, 0);
    wr16(BPL2MOD, 0);
    wr16(COLOR00, 0x000);
    wr16(COLOR00 + 2 * 1, 0xFF0);    /* playfield 1: yellow */
    wr16(COLOR00 + 2 * 9, 0x00F);    /* playfield 2: blue */
}

/* ---- 2: a sprite over a playfield column -----------------------------------
 *
 * Lores, one plane, DDFSTRT $38 and window $81: column 100 of the
 * playfield is set on every line, and sprite 0, one pixel wide, is at
 * HSTART $81 + 100 over it. Where the HRM's standard display puts both,
 * the red sprite covers the white column exactly.
 */
static void sprite_column(uint16_t *list)
{
    const int lines = 200, col = 100;
    uint8_t *pl = chip_alloc(40 * 256);
    uint16_t *spr = chip_alloc((4 + 2 * lines) * 2);
    uint16_t *nul = chip_alloc(8);
    for (int y = 0; y < 256; y++)
        pl[40 * y + col / 8] = (uint8_t)(0x80 >> (col % 8));
    unsigned x = 0x81 + col, vs = 0x40, ve = vs + lines;
    spr[0] = (uint16_t)((vs << 8) | (x >> 1));
    spr[1] = (uint16_t)(((ve & 0xFF) << 8) | ((ve >> 8) << 1) | (x & 1));
    for (int i = 0; i < lines; i++) {
        spr[2 + 2 * i] = 0x8000;
        spr[3 + 2 * i] = 0;
    }
    uint16_t *p = list;
    uint32_t a = (uint32_t)pl;
    *p++ = BPL1PT; *p++ = (uint16_t)(a >> 16); *p++ = BPL1PT + 2; *p++ = (uint16_t)a;
    for (int sn = 0; sn < 8; sn++) {
        uint32_t sa = (uint32_t)(sn ? nul : spr);
        *p++ = (uint16_t)(SPR0PT + 4 * sn);     *p++ = (uint16_t)(sa >> 16);
        *p++ = (uint16_t)(SPR0PT + 4 * sn + 2); *p++ = (uint16_t)sa;
    }
    *p++ = 0xFFFF; *p++ = 0xFFFE;
    if (mach.aga)
        wr16(FMODE, 0);
    wr16(DIWSTRT, 0x2C81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, 0x0038);
    wr16(DDFSTOP, 0x00D0);
    wr16(BPLCON0, 0x1200);
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0x0024);           /* sprites in front */
    wr16(BPL1MOD, 0);
    wr16(COLOR00, 0x000);
    wr16(COLOR00 + 2, 0xFFF);        /* the column: white */
    wr16(COLOR00 + 34, 0xF00);       /* sprite 0: red */
}

/* ---- 3: the same in hires ----
 * Hires, one plane, DDFSTRT $3C: playfield column 200 (hires pixels) and
 * a sprite at HSTART $81 + 100 (lores) -- the same place on the screen.
 */
static void sprite_column_hires(uint16_t *list)
{
    sprite_column(list);
    uint8_t *pl = chip_alloc(80 * 256);
    for (int y = 0; y < 256; y++)
        pl[80 * y + 200 / 8] = (uint8_t)(0x80 >> (200 % 8));
    uint32_t a = (uint32_t)pl;
    list[1] = (uint16_t)(a >> 16);
    list[3] = (uint16_t)a;
    wr16(DDFSTRT, 0x003C);
    wr16(DDFSTOP, 0x00D4);
    wr16(BPLCON0, 0x9200);
}

static const struct screen screens[] = {
    { "fetch-boundary",
      "top half solid yellow, bottom half solid blue, NO thin black or blue\n"
      "    vertical lines (a line every 32 pixels is a shifter that runs\n"
      "    empty before a late load: amigachips ee45a6e)",
      1, oscar },
    { "sprite-column",
      "one red vertical line on black with NO white beside it: sprite 0 at\n"
      "    HSTART $81+100 exactly covers playfield column 100 (lores, DDFSTRT $38)",
      0, sprite_column },
    { "sprite-column-hires",
      "the same in hires (DDFSTRT $3C, column 200 of 640): the red line covers\n"
      "    the white one",
      0, sprite_column_hires },
};
#define NSCREENS (int)(sizeof screens / sizeof screens[0])

void visual_list(void)
{
    for (int i = 0; i < NSCREENS; i++) {
        if (screens[i].aga_only && !mach.aga)
            continue;
        printf("  %d. %s: %s\n", i + 1, screens[i].name, screens[i].expect);
    }
}

static void wait_release(void)
{
    while (lmb() || rmb())
        ;
    for (int i = 0; i < 3; i++)
        wait_frame();
}

void visual_run(void)
{
    wait_release();
    for (int i = 0; i < NSCREENS; i++) {
        if (screens[i].aga_only && !mach.aga)
            continue;
        chip_reset();
        uint16_t *list = chip_alloc(512);
        if (!list)
            return;
        wr16(DMACON, DMAF_ALL);
        screens[i].setup(list);
        wrptr(COP1LC, list);
        wait_frame();
        wr16(DMACON, DMAF_SETCLR | DMAF_COPPER | DMAF_RASTER | DMAF_SPRITE);
        while (!lmb() && !rmb())
            ;
        int stop = rmb();
        wr16(DMACON, DMAF_ALL);
        wr16(BPLCON0, 0x0200);
        if (mach.aga)
            wr16(FMODE, 0);
        wait_release();
        if (stop)
            break;
    }
}
