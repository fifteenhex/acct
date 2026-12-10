/*
 * t_irq.c -- Paula's interrupt controller, with the 68k taking the
 * interrupts.
 *
 * The level each INTREQ bit interrupts at is the HRM's (appendix A,
 * INTENA/INTREQ): TBE, DSKBLK, SOFT at 1; PORTS at 2; COPER, VERTB, BLIT
 * at 3; the audio channels at 4; RBF, DSKSYN at 5; EXTER at 6. A request
 * reaches the CPU only with its INTENA bit and the master bit INTEN both
 * set; when several are pending the highest level is taken first.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"
#include "irq.h"

static const uint8_t level_of[14] = { 1, 1, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6 };

static void settle(void)
{
    for (volatile int i = 0; i < 2000; i++)
        ;
}

/* The CIA timer for the interrupt tests: one that is stopped, so no one
 * is using it. Returns 1 for timer A, 2 for B, 0 for neither. */
static int free_timer(unsigned long cia)
{
    if (!(cia_rd(cia, CIA_CRA) & 1)) return 1;
    if (!(cia_rd(cia, CIA_CRB) & 1)) return 2;
    return 0;
}

static void cia_periodic(unsigned long cia, int level, uint16_t intbit, const char *name)
{
    int t = free_timer(cia);
    if (!t) {
        info(name, "both timers running, so left alone");
        return;
    }
    const long n = 3547;                /* 17735 colour clocks, 78 lines */
    unsigned cr = t == 1 ? CIA_CRA : CIA_CRB;
    unsigned lo = t == 1 ? CIA_TALO : CIA_TBLO, hi = t == 1 ? CIA_TAHI : CIA_TBHI;
    uint8_t mask = (uint8_t)(t == 1 ? 0x01 : 0x02);

    cia_wr(cia, cr, 0x00);              /* stopped, continuous */
    cia_wr(cia, lo, (uint8_t)(n & 0xFF));
    cia_wr(cia, hi, (uint8_t)(n >> 8));
    (void)cia_rd(cia, CIA_ICR);         /* clear what is pending */
    cia_wr(cia, CIA_ICR, 0x80 | mask);  /* enable this timer's interrupt */
    wr16(INTREQ, intbit);
    irq_reset();
    wr16(INTENA, INTF_SETCLR | INTF_INTEN | intbit);
    wait_line(20);
    cia_wr(cia, cr, 0x11);              /* force load, start */
    for (int i = 0; i < 7; i++)
        wait_frame();
    cia_wr(cia, cr, 0x00);
    wr16(INTENA, 0x7FFF);
    /* the mask is left as it was found, as far as this knows: on */

    /* only the events that carry this timer's ICR bit: the OS may have
     * other interrupts of the same CIA enabled (the keyboard's, on A) */
    unsigned nev = 0, lvl_ok = 1;
    uint32_t first = 0, last = 0;
    long minp = 1L << 30, maxp = 0;
    uint32_t prev = 0;
    for (unsigned i = 0; i < irq_n; i++) {
        if (!(irq_ev[i].icr & mask))
            continue;
        lvl_ok &= irq_ev[i].level == level;
        if (nev) {
            long va = beam_v(prev), vb = beam_v(irq_ev[i].beam);
            if (vb < va) vb += mach.frame;
            long p = LINES_CCK(vb - va) + (long)beam_h(irq_ev[i].beam) - (long)beam_h(prev);
            if (p < minp) minp = p;
            if (p > maxp) maxp = p;
            last += (uint32_t)p;
        }
        prev = irq_ev[i].beam;
        nev++;
    }
    (void)first;
    char nm[48];
    snprintf(nm, sizeof nm, "%s.level", name);
    check(nev > 2 && lvl_ok, nm, "%u of the timer's interrupts, all at level %d: %s",
          nev, level, lvl_ok ? "yes" : "no");
    /* the AVERAGE says whether the timer counts right; one interval can
     * be long by however late the 68k took that interrupt */
    long avg = nev > 1 ? (long)last / (long)(nev - 1) : 0;
    snprintf(nm, sizeof nm, "%s.period", name);
    /* an 8520 timer loaded with N counts N + 1 E clocks: down to 0, then
     * the reload */
    check(nev > 2 && avg >= 5 * (n + 1) - 3 && avg <= 5 * (n + 1) + 3, nm,
          "%u intervals averaging %ld colour clocks, %ld expected", nev ? nev - 1 : 0, avg,
          5 * (n + 1));
    snprintf(nm, sizeof nm, "%s.jitter", name);
    meas(nm, "intervals %ld..%ld colour clocks: how late the 68k takes it varies by %ld",
         nev > 1 ? minp : 0, maxp, nev > 1 ? maxp - minp : 0);
}

void t_irq(void)
{
    irq_install();

    /* ---- the registers ---- */
    wait_line(100);
    int rq_ok = 1, en_ok = 1;
    unsigned bad_rq = 0, bad_en = 0;
    for (int b = 0; b < 14; b++) {
        if (b == 3 || b == 5 || b == 13)
            continue;       /* PORTS and EXTER follow the CIAs' lines, VERTB the beam */
        uint16_t m = (uint16_t)(1u << b);
        wr16(INTREQ, INTF_SETCLR | m);
        int set = (rd16(INTREQR) & m) != 0;
        wr16(INTREQ, m);
        int clr = (rd16(INTREQR) & m) == 0;
        if (!set || !clr) { rq_ok = 0; bad_rq |= m; }
    }
    for (int b = 0; b < 15; b++) {
        uint16_t m = (uint16_t)(1u << b);
        wr16(INTENA, INTF_SETCLR | m);
        int set = (rd16(INTENAR) & m) != 0;
        wr16(INTENA, m);
        int clr = (rd16(INTENAR) & m) == 0;
        if (!set || !clr) { en_ok = 0; bad_en |= m; }
    }
    check(rq_ok, "irq.intreq", "every INTREQ bit sets and clears (wrong: $%04x)", bad_rq);
    check(en_ok, "irq.intena", "every INTENA bit sets and clears (wrong: $%04x)", bad_en);

    /* ---- each request at its level ---- */
    char wrong[160] = "";
    int lv_ok = 1;
    for (int b = 0; b < 14; b++) {
        uint16_t m = (uint16_t)(1u << b);
        wait_line(150);
        irq_reset();
        wr16(INTREQ, m);
        wr16(INTENA, INTF_SETCLR | INTF_INTEN | m);
        wr16(INTREQ, INTF_SETCLR | m);
        settle();
        wr16(INTENA, 0x7FFF);
        int got = 0;
        for (unsigned i = 0; i < irq_n; i++)
            if (irq_ev[i].bits & m) { got = irq_ev[i].level; break; }
        if (got != level_of[b]) {
            lv_ok = 0;
            char t[24];
            snprintf(t, sizeof t, " bit %d:%d", b, got);
            if (strlen(wrong) + strlen(t) < sizeof wrong) strcat(wrong, t);
        }
    }
    check(lv_ok, "irq.levels", "each INTREQ bit interrupts at the HRM's level%s%s",
          lv_ok ? "" : "; got", wrong);

    /* ---- the master enable, and priority ---- */
    wait_line(150);
    irq_reset();
    uint16_t three = 0x0001 | 0x0010 | 0x1000;   /* TBE (1), COPER (3), DSKSYN (5) */
    wr16(INTREQ, three);
    wr16(INTENA, INTF_SETCLR | three);
    wr16(INTREQ, INTF_SETCLR | three);
    settle();
    unsigned before = irq_n;
    wr16(INTENA, INTF_SETCLR | INTF_INTEN);
    settle();
    wr16(INTENA, 0x7FFF);
    check(before == 0, "irq.inten", "with INTEN clear, %u interrupts taken; none expected", before);
    int order_ok = irq_n == 3 && irq_ev[0].level == 5 && irq_ev[1].level == 3 && irq_ev[2].level == 1;
    check(order_ok, "irq.priority", "three pending taken in the order %d %d %d; 5 3 1 expected",
          irq_n > 0 ? irq_ev[0].level : 0, irq_n > 1 ? irq_ev[1].level : 0,
          irq_n > 2 ? irq_ev[2].level : 0);

    /* ---- VERTB: when the 68k gets it ---- */
    wait_line(100);
    irq_reset();
    wr16(INTREQ, INTF_VERTB);
    wr16(INTENA, INTF_SETCLR | INTF_INTEN | INTF_VERTB);
    wait_frame();
    wait_line(10);
    wr16(INTENA, 0x7FFF);
    if (irq_n)
        meas("irq.vertb.latency", "the VERTB handler ran at line %u, colour clock $%02x",
             beam_v(irq_ev[0].beam), beam_h(irq_ev[0].beam));
    else
        fail("irq.vertb.latency", "no VERTB interrupt in a frame");

    /* ---- the CIAs' timers, through INT6 and INT2 ---- */
    cia_periodic(CIAB_BASE, 6, 0x2000, "irq.ciab");
    cia_periodic(CIAA_BASE, 2, 0x0008, "irq.ciaa");

    /* ---- BLIT: requested as the blit finishes ---- */
    {
        chip_reset();
        uint16_t *buf = chip_alloc(4096);
        wait_blit();
        wr16(DMACON, DMAF_SETCLR | DMAF_BLITTER);
        irq_reset();
        wr16(INTREQ, INTF_BLIT);
        wr16(INTENA, INTF_SETCLR | INTF_INTEN | INTF_BLIT);
        wr16(BLTCON0, 0x01F0);          /* D only, D = A (A from BLTADAT) */
        wr16(BLTCON1, 0);
        wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
        wr16(BLTADAT, 0);
        wr16(BLTDMOD, 0);
        wrptr(BLTDPT, buf);
        wait_line(40);
        wr16(BLTSIZE, (32 << 6) | 32);  /* 1024 words */
        (void)rd16(DMACONR);
        (void)POLL(!(rd16(DMACONR) & DMAF_BBUSY), POLL_LIMIT);
        uint32_t done = beam();
        settle();
        wr16(INTENA, 0x7FFF);
        wr16(DMACON, DMAF_BLITTER);
        if (irq_n) {
            long d = LINES_CCK(beam_v(irq_ev[0].beam) - beam_v(done)) +
                     (long)beam_h(irq_ev[0].beam) - (long)beam_h(done);
            check(irq_ev[0].level == 3, "irq.blit", "the blit's interrupt came at level %d, "
                  "%ld colour clocks after BBUSY was seen clear", irq_ev[0].level, d);
        } else {
            fail("irq.blit", "no interrupt at the end of a blit");
        }
    }

    irq_remove();
}
