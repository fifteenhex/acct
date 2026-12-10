# acct -- Amiga chipset compliance test

A bootable floppy that tests the Amiga's custom chips from software:
`acct.adf` boots on any Amiga with Kickstart 2.0 or later, takes the
machine away from AmigaOS, runs its tests, gives the machine back and
prints the results. The same disk runs on a real Amiga, an emulator or
an FPGA recreation, and the results are one line each so that two runs
can be compared with `diff`.

It exists to find faults in chipset recreations (amigachips, on an
FPGA and in QEMU), and its first two finds were real: Lisa showing an
empty shifter for a hires pixel at every lores FMODE 1 fetch boundary,
and Alice fetching bitplane 1 in the first free slot of a unit instead
of its own, which put a one-plane lores screen fourteen pixels left of
its window.

## What it tests

| test | how | kind |
| --- | --- | --- |
| `ident` | Agnus/Alice ID in VPOSR, DENISEID (Lisa reads $F8) | PASS/FAIL, INFO |
| `beam` | the last colour clock of a line, VERTB at line 0, LOF with and without LACE, the interlaced field lengths, ECS BEAMCON0's PAL bit (frame length and last colour clock of the other standard), VARBEAMEN with HTOTAL/VTOTAL | PASS/FAIL; a non-interlaced frame's length is MEAS |
| `irq` | every INTREQ and INTENA bit sets and clears, each source at its HRM level, INTEN, the order three pending levels are taken in, CIA timer interrupts at levels 2 and 6, the blitter's interrupt against BBUSY | PASS/FAIL; how late the 68k takes VERTB and the CIAs is MEAS |
| `copper` | WAIT at five positions (one past line 255), SKIP taken and not, COPJMP2 from a list, the danger bit both ways, a MOVE's speed, the blitter-finished-disable bit both ways, the WAIT mask | PASS/FAIL, the CPU polling INTREQ's COPER |
| `blit` | BBUSY from the first read; area mode against a model of the blitter: random blits ascending, descending, BLTADAT as A, cookie-cut, inclusive and exclusive fill, ECS BLTSIZV/BLTSIZH and BLTCON0L, a move one word right in place (the pipeline); line mode in every octant, with SING and XOR; every destination word and the words around it, and BZERO | PASS/FAIL; the time per word for six channel combinations, and with six lores or four hires planes fetching, is MEAS |
| `cia` | CIA-B's TOD against the line count and its alarm; a one-shot, a continuous timer, a forced load and a cascade of A into B against the colour clock; the ICR clearing on a read; the TOD read latch and write halt; PBON in toggle mode on CIA-A's PB6; a byte out of the serial port in output mode | PASS/FAIL; CIA-A's TOD is MEAS (it is the mains tick on some boards) |
| `uart` | a character at SERPER 99 against its bit time | MEAS |
| `audio` | the time between two audio interrupts against LEN x 2 x PER; CPU-driven playback (AUDxDAT with DMA off) asking for a word every 2 x PER; channel 0 modulating channel 1's period (ADKCON USE0P1) | PASS/FAIL; DMA switched off and on inside a sample period is MEAS |
| `collide` | where the playfield is, found with a sprite and CLXDAT, for lores, hires, super-hires and AGA's fetch modes | the offsets are MEAS; the differences the HRM gives (BPLCON1, DDFSTRT, hires against lores, AGA's PF1H) are PASS/FAIL |
| `diw` | the window's edges with a solid playfield and a one-pixel sprite: both horizontal edges at both parities, the top and bottom lines (with DIWSTOP's complemented ninth line bit), ECS DIWHIGH and turning it off by a DIWSTRT write; sprites in the border with and without BRDSPRT | PASS/FAIL; BRDSPRT is MEAS |
| `ddf` | words a plane a line for a DDFSTRT/DDFSTOP pair, from where a pixel past the first line's fetch shows on the second; the same with a positive and a negative BPL1MOD | the standard screens are PASS/FAIL; a DDFSTOP in the middle of a fetch block is MEAS |
| `sprite` | VSTART and VSTOP against the beam, the window's top and left edge, the modulo, sprite against sprite in CLXDAT, one sprite shown twice on a line by the copper and twice down the screen from one list, a sprite armed and disarmed by the CPU, ENSP, matching on zero, playfield against playfield and PF2's scroll, AGA sprite width and SPRES, AGA CLXCON2 (planes 7 and 8 in the collision match; whether a CLXCON write clears it is MEAS) | PASS/FAIL |
| `aga` | Lisa's colour table read back with BPLCON2's RDRAM: high and low nibbles (LOCT) in three banks, a LOCT-clear write setting both, and RDRAM stopping writes | PASS/FAIL |
| `disk` | DF0 by the CIA lines: /RDY, stepping to /TK0, a DMA read word-synced on $4489 with DSKSYN and DSKBLK, DSKBYTR's DMAON during and after the read, the eleven sectors of track 0 decoded and checksummed, then all 160 tracks read the same way, and DF1's too when it holds a disk | PASS/FAIL; /RDY's delay and the read time are MEAS |
| `input` | JOYTEST against JOY0DAT/JOY1DAT, ADKCON's set/clear read back through ADKCONR, POTGO and POTxDAT | PASS/FAIL, MEAS |

Then the **visual screens**, for what no register reads back. Each is
described on the console before they start, with what it should look
like; the left mouse button moves on, the right stops.

* `fetch-boundary` (AGA): eight planes, dual playfield, lores, FMODE 1,
  DDFSTRT $28 -- solid colours, no thin lines.
* `sprite-column`, `sprite-column-hires`: a one-pixel sprite at HSTART
  $81 + 100 over playfield column 100 (200 in hires) -- they coincide.
* `palette-256` (AGA), `ham6`, `ham8` (AGA), `ehb`, `dpf`: colour
  modes whose every pixel can be worked out on paper.
* `sprites`: eight sprites over stripes -- colours, the order sprites
  overlap in, priority against the playfield, an attached pair.
* `bplam` (AGA): the palette-256 band with BPLAM \$A5, index 0 included,
  and two sprites in ESPRM/OSPRM colour banks.

The screens with a computed answer are drawn so that a grab of the
picture can be compared pixel for pixel against a model of it, which
is how the FPGA build is checked.

## PASS, FAIL, MEAS, INFO

A **PASS** or **FAIL** checks a behaviour a document gives: the
Hardware Reference Manual, or two references that agree. A **MEAS** is
a measured value nothing settles -- where AGA's wide fetches put a
playfield, how long a non-interlaced frame is (WinUAE and amigachips
disagree), how fast a blit is. The reference for a MEAS is a real
machine: run the disk on one and its values are the expected ones.

## Output

Results go to the console when the OS is back, a page at a time (left
mouse button for the next), failures and measurements first. While the
machine is taken they also go out of the serial port at 9600 8N1, as
they happen, so a logging host gets the lot.

## Building

Needs `m68k-linux-gnu-gcc`, `meson`, `ninja` and `python3`.

```sh
meson setup build --cross-file m68k-linux-gnu.txt
ninja -C build
```

`build/acct.adf` is the disk; `build/acct` the program, for a hard
disk. The C library and the AmigaOS runtime are amipicolibc's, which
meson clones (with its picolibc submodule) from the revision pinned in
`subprojects/amipicolibc.wrap` -- a wrap and not a submodule because
this repository is SHA-256 and amipicolibc is SHA-1. Its picolibc and
elf2hunk are reached
through the symlinks `subprojects/picolibc` and `subprojects/elf2hunk`,
because meson looks for every subproject at the top level.
`tools/mkadf.py` writes the floppy (FFS, the standard bootblock), so no
other tool is needed. The GitHub workflow builds both and keeps them as
an artefact.

The program is built for a 68000, so one disk runs on every Amiga.
libgcc is linked for the 32-bit multiply and divide (its 68000-only
assembler versions).

## Layout

* `src/take.c` -- taking the machine and giving it back; chip RAM; waits
* `src/report.c` -- results, the serial port, the pager
* `src/t_*.c` -- the tests; `src/visual.c` -- the screens
* `src/hw.h` -- the chips' registers
* `tools/mkadf.py` -- the floppy writer
