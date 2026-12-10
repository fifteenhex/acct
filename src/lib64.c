/*
 * lib64.c -- the 64-bit multiply and divide gcc calls, in 68000 code.
 *
 * The cross compiler has no 68000 multilib, so its libgcc is built for
 * the 68020 and its __udivdi3, __umoddi3 and __muldi3 use the 64-bit
 * forms of DIVU.L and MULU.L. A 68000 has no such instruction and a
 * 68060 traps on it (vector 61, "unimplemented integer instruction",
 * error #8000003D) unless 68060.library is loaded -- which a floppy
 * boot without SetPatch does not do. These are linked ahead of libgcc
 * and so replace it. Only 16-bit multiplies and single-bit shifts here,
 * so nothing calls back into libgcc.
 */
#include <stdint.h>

uint64_t __muldi3(uint64_t a, uint64_t b);
uint64_t __udivdi3(uint64_t n, uint64_t d);
uint64_t __umoddi3(uint64_t n, uint64_t d);

static uint64_t mul32(uint32_t a, uint32_t b)
{
    uint32_t al = a & 0xFFFF, ah = a >> 16, bl = b & 0xFFFF, bh = b >> 16;
    uint32_t ll = (uint32_t)(uint16_t)al * (uint16_t)bl;
    uint32_t lh = (uint32_t)(uint16_t)al * (uint16_t)bh;
    uint32_t hl = (uint32_t)(uint16_t)ah * (uint16_t)bl;
    uint32_t hh = (uint32_t)(uint16_t)ah * (uint16_t)bh;
    uint32_t mid = (ll >> 16) + (lh & 0xFFFF) + (hl & 0xFFFF);
    uint32_t lo = (ll & 0xFFFF) | (mid << 16);
    uint32_t hi = hh + (lh >> 16) + (hl >> 16) + (mid >> 16);
    return ((uint64_t)hi << 32) | lo;
}

uint64_t __muldi3(uint64_t a, uint64_t b)
{
    uint32_t al = (uint32_t)a, ah = (uint32_t)(a >> 32);
    uint32_t bl = (uint32_t)b, bh = (uint32_t)(b >> 32);
    uint32_t cross = (uint32_t)mul32(ah, bl) + (uint32_t)mul32(al, bh);
    return mul32(al, bl) + ((uint64_t)cross << 32);
}

static uint64_t udivmod(uint64_t n, uint64_t d, uint64_t *rem)
{
    uint64_t q = 0, r = 0;
    if (d == 0) {
        *rem = n;
        return ~(uint64_t)0;
    }
    for (int i = 0; i < 64; i++) {
        r = (r << 1) | (n >> 63);
        n <<= 1;
        q <<= 1;
        if (r >= d) {
            r -= d;
            q |= 1;
        }
    }
    *rem = r;
    return q;
}

uint64_t __udivdi3(uint64_t n, uint64_t d)
{
    uint64_t r;
    return udivmod(n, d, &r);
}

uint64_t __umoddi3(uint64_t n, uint64_t d)
{
    uint64_t r;
    udivmod(n, d, &r);
    return r;
}
