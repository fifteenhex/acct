/*
 * t_blitter.c -- the blitter's area mode against a model of it.
 *
 * Each case is a blit with pseudo-random sources, shifts, masks,
 * modulos, minterm, direction and fill, run on the chip and computed by
 * the model below; the destination is compared word for word, including
 * the words around it, which a correct blit does not touch, and BZERO.
 *
 * The model is the Hardware Reference Manual's ("Blitter Hardware"):
 *   * the first-word mask applies to A's first word of each row and the
 *     last-word mask to its last (both, for a row of one word), before
 *     the shift;
 *   * A and B are shifted by the barrel shifter, which takes the bits
 *     shifted out of the previous word -- including the last word of the
 *     row before, so a shifted blit's rows are not independent; in
 *     descending mode the shift is to the left and "previous" is the
 *     word to the right;
 *   * the minterm combines A, B and C bit by bit;
 *   * fill (descending mode only) runs right to left along each row from
 *     FCI, toggling at every set bit: inclusive fill shows the edge and
 *     what is between, exclusive only from the right-hand edge on;
 *   * BZERO is set if every D word was zero.
 *
 * The shifter's previous words are whatever the last blit left there,
 * so before each case a priming blit of one word with zero sources and
 * zero masks clears them.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

#define BUF_WORDS 512
#define ORIGIN    200            /* where a blit starts, in words */

static uint16_t *src_a, *src_b, *src_c, *dst, *zero;
static uint16_t model[BUF_WORDS];
static uint32_t seed = 0x2545F491;

static uint32_t rnd(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

struct blit {
    unsigned w, h;               /* words, rows */
    unsigned ash, bsh;
    uint8_t  lf;                 /* minterm */
    uint16_t fwm, lwm;
    int      amod, bmod, cmod, dmod;   /* bytes, even */
    int      desc, ife, efe, fci;
    int      use_a;              /* 0: A is BLTADAT */
    uint16_t adat;
};

static uint16_t minterm(uint8_t lf, uint16_t a, uint16_t b, uint16_t c)
{
    uint16_t d = 0;
    for (int k = 0; k < 8; k++)
        if (lf & (1 << k))
            d |= (k & 4 ? a : (uint16_t)~a) & (k & 2 ? b : (uint16_t)~b) &
                 (k & 1 ? c : (uint16_t)~c);
    return d;
}

/* The model: writes into model[], returns whether every D word was 0. */
static int run_model(const struct blit *p)
{
    int step = p->desc ? -1 : 1;
    int ia = ORIGIN, ib = ORIGIN, ic = ORIGIN, id = ORIGIN;
    uint16_t aold = 0, bold = 0;
    int allzero = 1;

    for (unsigned r = 0; r < p->h; r++) {
        int fc = p->fci;
        for (unsigned i = 0; i < p->w; i++) {
            uint16_t a = p->use_a ? src_a[ia] : p->adat;
            uint16_t b = src_b[ib], c = src_c[ic];
            if (i == 0) a &= p->fwm;
            if (i == p->w - 1) a &= p->lwm;
            uint16_t as, bs;
            if (!p->desc) {
                as = (uint16_t)((((uint32_t)aold << 16) | a) >> p->ash);
                bs = (uint16_t)((((uint32_t)bold << 16) | b) >> p->bsh);
            } else {
                as = (uint16_t)((((uint32_t)a << 16) | aold) >> (16 - p->ash));
                bs = (uint16_t)((((uint32_t)b << 16) | bold) >> (16 - p->bsh));
            }
            aold = a;
            bold = b;
            uint16_t d = minterm(p->lf, as, bs, c);
            if (p->desc && (p->ife || p->efe)) {
                uint16_t o = 0;
                for (int j = 0; j < 16; j++) {
                    int in = d >> j & 1;
                    if (p->efe) {
                        fc ^= in;
                        o |= (uint16_t)(fc << j);
                    } else {
                        o |= (uint16_t)((in | fc) << j);
                        fc ^= in;
                    }
                }
                d = o;
            }
            if (d)
                allzero = 0;
            model[id] = d;
            if (p->use_a) ia += step;
            ib += step; ic += step; id += step;
        }
        if (p->use_a) ia += step * (p->amod / 2);
        ib += step * (p->bmod / 2);
        ic += step * (p->cmod / 2);
        id += step * (p->dmod / 2);
    }
    return allzero;
}

static void prime(void)
{
    wait_blit();
    wr16(BLTCON0, 0x0C00);       /* A and B, no D */
    wr16(BLTCON1, 0);
    wr16(BLTAFWM, 0);
    wr16(BLTALWM, 0);
    wrptr(BLTAPT, zero);
    wrptr(BLTBPT, zero);
    wr16(BLTSIZE, (1 << 6) | 1);
    wait_blit();
}

/* Run it on the chip; returns DMACONR's BZERO. */
static int run_chip(const struct blit *p)
{
    prime();
    wr16(BLTCON0, (uint16_t)((p->ash << 12) | (p->use_a ? 0x0F00 : 0x0700) | p->lf));
    wr16(BLTCON1, (uint16_t)((p->bsh << 12) | (p->efe << 4) | (p->ife << 3) |
                             (p->fci << 2) | (p->desc << 1)));
    wr16(BLTAFWM, p->fwm);
    wr16(BLTALWM, p->lwm);
    wr16(BLTAMOD, (uint16_t)p->amod);
    wr16(BLTBMOD, (uint16_t)p->bmod);
    wr16(BLTCMOD, (uint16_t)p->cmod);
    wr16(BLTDMOD, (uint16_t)p->dmod);
    if (!p->use_a)
        wr16(BLTADAT, p->adat);
    wrptr(BLTAPT, src_a + ORIGIN);
    wrptr(BLTBPT, src_b + ORIGIN);
    wrptr(BLTCPT, src_c + ORIGIN);
    wrptr(BLTDPT, dst + ORIGIN);
    wr16(BLTSIZE, (uint16_t)((p->h << 6) | p->w));
    wait_blit();
    return !!(rd16(DMACONR) & DMAF_BZERO);
}

static void describe(char *s, unsigned n, const struct blit *p)
{
    snprintf(s, n, "%ux%u ash %u bsh %u LF $%02x masks $%04x/$%04x mods %d/%d/%d/%d%s%s%s%s",
             p->w, p->h, p->ash, p->bsh, p->lf, p->fwm, p->lwm,
             p->amod, p->bmod, p->cmod, p->dmod, p->desc ? " desc" : "",
             p->ife ? " ife" : "", p->efe ? " efe" : "",
             p->use_a ? "" : " A=BLTADAT");
}

/* One case: 0 if the chip agrees with the model. */
static int one(const char *name, const struct blit *p, int *reported)
{
    for (int i = 0; i < BUF_WORDS; i++) {
        src_a[i] = (uint16_t)rnd();
        src_b[i] = (uint16_t)rnd();
        src_c[i] = (uint16_t)rnd();
        dst[i] = model[i] = (uint16_t)(0xD00D ^ i);
    }
    int mzero = run_model(p);
    int czero = run_chip(p);
    int bad = -1;
    for (int i = 0; i < BUF_WORDS && bad < 0; i++)
        if (dst[i] != model[i])
            bad = i;
    if (bad < 0 && mzero == czero)
        return 0;
    if (!*reported) {
        char d[160];
        describe(d, sizeof d, p);
        if (bad >= 0)
            fail(name, "%s: word %+d is $%04x, $%04x expected", d, bad - ORIGIN,
                 dst[bad], model[bad]);
        else
            fail(name, "%s: BZERO %d, %d expected", d, czero, mzero);
        *reported = 1;
    }
    return 1;
}

static int rmod(void)
{
    return ((int)(rnd() % 9) - 4) * 2;    /* -8..+8 bytes */
}

static void group(const char *name, int n, int desc, int fill, int use_a)
{
    int fails = 0, reported = 0;
    for (int k = 0; k < n; k++) {
        struct blit p;
        memset(&p, 0, sizeof p);
        p.w = 1 + rnd() % 6;
        p.h = 1 + rnd() % 5;
        p.ash = rnd() % 16;
        p.bsh = rnd() % 16;
        p.lf = (uint8_t)rnd();
        p.fwm = (uint16_t)rnd();
        p.lwm = (uint16_t)rnd();
        if (rnd() % 4 == 0) { p.fwm = 0xFFFF; p.lwm = 0xFFFF; }
        p.amod = rmod(); p.bmod = rmod(); p.cmod = rmod(); p.dmod = rmod();
        p.desc = desc;
        if (fill) {
            p.ife = fill == 1;
            p.efe = fill == 2;
            p.fci = rnd() & 1;
            /* sparse edges, as a filled shape has */
            p.lf = 0xF0;
        }
        p.use_a = use_a;
        p.adat = (uint16_t)rnd();
        fails += one(name, &p, &reported);
    }
    if (!fails)
        pass(name, "%d blits agree with the model", n);
}

void t_blitter(void)
{
    chip_reset();
    src_a = chip_alloc(BUF_WORDS * 2);
    src_b = chip_alloc(BUF_WORDS * 2);
    src_c = chip_alloc(BUF_WORDS * 2);
    dst = chip_alloc(BUF_WORDS * 2);
    zero = chip_alloc(16);
    if (!zero) {
        fail("blit", "no chip RAM");
        return;
    }
    wr16(DMACON, DMAF_SETCLR | DMAF_BLITTER);

    /* the plainest blits first, so a basic fault is named as such */
    {
        int rep = 0;
        struct blit p = { .w = 4, .h = 3, .lf = 0xF0, .fwm = 0xFFFF, .lwm = 0xFFFF, .use_a = 1 };
        if (!one("blit.copy", &p, &rep))
            pass("blit.copy", "A to D, 4x3, no shift");
        rep = 0;
        p.lf = 0xCA;
        p.ash = p.bsh = 5;
        if (!one("blit.cookie", &p, &rep))
            pass("blit.cookie", "cookie-cut minterm $CA, both shifted by 5");
    }
    group("blit.asc", 96, 0, 0, 1);
    group("blit.desc", 96, 1, 0, 1);
    group("blit.adat", 32, 0, 0, 0);
    group("blit.fill.incl", 48, 1, 1, 1);
    group("blit.fill.excl", 48, 1, 2, 1);

    /* How long a blit takes is measured, not checked: the HRM gives the
     * cycles per word for each channel combination with no other DMA,
     * and the display is off here. */
    {
        wait_blit();
        wr16(BLTCON0, 0x09F0);       /* A to D */
        wr16(BLTCON1, 0);
        wr16(BLTAFWM, 0xFFFF);
        wr16(BLTALWM, 0xFFFF);
        wr16(BLTAMOD, 0);
        wr16(BLTDMOD, 0);
        wrptr(BLTAPT, src_a);
        wrptr(BLTDPT, dst);
        wait_line(20);
        uint32_t b0 = beam();
        wr16(BLTSIZE, (16 << 6) | 16);
        wait_blit();
        uint32_t b1 = beam();
        long cck = (long)(beam_v(b1) - beam_v(b0)) * 227 + (long)beam_h(b1) - (long)beam_h(b0);
        meas("blit.time.ad", "A to D, 256 words: %ld colour clocks (%ld.%02ld a word)",
             cck, cck / 256, (cck % 256) * 100 / 256);
    }
    wr16(DMACON, DMAF_BLITTER);
}
