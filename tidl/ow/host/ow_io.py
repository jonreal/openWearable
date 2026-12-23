#!/usr/bin/env python3
# Sample the mailbox INPUT/OUTPUT/INVOKES a few times (read-only) to see live data moving.
# usage: ow_io.py [samples]   (uses INLEN/OUTLEN from the mailbox; 0 -> 16/8)
import mmap, os, struct, time, sys
fd = os.open("/dev/mem", os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x02200000, mmap.MAP_SHARED, mmap.PROT_READ, offset=0xB8000000)
u = lambda o: struct.unpack_from("<I", m, o)[0]
n_in, n_out = (u(0x78) or 16), (u(0x7C) or 8)
for k in range(int(sys.argv[1]) if len(sys.argv) > 1 else 5):
    x = struct.unpack_from("<%df" % n_in, m, 0x02100000)
    o = [round(v, 3) for v in struct.unpack_from("<%df" % n_out, m, 0x02180000)]
    print("invokes=%-7u in[:3]=%s in[-3:]=%s out=%s" % (u(0x70), [round(v, 3) for v in x[:3]], [round(v, 3) for v in x[-3:]], o))
    time.sleep(0.37)
