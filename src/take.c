/*
 * take.c -- take the machine from AmigaOS and give it back.
 *
 * The usual order: graphics.library's view off and the blitter owned
 * while the OS can still schedule, then multitasking and interrupts off
 * and every DMA channel stopped; the reverse to give it back. Nothing in
 * between uses the OS. The data cache is turned off for the duration,
 * because every check here reads chip RAM that a DMA channel wrote.
 */
#include <string.h>
#include <amigaos.h>
#include "acct.h"

struct machine mach;

#define LVO_OpenLibrary   (-552)
#define LVO_CloseLibrary  (-414)
#define LVO_LoadView      (-222)
#define LVO_WaitBlit      (-228)
#define LVO_WaitTOF       (-270)
#define LVO_OwnBlitter    (-456)
#define LVO_DisownBlitter (-462)

#define GFX_ACTIVIEW      34
#define GFX_COPINIT       38

static void *gfx;
static void *oldview;
static uint16_t s_dmacon, s_intena, s_adkcon;
static unsigned long s_cache;

static void *open_library(const char *name)
{
    register void *base __asm__("a6") = amigaos_execbase();
    register const char *n __asm__("a1") = name;
    register void *ret __asm__("d0") = 0;

    __asm__ volatile("jsr %c2(%%a6)"
                     : "+r"(ret), "+r"(n)
                     : "i"(LVO_OpenLibrary), "r"(base)
                     : "d1", "a0", "cc", "memory");
    return ret;
}

static void close_library(void *lib)
{
    register void *base __asm__("a6") = amigaos_execbase();
    register void *l __asm__("a1") = lib;

    __asm__ volatile("jsr %c1(%%a6)"
                     : "+r"(l)
                     : "i"(LVO_CloseLibrary), "r"(base)
                     : "d0", "d1", "a0", "cc", "memory");
}

/* A graphics.library call with no argument, or one in a1. */
#define gfx_call(lvo, arg) do {                                         \
        register void *base_ __asm__("a6") = gfx;                       \
        register void *a1_ __asm__("a1") = (arg);                       \
        __asm__ volatile("jsr %c2(%%a6)"                                \
                         : "+r"(a1_)                                    \
                         : "r"(base_), "i"(lvo)                         \
                         : "d0", "d1", "a0", "cc", "memory");           \
    } while (0)

int take(void)
{
    gfx = open_library("graphics.library");
    if (!gfx)
        return 0;
    oldview = *(void **)((char *)gfx + GFX_ACTIVIEW);
    gfx_call(LVO_OwnBlitter, 0);
    gfx_call(LVO_WaitBlit, 0);
    gfx_call(LVO_LoadView, 0);
    gfx_call(LVO_WaitTOF, 0);
    gfx_call(LVO_WaitTOF, 0);
    s_cache = amigaos_cachecontrol(0, AMIGA_CACRF_ENABLE_D);
    amigaos_forbid();
    amigaos_disable();

    s_dmacon = rd16(DMACONR);
    s_intena = rd16(INTENAR);
    s_adkcon = rd16(ADKCONR);
    wr16(INTENA, 0x7FFF);
    wr16(INTREQ, 0x7FFF);
    wr16(INTREQ, 0x7FFF);
    wait_blit();
    wr16(DMACON, 0x7FFF);
    wr16(DMACON, DMAF_SETCLR | DMAF_MASTER);
    wr16(ADKCON, 0x7FFF);
    wr16(BPLCON0, 0x0200);
    wr16(BPLCON1, 0);
    wr16(BPLCON2, 0);
    if (mach.aga) {
        wr16(FMODE, 0);
        wr16(BPLCON3, 0x0C00);
        wr16(BPLCON4, 0x0011);
    }
    wr16(COLOR00, 0x000);
    return 1;
}

void give(void)
{
    wait_blit();
    wr16(DMACON, 0x7FFF);
    wr16(INTENA, 0x7FFF);
    wr16(INTREQ, 0x7FFF);
    for (int i = 0; i < 4; i++)
        wr16(AUD0VOL + 16 * i, 0);
    if (mach.aga)
        wr16(FMODE, 0);
    wr16(CLXCON, 0);
    wrptr(COP1LC, *(void **)((char *)gfx + GFX_COPINIT));
    wr16(COPJMP1, 0);
    wr16(ADKCON, 0x7FFF);
    wr16(ADKCON, DMAF_SETCLR | (s_adkcon & 0x7FFF));
    wr16(DMACON, DMAF_SETCLR | (s_dmacon & 0x07FF));
    wr16(INTENA, INTF_SETCLR | (s_intena & 0x3FFF));

    amigaos_enable();
    amigaos_permit();
    amigaos_cachecontrol(s_cache, AMIGA_CACRF_ENABLE_D);
    gfx_call(LVO_LoadView, oldview);
    gfx_call(LVO_WaitTOF, 0);
    gfx_call(LVO_WaitTOF, 0);
    gfx_call(LVO_DisownBlitter, 0);
    close_library(gfx);
    gfx = 0;
}

/* ---- chip RAM ------------------------------------------------------------- */

#define CHIP_BYTES (320UL * 1024)

static uint8_t *chip_base, *chip_next;

void *chip_alloc(unsigned long bytes)
{
    if (!chip_base) {
        chip_base = amigaos_allocmem(CHIP_BYTES + 8, AMIGA_MEMF_CHIP | AMIGA_MEMF_CLEAR);
        if (!chip_base)
            return 0;
        chip_next = chip_base;
    }
    /* eight bytes: an FMODE 3 bitplane fetch is 64 bits and wants its
     * pointer on a 64-bit boundary */
    uint8_t *p = (uint8_t *)(((uint32_t)chip_next + 7) & ~7UL);
    if (p + bytes > chip_base + CHIP_BYTES)
        return 0;
    chip_next = p + bytes;
    memset(p, 0, bytes);
    return p;
}

void chip_reset(void)
{
    chip_next = chip_base;
}

/* ---- waits ---------------------------------------------------------------- */

void wait_line(unsigned v)
{
    while (beam_v(beam()) != v)
        ;
}

void wait_frame(void)
{
    while (beam_v(beam()) == 0)
        ;
    while (beam_v(beam()) != 0)
        ;
}

void wait_blit(void)
{
    (void)rd16(DMACONR);        /* the A1000's first read is early */
    (void)POLL(!(rd16(DMACONR) & DMAF_BBUSY), POLL_LIMIT);
}

int lmb(void)
{
    return !(cia_rd(CIAA_BASE, CIA_PRA) & 0x40);
}

int rmb(void)
{
    return !(rd16(POTGOR) & 0x0400);
}
