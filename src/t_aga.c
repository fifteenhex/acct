/*
 * t_aga.c -- Lisa's colour table, read back.
 *
 * On AGA the 256 colours are 24 bits each, written twelve bits at a
 * time: BPLCON3's BANK (bits 15..13) picks which 32 the COLORxx
 * registers reach, and LOCT (bit 9) whether a write goes to the low
 * nibbles of each component or to both (a write with LOCT clear sets the
 * low nibbles equal to the high ones, so twelve-bit software gets the
 * colour it asked for). BPLCON2's RDRAM (bit 8) turns COLORxx reads on
 * -- the high or low nibbles, by LOCT -- and turns writes off (AGA
 * documentation; WinUAE's COLOR_READ/COLOR_WRITE).
 */
#include "acct.h"

#define LOCT  0x0200
#define RDRAM 0x0100

static uint16_t rd_colour(unsigned bank, unsigned n, int low)
{
    wr16(BPLCON3, (uint16_t)((bank << 13) | 0x0C00 | (low ? LOCT : 0)));
    return rd16(COLOR00 + 2 * n) & 0x0FFF;
}

void t_aga(void)
{
    if (!mach.aga)
        return;
    static const struct { unsigned bank, n; uint16_t hi, lo; } c[] = {
        { 0, 1, 0x123, 0x456 }, { 7, 31, 0xA5C, 0x3E1 }, { 3, 17, 0xFED, 0x012 } };
    int ok_hi = 1, ok_lo = 1, ok_both = 1, ok_nowrite = 1;
    uint16_t got[4] = { 0, 0, 0, 0 };
    for (unsigned i = 0; i < 3; i++) {
        wr16(BPLCON2, 0x0024);
        /* high nibbles (and low = high), read back as both */
        wr16(BPLCON3, (uint16_t)((c[i].bank << 13) | 0x0C00));
        wr16(COLOR00 + 2 * c[i].n, c[i].hi);
        wr16(BPLCON2, 0x0024 | RDRAM);
        uint16_t lo0 = rd_colour(c[i].bank, c[i].n, 1);
        ok_both &= lo0 == c[i].hi;
        wr16(BPLCON2, 0x0024);
        /* then the low nibbles alone */
        wr16(BPLCON3, (uint16_t)((c[i].bank << 13) | 0x0C00 | LOCT));
        wr16(COLOR00 + 2 * c[i].n, c[i].lo);
        wr16(BPLCON2, 0x0024 | RDRAM);
        uint16_t h = rd_colour(c[i].bank, c[i].n, 0), l = rd_colour(c[i].bank, c[i].n, 1);
        ok_hi &= h == c[i].hi;
        ok_lo &= l == c[i].lo;
        /* a write with RDRAM set changes nothing */
        wr16(BPLCON3, (uint16_t)((c[i].bank << 13) | 0x0C00));
        wr16(COLOR00 + 2 * c[i].n, (uint16_t)(c[i].hi ^ 0x0FFF));
        uint16_t after = rd_colour(c[i].bank, c[i].n, 0);
        ok_nowrite &= after == c[i].hi;
        if (i == 1) { got[0] = h; got[1] = l; got[2] = lo0; got[3] = after; }
    }
    wr16(BPLCON2, 0x0024);
    wr16(BPLCON3, 0x0C00);
    check(ok_hi && ok_lo, "aga.colour.read",
          "COLORxx read with RDRAM: high and low nibbles as written in banks 0, 3, 7 "
          "(bank 7 colour 31: $%03x/$%03x, $A5C/$3E1 expected)", got[0], got[1]);
    check(ok_both, "aga.colour.loct",
          "a write with LOCT clear sets the low nibbles too (bank 7: low $%03x, $A5C expected)", got[2]);
    check(ok_nowrite, "aga.colour.rdram.nowrite",
          "a write with RDRAM set leaves the colour alone (bank 7: $%03x, $A5C expected)", got[3]);
}
