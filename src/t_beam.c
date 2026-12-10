/*
 * t_beam.c -- the chip identities and the beam counters.
 */
#include "acct.h"

void t_ident(void)
{
    info("ident", "Agnus/Alice ID $%02x (%s), DENISEID $%02x, %s chipset",
         mach.agnus_id, mach.pal ? "PAL" : "NTSC", mach.denise_id,
         mach.aga ? "AGA" : mach.ecs_agnus ? "ECS" : "OCS");

    /* HRM appendix C: OCS Agnus $00/$10, ECS $20/$30; Alice (AGA)
     * $22/$23 PAL, $32/$33 NTSC. Bit 4 is NTSC. */
    static const unsigned known[] = { 0x00, 0x10, 0x20, 0x30, 0x22, 0x23, 0x32, 0x33 };
    int ok = 0;
    for (unsigned i = 0; i < sizeof known / sizeof known[0]; i++)
        ok |= mach.agnus_id == known[i];
    check(ok, "ident.agnus", "VPOSR bits 14..8 = $%02x, one of the documented IDs",
          mach.agnus_id);

    /* DENISEID reads $F8 on Lisa and $FC on ECS Denise; OCS Denise does
     * not drive it, so it reads whatever the bus held. Read it 16 times. */
    int stable = 1;
    for (int i = 0; i < 16; i++)
        stable &= (rd16(DENISEID) & 0xFF) == mach.denise_id;
    if (mach.aga)
        check(stable && mach.denise_id == 0xF8, "ident.lisa",
              "DENISEID = $%02x on an AGA machine, $F8 expected, %s",
              mach.denise_id, stable ? "stable" : "unstable");
    else
        info("ident.denise", "DENISEID $%02x, %s", mach.denise_id,
             stable ? "stable (ECS Denise reads $FC)" : "unstable (an OCS Denise)");

    /* What the OS made of it. Kickstart's Lisa test reads the whole word.
     * graphics.library's ChipRevBits0 gets AA_ALICE and AA_LISA (bits 2, 3)
     * only from SetChipRev(), which SetPatch calls in a startup-sequence
     * (graphics.doc, SetChipRev) -- a floppy booted without one leaves
     * them clear, so that is reported, not checked. */
    if (mach.aga)
        check(mach.deniseid_ks, "ident.deniseid.word",
              "Kickstart's DENISEID test (17 reads after INTENAR, the same word): %s, $%04x then $%04x",
              mach.deniseid_ks ? "passes" : "fails", mach.deniseid_w[0], mach.deniseid_w[1]);
    info("ident.gfx", "graphics.library's ChipRevBits0 = $%02x (AA_ALICE and AA_LISA only after "
         "SetChipRev, which SetPatch calls)", mach.chiprevbits);
}

void t_beam(void)
{
    /* The last line and the last colour clock: frames of the beam,
     * the largest of each. A line is 227 colour clocks, H 0..$E2; NTSC
     * lines alternate 227 and 228, so its last is $E3.
     *
     * How many lines a NON-interlaced frame has is measured, not
     * checked: the long field is 313 lines PAL (263 NTSC) and the short
     * one 312 (262), and the references disagree on which a display
     * without LACE gets with LOF set -- WinUAE ends every frame at
     * 312 + LOF, amigachips at 312 unless interlaced. A real machine's
     * figure settles it. */
    /* twenty frames, because a polling loop is several colour clocks
     * long and catches the last one of a line only now and then */
    unsigned maxv = 0, maxh = 0, wraps = 0, lastv = beam_v(beam());
    while (wraps < 20) {
        uint32_t b = beam();
        unsigned v = beam_v(b), h = beam_h(b);
        if (v < lastv)
            wraps++;
        lastv = v;
        if (v > maxv) maxv = v;
        if (h > maxh) maxh = h;
    }
    mach.frame = maxv + 1;      /* what every later interval sum uses */
    /* LOF stays set without LACE, so every frame is a long one: 313
     * lines on PAL (the 49.92 Hz), 263 on NTSC (a real A4000 says so) */
    {
        unsigned lof = !!(rd16(VPOSR) & 0x8000);
        unsigned want = lof ? mach.lines : mach.lines - 1;
        check(maxv + 1 == want, "beam.lines", "a frame without LACE is %u lines, LOF %u; %u expected",
              maxv + 1, lof, want);
    }
    /* the last colour clock lasts one colour clock: read VHPOSR alone, as
     * fast as the bus allows, for a frame's worth of lines */
    maxh = 0;
    for (long i = 0; i < 400000; i++) {
        unsigned h = rd16(VHPOSR) & 0xFF;
        if (h > maxh) maxh = h;
    }
    check(maxh == (mach.pal ? 0xE2u : 0xE3u), "beam.hmax",
          "last colour clock $%02x, $%02x expected", maxh, mach.pal ? 0xE2u : 0xE3u);

    /* The vertical blank interrupt is requested at line 0. */
    wait_line(100);
    wr16(INTREQ, INTF_VERTB);
    (void)POLL(!(!(rd16(INTREQR) & INTF_VERTB)), POLL_LIMIT);
    uint32_t b = beam();
    check(beam_v(b) == 0, "beam.vertb", "VERTB seen at line %u, colour clock $%02x; line 0 expected",
          beam_v(b), beam_h(b));

    /* LOF: set in every frame without interlace; with BPLCON0's LACE it
     * alternates and the short frame is a line shorter. */
    unsigned lof_clear = 0;
    for (int i = 0; i < 4; i++) {
        wait_frame();
        lof_clear += !(rd16(VPOSR) & 0x8000);
    }
    check(lof_clear == 0, "beam.lof", "without LACE, LOF clear in %u of 4 frames, 0 expected",
          lof_clear);

    wr16(BPLCON0, 0x0204);
    wait_frame();
    wait_frame();
    /* four whole frames back to back: LOF read at each one's line 0,
     * the length counted to the next line 0 */
    unsigned seq = 0, len[4];
    for (int i = 0; i < 4; i++) {
        unsigned lof = !!(rd16(VPOSR) & 0x8000), mv = 0, v;
        seq = (seq << 1) | lof;
        while (beam_v(beam()) < 200)
            ;
        while ((v = beam_v(beam())) != 0)
            if (v > mv) mv = v;
        len[i] = mv + 1;
    }
    wr16(BPLCON0, 0x0200);
    int alt = seq == 0x5 || seq == 0xA;
    check(alt, "beam.lace.lof", "with LACE, LOF over 4 frames %u%u%u%u, alternating expected",
          seq >> 3 & 1, seq >> 2 & 1, seq >> 1 & 1, seq & 1);
    int lens_ok = 1;
    for (int i = 0; i < 4; i++) {
        unsigned lof = seq >> (3 - i) & 1;
        lens_ok &= len[i] == (lof ? mach.lines : mach.lines - 1);
    }
    check(lens_ok, "beam.lace.lines", "with LACE, frames of %u %u %u %u lines; %u long, %u short expected",
          len[0], len[1], len[2], len[3], mach.lines, mach.lines - 1);

    /* ECS: BEAMCON0's PAL bit picks the standard whatever the crystal.
     * Cleared, a frame is NTSC's -- fifty lines shorter than PAL's, by
     * whichever rule makes the non-interlaced length -- and lines
     * alternate 227 and 228 colour clocks, so the last is $E3. Then the
     * standard the machine came with is put back. */
    if (mach.ecs_agnus) {
        wr16(BEAMCON0, mach.pal ? 0x0000 : 0x0020);
        wait_frame();
        wait_frame();
        unsigned mv2 = 0, mh2 = 0, w2 = 0, lv = beam_v(beam());
        while (w2 < 6) {
            uint32_t bb = beam();
            unsigned v = beam_v(bb), h = beam_h(bb);
            if (v < lv) w2++;
            lv = v;
            if (v > mv2) mv2 = v;
            if (h > mh2) mh2 = h;
        }
        for (long i = 0; i < 400000; i++) {
            unsigned h = rd16(VHPOSR) & 0xFF;
            if (h > mh2) mh2 = h;
        }
        wr16(BEAMCON0, mach.pal ? 0x0020 : 0x0000);
        wait_frame();
        unsigned other = mv2 + 1;
        int want = mach.pal ? (int)mach.frame - 50 : (int)mach.frame + 50;
        check((int)other == want, "beam.beamcon0.pal",
              "BEAMCON0 PAL %s: frames of %u lines, %d expected (%u now)", mach.pal ? "clear" : "set",
              other, want, mach.frame);
        unsigned hw = mach.pal ? 0xE3u : 0xE2u;
        check(mh2 == hw, "beam.beamcon0.hmax", "and the last colour clock $%02x, $%02x expected", mh2, hw);

        /* VARBEAMEN (BEAMCON0 bit 7): the beam counts to HTOTAL and
         * VTOTAL instead of the standard's totals -- each names the last
         * count, so a line is HTOTAL + 1 colour clocks and a frame VTOTAL
         * + 1 lines (ECS hardware notes) -- and a long frame one more, as
         * at the standard totals: 201 on a real A4000 with LOF set, which
         * is also WinUAE's maxvpos + lof_store. LOLDIS keeps every line the
         * same length. 200 lines of 179 colour clocks, then back. HTOTAL
         * is even: the CPU's chip bus cycles fall on even colour clocks,
         * so an odd last count is never seen in VHPOSR (the A4000 build
         * shows $B0 for HTOTAL $B1). */
        wr16(0x1C0, 0x00B2);                /* HTOTAL */
        wr16(0x1C8, 199);                   /* VTOTAL */
        wr16(BEAMCON0, (uint16_t)((mach.pal ? 0x0020 : 0) | 0x0080 | 0x0800));
        for (int k = 0; k < 3; k++) {       /* frames end at the new total */
            unsigned v0 = beam_v(beam());
            while (beam_v(beam()) >= v0 && beam_v(beam()) != 0)
                ;
        }
        unsigned mv3 = 0, mh3 = 0, w3 = 0, lv3 = beam_v(beam());
        unsigned lof3 = rd16(VPOSR) >> 15;      /* without LACE it stays put */
        while (w3 < 6) {
            uint32_t bb = beam();
            unsigned v = beam_v(bb), h = beam_h(bb);
            if (v < lv3) w3++;
            lv3 = v;
            if (v > mv3) mv3 = v;
            if (h > mh3) mh3 = h;
        }
        for (long i = 0; i < 200000; i++) {
            unsigned h = rd16(VHPOSR) & 0xFF;
            if (h > mh3) mh3 = h;
        }
        wr16(BEAMCON0, mach.pal ? 0x0020 : 0x0000);
        wait_frame();
        wait_frame();
        /* $B1 or $B2: the CPU's reads land on even colour clocks on the
         * FPGA, but a real A4000's 68060 has read both */
        check(mv3 + 1 == 200 + lof3 && (mh3 == 0xB2 || mh3 == 0xB1), "beam.varbeam",
              "VARBEAMEN with VTOTAL 199 and HTOTAL $B2, LOF %u: frames of %u lines, last colour clock "
              "$%02x (%u and $B1 or $B2 expected)", lof3, mv3 + 1, mh3, 200 + lof3);
    }
}
