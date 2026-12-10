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
    serial_line("acct: chip IDs read, asking graphics.library");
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
    serial_line("acct 0.1 -- Amiga chipset compliance test: started");
    trap_install();
    printf("acct 0.1 -- Amiga chipset compliance test\n");
    serial_line("acct: identify");
    identify();
    serial_line("acct: identified");
    {
        char l[96];
        snprintf(l, sizeof l, "acct: Agnus/Alice ID $%02x (%s), DENISEID $%02x, %s",
                 mach.agnus_id, mach.pal ? "PAL" : "NTSC", mach.denise_id,
                 mach.aga ? "AGA" : "not AGA");
        serial_line(l);
    }
    if (!chip_alloc(16)) {
        printf("not enough chip RAM\n");
        trap_remove();
        return 20;
    }
    printf("running the tests: about eight minutes, the background a colour per test;\n"
           "each result also goes out of the serial port (9600 8N1) as it is made\n");
    serial_line("acct: taking the machine; a line per test follows");
    if (!take()) {
        printf("graphics.library would not open\n");
        trap_remove();
        return 20;
    }
    progress("ident", 1); t_ident();
    progress("beam", 2); t_beam();
    progress("irq", 3); t_irq();
    progress("copper", 4); t_copper();
    progress("blitter", 5); t_blitter();
    progress("cia", 6); t_cia();
    progress("cia2", 7); t_cia2();
    progress("audio", 8); t_audio();
    progress("collide", 9); t_collide();
    progress("sprite", 10); t_sprite();
    progress("ddf", 11); t_ddf();
    progress("diw", 12); t_diw();
    progress("aga", 13); t_aga();
    progress("disk", 14); t_disk();
    progress("input", 15); t_input();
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
    trap_remove();
    return nf ? 5 : 0;
}
