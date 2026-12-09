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
| `beam` | the last colour clock of a line, VERTB at line 0, LOF with and without LACE, the interlaced field lengths | PASS/FAIL; a non-interlaced frame's length is MEAS |
| `copper` | WAIT at five positions (one past line 255), SKIP taken and not, COPJMP2 from a list, the danger bit | PASS/FAIL, the CPU polling INTREQ's COPER |
| `blit` | area mode against a model of the blitter: 320 random blits of up to 6 x 5 words, ascending, descending, BLTADAT as A, inclusive and exclusive fill; every destination word and the words around it, and BZERO | PASS/FAIL |
| `cia` | CIA-B's TOD against the line count; a one-shot of CIA-B timer B against the colour clock | PASS/FAIL; CIA-A's TOD is MEAS (it is the mains tick on some boards) |
| `audio` | the time between two audio interrupts against LEN x 2 x PER | PASS/FAIL |
| `collide` | where the playfield is, found with a sprite and CLXDAT, for OCS and AGA fetch modes | the offsets are MEAS; the differences the HRM gives (BPLCON1, DDFSTRT, hires against lores) are PASS/FAIL |

Then the **visual screens**, for what no register reads back. Each is
described on the console before they start, with what it should look
like; the left mouse button moves on, the right stops.

* `fetch-boundary` (AGA): eight planes, dual playfield, lores, FMODE 1,
  DDFSTRT $28 -- solid colours, no thin lines.
* `sprite-column`: a one-pixel sprite at HSTART $81 + 100 over
  playfield column 100 -- they coincide.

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
