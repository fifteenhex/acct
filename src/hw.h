/*
 * hw.h -- the custom chips and the CIAs, by address.
 *
 * Register names and offsets are the Hardware Reference Manual's (third
 * edition, appendix A) plus the AGA additions (FMODE, BPLCON3/4,
 * DIWHIGH). Everything here is a plain volatile access; nothing goes
 * through the OS once the machine is ours (see take.c).
 */
#ifndef ACCT_HW_H
#define ACCT_HW_H

#include <stdint.h>

#define CUSTOM_BASE 0xDFF000UL

static inline void wr16(unsigned off, uint16_t v)
{
    *(volatile uint16_t *)(CUSTOM_BASE + off) = v;
}

static inline uint16_t rd16(unsigned off)
{
    return *(volatile uint16_t *)(CUSTOM_BASE + off);
}

/* A pointer register pair (xxxPTH/xxxPTL), high word first. */
static inline void wrptr(unsigned off, const void *p)
{
    uint32_t a = (uint32_t)p;
    wr16(off, (uint16_t)(a >> 16));
    wr16(off + 2, (uint16_t)a);
}

enum {
    BLTDDAT = 0x000, DMACONR = 0x002, VPOSR = 0x004, VHPOSR = 0x006,
    DSKDATR = 0x008, JOY0DAT = 0x00A, JOY1DAT = 0x00C, CLXDAT = 0x00E,
    ADKCONR = 0x010, POT0DAT = 0x012, POT1DAT = 0x014, POTGOR = 0x016,
    SERDATR = 0x018, DSKBYTR = 0x01A, INTENAR = 0x01C, INTREQR = 0x01E,
    DSKPT = 0x020, DSKLEN = 0x024, DSKDAT = 0x026, REFPTR = 0x028,
    VPOSW = 0x02A, VHPOSW = 0x02C, COPCON = 0x02E, SERDAT = 0x030,
    SERPER = 0x032, POTGO = 0x034, JOYTEST = 0x036,
    BLTCON0 = 0x040, BLTCON1 = 0x042, BLTAFWM = 0x044, BLTALWM = 0x046,
    BLTCPT = 0x048, BLTBPT = 0x04C, BLTAPT = 0x050, BLTDPT = 0x054,
    BLTSIZE = 0x058, BLTCON0L = 0x05A, BLTSIZV = 0x05C, BLTSIZH = 0x05E,
    BLTCMOD = 0x060, BLTBMOD = 0x062, BLTAMOD = 0x064, BLTDMOD = 0x066,
    BLTCDAT = 0x070, BLTBDAT = 0x072, BLTADAT = 0x074,
    DENISEID = 0x07C, DSKSYNC = 0x07E,
    COP1LC = 0x080, COP2LC = 0x084, COPJMP1 = 0x088, COPJMP2 = 0x08A,
    COPINS = 0x08C, DIWSTRT = 0x08E, DIWSTOP = 0x090, DDFSTRT = 0x092,
    DDFSTOP = 0x094, DMACON = 0x096, CLXCON = 0x098, INTENA = 0x09A,
    INTREQ = 0x09C, ADKCON = 0x09E,
    AUD0LC = 0x0A0, AUD0LEN = 0x0A4, AUD0PER = 0x0A6, AUD0VOL = 0x0A8,
    AUD0DAT = 0x0AA,
    BPL1PT = 0x0E0,
    BPLCON0 = 0x100, BPLCON1 = 0x102, BPLCON2 = 0x104, BPLCON3 = 0x106,
    BPL1MOD = 0x108, BPL2MOD = 0x10A, BPLCON4 = 0x10C, CLXCON2 = 0x10E,
    BPL1DAT = 0x110,
    SPR0PT = 0x120, SPR0POS = 0x140, SPR0CTL = 0x142,
    COLOR00 = 0x180,
    BEAMCON0 = 0x1DC, DIWHIGH = 0x1E4, FMODE = 0x1FC,
};

/* DMACON / DMACONR */
#define DMAF_SETCLR  0x8000
#define DMAF_BBUSY   0x4000
#define DMAF_BZERO   0x2000
#define DMAF_BLITHOG 0x0400
#define DMAF_MASTER  0x0200
#define DMAF_RASTER  0x0100
#define DMAF_COPPER  0x0080
#define DMAF_BLITTER 0x0040
#define DMAF_SPRITE  0x0020
#define DMAF_DISK    0x0010
#define DMAF_AUD0    0x0001
#define DMAF_ALL     0x01FF

/* INTENA / INTREQ */
#define INTF_SETCLR  0x8000
#define INTF_INTEN   0x4000
#define INTF_AUD0    0x0080
#define INTF_BLIT    0x0040
#define INTF_VERTB   0x0020
#define INTF_COPER   0x0010

/* The CIAs. CIA-A is on the odd bytes at $BFE001, CIA-B on the even
 * bytes at $BFD000; registers are $100 apart. */
#define CIAA_BASE 0xBFE001UL
#define CIAB_BASE 0xBFD000UL
enum {
    CIA_PRA = 0x000, CIA_PRB = 0x100, CIA_DDRA = 0x200, CIA_DDRB = 0x300,
    CIA_TALO = 0x400, CIA_TAHI = 0x500, CIA_TBLO = 0x600, CIA_TBHI = 0x700,
    CIA_TODLO = 0x800, CIA_TODMID = 0x900, CIA_TODHI = 0xA00,
    CIA_SDR = 0xC00, CIA_ICR = 0xD00, CIA_CRA = 0xE00, CIA_CRB = 0xF00,
};

static inline uint8_t cia_rd(unsigned long base, unsigned reg)
{
    return *(volatile uint8_t *)(base + reg);
}

static inline void cia_wr(unsigned long base, unsigned reg, uint8_t v)
{
    *(volatile uint8_t *)(base + reg) = v;
}

/* The beam, as one number: the line and the colour clock in it. VPOSR's
 * bits 2..0 are V10..V8; VHPOSR is V7..V0 and H8..H1. The two registers
 * are not latched together and the beam moves while they are read, so
 * VPOSR is read on both sides and the pair taken only if the high line
 * bits did not change in between. */
static inline uint32_t beam(void)
{
    uint16_t v1, hv, v2;
    do {
        v1 = rd16(VPOSR);
        hv = rd16(VHPOSR);
        v2 = rd16(VPOSR);
    } while ((v1 ^ v2) & 7);
    return ((uint32_t)(v1 & 7) << 16) | hv;
}

static inline unsigned beam_v(uint32_t b) { return (unsigned)(b >> 8) & 0x7FF; }
static inline unsigned beam_h(uint32_t b) { return (unsigned)b & 0xFF; }

/* Copper instructions. */
#define CMOVE(reg, val)   (uint16_t)(reg), (uint16_t)(val)
#define CWAIT(v, h)       (uint16_t)((((v) & 0xFF) << 8) | ((h) & 0xFE) | 1), 0xFFFE
#define CSKIP(v, h)       (uint16_t)((((v) & 0xFF) << 8) | ((h) & 0xFE) | 1), 0xFFFF
#define CEND              0xFFFF, 0xFFFE

#endif
