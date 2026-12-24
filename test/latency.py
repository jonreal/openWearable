#!/usr/bin/env python3
"""Measure how long a PRU sample takes to come back as a result. Run on the board, as root.

    python3 test/latency.py                 # 30 s run of apps/template, C66x core 1
    python3 test/latency.py --seconds 120 --core 2
    python3 test/latency.py --block 1 --rate 4000 --load     # 1-sample blocks, 0.25 ms ticks, busy A72
    python3 test/latency.py --log FILE      # analyse an existing template log instead

The template is run with the whole chain (PRU samples -> C66x filter -> C7x model) and logs
every PRU tick. Each result carries the frame number of the data it was computed from
(dsp_stamp, nn_stamp), and the PRU snapshots the results on every tick, so the log holds, in
the PRU's own time base, when a sample was taken and on which tick its result became visible
to the PRU. No clock other than the PRU loop is involved; the resolution is one tick, so
raise --rate to see below a millisecond. --block sets the samples per C66x block and --load
keeps both A72 cores busy with other work during the run.

Three paths are reported, each two ways:
  C66x   sample -> its envelope visible to the PRU
  C7x    model input taken -> its output visible to the PRU (the inference step alone)
  chain  sample -> a model output that includes it visible to the PRU
  "on arrival"  the delay at the tick a new result appears (best case for that result)
  "any tick"    the age of the result the PRU holds, over all ticks (what a controller sees)
"""
import argparse
import json
import os
import re
import resource
import struct
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FMT = {"u8": "B", "i8": "b", "u16": "H", "i16": "h", "u32": "I", "i32": "i",
       "u64": "Q", "i64": "q", "f32": "f", "f64": "d", "fix16": "i"}


def read_log(path):
    """Return (fs_hz, {field: [values]}) from an openWearable binary log."""
    raw = open(path, "rb").read()
    cut = raw.index(b"#DATA\n")
    header, data = raw[:cut].decode("ascii", "replace"), raw[cut + 6:]
    fields = [f.split(":") for f in re.search(r"#fields:\s*(\S+)", header).group(1).split(",")]
    size = int(re.search(r"#record_bytes:\s*(\d+)", header).group(1))
    fs = re.search(r"#fs_hz:\s*(\d+)", header)
    rec = struct.Struct("<" + "".join(FMT[t] for _, t in fields))
    if rec.size != size:
        sys.exit("log header says %d bytes per record, fields add up to %d" % (size, rec.size))
    cols = {name: [] for name, _ in fields}
    for off in range(0, len(data) - size + 1, size):
        for (name, _), v in zip(fields, rec.unpack_from(data, off)):
            cols[name].append(v)
    return (int(fs.group(1)) if fs else 1000), cols


def summary(ticks, fs):
    """min / median / 99 % / max of a list of tick counts, in milliseconds."""
    if not ticks:
        return "no samples"
    s = sorted(ticks)
    ms = 1000.0 / fs
    pick = lambda q: s[min(len(s) - 1, int(q * len(s)))] * ms
    return "min %5.1f   median %5.1f   99%% %5.1f   max %5.1f ms   (n = %d)" % (
        s[0] * ms, pick(0.50), pick(0.99), s[-1] * ms, len(s))


def analyse(path, skip_s=2.0):
    fs, c = read_log(path)
    frame, dstamp, nseq, nstamp = c["frame"], c["dsp_stamp"], c["nn_seq"], c["nn_stamp"]
    n = len(frame)
    lost = sum(1 for i in range(1, n) if frame[i] != frame[i - 1] + 1)
    print("%s: %d ticks at %d Hz (%.1f s), %d gaps in the frame count" % (path, n, fs, n / fs, lost))
    if c["dsp_status"][-1] != 0 or c["nn_status"][-1] != 0 or c["dsp_drops"][-1] != 0:
        print("WARNING: dsp_status %d, nn_status %d, dropped samples %d"
              % (c["dsp_status"][-1], c["nn_status"][-1], c["dsp_drops"][-1]))

    first = frame[0]
    at = lambda f: f - first                    # row of a frame number (valid when no gaps)
    start = int(skip_s * fs)                    # leave out start-up (model creation, first blocks)

    c66_arrive, c66_any, c66_block = [], [], []
    c7x_arrive, chain_arrive, chain_any = [], [], []
    data_of_nn = None                           # frame of the newest sample behind the current model output
    for i in range(1, n):
        new_env = dstamp[i] != dstamp[i - 1]
        new_out = nseq[i] != nseq[i - 1] and nseq[i] % 2 == 0
        if new_out and 0 <= at(nstamp[i]) < n:
            # the model's input was the envelope history as it stood at frame nn_stamp
            data_of_nn = dstamp[at(nstamp[i])]
        if i < start or lost:
            continue
        if new_env:
            c66_arrive.append(frame[i] - dstamp[i])
            c66_block.append(dstamp[i] - dstamp[i - 1])
        c66_any.append(frame[i] - dstamp[i])
        if new_out:
            c7x_arrive.append(frame[i] - nstamp[i])
            if data_of_nn is not None:
                chain_arrive.append(frame[i] - data_of_nn)
        if data_of_nn is not None:
            chain_any.append(frame[i] - data_of_nn)

    if lost:
        print("The log has gaps, so tick arithmetic is not valid; nothing measured.")
        return 1
    seconds = (n - start) / fs
    print("results per second: C66x %.0f, C7x %.0f; samples per C66x block: %s"
          % (len(c66_arrive) / seconds, len(c7x_arrive) / seconds, summary(c66_block, 1000).replace(" ms", "")))
    print("C66x  on arrival  " + summary(c66_arrive, fs))
    print("C66x  any tick    " + summary(c66_any, fs))
    print("C7x   on arrival  " + summary(c7x_arrive, fs))
    print("chain on arrival  " + summary(chain_arrive, fs))
    print("chain any tick    " + summary(chain_any, fs))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--seconds", type=int, default=30)
    ap.add_argument("--core", type=int, default=1, choices=(1, 2), help="C66x core")
    ap.add_argument("--log", help="analyse this log instead of running the app")
    ap.add_argument("--keep", action="store_true", help="keep the log of the run")
    ap.add_argument("--block", type=int, default=None, help="PRU samples per C66x block (c66_block_samples)")
    ap.add_argument("--rate", type=int, default=None, help="PRU loop rate in Hz (loop_rate_hz)")
    ap.add_argument("--load", action="store_true", help="run two busy processes alongside the app")
    a = ap.parse_args()
    if a.log:
        return analyse(a.log)

    log = "/tmp/ow-latency-%d.owlog" % int(time.time())
    settings = {}
    if a.block is not None:
        settings["c66_block_samples"] = a.block
    if a.rate is not None:
        settings["loop_rate_hz"] = a.rate
    config = log.replace(".owlog", ".json")
    json.dump(settings, open(config, "w"))
    load = [subprocess.Popen([sys.executable, "-c", "while True: pass"]) for _ in range(2 if a.load else 0)]
    cmd = [os.path.join(ROOT, "apps/bin/template"), "-t", str(a.seconds), "-o", log, "-p", str(a.core),
           "-c", config,
           "-n", os.path.join(ROOT, "tidl/ow/models/ow_tiny_net.bin"),
           "-i", os.path.join(ROOT, "tidl/ow/models/ow_tiny_io.bin")]
    try:
        p = subprocess.run(cmd, cwd=ROOT, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, universal_newlines=True, timeout=a.seconds + 120)
    finally:
        for proc in load:
            proc.kill()
        os.remove(config)
    if p.returncode != 0 or not os.path.exists(log):
        sys.exit("template ended with status %d\n%s" % (p.returncode, (p.stdout + p.stderr)[-400:]))
    use = resource.getrusage(resource.RUSAGE_CHILDREN)
    print("settings: %s%s" % (json.dumps(settings) if settings else "the app's defaults",
                              "; two busy processes alongside" if a.load else ""))
    if not a.load:
        print("A72 time used by the app: %.0f %% of one core" % (100.0 * (use.ru_utime + use.ru_stime) / a.seconds))
    trip = re.search(r"DSP: .*request to answer.*", p.stdout)
    if trip:
        print("A72's own clock: " + trip.group(0)[5:])
    rc = analyse(log)
    if a.keep:
        print("log kept: " + log)
    else:
        os.remove(log)
    return rc


if __name__ == "__main__":
    sys.exit(main())
