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

/* ---- line mode ----
 *
 * The model is the stepping the HRM describes and WinUAE implements
 * (blitter.cpp, the line procedures): the accumulator starts at
 * 4*dmin - 2*dmaj with SIGN set if that is negative; at each pixel the
 * word at C's address, with A's one pixel at the current x, is written to
 * D through the minterm; then the major axis steps, and the minor axis
 * steps only if SIGN was clear, the accumulator adding AMOD (4*dmin -
 * 4*dmaj) when SIGN was clear and BMOD (4*dmin) when it was set; SIGN is
 * recomputed from the new accumulator. SUD set means x is the major axis;
 * AUL is the major direction (1 left or up), SUL the minor one. With SING
 * only the first pixel on each line is drawn. dmaj + 1 pixels. */
#define LROW 16                         /* bytes a row: 128 pixels */
#define LROWS 64

struct line { int x0, y0, x1, y1, sing, xor_; };

static void line_model(uint16_t *m, const struct line *l)
{
    int dx = l->x1 - l->x0, dy = l->y1 - l->y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int xmaj = adx >= ady;
    int dmaj = xmaj ? adx : ady, dmin = xmaj ? ady : adx;
    int acc = 4 * dmin - 2 * dmaj, sign = acc < 0;
    int x = l->x0, y = l->y0, onedot = 0;
    for (int i = 0; i <= dmaj; i++) {
        if (!l->sing || !onedot) {
            uint16_t *w = &m[y * (LROW / 2) + x / 16];
            uint16_t a = (uint16_t)(0x8000 >> (x & 15));
            *w = l->xor_ ? (uint16_t)(*w ^ a) : (uint16_t)(*w | a);
        }
        onedot = 1;
        int ystep = 0;
        if (xmaj) {
            x += dx < 0 ? -1 : 1;
            if (!sign) { ystep = dy < 0 ? -1 : 1; }
        } else {
            ystep = dy < 0 ? -1 : 1;
            if (!sign) x += dx < 0 ? -1 : 1;
        }
        if (ystep) { y += ystep; onedot = 0; }
        acc += sign ? 4 * dmin : 4 * dmin - 4 * dmaj;
        acc = (int16_t)acc;
        sign = acc < 0;
    }
}

static void line_chip(uint16_t *buf, const struct line *l)
{
    int dx = l->x1 - l->x0, dy = l->y1 - l->y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int xmaj = adx >= ady;
    int dmaj = xmaj ? adx : ady, dmin = xmaj ? ady : adx;
    int acc = 4 * dmin - 2 * dmaj;
    int sud = xmaj, aul = xmaj ? dx < 0 : dy < 0, sul = xmaj ? dy < 0 : dx < 0;
    uint16_t *start = &buf[l->y0 * (LROW / 2) + l->x0 / 16];
    wait_blit();
    wr16(BLTCON0, (uint16_t)(((l->x0 & 15) << 12) | 0x0B00 | (l->xor_ ? 0x4A : 0xCA)));
    wr16(BLTCON1, (uint16_t)(((acc < 0) << 6) | (sud << 4) | (sul << 3) | (aul << 2) |
                             (l->sing << 1) | 1));
    wr16(BLTADAT, 0x8000);
    wr16(BLTBDAT, 0xFFFF);
    wr16(BLTAFWM, 0xFFFF);
    wr16(BLTALWM, 0xFFFF);
    wr16(BLTAPT + 2, (uint16_t)acc);
    wr16(BLTAPT, 0);
    wr16(BLTAMOD, (uint16_t)(4 * dmin - 4 * dmaj));
    wr16(BLTBMOD, (uint16_t)(4 * dmin));
    wr16(BLTCMOD, LROW);
    wr16(BLTDMOD, LROW);
    wrptr(BLTCPT, start);
    wrptr(BLTDPT, start);
    wr16(BLTSIZE, (uint16_t)(((dmaj + 1) << 6) | 2));
    wait_blit();
}

static void t_lines(uint16_t *buf, uint16_t *mdl)
{
    const char *name[4] = { "blit.line", "blit.line.sing", "blit.line.xor", "blit.line.xor.sing" };
    for (int kind = 0; kind < 4; kind++) {
        int fails = 0;
        char first[120] = "";
        for (int k = 0; k < 64; k++) {
            struct line l;
            l.x0 = 8 + (int)(rnd() % 112); l.y0 = 4 + (int)(rnd() % 56);
            l.x1 = 8 + (int)(rnd() % 112); l.y1 = 4 + (int)(rnd() % 56);
            if (k < 8) {                /* the eight octants, and flat and steep */
                l.x0 = 64; l.y0 = 32;
                l.x1 = 64 + ((k & 1) ? -1 : 1) * ((k & 2) ? 30 : 10);
                l.y1 = 32 + ((k & 4) ? -1 : 1) * ((k & 2) ? 10 : 30);
            }
            l.sing = kind & 1;
            l.xor_ = kind >> 1;
            for (int i = 0; i < LROWS * LROW / 2; i++)
                buf[i] = mdl[i] = (uint16_t)(rnd() & rnd() & rnd());
            line_model(mdl, &l);
            line_chip(buf, &l);
            int bad = -1;
            for (int i = 0; i < LROWS * LROW / 2 && bad < 0; i++)
                if (buf[i] != mdl[i]) bad = i;
            if (bad >= 0 && !fails++)
                snprintf(first, sizeof first, "(%d,%d)-(%d,%d): row %d word %d is $%04x, $%04x expected",
                         l.x0, l.y0, l.x1, l.y1, bad / (LROW / 2), bad % (LROW / 2), buf[bad], mdl[bad]);
        }
        if (fails)
            fail(name[kind], "%d of 64 lines differ from the model; first %s", fails, first);
        else
            pass(name[kind], "64 lines, every octant, agree with the model");
    }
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
    /* ECS: BLTSIZV then BLTSIZH starts a blit up to 32768 lines and 2048
     * words; BLTSIZE cannot say 100 words. A to D, 100 words x 2 rows. */
    if (mach.ecs_agnus) {
        int rep = 0, bad = -1;
        struct blit p = { .w = 100, .h = 2, .lf = 0xF0, .fwm = 0xFFFF, .lwm = 0xFFFF, .use_a = 1 };
        for (int i = 0; i < BUF_WORDS; i++) {
            src_a[i] = (uint16_t)rnd();
            dst[i] = model[i] = (uint16_t)(0xD00D ^ i);
        }
        (void)run_model(&p);
        prime();
        wr16(BLTCON0, 0x09F0); wr16(BLTCON1, 0);
        wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
        wr16(BLTAMOD, 0); wr16(BLTDMOD, 0);
        wrptr(BLTAPT, src_a + ORIGIN);
        wrptr(BLTDPT, dst + ORIGIN);
        wr16(BLTSIZV, 2);
        wr16(BLTSIZH, 100);
        wait_blit();
        for (int i = 0; i < BUF_WORDS && bad < 0; i++)
            if (dst[i] != model[i]) bad = i;
        (void)rep;
        check(bad < 0, "blit.ecs.bigsize", "BLTSIZV/BLTSIZH, 100 words x 2: %s",
              bad < 0 ? "agrees with the model" : "differs");
    }
    /* ECS BLTCON0L writes the minterm alone: BLTCON0 set up as A to D
     * with A shifted by 4, then BLTCON0L $0F -- NOT A -- leaves the
     * channels and the shift as they were. */
    if (mach.ecs_agnus) {
        struct blit p = { .w = 4, .h = 2, .ash = 4, .lf = 0x0F, .fwm = 0xFFFF, .lwm = 0xFFFF, .use_a = 1 };
        for (int i = 0; i < BUF_WORDS; i++) {
            src_a[i] = (uint16_t)rnd();
            dst[i] = model[i] = (uint16_t)(0xBEEF ^ i);
        }
        (void)run_model(&p);
        prime();
        wr16(BLTCON0, (uint16_t)((4 << 12) | 0x09F0));
        wr16(BLTCON0L, 0x000F);
        wr16(BLTCON1, 0);
        wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
        wr16(BLTAMOD, 0); wr16(BLTDMOD, 0);
        wrptr(BLTAPT, src_a + ORIGIN);
        wrptr(BLTDPT, dst + ORIGIN);
        wr16(BLTSIZE, (2 << 6) | 4);
        wait_blit();
        int bad = -1;
        for (int i = 0; i < BUF_WORDS && bad < 0; i++)
            if (dst[i] != model[i]) bad = i;
        check(bad < 0, "blit.ecs.bltcon0l",
              "BLTCON0L $0F after BLTCON0 $49F0: %s", bad < 0 ? "NOT A, shifted by 4, as the model"
              : "differs from the model");
    }
    /* BBUSY from the first read: software that polls DMACONR straight
     * after BLTSIZE (WaitBlit's dummy read is for the A1000 only) must see
     * the blitter busy, or a fast CPU writes the next blit's registers
     * over this one. A blit of 64 x 64 words, then DMACONR read at once,
     * twice. */
    {
        prime();
        wr16(BLTCON0, 0x09F0); wr16(BLTCON1, 0);
        wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
        wr16(BLTAMOD, 0); wr16(BLTDMOD, 0);
        wrptr(BLTAPT, src_a);
        wrptr(BLTDPT, dst);
        wr16(BLTSIZE, (uint16_t)((8 << 6) | 32));
        uint16_t r1 = rd16(DMACONR), r2 = rd16(DMACONR);
        wait_blit();
        check((r1 & DMAF_BBUSY) && (r2 & DMAF_BBUSY), "blit.bbusy.first",
              "DMACONR straight after BLTSIZE: BBUSY %s, then %s; set both times expected",
              (r1 & DMAF_BBUSY) ? "set" : "clear", (r2 & DMAF_BBUSY) ? "set" : "clear");
    }
    /* THE PIPELINE: the blitter reads A(n+1) before it writes D(n) (HRM,
     * "Pipeline Register": A0 - A1 D0 A2 D1 ...). So an ascending blit
     * whose D runs one word ahead of its A -- data moved right by a word
     * in place, shifted or not -- reads every source word before it is
     * overwritten. A blitter that wrote D(n) first would copy its own
     * output: one word repeated down the buffer. */
    {
        static const unsigned shifts[] = { 0, 4 };
        for (unsigned k = 0; k < 2; k++) {
            unsigned ash = shifts[k];
            const unsigned n = 64;
            for (int i = 0; i < BUF_WORDS; i++)
                src_a[i] = model[i] = (uint16_t)rnd();
            uint16_t prev = 0;
            for (unsigned i = 0; i < n; i++) {
                uint16_t a = src_a[ORIGIN + i];
                model[ORIGIN + 1 + i] = (uint16_t)((((uint32_t)prev << 16) | a) >> ash);
                prev = a;
            }
            prime();
            wr16(BLTCON0, (uint16_t)((ash << 12) | 0x09F0));
            wr16(BLTCON1, 0);
            wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
            wr16(BLTAMOD, 0); wr16(BLTDMOD, 0);
            wrptr(BLTAPT, src_a + ORIGIN);
            wrptr(BLTDPT, src_a + ORIGIN + 1);
            wr16(BLTSIZE, (uint16_t)((4 << 6) | 16));
            wait_blit();
            int bad = -1;
            for (int i = 0; i < BUF_WORDS && bad < 0; i++)
                if (src_a[i] != model[i]) bad = i;
            const char *nm = ash ? "blit.inplace.shift" : "blit.inplace";
            if (bad < 0)
                pass(nm, "A to D one word ahead in the same buffer, 16x4, shift %u: agrees with the model",
                     ash);
            else
                fail(nm, "A to D one word ahead in the same buffer, 16x4, shift %u: word %d is $%04x, "
                     "$%04x expected", ash, bad - ORIGIN, src_a[bad], model[bad]);
        }
    }
    group("blit.asc", 96, 0, 0, 1);
    group("blit.desc", 96, 1, 0, 1);
    group("blit.adat", 32, 0, 0, 0);
    group("blit.fill.incl", 48, 1, 1, 1);
    group("blit.fill.excl", 48, 1, 2, 1);
    {
        uint16_t *lb = chip_alloc(LROWS * LROW);
        static uint16_t lm[LROWS * LROW / 2];
        if (lb)
            t_lines(lb, lm);
    }

    /* How long a blit takes is measured, not checked: the HRM's table of
     * cycles per word for each channel combination is for a machine with
     * no other DMA, which this is (the display is off), and a real
     * machine's figures are the reference. 256 words each. */
    {
        static const struct { const char *name; uint16_t con0, con1; } t[] = {
            { "d",    0x01F0, 0x0000 },     /* D only, A from BLTADAT */
            { "ad",   0x09F0, 0x0000 },     /* A to D */
            { "acd",  0x0BCA, 0x0000 },     /* A, C to D */
            { "abcd", 0x0FCA, 0x0000 },     /* all four */
            { "bcd",  0x07CA, 0x0000 },
            { "fill", 0x09F0, 0x000A },     /* A to D, descending, inclusive fill */
        };
        for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
            wait_blit();
            wr16(BLTCON0, t[i].con0);
            wr16(BLTCON1, t[i].con1);
            wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
            wr16(BLTAMOD, 0); wr16(BLTBMOD, 0); wr16(BLTCMOD, 0); wr16(BLTDMOD, 0);
            wr16(BLTADAT, 0x1234);
            uint16_t *top = (t[i].con1 & 2) ? src_a + 255 : src_a;
            wrptr(BLTAPT, top);
            wrptr(BLTBPT, (t[i].con1 & 2) ? src_b + 255 : src_b);
            wrptr(BLTCPT, (t[i].con1 & 2) ? src_c + 255 : src_c);
            wrptr(BLTDPT, (t[i].con1 & 2) ? dst + 255 : dst);
            wait_line(20);
            uint32_t b0 = beam();
            wr16(BLTSIZE, (16 << 6) | 16);
            wait_blit();
            uint32_t b1 = beam();
            long cck = LINES_CCK(beam_v(b1) - beam_v(b0)) + (long)beam_h(b1) - (long)beam_h(b0);
            char nm[32];
            snprintf(nm, sizeof nm, "blit.time.%s", t[i].name);
            meas(nm, "BLTCON0 $%04x%s, 256 words: %ld colour clocks (%ld.%02ld a word)",
                 t[i].con0, (t[i].con1 & 8) ? " fill" : "", cck, cck / 256, (cck % 256) * 100 / 256);
        }
    }
    /* The same A-to-D blit with a display fetching, inside the window:
     * the bitplanes take their slots first and the blitter gets what is
     * left (HRM, "DMA time slot allocation"). Six lores planes leave it
     * two slots in eight; four hires planes none during the fetch. */
    {
        static const struct { const char *name; uint16_t con0, ddfs, ddfe; } d[] = {
            { "ad.lores6", 0x6200, 0x38, 0xD0 },
            { "ad.hires4", 0xC200, 0x3C, 0xD4 },
        };
        for (unsigned i = 0; i < 2; i++) {
            for (int pl = 0; pl < 6; pl++)
                wrptr(BPL1PT + 4 * pl, src_c);
            wr16(BPL1MOD, (uint16_t)-80); wr16(BPL2MOD, (uint16_t)-80);
            wr16(DIWSTRT, 0x2C81); wr16(DIWSTOP, 0x2CC1);
            wr16(DDFSTRT, d[i].ddfs); wr16(DDFSTOP, d[i].ddfe);
            if (mach.aga) wr16(FMODE, 0);
            wr16(BPLCON0, d[i].con0);
            wr16(DMACON, DMAF_SETCLR | DMAF_RASTER);
            wait_blit();
            wr16(BLTCON0, 0x09F0); wr16(BLTCON1, 0);
            wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
            wr16(BLTAMOD, 0); wr16(BLTDMOD, 0);
            wrptr(BLTAPT, src_a);
            wrptr(BLTDPT, dst);
            wait_line(100);
            uint32_t b0 = beam();
            wr16(BLTSIZE, (16 << 6) | 16);
            wait_blit();
            uint32_t b1 = beam();
            wr16(DMACON, DMAF_RASTER);
            wr16(BPLCON0, 0x0200);
            wr16(BPL1MOD, 0); wr16(BPL2MOD, 0);
            long cck = LINES_CCK(beam_v(b1) - beam_v(b0)) + (long)beam_h(b1) - (long)beam_h(b0);
            char nm[32];
            snprintf(nm, sizeof nm, "blit.time.%s", d[i].name);
            meas(nm, "A to D, 256 words, with %s fetching: %ld colour clocks (%ld.%02ld a word)",
                 i ? "four hires planes" : "six lores planes", cck, cck / 256, (cck % 256) * 100 / 256);
        }
    }
    /* BLTPRI ("blitter nasty", DMACON bit 10): with it set the blitter
     * takes every slot it can use and the CPU waits; clear, the CPU gets
     * a slot after the blitter has kept it waiting for three. Measured as
     * the DMACONR polls a line the CPU manages while a long all-channel
     * blit runs, without and with it. */
    {
        long got[2];
        for (int k = 0; k < 2; k++) {
            wait_blit();
            wr16(DMACON, (uint16_t)(k ? (DMAF_SETCLR | DMAF_BLITHOG) : DMAF_BLITHOG));
            wr16(BLTCON0, 0x0FCA); wr16(BLTCON1, 0);
            wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
            wr16(BLTAMOD, 0); wr16(BLTBMOD, 0); wr16(BLTCMOD, 0); wr16(BLTDMOD, 0);
            wrptr(BLTAPT, src_a); wrptr(BLTBPT, src_b); wrptr(BLTCPT, src_c); wrptr(BLTDPT, dst);
            wait_line(30);
            wr16(BLTSIZE, (uint16_t)((64 << 6) | 16));    /* 1024 words, about 20 lines */
            uint32_t t0 = beam();
            long n = 0;
            while ((rd16(DMACONR) & DMAF_BBUSY) && n < POLL_LIMIT)
                n++;
            uint32_t t1 = beam();
            long cc = LINES_CCK(beam_v(t1) - beam_v(t0)) + (long)beam_h(t1) - (long)beam_h(t0);
            got[k] = cc > 0 ? LINES_CCK(n) / cc : -1;      /* polls a line */
            wait_blit();
        }
        wr16(DMACON, DMAF_BLITHOG);
        meas("blit.nasty", "CPU DMACONR polls a line during an ABCD blit: %ld without BLTPRI, %ld with",
             got[0], got[1]);
    }
    wr16(DMACON, DMAF_BLITTER);
}
