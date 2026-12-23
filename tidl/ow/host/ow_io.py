#!/usr/bin/env python3
# Sample the mailbox INPUT/OUTPUT/INVOKES a few times (read-only) to see live data moving.
import mmap, os, struct, time, sys
fd = os.open("/dev/mem", os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x02200000, mmap.MAP_SHARED, mmap.PROT_READ, offset=0xB8000000)
for k in range(int(sys.argv[1]) if len(sys.argv) > 1 else 5):
    inv = struct.unpack_from("<I", m, 0x70)[0]
    i = [round(v, 3) for v in struct.unpack_from("<4f", m, 0x02100000)]
    o = [round(v, 3) for v in struct.unpack_from("<8f", m, 0x02180000)]
    print("invokes=%-7u in[0:4]=%s out=%s" % (inv, i, o))
    time.sleep(0.37)
