#!/usr/bin/env python3
"""Run recordings through the gesture app on the board and score its decisions.

    python3 apps/gesture/model/evaluate.py <recording.owlog> [more recordings ...]

Run on the board, as root, from the repository root. Each recording (made by prepare.py:
eight EMG channels and a label) is replayed through the whole pipeline:
    R5F delivers the samples -> PRU -> C66x envelopes -> C7x model -> decision in the PRU's state
and the app's log of every tick is then compared with the recording's labels.

A tick is scored when the recording's label has been the same gesture (1..6) for the last
SETTLED_MS, the same rule the training windows were chosen by, so the number is comparable
with the offline test accuracy. It also reports how long a decision takes: from the last EMG
sample of a block to the first decision that includes that block being visible to the PRU.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.join(ROOT, "utils"))
import owlog

APP = os.path.join(ROOT, "apps/bin/gesture")
MODEL = os.path.join(ROOT, "apps/gesture")
SETTLED_MS = 400


def run(recording, core=1, keep=None):
    """Replay one recording; return the log of the run as an owlog.Trial."""
    log = keep or "/tmp/gesture-eval-%d.owlog" % os.getpid()
    for f in (log, log + ".events"):
        if os.path.exists(f):
            os.remove(f)
    p = subprocess.run([APP, "-r", recording, "-o", log, "-p", str(core),
                        "-n", os.path.join(MODEL, "gesture_net.bin"), "-i", os.path.join(MODEL, "gesture_io.bin")],
                       cwd=ROOT, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True, timeout=600)
    if p.returncode != 0:
        sys.exit("gesture ended with status %d\n%s" % (p.returncode, (p.stdout + p.stderr)[-400:]))
    trial = owlog.read(log)
    if not keep:
        os.remove(log)
        if os.path.exists(log + ".events"):
            os.remove(log + ".events")
    return trial


def score(trial):
    """(scored ticks, correct ticks, confusion, list of decision ages in ms, health dict)."""
    fs = trial.fs_hz or 1000
    settled = SETTLED_MS * fs // 1000
    label, gesture, seq = trial["label"], trial["gesture"], trial["nn_seq"]
    frame, dstamp, nstamp = trial["frame"], trial["dsp_stamp"], trial["nn_stamp"]
    first = int(frame[0])
    n = len(frame)
    confusion = [[0] * 6 for _ in range(6)]
    scored = correct = run_len = 0
    ages, data_frame, last_data = [], None, None
    for i in range(1, n):
        run_len = run_len + 1 if label[i] == label[i - 1] else 1
        if seq[i] != seq[i - 1] and seq[i] % 2 == 0:            # a new decision arrived on this tick
            j = int(nstamp[i]) - first                           # the tick its input window was taken
            if 0 <= j < n:
                data_frame = int(dstamp[j])                      # newest EMG sample inside that window
                if data_frame != last_data:                      # the first decision that includes a new block
                    ages.append((int(frame[i]) - data_frame) * 1000.0 / fs)
                    last_data = data_frame
        if 1 <= label[i] <= 6 and run_len >= settled and seq[i] > 0:
            scored += 1
            correct += int(gesture[i] == label[i] - 1)
            confusion[int(label[i]) - 1][int(gesture[i])] += 1
    health = {"gaps": trial.gaps(), "dropped": int(trial["dsp_drops"][-1]), "underruns": int(trial["underruns"][-1]),
              "dsp_status": int(trial["dsp_status"][-1]), "nn_status": int(trial["nn_status"][-1]),
              "samples": int(trial["nsample"][-1]), "decisions": int(seq[-1]) // 2}
    return scored, correct, confusion, ages, health


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    total = right = 0
    confusion = [[0] * 6 for _ in range(6)]
    ages = []
    for recording in sys.argv[1:]:
        trial = run(recording)
        s, c, conf, a, health = score(trial)
        total, right = total + s, right + c
        ages += a
        for r in range(6):
            for k in range(6):
                confusion[r][k] += conf[r][k]
        print("%-22s %6.1f s  accuracy %.3f on %6d ticks  %s"
              % (os.path.basename(recording), len(trial) / (trial.fs_hz or 1000), c / max(s, 1), s, health), flush=True)
    ages.sort()
    print("\nON-BOARD accuracy: %.3f over %d scored ticks of %d recording(s)" % (right / max(total, 1), total, len(sys.argv) - 1))
    if ages:
        print("from a block's last EMG sample to the decision that includes it reaching the PRU: "
              "median %.0f ms, 99%% %.0f ms, max %.0f ms (%d blocks)"
              % (ages[len(ages) // 2], ages[int(0.99 * len(ages))], ages[-1], len(ages)))
    print("confusion (rows = true gesture 0..5, columns = decided):")
    for row in confusion:
        print("  " + " ".join("%7d" % v for v in row))


if __name__ == "__main__":
    main()
