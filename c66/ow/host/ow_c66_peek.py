#!/usr/bin/env python3
"""Read the openWearable C66x mailboxes and test the ping/pong word. Run on the board, as root.

    ow_c66_peek.py            status of both cores, and their heartbeat rate over one second
    ow_c66_peek.py --ping     also send a ping to each core and check the answer

The mailbox layout is in src/ow_c66.h.
"""
import mmap, os, struct, sys, time

MAILBOX = {1: 0xA8FF0000, 2: 0xA9FF0000}      # core -> physical address (ow_c66.h)
MAGIC = 0x3636574F                            # "OW66"
CMD_OFFSET = 0x100
STAGES = {0: "not started", 1: "main entered", 2: "OS_init passed", 3: "service task running", 4: "stopped on request"}
FIELDS = ("magic", "core", "stage", "beat", "ticks", "pong", "version", "done_seq", "error", "cycles",
          "sci_init", "irq_set")


class Mailbox:
    def __init__(self, addr):
        self.fd = os.open("/dev/mem", os.O_RDWR | os.O_SYNC)
        self.m = mmap.mmap(self.fd, 0x1000, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=addr)
        self.words = memoryview(self.m).cast("I")

    def status(self):
        # one aligned 32-bit word at a time: /dev/mem maps this as device memory
        return {f: self.words[i] for i, f in enumerate(FIELDS)}

    def text(self, offset, length):
        # a string in the mailbox, read one 32-bit word at a time like everything else
        raw = b"".join(struct.pack("<I", self.words[offset // 4 + i]) for i in range(length // 4))
        return raw.split(b"\0", 1)[0].decode("ascii", "replace")

    def ping(self, value):
        self.words[CMD_OFFSET // 4] = value    # one whole word: the firmware may read at any moment


def main():
    do_ping = "--ping" in sys.argv
    ok = True
    for core, addr in MAILBOX.items():
        mb = Mailbox(addr)
        a = mb.status()
        if a["magic"] != MAGIC:
            print("core %d @ 0x%08X: no firmware signature (magic 0x%08X)" % (core, addr, a["magic"]))
            ok = False
            continue
        time.sleep(1.0)
        b = mb.status()
        rate = b["beat"] - a["beat"]
        alive = 90 <= rate <= 110
        s32 = lambda v: v - (1 << 32) if v & 0x80000000 else v
        show = lambda v: "not reached" if v == 0x7FFFFFFF else str(s32(v))
        name = mb.text(0x30, 32)
        src = mb.text(0x50, 20)
        print("core %d runs \"%s\" (mailbox version %d), built from sources %s"
              % (core, name, b["version"], src or "(not recorded)"))
        print("core %d start-up: Sciclient_init %s, tick route request %s (0 after a cold boot, -1 after a restart)"
              % (core, show(b["sci_init"]), show(b["irq_set"])))
        print("core %d @ 0x%08X: %s, beat %d (+%d in 1 s, expect 100), ticks %d (+%d, expect 1000)%s"
              % (core, addr, STAGES.get(b["stage"], "stage %d" % b["stage"]), b["beat"], rate,
                 b["ticks"], b["ticks"] - a["ticks"], "" if alive else "   <-- NOT TICKING AS EXPECTED"))
        ok = ok and alive and b["core"] == core
        if do_ping:
            value = (int(time.time() * 1000) & 0x7FFFFFFF) | 1
            mb.ping(value)
            time.sleep(0.1)
            pong = mb.status()["pong"]
            good = pong == value + 1
            print("        ping 0x%08X -> pong 0x%08X %s" % (value, pong, "ok" if good else "<-- WRONG"))
            ok = ok and good
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
