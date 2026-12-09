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

/* ---- 4: all 256 colours, 24-bit ----
 * Eight lores planes; column c (0..255) of every line shows colour index
 * c, and colour i is R = i, G = 255 - i, B = i ^ $5A, loaded a bank of 32
 * at a time through BPLCON3 (BANK, bits 15..13), high nibbles first and
 * then the low ones with LOCT (bit 9). Columns 256..319 are colour 0,
 * which is (0, 255, $5A).
 * acct's host check compares the picture with this, pixel for pixel. */
static void palette256(uint16_t *list)
{
    uint8_t *pl[8];
    for (int p = 0; p < 8; p++) {
        pl[p] = chip_alloc(40 * 256);
        for (int x = 0; x < 256; x++)
            if (x & (1 << p))
                for (int y = 0; y < 256; y++)
                    pl[p][40 * y + x / 8] |= (uint8_t)(0x80 >> (x % 8));
    }
    uint16_t *q = list;
    for (int p = 0; p < 8; p++) {
        uint32_t a = (uint32_t)pl[p];
        *q++ = (uint16_t)(BPL1PT + 4 * p);     *q++ = (uint16_t)(a >> 16);
        *q++ = (uint16_t)(BPL1PT + 4 * p + 2); *q++ = (uint16_t)a;
    }
    *q++ = 0xFFFF; *q++ = 0xFFFE;
    for (int i = 0; i < 256; i++) {
        unsigned r = (unsigned)i, g = 255u - (unsigned)i, b = (unsigned)i ^ 0x5Au;
        uint16_t hi = (uint16_t)(((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4));
        uint16_t lo = (uint16_t)(((r & 15) << 8) | ((g & 15) << 4) | (b & 15));
        wr16(BPLCON3, (uint16_t)(((i >> 5) << 13) | 0x0C00));
        wr16(COLOR00 + 2 * (i & 31), hi);
        wr16(BPLCON3, (uint16_t)(((i >> 5) << 13) | 0x0C00 | 0x0200));
        wr16(COLOR00 + 2 * (i & 31), lo);
    }
    wr16(BPLCON3, 0x0C00);
    wr16(FMODE, 0);
    wr16(DIWSTRT, 0x2C81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, 0x0038);
    wr16(DDFSTOP, 0x00D0);
    wr16(BPLCON0, 0x0211);              /* eight planes, ECSENA */
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0x0024);
    wr16(BPLCON4, 0x0011);
    wr16(BPL1MOD, 0);
    wr16(BPL2MOD, 0);
}

/* ---- one row of pixels, repeated on every line ----
 * val[c] is lores column c's colour index; plane p gets bit p of it. The
 * modulos are -40, so every line shows the same forty bytes. */
static void one_row(uint16_t *list, int nplanes, const uint8_t *val)
{
    uint16_t *q = list;
    for (int p = 0; p < nplanes; p++) {
        uint8_t *pl = chip_alloc(40);
        for (int c = 0; c < 320; c++)
            if (val[c] & (1 << p))
                pl[c / 8] |= (uint8_t)(0x80 >> (c % 8));
        uint32_t a = (uint32_t)pl;
        *q++ = (uint16_t)(BPL1PT + 4 * p);     *q++ = (uint16_t)(a >> 16);
        *q++ = (uint16_t)(BPL1PT + 4 * p + 2); *q++ = (uint16_t)a;
    }
    *q++ = 0xFFFF; *q++ = 0xFFFE;
    if (mach.aga) {
        wr16(FMODE, 0);
        wr16(BPLCON3, 0x0C00);
        wr16(BPLCON4, 0x0011);
    }
    wr16(DIWSTRT, 0x2C81);
    wr16(DIWSTOP, 0x2CC1);
    wr16(DDFSTRT, 0x0038);
    wr16(DDFSTOP, 0x00D0);
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0x0024);
    wr16(BPL1MOD, (uint16_t)-40);
    wr16(BPL2MOD, (uint16_t)-40);
}

static uint8_t rowv[320];

/* colour k of the sixteen: (k, 15-k, k^5), four bits each */
static uint16_t c16(int k) { return (uint16_t)((k << 8) | ((15 - k) << 4) | ((k ^ 5) & 15)); }

/* ---- 5: HAM6 ----
 * Each group of four columns: set from the palette (index group & 15),
 * then modify blue, red and green, each to (column & 15). */
static void ham6(uint16_t *list)
{
    for (int c = 0; c < 320; c++) {
        int op = c & 3, d = (op == 0) ? ((c >> 2) & 15) : (c & 15);
        static const uint8_t ctl[4] = { 0, 1, 2, 3 };     /* palette, B, R, G */
        rowv[c] = (uint8_t)((ctl[op] << 4) | d);
    }
    one_row(list, 6, rowv);
    for (int k = 0; k < 16; k++) wr16(COLOR00 + 2 * k, c16(k));
    wr16(BPLCON0, 0x6A00);              /* six planes, HAM, COLOR */
}

/* ---- 6: HAM8 (AGA) ----
 * Control in planes 1-2, data in 3-8. Each group of four: set from the
 * palette (index group & 63), then modify blue, red, green to data
 * (column & 63) -- the upper six bits of the component. */
static void ham8(uint16_t *list)
{
    for (int c = 0; c < 320; c++) {
        int op = c & 3, d = (op == 0) ? ((c >> 2) & 63) : (c & 63);
        rowv[c] = (uint8_t)((d << 2) | op);
    }
    one_row(list, 8, rowv);
    for (int i = 0; i < 64; i++) {      /* colour i: (4i+1, 255-4i, 3*i) */
        unsigned r = 4u * (unsigned)i + 1u, g = 255u - 4u * (unsigned)i, b = (3u * (unsigned)i) & 255u;
        wr16(BPLCON3, (uint16_t)(((i >> 5) << 13) | 0x0C00));
        wr16(COLOR00 + 2 * (i & 31), (uint16_t)(((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4)));
        wr16(BPLCON3, (uint16_t)(((i >> 5) << 13) | 0x0E00));
        wr16(COLOR00 + 2 * (i & 31), (uint16_t)(((r & 15) << 8) | ((g & 15) << 4) | (b & 15)));
    }
    wr16(BPLCON3, 0x0C00);
    wr16(BPLCON0, 0x0A11);              /* eight planes, HAM, ECSENA */
}

/* ---- 7: EHB ----
 * Six planes, no HAM: column c shows index c & 63; 32..63 are 0..31 at
 * half brightness. */
static void ehb(uint16_t *list)
{
    for (int c = 0; c < 320; c++) rowv[c] = (uint8_t)(c & 63);
    one_row(list, 6, rowv);
    for (int k = 0; k < 32; k++)
        wr16(COLOR00 + 2 * k, (uint16_t)((((k & 15) ^ 0xA) << 8) | ((k >> 1) << 4) | (15 - (k & 15))));
    wr16(BPLCON0, 0x6200);
}

/* ---- 8: dual playfield ----
 * Four planes, DPF. Playfield 1 (planes 1, 3) is index 1 over columns
 * 32..159; playfield 2 (planes 2, 4) index 1 over 96..223. The top half
 * has playfield 1 in front, the bottom half playfield 2 (BPLCON2 PF2PRI,
 * by the copper at line $AC). On AGA, PF2OF is 4: playfield 2's colours
 * from 16, so its index 1 is colour 17; otherwise it is colour 9. */
static void dpf(uint16_t *list)
{
    for (int c = 0; c < 320; c++)
        rowv[c] = (uint8_t)(((c >= 32 && c < 160) ? 1 : 0) | ((c >= 96 && c < 224) ? 2 : 0));
    one_row(list, 4, rowv);
    uint16_t *q = list;
    while (q[0] != 0xFFFF) q += 2;
    const uint16_t l[] = { CMOVE(BPLCON2, 0x0024), CWAIT(0xAC, 0x07), CMOVE(BPLCON2, 0x0064), CEND };
    memcpy(q, l, sizeof l);
    wr16(COLOR00, 0x000);
    wr16(COLOR00 + 2, 0xF00);           /* PF1 index 1: red */
    wr16(COLOR00 + 18, 0x00F);          /* colour 9: blue */
    wr16(COLOR00 + 34, 0x0F0);          /* colour 17: green */
    if (mach.aga)
        wr16(BPLCON3, (uint16_t)(0x0C00 & ~0x1C00) | (4 << 10));   /* PF2OF 4 */
    wr16(BPLCON0, 0x4600);              /* four planes, DPF, COLOR */
}

/* ---- 9: sprites: colours, priority, attachment ----
 * One lores plane of 4-pixel stripes (colour 1 on odd quads), and the
 * eight sprites over it on lines $60..$6F. Sprites 0-5 at HSTART
 * $91 + 36n, except sprite 1 at sprite 0's + 8 (overlapping: 0 is in
 * front); DATA $F0F0, DATB $FF00 gives each 4-pixel quad indices 3, 2, 1,
 * 0. Sprites 6 and 7 attached (SPR7CTL bit 7) at $91 + 36*6: sprite 7's
 * DATA $FF00, DATB $F0F0. Colours 16..31 are distinct; BPLCON2 PF1P =
 * PF2P = 2, so sprites 0-3 are in front of the stripes and 4-7 behind. */
static void sprites(uint16_t *list)
{
    for (int c = 0; c < 320; c++) rowv[c] = (uint8_t)((c >> 2) & 1);
    one_row(list, 1, rowv);
    uint16_t *q = list;
    while (q[0] != 0xFFFF) q += 2;
    uint16_t *sp[8];
    for (int n = 0; n < 8; n++) {
        sp[n] = chip_alloc((2 + 2 * 16 + 2) * 2);
        unsigned x = 0x91 + 36 * (unsigned)(n < 6 ? n : 6) + (n == 1 ? 8u - 36u : 0u);
        unsigned vs = 0x60, ve = 0x70;
        uint16_t d0 = (n == 7) ? 0xFF00 : 0xF0F0, d1 = (n == 7) ? 0xF0F0 : 0xFF00;
        sp[n][0] = (uint16_t)((vs << 8) | (x >> 1));
        sp[n][1] = (uint16_t)((ve << 8) | (x & 1) | (n == 7 ? 0x80 : 0));
        for (int l = 0; l < 16; l++) { sp[n][2 + 2 * l] = d0; sp[n][3 + 2 * l] = d1; }
        uint32_t a = (uint32_t)sp[n];
        *q++ = (uint16_t)(SPR0PT + 4 * n);     *q++ = (uint16_t)(a >> 16);
        *q++ = (uint16_t)(SPR0PT + 4 * n + 2); *q++ = (uint16_t)a;
    }
    *q++ = 0xFFFF; *q++ = 0xFFFE;
    wr16(COLOR00, 0x000);
    wr16(COLOR00 + 2, 0x888);
    for (int k = 16; k < 32; k++)
        wr16(COLOR00 + 2 * k, (uint16_t)(((k & 15) << 8) | ((15 - (k & 15)) << 4) | ((k * 5) & 15)));
    wr16(BPLCON2, 0x0012);
    wr16(BPLCON0, 0x1200);
}

/* ---- 10: BPLAM and the sprite colour banks (AGA) ----
 * The palette-256 screen with BPLCON4's BPLAM = $A5: every playfield
 * index inside the window is XORed with it, so column c shows colour
 * (c & 255) ^ $A5 and columns 256..319 colour $A5. On lines $60..$6F,
 * sprite 0 at column 40 and sprite 1 at column 80, DATA $F0F0 DATB $FF00
 * (quads of 3, 2, 1, 0), with ESPRM 3 and OSPRM 5: the even sprite's
 * colours are $31..$33, the odd one's $51..$53 (the bank replaces the
 * 16 both sprites of a pair add on OCS). */
static void bplam(uint16_t *list)
{
    palette256(list);
    uint16_t *q = list;
    while (q[0] != 0xFFFF) q += 2;
    for (int n = 0; n < 2; n++) {
        uint16_t *sp = chip_alloc((2 + 2 * 16 + 2) * 2);
        unsigned x = 0x81 + (n ? 80 : 40);
        sp[0] = (uint16_t)((0x60 << 8) | (x >> 1));
        sp[1] = (uint16_t)((0x70 << 8) | (x & 1));
        for (int l = 0; l < 16; l++) { sp[2 + 2 * l] = 0xF0F0; sp[3 + 2 * l] = 0xFF00; }
        uint32_t a = (uint32_t)sp;
        *q++ = (uint16_t)(SPR0PT + 4 * n);     *q++ = (uint16_t)(a >> 16);
        *q++ = (uint16_t)(SPR0PT + 4 * n + 2); *q++ = (uint16_t)a;
    }
    uint16_t *nul = chip_alloc(16);
    for (int n = 2; n < 8; n++) {
        uint32_t a = (uint32_t)nul;
        *q++ = (uint16_t)(SPR0PT + 4 * n);     *q++ = (uint16_t)(a >> 16);
        *q++ = (uint16_t)(SPR0PT + 4 * n + 2); *q++ = (uint16_t)a;
    }
    *q++ = 0xFFFF; *q++ = 0xFFFE;
    wr16(BPLCON4, 0xA535);              /* BPLAM $A5, ESPRM 3, OSPRM 5 */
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
    { "palette-256",
      "a smooth band, red rising and green falling left to right, across\n"
      "    256 of the 320 columns, then green (colour 0) to the right edge",
      1, palette256 },
    { "ham6", "groups of four columns: a palette colour then three modified ones", 0, ham6 },
    { "ham8", "the same in HAM8, finer steps", 1, ham8 },
    { "ehb", "64 columns repeating: 32 colours, then the same at half brightness", 0, ehb },
    { "dpf", "red over 32..159 and green (blue on ECS) over 96..223; red in front\n"
      "    in the top half, green in front in the bottom half", 0, dpf },
    { "sprites", "eight sprites over grey stripes: the left four in front of the\n"
      "    stripes, the right ones (the last an attached pair) behind them", 0, sprites },
    { "bplam", "the palette-256 band scrambled by BPLAM $A5 (columns 256..319 one\n"
      "    colour, not green), and two sprites in banked colours on lines $60..$6F", 1, bplam },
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
