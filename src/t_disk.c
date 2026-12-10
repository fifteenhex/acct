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
static uint8_t selbit = PRB_SEL0;    /* the drive being driven: /SEL0 or /SEL1 */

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
    prb((uint8_t)(base & ~selbit));
    prb(base);
    prb((uint8_t)(base & ~selbit));      /* stay selected */
}

static void step(int outward)
{
    uint8_t sel = (uint8_t)(0xFF & ~PRB_MTR & ~selbit);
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

struct trk {
    int synced, done, found, hdr_ok, dat_ok, trk_ok, dos, track, dmaon, dmaoff;
    long lines;
};

/* One track off the selected drive's head `side` (0 lower, 1 upper), by
 * DMA word-synced on $4489, its sectors decoded and checked. */
static struct trk read_track(uint16_t *buf, int side)
{
    struct trk r = { 0 };
    prb((uint8_t)(0xFF & ~PRB_MTR & ~selbit & ~(side ? PRB_SIDE : 0)));
    lines(2);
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
    r.dmaon = (rd16(DSKBYTR) & 0x4000) != 0;
    while (f < 50) {
        uint16_t rq = rd16(INTREQR);
        r.synced |= (rq & 0x1000) != 0;
        if (rq & 0x0002) { r.done = 1; break; }
        unsigned v = beam_v(beam());
        if (v < lastv) f++;
        lastv = v;
    }
    uint32_t r1 = beam();
    wr16(DSKLEN, 0x4000);
    wr16(DMACON, DMAF_DISK);
    r.dmaoff = !(rd16(DSKBYTR) & 0x4000);
    r.lines = (long)f * mach.frame + (long)beam_v(r1) - (long)beam_v(r0);
    r.track = -1;
    if (!r.done)
        return r;
    unsigned seen = 0;
    for (int i = 0; i + 4 + 544 < TRACK_WORDS; i++) {
        if (buf[i] != 0x4489 || (i + 1 < TRACK_WORDS && buf[i + 1] == 0x4489))
            continue;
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
        r.found++;
        r.hdr_ok += hsum == hck;
        r.dat_ok += dsum == dck;
        if (r.track < 0) r.track = (int)trk;
        r.trk_ok += (int)trk == r.track;
        if (sec == 0 && dsum == dck) {
            uint32_t first = mfm_long(d, d + 256);
            r.dos = (first >> 8) == 0x444F53;    /* "DOS" */
        }
        i += 540;
    }
    return r;
}

/* Every track: all 80 cylinders, both heads, from cylinder 0. Each read
 * must give the eleven sectors of that track with both checksums right
 * and the track number in the header -- what a game loading a whole disk
 * does, and what one drive's worth of wrong track buffering would break.
 * Leaves the head on cylinder 79. */
static void sweep(uint16_t *buf, const char *name)
{
    int good = 0, first_bad = -1;
    struct trk bad = { 0 };
    for (int cyl = 0; cyl < 80; cyl++) {
        if (cyl) step(0);
        for (int side = 0; side < 2; side++) {
            struct trk r = read_track(buf, side);
            int t = cyl * 2 + side;
            int ok = r.done && r.found == 11 && r.hdr_ok == 11 && r.dat_ok == 11 && r.trk_ok == 11;
            if (r.found) ok &= r.track == t;
            if (ok) good++;
            else if (first_bad < 0) { first_bad = t; bad = r; }
        }
    }
    if (first_bad < 0)
        pass(name, "all 160 tracks read whole: 11 sectors, both checksums, the right track number");
    else
        fail(name, "%d of 160 tracks read whole; the first bad is %d: %d sectors, "
             "%d/%d checksums, %d with its number (it said %d)", good, first_bad, bad.found,
             bad.hdr_ok, bad.dat_ok, bad.trk_ok, bad.track);
}

/* DF1, if there is a disk in it: the same sweep through /SEL1, so a disk
 * a game loads from a second drive is checked as well. Nothing is
 * reported as a fault when there is no drive or no disk. */
static void df1(uint16_t *buf)
{
    selbit = 0x10;
    motor(1);
    lines(mach.frame * 25);
    int steps = 0;
    while (!at_track0() && steps < 90) {
        step(1);
        steps++;
    }
    if (!at_track0()) {
        info("disk.df1", "no /TK0 from DF1 in 90 steps: no second drive");
    } else {
        struct trk r = read_track(buf, 0);
        if (!r.found)
            info("disk.df1", "DF1 answers but track 0 has no sectors: no disk in it");
        else {
            sweep(buf, "disk.df1.alltracks");
            steps -= 79;
        }
    }
    for (int i = 0; i < steps; i++)
        step(0);
    for (int i = 0; i > steps; i--)
        step(1);
    motor(0);
    prb(0xFF);
    selbit = PRB_SEL0;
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
    prb((uint8_t)(0xFF & ~PRB_MTR & ~selbit));    /* side 0 (/SIDE high), selected */
    lines(10);

    /* ---- one track by DMA, word-synced on $4489 ---- */
    {
        struct trk r = read_track(buf, 0);
        check(r.synced, "disk.dsksyn", "DSKSYN set when the sync word went by");
        check(r.done, "disk.dskblk", "DSKBLK at the end of a %d-word read%s", TRACK_WORDS,
              r.done ? "" : " (it never came)");
        if (r.done)
            meas("disk.read.time", "a %d-word read took %ld lines (%ld.%02ld frames)",
                 TRACK_WORDS, r.lines, r.lines / mach.frame, (r.lines % mach.frame) * 100 / mach.frame);
        check(r.found == 11, "disk.sectors", "%d of the 11 sectors of track 0 found", r.found);
        check(r.found && r.hdr_ok == r.found && r.dat_ok == r.found, "disk.checksums",
              "header checksums %d, data checksums %d right of %d", r.hdr_ok, r.dat_ok, r.found);
        check(r.found && r.trk_ok == r.found && r.track == 0, "disk.trackno", "%d of %d sectors say track %d, 0 expected", r.trk_ok, r.found, r.track);
        check(r.dos, "disk.bootblock", "sector 0 begins with \"DOS\"");
        check(r.dmaon && r.dmaoff, "disk.dskbytr.dmaon",
              "DSKBYTR's DMAON during the read %s, after it %s (set, then clear expected)",
              r.dmaon ? "set" : "clear", r.dmaoff ? "clear" : "set");
    }

    /* ---- every track: all 80 cylinders, both heads ---- */
    sweep(buf, "disk.alltracks");
    steps -= 79;                        /* the head is on cylinder 79 now */

out:
    /* back to where the head was, and the motor off */
    for (int i = 0; i < steps; i++)
        step(0);
    for (int i = 0; i > steps; i--)
        step(1);
    motor(0);
    prb(0xFF);
    df1(buf);
    prb(prb_saved);
    wr16(ADKCON, 0x7F00);
}
