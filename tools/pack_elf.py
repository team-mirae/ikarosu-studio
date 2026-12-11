# Python port of toolkit/lib/pack.nu from hhkb-studio-re (spec-writer side of the clean room).
#
# Copyright (c) 2026, larandar
# BSD 3-Clause License: see third_party/hhkb-studio-re/LICENSE.
#
# Usage: pack_elf.py <elf> <out.bin>   |   pack_elf.py check <image.bin>
import struct, sys, zlib
APP_BASE, APP_LIMIT = 0x08008400, 0x0802F000
DFU_HEAD = bytes.fromhex("ffff11df8304000155464410")
VERSION = bytes.fromhex("0224")
def trailer(app, tail=b"\0\0\0\0"):
    crc = zlib.crc32(app + DFU_HEAD) ^ 0xFFFFFFFF
    return DFU_HEAD + struct.pack("<I", crc) + VERSION + tail
def pack(elf):
    d = open(elf, "rb").read()
    assert d[:6] == b"\x7fELF\x01\x01"
    phoff, = struct.unpack_from("<I", d, 0x1c); phentsize, phnum = struct.unpack_from("<HH", d, 0x2a)
    segs = []
    for i in range(phnum):
        o = phoff + i * phentsize
        p_type, p_offset, _, p_paddr, p_filesz = struct.unpack_from("<IIIII", d, o)
        if p_type == 1 and p_filesz > 0:
            segs.append((p_paddr, d[p_offset:p_offset + p_filesz]))
    segs.sort()
    assert segs[0][0] == APP_BASE, hex(segs[0][0])
    app, cur = bytearray(), APP_BASE
    for addr, blob in segs:
        assert addr >= cur, "overlap"
        app += b"\xff" * (addr - cur) + blob; cur = addr + len(blob)
    app += b"\xff" * ((4 - len(app) % 4) % 4)
    sp, rst = struct.unpack_from("<II", app, 0)
    assert 0x20000000 <= sp <= 0x20010000 and sp % 4 == 0
    assert rst % 2 == 1 and APP_BASE <= rst < APP_BASE + len(app)
    img = bytes(app) + trailer(bytes(app))
    assert APP_BASE + len(img) <= APP_LIMIT
    return img
if __name__ == "__main__":
    if sys.argv[1] == "check":   # verify trailer formula against a shipped image
        img = open(sys.argv[2], "rb").read()
        app, tr = img[:-22], img[-22:]
        print("trailer matches:", trailer(app, tr[-4:]) == tr, tr.hex())
    else:
        img = pack(sys.argv[1]); open(sys.argv[2], "wb").write(img)
        print(sys.argv[2], len(img), "bytes, additive checksum", hex(sum(img) % 256), "packets", (len(img) + 55) // 56)
