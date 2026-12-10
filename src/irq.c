/*
 * irq.c -- the kit's own interrupt handlers, for the tests that need the
 * 68k to take an interrupt rather than poll for one.
 *
 * irq_install() puts a handler on each of the six autovectors (levels 1
 * to 6) at the vector base, wherever the CPU has it; irq_remove() puts
 * the OS's back. Both run with the machine taken, so with INTENA's
 * master bit off nothing is taken until a test turns it on.
 *
 * Each handler records what it saw -- its level, INTREQR & INTENAR, the
 * beam, and for levels 2 and 6 the CIA's ICR (reading it is what clears
 * the CIA's interrupt) -- and clears the requests it serviced, so it is
 * not taken again for them.
 */
#include <amigaos.h>
#include "acct.h"
#include "irq.h"

struct irq_event irq_ev[IRQ_EVENTS];
volatile unsigned irq_n;

static volatile uint32_t *vbr;
static uint32_t saved[6];

/* Supervisor() runs this in supervisor mode; MOVEC VBR,D0 then RTE. The
 * opcodes are written out because the program is built for a 68000,
 * which has no VBR, and this is only called on a 68010 or later. */
__asm__(
    "    .text\n"
    "    .even\n"
    "acct_getvbr:\n"
    "    .short 0x4e7a, 0x0801\n"       /* movec vbr,d0 */
    "    rte\n");
extern char acct_getvbr[];

static uint32_t get_vbr(void)
{
    if (!(amigaos_attnflags() & (1 << AMIGA_AFB_68010)))
        return 0;                       /* a 68000: the vectors are at 0 */
    register void *base __asm__("a6") = amigaos_execbase();
    register void *fn __asm__("a5") = acct_getvbr;
    register uint32_t ret __asm__("d0");
    __asm__ volatile("jsr -30(%%a6)"    /* Supervisor() */
                     : "=r"(ret)
                     : "r"(base), "r"(fn)
                     : "d1", "a0", "a1", "cc", "memory");
    return ret;
}

static void record(unsigned level, uint16_t bits, uint8_t icr)
{
    unsigned n = irq_n;
    if (n < IRQ_EVENTS) {
        irq_ev[n].level = (uint8_t)level;
        irq_ev[n].icr = icr;
        irq_ev[n].bits = bits;
        irq_ev[n].beam = beam();
        irq_n = n + 1;
    }
}

/* What is pending and enabled at a level. */
static uint16_t pending(uint16_t level_bits)
{
    return rd16(INTREQR) & rd16(INTENAR) & level_bits;
}

#define LEVEL_BITS_1 0x0007     /* TBE, DSKBLK, SOFT */
#define LEVEL_BITS_2 0x0008     /* PORTS */
#define LEVEL_BITS_3 0x0070     /* COPER, VERTB, BLIT */
#define LEVEL_BITS_4 0x0780     /* AUD0-3 */
#define LEVEL_BITS_5 0x1800     /* RBF, DSKSYN */
#define LEVEL_BITS_6 0x2000     /* EXTER */

#define HANDLER(n, extra)                                               \
    static void __attribute__((interrupt_handler)) h##n(void)           \
    {                                                                   \
        uint16_t b = pending(LEVEL_BITS_##n);                           \
        uint8_t icr = 0;                                                \
        extra;                                                          \
        record(n, b, icr);                                              \
        wr16(INTREQ, b ? b : LEVEL_BITS_##n);                           \
        wr16(INTREQ, b ? b : LEVEL_BITS_##n);                           \
    }

HANDLER(1, )
HANDLER(2, icr = cia_rd(CIAA_BASE, CIA_ICR))
HANDLER(3, )
HANDLER(4, )
HANDLER(5, )
HANDLER(6, icr = cia_rd(CIAB_BASE, CIA_ICR))

void irq_install(void)
{
    static void (*const h[6])(void) = { h1, h2, h3, h4, h5, h6 };
    vbr = (volatile uint32_t *)get_vbr();
    for (int i = 0; i < 6; i++) {
        saved[i] = vbr[25 + i];
        vbr[25 + i] = (uint32_t)h[i];
    }
    amigaos_cacheclearu();
    irq_n = 0;
}

void irq_remove(void)
{
    wr16(INTENA, 0x7FFF);
    for (int i = 0; i < 6; i++)
        vbr[25 + i] = saved[i];
    amigaos_cacheclearu();
}

void irq_reset(void)
{
    irq_n = 0;
}
