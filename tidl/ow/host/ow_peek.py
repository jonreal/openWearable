#!/usr/bin/env python3
# Read-only look at the A72<->C7x mailbox (no trigger): flags, probes, firmware log, output.
import mmap, os, struct
BASE, MAPLEN = 0xB8000000, 0x02200000
fd = os.open("/dev/mem", os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, MAPLEN, mmap.MAP_SHARED, mmap.PROT_READ, offset=BASE)
u = lambda o: struct.unpack_from("<I", m, o)[0]
print("READY=%08x DONE=%08x STATUS=%08x INVOKES=%u INLEN=%u OUTLEN=%u" % (u(0), u(0x10), u(0x20), u(0x70), u(0x78), u(0x7C)))
print("MODEL=%u (number of the model the host last staged)  LOADS=%u (networks created since boot)" % (u(0x1C0), u(0x1C4)))
print("OW_DBG 0x40..0x6c:", " ".join("%08x" % u(0x40 + 4 * i) for i in range(12)))
print("create 0x80..0x9c:", " ".join("%08x" % u(0x80 + 4 * i) for i in range(8)))
print("memrec 0xa0..0xb4:", " ".join("%08x" % u(0xa0 + 4 * i) for i in range(6)))
print("invoke 0xc0..0xc8:", " ".join("%08x" % u(0xc0 + 4 * i) for i in range(3)), " (f0f00001=before algProcess, f0f00002=after, then status)")
print("OUTPUT:", [round(v, 4) for v in struct.unpack_from("<8f", m, 0x02180000)])
txt = m[0x200:0x200 + 0x800].split(b"\x00", 1)[0].decode("ascii", "replace")
print("--- firmware log ---"); print(txt)
