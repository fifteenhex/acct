/*
 * t_disk.c -- the floppy: CIA control lines, disk DMA with sync, and the
 * MFM it brings in, read from the disk the kit booted from.
 *
 * DF0 is driven directly (CIA-B port B: /STEP 0, /DIR 1, /SIDE 2, /SEL0
 * 3, /MTR 7; CIA-A port A: /CHNG 2, /WPRO 3, /TK0 4, /RDY 5), stepped to
 * track 0 counting the steps, track 0 is read by DMA with WORDSYNC on
 * $4489, every sector is decoded and checked, and the head is stepped
 * back to where it was so trackdisk.device's idea of it stays true.
 *
 * The decoding is the AmigaDOS track format (the ROM Kernel Manual's
 * trackdisk chapter): after two $4489 syncs an info long (format $FF,
 * track, sector, sectors to the gap), sixteen bytes of label, a header
 * checksum and a data checksum, then 512 bytes of data -- each split into
 * its odd and even bits, odd first.
 */
#include <stdio.h>
#include <string.h>
#include "acct.h"

#define PRB_STEP 0x01
#define PRB_DIR  0x02
#define PRB_SIDE 0x04
#define PRB_SEL0 0x08
#define PRB_MTR  0x80
#define PRA_TK0  0x10
#define PRA_RDY  0x20

#define TRACK_WORDS 0x1900              /* 12800 bytes, more than a track */

static uint8_t prb_saved;

static void lines(unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        unsigned v = beam_v(beam());
        while (beam_v(beam()) == v)
            ;
    }
}

static void prb(uint8_t v)
{
    cia_wr(CIAB_BASE, CIA_PRB, v);
}

/* The motor is latched from /MTR when the drive is selected. */
static void motor(int on)
{
    uint8_t base = (uint8_t)(0xFF & ~(on ? PRB_MTR : 0));
    prb(base);
    prb((uint8_t)(base & ~PRB_SEL0));
    prb(base);
    prb((uint8_t)(base & ~PRB_SEL0));      /* stay selected */
}

static void step(int outward)
{
    uint8_t sel = (uint8_t)(0xFF & ~PRB_MTR & ~PRB_SEL0);
    uint8_t dir = outward ? sel : (uint8_t)(sel & ~PRB_DIR);   /* /DIR low = inward */
    prb(dir);
    lines(1);
    prb((uint8_t)(dir & ~PRB_STEP));
    prb(dir);
    lines(50);                          /* about 3 ms */
}

static int at_track0(void)
{
    return !(cia_rd(CIAA_BASE, CIA_PRA) & PRA_TK0);
}

static uint32_t mfm_long(const uint16_t *odd, const uint16_t *even)
{
    uint32_t o = ((uint32_t)odd[0] << 16) | odd[1];
    uint32_t e = ((uint32_t)even[0] << 16) | even[1];
    return ((o & 0x55555555u) << 1) | (e & 0x55555555u);
}

void t_disk(void)
{
    chip_reset();
    uint16_t *buf = chip_alloc(TRACK_WORDS * 2 + 16);
    if (!buf) {
        fail("disk", "no chip RAM");
        return;
    }
    prb_saved = cia_rd(CIAB_BASE, CIA_PRB);
    cia_wr(CIAB_BASE, CIA_DDRB, 0xFF);

    /* ---- the motor ---- */
    motor(1);
    uint32_t t0 = beam();
    long spin = -1;
    for (unsigned f = 0, lastv = beam_v(t0); f < 100; ) {
        if (!(cia_rd(CIAA_BASE, CIA_PRA) & PRA_RDY)) {
            uint32_t t1 = beam();
            long d = (long)beam_v(t1) - (long)beam_v(t0);
            spin = (long)f * mach.frame + d;
            break;
        }
        unsigned v = beam_v(beam());
        if (v < lastv) f++;
        lastv = v;
    }
    if (spin < 0)
        meas("disk.ready", "/RDY never came in two seconds with the motor on (some drives do not drive it)");
    else
        meas("disk.ready", "/RDY %ld lines after the motor was switched on", spin);
    lines(mach.frame * 25);             /* half a second, whatever /RDY said */

    /* ---- to track 0, counting ---- */
    int steps = 0;
    while (!at_track0() && steps < 90) {
        step(1);
        steps++;
    }
    check(at_track0(), "disk.track0", "/TK0 after %d steps outward", steps);
    if (!at_track0())
        goto out;
    prb((uint8_t)(0xFF & ~PRB_MTR & ~PRB_SEL0));    /* side 0 (/SIDE high), selected */
    lines(10);

    /* ---- one track by DMA, word-synced on $4489 ---- */
    wr16(DSKLEN, 0x4000);
    wr16(ADKCON, 0x7F00);
    wr16(ADKCON, 0x8000 | 0x1000 | 0x0400 | 0x0100);  /* MFMPREC, WORDSYNC, FAST */
    wr16(DSKSYNC, 0x4489);
    wrptr(DSKPT, buf);
    wr16(INTREQ, 0x1002);                /* DSKBLK, DSKSYN */
    wr16(DMACON, DMAF_SETCLR | DMAF_DISK);
    wr16(DSKLEN, 0x8000 | TRACK_WORDS);
    wr16(DSKLEN, 0x8000 | TRACK_WORDS);
    uint32_t r0 = beam();
    unsigned f = 0, lastv = beam_v(r0);
    int synced = 0, done = 0;
    while (f < 50) {
        uint16_t rq = rd16(INTREQR);
        synced |= (rq & 0x1000) != 0;
        if (rq & 0x0002) { done = 1; break; }
        unsigned v = beam_v(beam());
        if (v < lastv) f++;
        lastv = v;
    }
    uint32_t r1 = beam();
    wr16(DSKLEN, 0x4000);
    wr16(DMACON, DMAF_DISK);
    check(synced, "disk.dsksyn", "DSKSYN set when the sync word went by");
    check(done, "disk.dskblk", "DSKBLK at the end of a %d-word read%s", TRACK_WORDS,
          done ? "" : " (it never came)");
    if (done) {
        long lns = (long)f * mach.frame + (long)beam_v(r1) - (long)beam_v(r0);
        meas("disk.read.time", "a %d-word read took %ld lines (%ld.%02ld frames)",
             TRACK_WORDS, lns, lns / mach.frame, (lns % mach.frame) * 100 / mach.frame);
    }

    /* ---- the sectors ---- */
    {
        int found = 0, hdr_ok = 0, dat_ok = 0, trk_ok = 0;
        unsigned seen = 0;
        int dos = 0;
        for (int i = 0; i + 4 + 544 < TRACK_WORDS; i++) {
            if (buf[i] != 0x4489 || (i + 1 < TRACK_WORDS && buf[i + 1] == 0x4489))
                continue;
            /* buf[i] is the last sync word; the sector follows */
            const uint16_t *p = &buf[i + 1];
            uint32_t info = mfm_long(p, p + 2);
            uint32_t hsum = 0, dsum = 0;
            for (int k = 0; k < 10; k++)
                hsum ^= ((uint32_t)p[2 * k] << 16) | p[2 * k + 1];
            hsum &= 0x55555555u;
            uint32_t hck = mfm_long(p + 20, p + 22);
            uint32_t dck = mfm_long(p + 24, p + 26);
            const uint16_t *d = p + 28;
            for (int k = 0; k < 256; k++)
                dsum ^= ((uint32_t)d[2 * k] << 16) | d[2 * k + 1];
            dsum &= 0x55555555u;
            unsigned fmt = info >> 24, trk = (info >> 16) & 0xFF, sec = (info >> 8) & 0xFF;
            if (fmt != 0xFF || sec > 10 || (seen & (1u << sec)))
                continue;
            seen |= 1u << sec;
            found++;
            hdr_ok += hsum == hck;
            dat_ok += dsum == dck;
            trk_ok += trk == 0;
            if (sec == 0 && dsum == dck) {
                uint32_t first = mfm_long(d, d + 256);
                dos = (first >> 8) == 0x444F53;    /* "DOS" */
            }
            i += 540;
        }
        check(found == 11, "disk.sectors", "%d of the 11 sectors of track 0 found", found);
        check(found && hdr_ok == found && dat_ok == found, "disk.checksums",
              "header checksums %d, data checksums %d right of %d", hdr_ok, dat_ok, found);
        check(found && trk_ok == found, "disk.trackno", "%d of %d sectors say track 0", trk_ok, found);
        check(dos, "disk.bootblock", "sector 0 begins with \"DOS\"");
    }

out:
    /* back to where the head was, and the motor off */
    for (int i = 0; i < steps; i++)
        step(0);
    motor(0);
    prb(0xFF);
    prb(prb_saved);
    wr16(ADKCON, 0x7F00);
}
