/*
 * acct.h -- the test kit's own interfaces: owning the machine, chip
 * memory, results.
 */
#ifndef ACCT_H
#define ACCT_H

#include <stdint.h>
#include "hw.h"

/* What the machine is, read once with the OS still running. */
struct machine {
    int      aga;           /* Lisa present (graphics.library says so) */
    int      ecs_agnus;     /* ECS Agnus or Alice */
    int      pal;           /* from Agnus's ID: its NTSC bit clear */
    unsigned agnus_id;      /* VPOSR bits 14..8 */
    unsigned denise_id;     /* DENISEID's low byte; $FF for an OCS Denise */
    unsigned lines;         /* the last line of a long frame + 1: 313 or 263 */
    unsigned frame;         /* lines in a frame as t_beam measured it (lines until then) */
    unsigned chiprevbits;   /* graphics.library's GfxBase->ChipRevBits0 */
    unsigned deniseid_w[2]; /* DENISEID's whole word, the first read and the first that differed */
    int      deniseid_ks;   /* Kickstart 3.1's own test of it passed */
};
extern struct machine mach;

/* take.c: the machine is the kit's between take() and give(). Display,
 * blitter, copper and interrupts are all off after take(); a test turns
 * on what it uses and turns it off again. */
int  take(void);            /* 0 if graphics.library would not open */
void give(void);

/* Chip RAM, from one block allocated before take(). chip_reset() hands
 * the whole block out again; every test starts with it. */
void *chip_alloc(unsigned long bytes);   /* longword aligned, cleared */
void  chip_reset(void);

/* Waits, all by the beam. */
void wait_line(unsigned v);              /* until the beam reaches line v */
void wait_frame(void);                   /* until line 0 of the next frame */
void wait_blit(void);

/* report.c: results. While the machine is taken they are kept in memory
 * and sent to Paula's serial port as they happen; report_print() writes
 * them to the console once the OS is back.
 *
 *   PASS / FAIL  a documented behaviour, checked
 *   MEAS         a measured value no document settles; the kit's
 *                reference values come from a real machine
 *   INFO         what was found (IDs, the configuration)
 */
void pass(const char *test, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void fail(const char *test, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void meas(const char *test, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void info(const char *test, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
/* check(): pass or fail by a condition, with the same detail either way */
void check(int ok, const char *test, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void report_print(void);
void progress(const char *name, unsigned n);   /* serial + background colour */
/* colour clocks in dv lines: 227 a line on PAL; NTSC lines alternate
 * 227 and 228, so 227.5 on average, the odd half rounded away */
#define LINES_CCK(dv) ((long)(dv) * (mach.pal ? 454 : 455) / 2)
void serial_line(const char *s);
void trap_install(void);                    /* processor exceptions to serial */
void trap_remove(void);             /* one line out of the serial port */
/* poll(): wait for a condition, at most `limit` tries; 0 if it never came */
#define POLL(cond, limit) ({ long _n = 0; while (!(cond) && ++_n < (limit)) ; _n < (limit); })
#define POLL_LIMIT 4000000L
void report_counts(unsigned *npass, unsigned *nfail);

/* The tests. Each runs with the machine taken. */
void t_ident(void);
void t_beam(void);
void t_copper(void);
void t_blitter(void);
void t_cia(void);
void t_audio(void);
void t_collide(void);
void t_irq(void);
void t_cia2(void);
void t_sprite(void);
void t_disk(void);
void t_input(void);
void t_ddf(void);
void t_diw(void);
void t_aga(void);

/* visual.c: screens for what software cannot read back. */
void visual_list(void);     /* print what each screen should look like */
void visual_run(void);      /* show them; left button for the next */

/* Mouse buttons, read straight from the CIA and Paula. */
int lmb(void);
int rmb(void);

#endif
