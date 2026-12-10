#!/bin/sh
# check-060.sh ELF -- fail if the program holds an integer instruction a
# 68060 traps on without 68060.library (64-bit MULx.L/DIVx.L, MOVEP,
# CAS2, CHK2/CMP2): a floppy boot runs no SetPatch, so nothing emulates
# them and the program dies with error #8000003D. objdump must be told
# the CPU; its default decodes for the 68000 and shows them as .short.
bad=$(m68k-linux-gnu-objdump -d -m m68k:68060 "$1" | awk '
    /^[0-9a-f]+ <[^>]+>:/ { fn = $2 }
    /\t(divul|divsl|divull|divsll|mulul|mulsl|movepw|movepl|cas2w|cas2l|chk2[bwl]|cmp2[bwl]) / { print fn, $0 }')
[ -z "$bad" ] && exit 0
echo "instructions a 68060 does not implement:"
echo "$bad"
exit 1
