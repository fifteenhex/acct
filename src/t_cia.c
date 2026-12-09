/*
 * t_cia.c -- the CIAs' time of day counters and a timer, against the beam;
 * and Paula's audio DMA, against the same clock.
 */
#include "acct.h"

/* The colour clocks from a to b, b later, both in the same or the next
 * frame. Lines are taken as 227 colour clocks, which is PAL's and the
 * average of NTSC's two. */
static long cck_between(uint32_t a, uint32_t b)
{
    long va = beam_v(a), vb = beam_v(b);
    if (vb < va)
        vb += mach.lines;
    return (vb - va) * 227 + (long)beam_h(b) - (long)beam_h(a);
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
    check(d >= (long)mach.lines - 1 && d <= (long)mach.lines + 1, "cia.b.tod",
          "CIA-B TOD counted %ld in a frame, %u (one a line) expected", d, mach.lines);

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
    while (cia_rd(CIAB_BASE, CIA_CRB) & 1)
        ;
    uint32_t b1 = beam();
    cia_wr(CIAB_BASE, CIA_CRB, 0x00);
    long cck = cck_between(b0, b1);
    check(cck >= 5L * n - 40 && cck <= 5L * n + 80, "cia.b.timerb",
          "a one-shot of %ld E clocks took %ld colour clocks, %ld expected",
          n, cck, 5L * n);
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
        while (!(rd16(INTREQR) & INTF_AUD0))
            ;
        b[i] = beam();
        wr16(INTREQ, INTF_AUD0);
    }
    wr16(DMACON, DMAF_AUD0);
    long want = 2L * len * per;
    long d1 = cck_between(b[1], b[2]);
    check(d1 >= want - 30 && d1 <= want + 30, "audio.period",
          "buffers %ld colour clocks apart, %ld expected", d1, want);
}
