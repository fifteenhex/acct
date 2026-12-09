/*
 * acct -- Amiga chipset compliance test.
 *
 * Takes the machine, runs the self-checking tests, gives it back and
 * prints the results; then, on request, the visual screens.
 */
#include <stdio.h>
#include <amigaos.h>
#include "acct.h"

AMIGA_VERSTAG("acct", "0.1", "09.12.2026");

static void identify(void)
{
    /* From the chips, not from graphics.library: a chipset test should
     * believe the chip. Lisa reads $F8 in DENISEID's low byte every
     * time; an OCS Denise does not drive it at all. */
    mach.agnus_id = (rd16(VPOSR) >> 8) & 0x7F;
    mach.ecs_agnus = mach.agnus_id >= 0x20;
    mach.pal = !(mach.agnus_id & 0x10);
    mach.lines = mach.pal ? 313 : 263;
    mach.frame = mach.lines;
    mach.denise_id = rd16(DENISEID) & 0xFF;
    int lisa = 1;
    for (int i = 0; i < 16; i++)
        lisa &= (rd16(DENISEID) & 0xFF) == 0xF8;
    mach.aga = lisa;
    mach.chiprevbits = amigaos_chiprevbits();
    /* Kickstart 3.1's graphics.library decides there is a Lisa from 17
     * reads of DENISEID, each after a read of INTENAR, all the same WORD
     * and none with a low nibble of 9 (what a floating bus would hold
     * after INTENA was written with 9); otherwise it takes the chip for
     * an OCS Denise. The same, here, keeping what differed. */
    {
        uint16_t first = rd16(DENISEID), d = first;
        int ok = 1;
        for (int i = 0; i < 17 && ok; i++) {
            (void)rd16(INTENAR);
            d = rd16(DENISEID);
            ok = d == first && (d & 0xF) != 9;
        }
        mach.deniseid_w[0] = first;
        mach.deniseid_w[1] = d;
        mach.deniseid_ks = ok;
    }
    if (mach.aga != amigaos_aga())
        printf("note: graphics.library says %s, DENISEID says %s%s\n",
               amigaos_aga() ? "AGA" : "not AGA", mach.aga ? "AGA" : "not AGA",
               mach.aga ? " (no SetPatch has run SetChipRev)" : "");
}

int main(void)
{
    printf("acct 0.1 -- Amiga chipset compliance test\n");
    identify();
    if (!chip_alloc(16)) {
        printf("not enough chip RAM\n");
        return 20;
    }
    printf("running the tests: the screen goes dark for about a minute\n");
    if (!take()) {
        printf("graphics.library would not open\n");
        return 20;
    }
    t_ident();
    t_beam();
    t_irq();
    t_copper();
    t_blitter();
    t_cia();
    t_cia2();
    t_audio();
    t_collide();
    t_sprite();
    t_ddf();
    t_diw();
    t_aga();
    t_disk();
    t_input();
    give();

    report_print();
    unsigned np, nf;
    report_counts(&np, &nf);
    printf("\n%u passed, %u failed\n", np, nf);

    printf("\nvisual screens -- each should look like this:\n");
    visual_list();
    printf("\nleft mouse button: show them (left again for the next, right to stop)\n"
           "right mouse button: finish\n");
    while (!lmb() && !rmb())
        ;
    if (lmb() && take()) {
        visual_run();
        give();
    }
    printf("done\n");
    return nf ? 5 : 0;
}
