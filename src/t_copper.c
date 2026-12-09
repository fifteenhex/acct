/*
 * t_copper.c -- the copper: WAIT, SKIP, the second list, the danger bit.
 *
 * The copper's only output a program can see is a register write, so
 * every list here ends in a MOVE to INTREQ that sets COPER, and the CPU
 * polls INTREQR and reads the beam when it appears. The CPU's polling
 * adds a little to the colour clock; the line is exact.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

/* How far after a WAIT's colour clock the CPU may see the copper's
 * write: the copper's own two fetches plus a polling loop on a 7 MHz
 * 68000. */
#define POLL_SLACK 48

static uint16_t *list1, *list2;

static void run_list(void)
{
    /* started at line 0, where every list's first WAIT is still ahead;
     * the copper restarts at COP1LC there by itself too */
    wr16(DMACON, DMAF_COPPER);
    wrptr(COP1LC, list1);
    wait_frame();
    wr16(COPJMP1, 0);
    wr16(DMACON, DMAF_SETCLR | DMAF_COPPER);
    wr16(INTREQ, INTF_COPER);
}

/* The beam when COPER first appears, or ~0 if it does not within a frame
 * and a half. */
static uint32_t when_coper(void)
{
    unsigned frames = 0, lastv = 0;
    for (;;) {
        if (rd16(INTREQR) & INTF_COPER)
            return beam();
        unsigned v = beam_v(beam());
        if (v < lastv && ++frames == 2)
            return ~0u;
        lastv = v;
    }
}

static void stop(void)
{
    wr16(DMACON, DMAF_COPPER);
    wr16(INTREQ, INTF_COPER);
}

static void wait_case(unsigned v, unsigned h)
{
    uint16_t *p = list1;
    if (v > 255) {
        /* the copper compares eight bits of the line: past 255, wait for
         * the end of line 255 and then for the low eight bits */
        const uint16_t w[] = { CWAIT(255, 0xDE) };
        memcpy(p, w, sizeof w);
        p += 2;
    }
    const uint16_t l[] = { CWAIT(v, h), CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
    memcpy(p, l, sizeof l);
    run_list();
    uint32_t b = when_coper();
    stop();
    char name[32];
    snprintf(name, sizeof name, "copper.wait.%u.%02x", v, h);
    if (b == ~0u) {
        fail(name, "the MOVE after WAIT %u,$%02x never ran", v, h);
        return;
    }
    unsigned dh = beam_h(b) - h;
    check(beam_v(b) == v && beam_h(b) >= h && dh < POLL_SLACK, name,
          "seen at line %u, colour clock $%02x", beam_v(b), beam_h(b));
}

void t_copper(void)
{
    chip_reset();
    list1 = chip_alloc(256);
    list2 = chip_alloc(256);
    wr16(COPCON, 0);

    wait_case(40, 0x40);
    wait_case(100, 0x20);
    wait_case(200, 0x80);
    wait_case(255, 0x60);
    wait_case(mach.pal ? 290 : 250, 0x40);

    /* SKIP: past line 50, so the MOVE after it is skipped and the first
     * COPER is at line 70. */
    {
        const uint16_t l[] = {
            CWAIT(60, 0x20), CSKIP(50, 0x00),
            CMOVE(INTREQ, INTF_SETCLR | INTF_COPER),
            CWAIT(70, 0x20), CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
        memcpy(list1, l, sizeof l);
        run_list();
        uint32_t b = when_coper();
        stop();
        check(b != ~0u && beam_v(b) == 70, "copper.skip",
              "first COPER at line %u, 70 expected (the skipped MOVE is at 60)",
              b == ~0u ? 0 : beam_v(b));
    }

    /* A SKIP that is not yet true does nothing: the MOVE after it runs. */
    {
        const uint16_t l[] = {
            CWAIT(60, 0x20), CSKIP(90, 0x00),
            CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
        memcpy(list1, l, sizeof l);
        run_list();
        uint32_t b = when_coper();
        stop();
        check(b != ~0u && beam_v(b) == 60, "copper.noskip",
              "COPER at line %u, 60 expected", b == ~0u ? 0 : beam_v(b));
    }

    /* COPJMP2 from the copper: the second list sets COPER at line 80. */
    {
        uint32_t a2 = (uint32_t)list2;
        const uint16_t l[] = {
            CMOVE(COP2LC, a2 >> 16), CMOVE(COP2LC + 2, a2 & 0xFFFF),
            CWAIT(40, 0x20), CMOVE(COPJMP2, 0),
            CWAIT(60, 0x20), CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
        const uint16_t l2[] = { CWAIT(80, 0x20), CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
        memcpy(list1, l, sizeof l);
        memcpy(list2, l2, sizeof l2);
        run_list();
        uint32_t b = when_coper();
        stop();
        check(b != ~0u && beam_v(b) == 80, "copper.jmp2",
              "COPER at line %u, 80 expected (list 1's own is at 60)",
              b == ~0u ? 0 : beam_v(b));
    }

    /* The danger bit: with COPCON clear the copper may not write the
     * blitter's registers, and a MOVE to one stops it (HRM, "Coprocessor
     * Hardware"). With CDANG set it may. */
    for (int dang = 0; dang < 2; dang++) {
        const uint16_t l[] = {
            CWAIT(50, 0x20), CMOVE(BLTAFWM, 0xFFFF),
            CWAIT(60, 0x20), CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
        memcpy(list1, l, sizeof l);
        wr16(COPCON, dang ? 2 : 0);
        run_list();
        uint32_t b = when_coper();
        stop();
        if (dang)
            check(b != ~0u && beam_v(b) == 60, "copper.cdang.set",
                  "with CDANG the MOVE after a blitter write ran at line %u, 60 expected",
                  b == ~0u ? 0 : beam_v(b));
        else
            check(b == ~0u, "copper.cdang.clear",
                  "without CDANG a blitter write stops the copper: %s",
                  b == ~0u ? "it stopped" : "it carried on");
    }
    wr16(COPCON, 0);

    /* ---- how fast the copper is ----
     * A MOVE is two words fetched in the copper's slots, which are every
     * other colour clock: four colour clocks a MOVE with nothing else on
     * the bus (HRM, "Coprocessor Hardware"). Fifty MOVEs to COLOR00 before
     * the one to INTREQ, against none. */
    {
        long t[2];
        for (int k = 0; k < 2; k++) {
            uint16_t *p = list1;
            *p++ = (uint16_t)((60 << 8) | 0x21); *p++ = 0xFFFE;
            for (int i = 0; i < (k ? 50 : 0); i++) { *p++ = COLOR00; *p++ = 0x000; }
            *p++ = INTREQ; *p++ = INTF_SETCLR | INTF_COPER;
            *p++ = 0xFFFF; *p++ = 0xFFFE;
            run_list();
            uint32_t b = when_coper();
            stop();
            t[k] = b == ~0u ? -1 : (long)beam_v(b) * 227 + (long)beam_h(b);
        }
        long d = t[1] - t[0];
        check(t[0] >= 0 && t[1] >= 0 && d >= 200 - 12 && d <= 200 + 12, "copper.speed",
              "fifty MOVEs took %ld colour clocks; 200 expected (4 a MOVE)", d);
    }

    /* ---- BFD: a WAIT that also waits for the blitter ----
     * With bit 15 of the WAIT's second word clear the copper waits for the
     * blitter to finish as well as for the beam. A long blit started at
     * line 30 and a WAIT for line 31: COPER after the blit, not at 31. */
    {
        uint16_t *dst = chip_alloc(8192);
        for (int bfd = 1; bfd >= 0; bfd--) {
            const uint16_t l[] = {
                (uint16_t)((31 << 8) | 0x21), (uint16_t)(bfd ? 0xFFFE : 0x7FFE),
                CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
            memcpy(list1, l, sizeof l);
            wr16(DMACON, DMAF_SETCLR | DMAF_BLITTER);
            wait_blit();
            wr16(BLTCON0, 0x01F0); wr16(BLTCON1, 0);
            wr16(BLTAFWM, 0xFFFF); wr16(BLTALWM, 0xFFFF);
            wr16(BLTADAT, 0); wr16(BLTDMOD, 0);
            wrptr(BLTDPT, dst);
            run_list();
            wait_line(30);
            wr16(BLTSIZE, (64 << 6) | 32);      /* 2048 words */
            uint32_t coper = ~0u, bdone = ~0u;
            (void)rd16(DMACONR);
            for (long i = 0; i < 2000000 && (coper == ~0u || bdone == ~0u); i++) {
                if (coper == ~0u && (rd16(INTREQR) & INTF_COPER)) coper = beam();
                if (bdone == ~0u && !(rd16(DMACONR) & DMAF_BBUSY)) bdone = beam();
            }
            stop();
            wait_blit();
            wr16(DMACON, DMAF_BLITTER);
            long c = coper == ~0u ? -1 : (long)beam_v(coper) * 227 + (long)beam_h(coper);
            long bl = bdone == ~0u ? -1 : (long)beam_v(bdone) * 227 + (long)beam_h(bdone);
            if (bfd)
                check(c >= 0 && beam_v(coper) == 31, "copper.bfd.set",
                      "WAIT with BFD set: COPER at line %u while the blit ran to line %u",
                      c >= 0 ? beam_v(coper) : 0, bl >= 0 ? beam_v(bdone) : 0);
            else
                check(c >= 0 && bl >= 0 && c >= bl - 8 && beam_v(coper) > 31, "copper.bfd.clear",
                      "WAIT with BFD clear: COPER at line %u, colour clock $%02x; the blit ended at "
                      "line %u, $%02x", c >= 0 ? beam_v(coper) : 0, c >= 0 ? beam_h(coper) : 0,
                      bl >= 0 ? beam_v(bdone) : 0, bl >= 0 ? beam_h(bdone) : 0);
        }
    }

    /* ---- the WAIT's masks ----
     * The second word's bits 14..8 mask the line and 7..1 the colour
     * clock: only the unmasked bits are compared. Started at line $48, a
     * WAIT for line 3 with only the low three line bits compared waits for
     * line $4B ($48 & 7 = 0 is below 3); unmasked it would be past already. */
    {
        const uint16_t l[] = { 0x0321, (uint16_t)(0x8000 | (0x07 << 8) | 0xFE),
                               CMOVE(INTREQ, INTF_SETCLR | INTF_COPER), CEND };
        memcpy(list1, l, sizeof l);
        wr16(DMACON, DMAF_COPPER);
        wrptr(COP1LC, list1);
        wait_line(0x48);
        wr16(INTREQ, INTF_COPER);
        wr16(COPJMP1, 0);
        wr16(DMACON, DMAF_SETCLR | DMAF_COPPER);
        uint32_t b = when_coper();
        stop();
        check(b != ~0u && beam_v(b) == 0x4B, "copper.mask",
              "WAIT for line 3 comparing the low three bits, started at $48: COPER at line $%02x, $4B expected",
              b == ~0u ? 0 : beam_v(b));
    }
}
