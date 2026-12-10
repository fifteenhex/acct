# Readings from real machines

One file per run, the serial output as captured (9600 8N1). Compare a
run on an emulator or an FPGA with `diff` against these.

| file | machine | acct |
| --- | --- | --- |
| `a4000-ntsc-lisa-tf4060-20261210.log` | A4000, Alice $33 (NTSC), Lisa, TF4060 68060, Kickstart 3.1, floppy boot without SetPatch | cd21b720 (before 58ee7e7) |
| `a4000-ntsc-lisa-tf4060-20261210b.log` | the same | 20f5963a (9bc6896): 116 PASS, 4 FAIL |
| `a4000-ntsc-lisa-tf4060-20261210c.log` | the same | fc14c00e (66df7fa): 116 PASS, 4 FAIL; TOD latch and shres probes |
| `a4000-ntsc-lisa-tf4060-20261210d.log` | the same | 5f0a144a (b94e455): shres FMODE 3 pixel not within +-224 |
| `a4000-ntsc-lisa-tf4060-20261210e.log` | the same | 52e28322 (50111fb): solid-plane extents |
| `a4000-ntsc-lisa-tf4060-20261210f.log` | the same | 4e9e62aa (5c7a301): first400 spans; the shres pixel is at $0E4 |
| `a4000-ntsc-lisa-tf4060-20261210g.log` | the same | ebe177a1 (f9d4e96): **121 PASS, 0 FAIL** |
