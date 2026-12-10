/*
 * t_cia.c -- the CIAs' time of day counters and a timer, against the beam;
 * and Paula's audio DMA, against the same clock.
 */
#include "acct.h"

/* The colour clocks from a to b, b later, both in the same or the next
 * frame. Lines are PAL's 227 colour clocks, or NTSC's 227.5 on average
 * (they alternate 227 and 228). */
static long cck_between(uint32_t a, uint32_t b)
{
    long va = beam_v(a), vb = beam_v(b);
    if (vb < va)
        vb += mach.frame;
    return LINES_CCK(vb - va) + (long)beam_h(b) - (long)beam_h(a);
}

/* Reading TODHI latches the counter until TODLO is read. */
static uint32_t tod(unsigned long base)
{
    uint32_t hi = cia_rd(base, CIA_TODHI);
    uint32_t mid = cia_rd(base, CIA_TODMID);
    uint32_t lo = cia_rd(base, CIA_TODLO);
    return (hi << 16) | (mid << 8) | lo;
}

void t_cia(void)
{
    /* CIA-B's TOD counts horizontal syncs on every Amiga, so a frame is
     * one count a line. */
    wait_frame();
    uint32_t t0 = tod(CIAB_BASE);
    wait_frame();
    uint32_t t1 = tod(CIAB_BASE);
    long d = (long)((t1 - t0) & 0xFFFFFF);
    check(d >= (long)mach.frame - 1 && d <= (long)mach.frame + 1, "cia.b.tod",
          "CIA-B TOD counted %ld in a frame, %u (one a line) expected", d, mach.frame);

    /* CIA-A's TOD is the 50/60 Hz tick, which depends on the board:
     * the power supply's mains tick on some, vertical sync on others. */
    t0 = tod(CIAA_BASE);
    for (int i = 0; i < 50; i++)
        wait_frame();
    t1 = tod(CIAA_BASE);
    meas("cia.a.tod", "CIA-A TOD counted %lu in 50 frames",
         (unsigned long)((t1 - t0) & 0xFFFFFF));

    /* A one-shot of CIA-B's timer B, if nothing is using it: N counts of
     * the E clock are 5N colour clocks (E is the colour clock / 5). */
    if (cia_rd(CIAB_BASE, CIA_CRB) & 1) {
        info("cia.b.timerb", "running, so left alone");
        return;
    }
    const long n = 7000;
    cia_wr(CIAB_BASE, CIA_CRB, 0x08);           /* one-shot, stopped */
    cia_wr(CIAB_BASE, CIA_TBLO, (uint8_t)(n & 0xFF));
    wait_line(30);
    cia_wr(CIAB_BASE, CIA_TBHI, (uint8_t)(n >> 8));        /* in one-shot mode this starts it */
    uint32_t b0 = beam();
    (void)POLL(!(cia_rd(CIAB_BASE, CIA_CRB) & 1), POLL_LIMIT);
    uint32_t b1 = beam();
    cia_wr(CIAB_BASE, CIA_CRB, 0x00);
    long cck = cck_between(b0, b1);
    check(cck >= 5L * (n + 1) - 10 && cck <= 5L * (n + 1) + 40, "cia.b.timerb",
          "a one-shot loaded with %ld took %ld colour clocks, %ld (N + 1 E clocks) expected",
          n, cck, 5L * (n + 1));
}

/* CIA-B's timer B counting timer A's underflows (CRB INMODE %10), and
 * CIA-B's TOD alarm; then Paula's UART, a character's time on the line. */
void t_cia2(void)
{
    if (!(cia_rd(CIAB_BASE, CIA_CRA) & 1) && !(cia_rd(CIAB_BASE, CIA_CRB) & 1)) {
        cia_wr(CIAB_BASE, CIA_CRA, 0x00);
        cia_wr(CIAB_BASE, CIA_CRB, 0x00);
        cia_wr(CIAB_BASE, CIA_TALO, 100); cia_wr(CIAB_BASE, CIA_TAHI, 0);
        cia_wr(CIAB_BASE, CIA_TBLO, 20);  cia_wr(CIAB_BASE, CIA_TBHI, 0);
        cia_wr(CIAB_BASE, CIA_CRB, 0x50 | 0x08 | 0x10);   /* count A's underflows, one-shot, load */
        wait_line(30);
        cia_wr(CIAB_BASE, CIA_CRB, 0x40 | 0x08 | 0x01);   /* start B */
        cia_wr(CIAB_BASE, CIA_CRA, 0x11);                 /* load and start A, continuous */
        uint32_t b0 = beam();
        (void)POLL(!(cia_rd(CIAB_BASE, CIA_CRB) & 1), POLL_LIMIT);
        uint32_t b1 = beam();
        cia_wr(CIAB_BASE, CIA_CRA, 0x00);
        cia_wr(CIAB_BASE, CIA_CRB, 0x00);
        /* N + 1 counts of each: B loaded with 20 waits for 21 of A's
         * underflows, each 101 E clocks */
        long c = cck_between(b0, b1), want = 21L * 101 * 5;
        check(c >= want - 30 && c <= want + 60, "cia.b.cascade",
              "timer B (20) counting underflows of timer A (100) took %ld colour clocks, %ld expected",
              c, want);
        /* Continuous mode reloads on every underflow, so underflows are
         * N + 1 E clocks apart; the ICR's bits clear when it is read;
         * and LOAD (CRA bit 4) while running restarts the count. */
        cia_wr(CIAB_BASE, CIA_TALO, (uint8_t)(1000 & 0xFF));
        cia_wr(CIAB_BASE, CIA_TAHI, (uint8_t)(1000 >> 8));
        (void)cia_rd(CIAB_BASE, CIA_ICR);
        cia_wr(CIAB_BASE, CIA_CRA, 0x11);                 /* load, start, continuous */
        uint32_t u[3];
        uint8_t again = 0;
        for (int k = 0; k < 3; k++) {
            (void)POLL(!(!(cia_rd(CIAB_BASE, CIA_ICR) & 0x01)), POLL_LIMIT);
            u[k] = beam();
            again |= cia_rd(CIAB_BASE, CIA_ICR) & 0x01;   /* just read: clear */
        }
        /* force load half way through a count of 5000: the new latch is
         * taken at the next underflow, which the ICR (read clear first)
         * says has happened */
        cia_wr(CIAB_BASE, CIA_TALO, (uint8_t)(5000 & 0xFF));
        cia_wr(CIAB_BASE, CIA_TAHI, (uint8_t)(5000 >> 8));
        (void)cia_rd(CIAB_BASE, CIA_ICR);
        (void)POLL(!(!(cia_rd(CIAB_BASE, CIA_ICR) & 0x01)), POLL_LIMIT);
        uint32_t f0 = beam();
        while (cck_between(f0, beam()) < 5001L * 5 / 2)
            ;
        uint8_t early = cia_rd(CIAB_BASE, CIA_ICR) & 0x01;
        cia_wr(CIAB_BASE, CIA_CRA, 0x11);                 /* LOAD while running */
        uint32_t f1 = beam();
        (void)POLL(!(!(cia_rd(CIAB_BASE, CIA_ICR) & 0x01)), POLL_LIMIT);
        uint32_t f2 = beam();
        cia_wr(CIAB_BASE, CIA_CRA, 0x00);
        long fl = cck_between(f1, f2), fw = 5001L * 5;
        /* the results only now: a result goes out of the serial port as
         * it is made, which takes frames, and the timer runs on */
        long p1 = cck_between(u[1], u[2]), pw = 1001L * 5;
        check(p1 >= pw - 30 && p1 <= pw + 30, "cia.b.continuous",
              "continuous timer A (1000): underflows %ld colour clocks apart, %ld expected", p1, pw);
        check(!again, "cia.icr.clear", "reading the ICR clears it: TA %s on the read after",
              again ? "still set" : "clear");
        if (early)
            fail("cia.b.forceload", "timer A (5000) underflowed half way through its count");
        else
        check(fl >= fw - 40 && fl <= fw + 40, "cia.b.forceload",
              "LOAD half way through a count of 5000: the underflow came %ld colour clocks later, %ld expected",
              fl, fw);
    } else {
        info("cia.b.cascade", "a timer is running, so left alone");
    }

    /* TOD latch: reading TODHI freezes what TODMID and TODLO return until
     * TODLO has been read (8520 datasheet), while the counter runs on.
     * CIA-B's counts lines: read TODHI, wait ten lines, read the rest --
     * the old value -- then read again -- ten more. */
    {
        uint32_t ref = tod(CIAB_BASE);
        uint8_t hi = cia_rd(CIAB_BASE, CIA_TODHI);
        uint32_t w0 = beam();
        while (cck_between(w0, beam()) < LINES_CCK(10))
            ;
        uint8_t mid = cia_rd(CIAB_BASE, CIA_TODMID), lo = cia_rd(CIAB_BASE, CIA_TODLO);
        uint32_t held = ((uint32_t)hi << 16) | ((uint32_t)mid << 8) | lo;
        uint32_t now = tod(CIAB_BASE);
        long dh = (long)(held - ref), dn = (long)(now - held);
        /* A MEASUREMENT, not a check: the 8520 datasheet and WinUAE
         * ("A1200 confirmed") latch on a TODHI read; a real A4000 did not,
         * three runs out of three, not even with TODLO read straight
         * after (cia.b.todlatch.lo below). */
        meas("cia.b.todlatch",
              "TODHI read, ten lines, then TODMID/TODLO: %ld counts on from before (0 or 1 if it "
              "latched), the next read %ld on; ref $%06lx held $%06lx now $%06lx, CRB $%02x",
              dh, dn, (unsigned long)ref, (unsigned long)held, (unsigned long)now,
              cia_rd(CIAB_BASE, CIA_CRB));
    }

    /* Which reads release it. The datasheet (and WinUAE) say TODLO's;
     * minimig releases on any other CIA read, from the read after it. A
     * real A4000 gave TODLO's live count after TODHI then TODMID, which
     * either fits. So: TODHI, ten lines, TODLO alone; TODHI, ten lines,
     * TODMID, ten lines, TODLO; TODHI, ten lines, CRA, TODLO. The counts
     * TODLO is on from what TODHI's read saw, 0 if it was held. */
    {
        static const char *const nm[3] = { "cia.b.todlatch.lo", "cia.b.todlatch.mid",
                                           "cia.b.todlatch.other" };
        static const char *const how[3] = { "TODHI, ten lines, TODLO",
                                            "TODHI, ten lines, TODMID, ten lines, TODLO",
                                            "TODHI, ten lines, CRA, TODLO" };
        for (int k = 0; k < 3; k++) {
            uint32_t ref = tod(CIAB_BASE);
            (void)cia_rd(CIAB_BASE, CIA_TODHI);
            uint32_t w0 = beam();
            while (cck_between(w0, beam()) < LINES_CCK(10))
                ;
            if (k == 1) {
                (void)cia_rd(CIAB_BASE, CIA_TODMID);
                w0 = beam();
                while (cck_between(w0, beam()) < LINES_CCK(10))
                    ;
            } else if (k == 2) {
                (void)cia_rd(CIAB_BASE, CIA_CRA);
            }
            uint8_t lo = cia_rd(CIAB_BASE, CIA_TODLO);
            meas(nm[k], "%s: TODLO %u on from before the TODHI read (0 if held)", how[k],
                 (unsigned)((uint8_t)(lo - (uint8_t)ref)));
        }
    }

    /* TOD write halt: writing TODHI stops the count until TODLO is
     * written (8520 datasheet), so setting a time takes effect whole.
     * The counter is written with what it held, then left halted for ten
     * lines; read just after TODLO it has moved on by none of them. */
    {
        uint8_t crb = cia_rd(CIAB_BASE, CIA_CRB);
        cia_wr(CIAB_BASE, CIA_CRB, (uint8_t)(crb & 0x7F));      /* writes go to the time */
        uint32_t t0 = tod(CIAB_BASE);
        cia_wr(CIAB_BASE, CIA_TODHI, (uint8_t)(t0 >> 16));
        uint32_t w0 = beam();
        while (cck_between(w0, beam()) < LINES_CCK(10))
            ;
        cia_wr(CIAB_BASE, CIA_TODMID, (uint8_t)(t0 >> 8));
        cia_wr(CIAB_BASE, CIA_TODLO, (uint8_t)t0);
        uint32_t t1 = tod(CIAB_BASE);
        cia_wr(CIAB_BASE, CIA_CRB, crb);
        long d = (long)(t1 - t0);
        check(d >= 0 && d <= 1, "cia.b.todhalt",
              "TOD written back after ten lines halted by the TODHI write: %ld counts on, 0 or 1 expected", d);
    }

    /* PBON: timer A's underflow on PB6 instead of the port register, in
     * toggle mode a level that flips at every underflow (8520 datasheet).
     * CIA-A's port B is the parallel port's data; read back through PRB,
     * PB6 flips every N + 1 E clocks. */
    if (!(cia_rd(CIAA_BASE, CIA_CRA) & 1)) {
        const unsigned n = 1000;
        uint8_t ddrb = cia_rd(CIAA_BASE, CIA_DDRB);
        cia_wr(CIAA_BASE, CIA_TALO, (uint8_t)(n & 0xFF));
        cia_wr(CIAA_BASE, CIA_TAHI, (uint8_t)(n >> 8));
        cia_wr(CIAA_BASE, CIA_CRA, 0x17);         /* load, start, continuous, PBON, toggle */
        uint32_t edge[4];
        int ne = 0;
        unsigned last = cia_rd(CIAA_BASE, CIA_PRB) & 0x40;
        uint32_t g0 = beam();
        while (ne < 4 && cck_between(g0, beam()) < 30000) {
            unsigned b = cia_rd(CIAA_BASE, CIA_PRB) & 0x40;
            if (b != last) { edge[ne++] = beam(); last = b; }
        }
        cia_wr(CIAA_BASE, CIA_CRA, 0x00);
        cia_wr(CIAA_BASE, CIA_DDRB, ddrb);
        long per = ne >= 3 ? cck_between(edge[1], edge[2]) : -1, want = (n + 1) * 5L;
        check(per >= want - 30 && per <= want + 30, "cia.a.pbon",
              "PB6 under PBON toggle mode, timer A %u: %d flips, %ld colour clocks apart; %ld expected",
              n, ne, per, want);
    }

    /* The serial port in output mode: CRA SPMODE set, a byte written to
     * SDR goes out of SP at half timer A's underflow rate -- a bit every
     * two underflows -- and the ICR's SP bit sets when the eighth has
     * gone (8520 datasheet). CIA-B's SP goes nowhere on an Amiga. */
    if (!(cia_rd(CIAB_BASE, CIA_CRA) & 1)) {
        const unsigned ta = 20;
        cia_wr(CIAB_BASE, CIA_TALO, (uint8_t)ta); cia_wr(CIAB_BASE, CIA_TAHI, 0);
        cia_wr(CIAB_BASE, CIA_CRA, 0x51);             /* SPMODE out, load, start, continuous */
        (void)cia_rd(CIAB_BASE, CIA_ICR);
        uint32_t s0 = beam();
        cia_wr(CIAB_BASE, CIA_SDR, 0xA5);
        uint8_t icr = 0;
        long t;
        for (t = 0; t < 1000000 && !(icr & 0x08); t++)
            icr |= cia_rd(CIAB_BASE, CIA_ICR);
        uint32_t s1 = beam();
        cia_wr(CIAB_BASE, CIA_CRA, 0x00);
        long c = cck_between(s0, s1), per = 2L * (ta + 1) * 5, want = 8 * per;
        if (!(icr & 0x08))
            fail("cia.b.sdr.out", "the SP interrupt never came after a byte written in output mode");
        else
            check(c >= want - per && c <= want + per, "cia.b.sdr.out",
                  "a byte out of SDR at timer A %u: SP after %ld colour clocks, %ld expected (8 bits of %ld)",
                  ta, c, want, per);
    }

    /* TOD alarm: CRB bit 7 set makes TOD writes go to the alarm. CIA-B's
     * TOD counts lines, so an alarm 50 ahead is 50 lines away. */
    {
        uint8_t crb = cia_rd(CIAB_BASE, CIA_CRB);
        wait_line(20);
        (void)cia_rd(CIAB_BASE, CIA_ICR);       /* clear an alarm already pending */
        uint32_t now = tod(CIAB_BASE), at = (now + 50) & 0xFFFFFF;
        cia_wr(CIAB_BASE, CIA_CRB, (uint8_t)(crb | 0x80));
        cia_wr(CIAB_BASE, CIA_TODHI, (uint8_t)(at >> 16));
        cia_wr(CIAB_BASE, CIA_TODMID, (uint8_t)(at >> 8));
        cia_wr(CIAB_BASE, CIA_TODLO, (uint8_t)at);
        cia_wr(CIAB_BASE, CIA_CRB, (uint8_t)(crb & 0x7F));
        uint32_t b0 = beam();
        uint8_t icr = 0;
        long t;
        for (t = 0; t < 3000000 && !(icr & 0x04); t++)
            icr |= cia_rd(CIAB_BASE, CIA_ICR);
        uint32_t b1 = beam();
        long lines = cck_between(b0, b1) * 2 / (mach.pal ? 454 : 455);
        check((icr & 0x04) && lines >= 48 && lines <= 51, "cia.b.alarm",
              "a TOD alarm 50 counts ahead came after %ld lines%s", lines,
              (icr & 0x04) ? "" : " (it never came)");
    }

    /* Paula's UART: a character is a start bit, eight data bits and the
     * stop bit (SERDAT bit 8) at SERPER + 1 colour clocks each; TSRE sets
     * when the shift register has sent it all. */
    {
        const unsigned per = 99;
        wr16(SERPER, per);
        (void)POLL(!((rd16(SERDATR) & 0x3000) != 0x3000), POLL_LIMIT);
        wait_line(40);
        uint32_t b0 = beam();
        wr16(SERDAT, 0x0155);
        (void)POLL(!(rd16(SERDATR) & 0x1000), POLL_LIMIT);   /* until TSRE drops */
        (void)POLL(!(!(rd16(SERDATR) & 0x1000)), POLL_LIMIT);
        uint32_t b1 = beam();
        long c = cck_between(b0, b1), bit = per + 1;
        /* a start bit, nine bits of SERDAT (bit 8 the stop bit) -- and
         * whether TSRE waits a further bit time is the chip's to say */
        meas("uart.frame", "a character at SERPER %u took %ld colour clocks: %ld.%ld bit times of %ld",
             per, c, c / bit, (c % bit) * 10 / bit, bit);
        wr16(SERPER, mach.pal ? 368 : 371);
    }
}

void t_audio(void)
{
    /* An audio channel requests its interrupt as it takes a new buffer,
     * so two requests are LEN words of two samples of PER colour clocks
     * apart (HRM, "Audio Hardware"). */
    chip_reset();
    uint16_t *s = chip_alloc(64);
    const unsigned len = 16, per = 400;
    wr16(ADKCON, 0x00FF);
    wrptr(AUD0LC, s);
    wr16(AUD0LEN, len);
    wr16(AUD0PER, per);
    wr16(AUD0VOL, 0);
    wr16(INTREQ, INTF_AUD0);
    wr16(DMACON, DMAF_SETCLR | DMAF_AUD0);
    uint32_t b[3];
    for (int i = 0; i < 3; i++) {
        (void)POLL(!(!(rd16(INTREQR) & INTF_AUD0)), POLL_LIMIT);
        b[i] = beam();
        wr16(INTREQ, INTF_AUD0);
    }
    wr16(DMACON, DMAF_AUD0);
    long want = 2L * len * per;
    long d1 = cck_between(b[1], b[2]);
    check(d1 >= want - 30 && d1 <= want + 30, "audio.period",
          "buffers %ld colour clocks apart, %ld expected", d1, want);

    /* Period modulation: ADKCON USE0P1 sends channel 0's DMA words to
     * AUD1PER instead of its output. Every word here is the same period,
     * half channel 1's own, so whenever channel 1 takes one its buffers
     * come twice as fast. */
    {
        uint16_t *m = chip_alloc(32), *s1 = chip_alloc(64);
        const unsigned mper = 200, own = 400, len1 = 16;
        for (int i = 0; i < 16; i++) m[i] = (uint16_t)mper;
        wr16(ADKCON, 0x00FF);
        wr16(ADKCON, 0x8000 | 0x0010);          /* USE0P1 */
        wrptr(AUD0LC, m);
        wr16(AUD0LEN, 16);
        wr16(AUD0PER, 100);
        wr16(AUD0VOL, 0);
        wrptr(AUD0LC + 0x10, s1);
        wr16(AUD0LEN + 0x10, len1);
        wr16(AUD0PER + 0x10, own);
        wr16(AUD0VOL + 0x10, 0);
        wr16(INTREQ, 0x0100);                   /* AUD1 */
        wr16(DMACON, DMAF_SETCLR | DMAF_AUD0 | (DMAF_AUD0 << 1));
        uint32_t q[4];
        int got = 0;
        for (int i = 0; i < 4; i++) {
            long spin = 0;
            (void)POLL(!(!(rd16(INTREQR) & 0x0100) && ++spin < 3000000), POLL_LIMIT);
            if (spin >= 3000000) break;
            q[i] = beam();
            wr16(INTREQ, 0x0100);
            got++;
        }
        wr16(DMACON, DMAF_AUD0 | (DMAF_AUD0 << 1));
        wr16(ADKCON, 0x00FF);
        if (got < 4)
            fail("audio.mod.period", "only %d channel 1 interrupts", got);
        else {
            long d = cck_between(q[2], q[3]), mw = 2L * len1 * mper;
            check(d >= mw - 30 && d <= mw + 30, "audio.mod.period",
                  "channel 0 modulating channel 1's period with %u (its own %u): buffers %ld colour clocks "
                  "apart, %ld expected (%ld unmodulated)", mper, own, d, mw, 2L * len1 * own);
        }
    }

    /* DMA off and back on inside one sample period. A real Paula looks
     * at AUDxEN only at the end of a period, so the channel never went
     * idle and carries on with the long sample to its end before taking
     * the new AUDxLC; a recreation built for a fast CPU (WinUAE's "DMA
     * wait hack", amigachips' DMAOFF_RESTART) restarts at once. Which a
     * machine does is reported, not judged. */
    {
        uint16_t *a = chip_alloc(2000 * 2), *bb = chip_alloc(16);
        wrptr(AUD0LC, a);
        wr16(AUD0LEN, 1000);
        wr16(AUD0PER, 300);
        wr16(INTREQ, INTF_AUD0);
        wr16(DMACON, DMAF_SETCLR | DMAF_AUD0);
        (void)POLL(!(!(rd16(INTREQR) & INTF_AUD0)), POLL_LIMIT);
        wr16(INTREQ, INTF_AUD0);
        uint32_t t0 = beam();
        while (cck_between(t0, beam()) < LINES_CCK(3))
            ;
        wr16(DMACON, DMAF_AUD0);
        wrptr(AUD0LC, bb);
        wr16(AUD0LEN, 8);
        t0 = beam();
        while (cck_between(t0, beam()) < 40)
            ;
        wr16(DMACON, DMAF_SETCLR | DMAF_AUD0);
        uint32_t on = beam();
        long waited = 0;
        unsigned frames = 0, lastv = beam_v(on);
        while (!(rd16(INTREQR) & INTF_AUD0)) {
            unsigned v = beam_v(beam());
            if (v < lastv && ++frames == 12)
                break;
            lastv = v;
        }
        if (frames < 12) {
            uint32_t got = beam();
            long pon = LINES_CCK(beam_v(on)) + (long)beam_h(on);
            long pgot = LINES_CCK(beam_v(got)) + (long)beam_h(got);
            waited = LINES_CCK((long)frames * mach.frame) + pgot - pon;
        } else {
            waited = -1;
        }
        wr16(DMACON, DMAF_AUD0);
        if (waited < 0)
            meas("audio.dmaoff", "DMA off and on 40 colour clocks apart: no interrupt in 12 frames");
        else
            meas("audio.dmaoff", "DMA off and on 40 colour clocks apart, inside a sample period of 300: "
                 "the next interrupt %ld colour clocks later -- the channel %s",
                 waited, waited < 2000 ? "restarted" : "carried on with its sample");
    }

    /* CPU-driven audio: with the channel's DMA off, a word written to
     * AUDxDAT plays (two samples of PER colour clocks) and the channel
     * asks for the next with its interrupt -- once a word, 2 x PER apart
     * (HRM, "Audio Hardware": playing without DMA). */
    {
        const long cper = 500;
        wr16(DMACON, DMAF_AUD0);
        wr16(AUD0PER, (uint16_t)cper);
        wr16(AUD0VOL, 0);
        wr16(INTREQ, INTF_AUD0);
        uint32_t t[4];
        int got = 0;
        wr16(AUD0DAT, 0);
        for (int k = 0; k < 4; k++) {
            long spin = 0;
            (void)POLL(!(!(rd16(INTREQR) & INTF_AUD0) && ++spin < 2000000), POLL_LIMIT);
            if (spin >= 2000000) break;
            t[k] = beam();
            wr16(INTREQ, INTF_AUD0);
            wr16(AUD0DAT, 0);
            got++;
        }
        if (got < 4)
            fail("audio.cpu", "only %d interrupts from CPU-written AUD0DAT", got);
        else {
            long d = cck_between(t[2], t[3]);
            check(d >= 2L * cper - 20 && d <= 2L * cper + 20, "audio.cpu",
                  "CPU-written words %ld colour clocks apart, %ld expected", d, 2 * cper);
        }
    }
}

/* The input registers: JOYTEST loads bits 7..2 and 15..10 of all four
 * counters (HRM, appendix A); the low two of each byte follow the port's
 * lines and stay as they were. The pot counters, with whatever is (or is
 * not) plugged in, are a measurement. */
void t_input(void)
{
    uint16_t j0 = rd16(JOY0DAT), j1 = rd16(JOY1DAT);
    wr16(JOYTEST, 0xA8A8);
    uint16_t k0 = rd16(JOY0DAT), k1 = rd16(JOY1DAT);
    check((k0 & 0xFCFC) == 0xA8A8 && (k1 & 0xFCFC) == 0xA8A8, "input.joytest",
          "JOYTEST $A8A8: JOY0DAT $%04x, JOY1DAT $%04x; $A8A8 in bits 15..10 and 7..2 expected",
          k0, k1);
    check((k0 & 0x0303) == (j0 & 0x0303) && (k1 & 0x0303) == (j1 & 0x0303), "input.joytest.low",
          "the low two bits of each byte kept the lines' state ($%04x/$%04x before, $%04x/$%04x after)",
          j0 & 0x0303, j1 & 0x0303, k0 & 0x0303, k1 & 0x0303);
    wr16(JOYTEST, j0 & 0xFCFC);         /* put port 0's counters back for the mouse */

    /* ADKCON reads back through ADKCONR: bit 15 of a write says set or
     * clear, the rest which bits (HRM). Set $0F00, clear $0500. */
    {
        uint16_t was = rd16(ADKCONR);
        wr16(ADKCON, 0x7FFF);
        wr16(ADKCON, 0x8F00);
        uint16_t a1 = rd16(ADKCONR);
        wr16(ADKCON, 0x0500);
        uint16_t a2 = rd16(ADKCONR);
        wr16(ADKCON, 0x7FFF);
        wr16(ADKCON, (uint16_t)(0x8000 | (was & 0x7FFF)));
        check((a1 & 0x7FFF) == 0x0F00 && (a2 & 0x7FFF) == 0x0A00, "paula.adkcon",
              "ADKCONR after setting $0F00: $%04x, after clearing $0500: $%04x ($0F00, $0A00 expected)",
              a1 & 0x7FFF, a2 & 0x7FFF);
    }

    wr16(POTGO, 0x0001);                /* START: discharge, then count */
    wait_frame();
    wait_frame();
    meas("input.pots", "after a frame POT0DAT $%04x, POT1DAT $%04x, POTGOR $%04x",
         rd16(POT0DAT), rd16(POT1DAT), rd16(POTGOR));
}
