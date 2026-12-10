/*
 * trap.c -- a processor exception in acct's task, reported on the serial
 * port before AmigaOS shows its requester.
 *
 * exec calls a task's tc_TrapCode in supervisor mode with the trap
 * number above the exception frame. This one sends the number, the
 * frame, the words at the faulting PC and the top of the user stack
 * (where the return addresses into acct are), then goes on to the
 * handler that was there, so the machine behaves as it did.
 */
#include <stdint.h>
#include <amigaos.h>
#include "acct.h"

#define TC_TRAPCODE 50          /* struct Task */

int main(void);
void *acct_old_trap;
void acct_trap(void);
void acct_trap_report(uint32_t num, uint16_t *frame, uint32_t *usp);

__asm__(
"   .globl acct_trap\n"
"acct_trap:\n"
"   movem.l %d0-%d1/%a0-%a1,-(%sp)\n"
"   move.l  %usp,%a0\n"
"   move.l  %a0,-(%sp)\n"           /* usp */
"   pea     24(%sp)\n"              /* the frame, above the trap number */
"   move.l  24(%sp),-(%sp)\n"       /* the trap number */
"   jsr     acct_trap_report\n"
"   lea     12(%sp),%sp\n"
"   movem.l (%sp)+,%d0-%d1/%a0-%a1\n"
"   move.l  acct_old_trap,-(%sp)\n"
"   rts\n");

static void hex(char *p, uint32_t v, int n)
{
    for (int i = n - 1; i >= 0; i--, v >>= 4)
        p[i] = "0123456789ABCDEF"[v & 15];
}

static void line_hex(const char *label, const void *base, int n, int size)
{
    char l[128];
    int k = 0;
    while (*label)
        l[k++] = *label++;
    for (int i = 0; i < n && k < 110; i++) {
        uint32_t v = size == 2 ? ((const uint16_t *)base)[i] : ((const uint32_t *)base)[i];
        l[k++] = ' ';
        hex(l + k, v, size * 2);
        k += size * 2;
    }
    l[k] = 0;
    serial_line(l);
}

void acct_trap_report(uint32_t num, uint16_t *frame, uint32_t *usp)
{
    uint32_t a[3] = { num, (uint32_t)main, (uint32_t)usp };
    line_hex("TRAP vector, main, usp:", a, 3, 4);
    line_hex("TRAP frame (SR PC.h PC.l fmt ...):", frame, 8, 2);
    uint32_t pc = ((uint32_t)frame[1] << 16) | frame[2];
    if (!(pc & 1) && pc < 0x10000000)
        line_hex("TRAP words at PC:", (const void *)pc, 8, 2);
    if (!((uint32_t)usp & 1))
        line_hex("TRAP user stack:", usp, 24, 4);
}

static char *this_task(void)
{
    register void *base __asm__("a6") = amigaos_execbase();
    register void *n __asm__("a1") = 0;
    register char *ret __asm__("d0");

    __asm__ volatile("jsr -294(%%a6)"          /* FindTask */
                     : "=r"(ret), "+r"(n)
                     : "r"(base)
                     : "d1", "a0", "cc", "memory");
    return ret;
}

void trap_install(void)
{
    char *task = this_task();
    acct_old_trap = *(void **)(task + TC_TRAPCODE);
    *(void **)(task + TC_TRAPCODE) = (void *)acct_trap;
}

void trap_remove(void)
{
    char *task = this_task();
    *(void **)(task + TC_TRAPCODE) = acct_old_trap;
}
