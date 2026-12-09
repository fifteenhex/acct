/*
 * irq.h -- the kit's interrupt handlers (irq.c).
 */
#ifndef ACCT_IRQ_H
#define ACCT_IRQ_H

#include <stdint.h>

struct irq_event {
    uint8_t  level;     /* 1..6 */
    uint8_t  icr;       /* the CIA's ICR, for levels 2 and 6 */
    uint16_t bits;      /* INTREQR & INTENAR at that level */
    uint32_t beam;      /* beam() on entry */
};

#define IRQ_EVENTS 64
extern struct irq_event irq_ev[IRQ_EVENTS];
extern volatile unsigned irq_n;

void irq_install(void);     /* with the machine taken */
void irq_remove(void);      /* INTENA all off, the OS's vectors back */
void irq_reset(void);       /* forget the events */

#endif
