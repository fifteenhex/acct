#!/usr/bin/env python3
"""mkadf.py - write a bootable 880K FFS floppy image, no other tools needed.

usage: mkadf.py OUT.adf LABEL HOSTFILE=AMIGAPATH ...

AMIGAPATH may have one directory level ("s/startup-sequence"); the
directory is made. The bootblock is the standard one AmigaOS's Install
writes: it finds dos.library's resident and returns its init.

The layout is the Amiga Guru Book's / the ADF FAQ's: 1760 blocks of 512
bytes, the root at 880 with a 72-entry hash table, one bitmap block, file
headers with their data block table filled from the end, extension
blocks past 72 data blocks, and FFS (DOS\\1) data blocks that are only
data.
"""
import struct
import sys

BLOCKS = 1760
BSIZE = 512
ROOT = 880
HT = 72
T_HEADER, T_LIST = 2, 16
ST_ROOT, ST_USERDIR, ST_FILE = 1, 2, -3

# The standard bootblock code (from offset 12): lea dosname(pc),a1;
# jsr FindResident(a6); tst.l d0; beq.s fail; move.l d0,a0;
# move.l 22(a0),a0; moveq #0,d0; rts; fail: moveq #-1,d0; rts
BOOTCODE = bytes.fromhex("43fa00184eaeffa04a80670a20402068001670004e7570ff4e75") + b"dos.library\0"


def u32(v):
    return v & 0xFFFFFFFF


class Disk:
    def __init__(self, label):
        self.img = bytearray(BLOCKS * BSIZE)
        self.used = {0, 1, ROOT}
        self.next = ROOT + 2       # the bitmap is ROOT + 1
        self.used.add(ROOT + 1)
        self.dirs = {"": ROOT}
        self.tables = {ROOT: [0] * HT}
        self.label = label

    def alloc(self):
        while self.next in self.used:
            self.next += 1
            if self.next >= BLOCKS:
                sys.exit("mkadf: the disk is full")
        self.used.add(self.next)
        return self.next

    def put(self, blk, data):
        assert len(data) == BSIZE
        self.img[blk * BSIZE:(blk + 1) * BSIZE] = data

    @staticmethod
    def hash(name):
        h = len(name)
        for c in name.upper():
            h = (h * 13 + ord(c)) & 0x7FF
        return h % HT

    @staticmethod
    def checksum(blk, off):
        """The header checksum: the longword that makes the block sum to 0."""
        blk[off:off + 4] = b"\0\0\0\0"
        s = sum(struct.unpack(">128L", bytes(blk))) & 0xFFFFFFFF
        blk[off:off + 4] = struct.pack(">L", u32(-s))

    @staticmethod
    def bstr(blk, off, s):
        b = s.encode("latin-1")[:30]
        blk[off] = len(b)
        blk[off + 1:off + 1 + len(b)] = b

    def link(self, parent, name, blk):
        """Put blk into parent's hash table, chaining a collision."""
        t = self.tables[parent]
        h = self.hash(name)
        if t[h] == 0:
            t[h] = blk
            return
        cur = t[h]
        while True:
            nxt = struct.unpack_from(">L", self.img, cur * BSIZE + 496)[0]
            if nxt == 0:
                struct.pack_into(">L", self.img, cur * BSIZE + 496, blk)
                # the chained header's checksum changes with it
                b = bytearray(self.img[cur * BSIZE:(cur + 1) * BSIZE])
                self.checksum(b, 20)
                self.put(cur, b)
                return
            cur = nxt

    def mkdir(self, name):
        if name in self.dirs:
            return self.dirs[name]
        blk = self.alloc()
        b = bytearray(BSIZE)
        struct.pack_into(">LL", b, 0, T_HEADER, blk)
        self.bstr(b, 432, name)
        struct.pack_into(">L", b, 500, ROOT)
        struct.pack_into(">l", b, 508, ST_USERDIR)
        self.put(blk, b)
        self.dirs[name] = blk
        self.tables[blk] = [0] * HT
        self.link(ROOT, name, blk)
        return blk

    def write(self, path, data):
        parts = path.split("/")
        if len(parts) > 2:
            sys.exit("mkadf: one directory level only: " + path)
        parent = self.mkdir(parts[0]) if len(parts) == 2 else ROOT
        name = parts[-1]
        hdr = self.alloc()
        nblk = (len(data) + BSIZE - 1) // BSIZE
        datab = [self.alloc() for _ in range(nblk)]
        for i, d in enumerate(datab):
            self.put(d, bytes(data[i * BSIZE:(i + 1) * BSIZE]).ljust(BSIZE, b"\0"))
        # the header holds the first 72; extension blocks the rest
        chunks = [datab[i:i + HT] for i in range(0, max(nblk, 1), HT)] or [[]]
        hdrs = [hdr] + [self.alloc() for _ in chunks[1:]]
        for k, (h, chunk) in enumerate(zip(hdrs, chunks)):
            b = bytearray(BSIZE)
            struct.pack_into(">LLL", b, 0, T_HEADER if k == 0 else T_LIST, h, len(chunk))
            if k == 0 and chunk:
                struct.pack_into(">L", b, 16, chunk[0])
            for i, d in enumerate(chunk):
                struct.pack_into(">L", b, 24 + 4 * (HT - 1 - i), d)
            if k == 0:
                struct.pack_into(">L", b, 324, len(data))
                self.bstr(b, 432, name)
            struct.pack_into(">L", b, 500, parent if k == 0 else hdr)
            struct.pack_into(">L", b, 504, hdrs[k + 1] if k + 1 < len(hdrs) else 0)
            struct.pack_into(">l", b, 508, ST_FILE)
            self.checksum(b, 20)
            self.put(h, b)
        self.link(parent, name, hdr)

    def finish(self):
        # directories' hash tables, then their checksums
        for d, blk in self.dirs.items():
            if blk == ROOT:
                continue
            b = bytearray(self.img[blk * BSIZE:(blk + 1) * BSIZE])
            struct.pack_into(">72L", b, 24, *self.tables[blk])
            self.checksum(b, 20)
            self.put(blk, b)
        # the root
        b = bytearray(BSIZE)
        struct.pack_into(">LLLL", b, 0, T_HEADER, 0, 0, HT)
        struct.pack_into(">72L", b, 24, *self.tables[ROOT])
        struct.pack_into(">l", b, 312, -1)              # bitmap valid
        struct.pack_into(">L", b, 316, ROOT + 1)
        self.bstr(b, 432, self.label)
        struct.pack_into(">l", b, 508, ST_ROOT)
        self.checksum(b, 20)
        self.put(ROOT, b)
        # the bitmap: a set bit is a free block, block 2 is bit 0
        bm = [0] * 127
        for blk in range(2, BLOCKS):
            if blk not in self.used:
                bm[(blk - 2) // 32] |= 1 << ((blk - 2) % 32)
        b = bytearray(BSIZE)
        struct.pack_into(">127L", b, 4, *bm)
        self.checksum(b, 0)
        self.put(ROOT + 1, b)
        # the bootblock: DOS\1, its own checksum (end-around carry), the
        # root's block number, the code
        boot = bytearray(2 * BSIZE)
        boot[0:4] = b"DOS\x01"
        struct.pack_into(">L", boot, 8, ROOT)
        boot[12:12 + len(BOOTCODE)] = BOOTCODE
        s = 0
        for (w,) in struct.iter_unpack(">L", boot):
            s += w
            if s > 0xFFFFFFFF:
                s = (s & 0xFFFFFFFF) + 1
        struct.pack_into(">L", boot, 4, u32(~s))
        self.img[0:2 * BSIZE] = boot
        return bytes(self.img)


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    d = Disk(argv[2])
    for spec in argv[3:]:
        host, _, path = spec.partition("=")
        with open(host, "rb") as f:
            d.write(path, f.read())
    with open(argv[1], "wb") as f:
        f.write(d.finish())


if __name__ == "__main__":
    main(sys.argv)
