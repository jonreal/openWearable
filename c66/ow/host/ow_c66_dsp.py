#!/usr/bin/env python3
"""Test the C66x filter service against a reference computed here. Run on the board, as root.

    ow_c66_dsp.py [--core 1|2] [--blocks N] [--samples N]

Sends blocks of an 8-channel test signal (one sine per channel, each with a DC offset) through
the mailbox, with the default EMG filter: a 20-450 Hz band-pass at 1 kHz sampling and a 50 ms
envelope. Every output sample and envelope is compared with the same arithmetic done in Python.
The reference is that of the default hooks (c66/ow/src/c66loop.c): run it against a core that
has the default image, not an app's own.
Needs no packages beyond the standard library. The mailbox layout is in src/ow_c66.h.
"""
import math, mmap, os, struct, sys, time

MAILBOX = {1: 0xA8FF0000, 2: 0xA9FF0000}
SIZE, MAGIC, VERSION = 0x10000, 0x3636574F, 3
STATUS, CMD, CONFIG, INPUT, OUTPUT, ENV = 0x0000, 0x0100, 0x0200, 0x1000, 0x8000, 0xF000
N_CH, FS = 8, 1000.0

# Butterworth band-pass, order 2 (two biquads), 20-450 Hz at fs = 1 kHz: (b0, b1, b2, a1, a2)
# from scipy.signal.butter(2, [20, 450], "bandpass", fs=1000, output="sos")
SOS = [(0.7320224765566226, 1.4640449531132451, 0.7320224765566226, 1.559708144216098, 0.6416146817745441),
       (1.0, -2.0, 1.0, -1.8224796026964678, 0.8372542587637753)]
ALPHA = 1.0 - math.exp(-1.0 / (FS * 0.050))          # 50 ms envelope time constant
FREQS = [5.0, 20.0, 50.0, 100.0, 200.0, 300.0, 450.0, 480.0]   # Hz, one per channel

f32 = lambda v: struct.unpack("<f", struct.pack("<f", v))[0]   # round to what the C66x holds


class Reference:
    """The same filter as src/ow_c66.c, in Python, with coefficients rounded to float32."""
    def __init__(self):
        self.sos = [tuple(f32(c) for c in s) for s in SOS]
        self.alpha = f32(ALPHA)
        self.z1 = [[0.0] * len(SOS) for _ in range(N_CH)]
        self.z2 = [[0.0] * len(SOS) for _ in range(N_CH)]
        self.power = [0.0] * N_CH

    def block(self, ch, x):
        y = []
        for v in x:
            for s, (b0, b1, b2, a1, a2) in enumerate(self.sos):
                w = b0 * v + self.z1[ch][s]
                self.z1[ch][s] = b1 * v - a1 * w + self.z2[ch][s]
                self.z2[ch][s] = b2 * v - a2 * w
                v = w
            y.append(v)
            self.power[ch] += self.alpha * (v * v - self.power[ch])
        return y, math.sqrt(self.power[ch])


def main():
    arg = lambda name, default: int(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default
    core, blocks, n = arg("--core", 1), arg("--blocks", 16), arg("--samples", 64)

    fd = os.open("/dev/mem", os.O_RDWR | os.O_SYNC)
    m = mmap.mmap(fd, SIZE, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=MAILBOX[core])
    # /dev/mem maps this memory as device memory, where an access must be aligned to its own
    # size: move one 32-bit word at a time, never a multi-word copy.
    # Every access is one whole 32-bit word: the firmware may read a word at any moment, so
    # it must never see one half-written (struct.pack_into with "<" stores byte by byte).
    words  = memoryview(m).cast("I")
    floats = memoryview(m).cast("f")
    u32 = lambda off: words[off // 4]
    def put(off, fmt, values):                    # fmt "I" or "f"
        view = words if fmt == "I" else floats
        for i, v in enumerate(values):
            view[off // 4 + i] = v
    get_f = lambda off, count: [floats[off // 4 + i] for i in range(count)]
    magic, version = u32(STATUS), u32(STATUS + 24)
    if magic != MAGIC or version != VERSION:
        print("core %d: no matching firmware (magic 0x%08X, mailbox version %d, want %d)" % (core, magic, version, VERSION))
        return 1

    # config: sections, envelope constant; a new cfg_seq resets the filter memory on the C66x
    put(CONFIG, "I", [len(SOS)])
    put(CONFIG + 4, "f", [ALPHA])
    for s, coef in enumerate(SOS):
        put(CONFIG + 8 + 20 * s, "f", coef)
    cfg_seq = (u32(CMD + 16) + 1) & 0xFFFFFFFF

    ref, worst, worst_env, cycles, t = Reference(), 0.0, 0.0, [], 0
    for b in range(blocks):
        x = [[f32(math.sin(2 * math.pi * FREQS[c] * (t + i) / FS) + 0.5 * c) for i in range(n)] for c in range(N_CH)]
        t += n
        for c in range(N_CH):
            put(INPUT + 4 * c * n, "f", x[c])
        req = (u32(STATUS + 28) + 1) & 0xFFFFFFFF                # done_seq + 1
        put(CMD + 8, "I", [N_CH, n, cfg_seq])      # the request word goes in last
        put(CMD + 4, "I", [req])

        deadline = time.time() + 1.0
        while u32(STATUS + 28) != req:
            if time.time() > deadline:
                print("block %d: no answer within 1 s (done_seq %d, want %d)" % (b, u32(STATUS + 28), req))
                return 1
            time.sleep(0.0005)
        if u32(STATUS + 32) != 0:
            print("block %d: firmware reported error %d" % (b, u32(STATUS + 32)))
            return 1
        cycles.append(u32(STATUS + 36))

        for c in range(N_CH):
            y = get_f(OUTPUT + 4 * c * n, n)
            e = get_f(ENV + 4 * c, 1)[0]
            y_ref, e_ref = ref.block(c, x[c])
            worst = max(worst, max(abs(a - r) for a, r in zip(y, y_ref)))
            worst_env = max(worst_env, abs(e - e_ref))
        if b == blocks - 1:
            env = get_f(ENV, N_CH)
            print("envelope after %d samples, per channel (input sine amplitude 1, RMS 0.707):" % t)
            print("   " + "  ".join("%g Hz: %.3f" % (f, e) for f, e in zip(FREQS, env)))

    ok = worst < 1e-3 and worst_env < 1e-3
    print("core %d: %d blocks of %d channels x %d samples" % (core, blocks, N_CH, n))
    print("   largest difference from the reference: output %.2e, envelope %.2e (limit 1e-3)" % (worst, worst_env))
    print("   C66x cycles per block: min %d, max %d (%.0f per sample per channel)"
          % (min(cycles), max(cycles), min(cycles) / (N_CH * n)))
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
