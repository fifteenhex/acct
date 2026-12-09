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
}
