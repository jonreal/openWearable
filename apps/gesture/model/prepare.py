#!/usr/bin/env python3
"""Turn the EMG gesture dataset into what the rest of the flow needs.

    python3 prepare.py <dataset dir> <out dir>

Dataset: "EMG data for gestures" (UCI Machine Learning Repository, id 481; Lobov et al.,
Sensors 2018, doi:10.3390/s18041122): 36 people, 2 recordings each, 8 forearm EMG channels
from a Myo armband, logged about once per millisecond, with a label per row
(0 unmarked, 1 rest, 2 fist, 3 wrist flexion, 4 wrist extension, 5 radial deviation,
6 ulnar deviation, 7 extended palm, which not everyone did and is left out here).

Each recording is put on an even 1 ms grid (the newest value is held) and converted to
integer counts, which is what an ADC would deliver. Then, exactly as the board does it
(apps/gesture/dsploop.c and the default C66x image, c66/ow/src/c66loop.c):
    counts * COUNTS_TO_UNITS -> band-pass 20-450 Hz -> RMS envelope (100 ms)
    -> one vector of 8 envelopes every HOP samples
and the model's input is the last STEPS vectors.

Written to <out dir>:
    windows.npz        model inputs and labels for training, validation and test
                       (split by person, so the test people are never seen in training)
    replay/*.owlog     the test people's recordings as openWearable logs: columns
                       emg1..emg8 (counts) and label, ready for  gesture -r <file>
"""
import glob
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..", "..", "utils")]    # owlog.py: beside this file, or in the repo

FS = 1000                      # Hz, the board's loop rate
COUNTS_PER_UNIT = 1e5          # the dataset's values are counts * 1e-5
COUNTS_TO_UNITS = 0.03125      # parameter emg_counts_to_units
HOP = 25                       # parameter c66_block_samples
STEPS = 32                     # GESTURE_STEPS in state.h
SETTLED = 16                   # a window is used when its last SETTLED vectors share one label
TRAIN, VAL, TEST = range(1, 29), range(29, 33), range(33, 37)      # people

# scipy.signal.butter(2, [20, 450], "bandpass", fs=1000, output="sos"), as in dsploop.c
SOS = np.array([[0.7320224765566226, 1.4640449531132451, 0.7320224765566226, 1.559708144216098, 0.6416146817745441],
                [1.0, -2.0, 1.0, -1.8224796026964678, 0.8372542587637753]], dtype=np.float32)
ALPHA = np.float32(1.0 - np.exp(-1.0 / (FS * 0.100)))


def load(path):
    """One recording on an even 1 ms grid: counts [n, 8] (int32) and labels [n]."""
    rows = [line.split() for line in open(path)][1:]
    d = np.array([r for r in rows if len(r) == 10], dtype=np.float64)   # one file ends in a cut-off row
    t = d[:, 0].astype(np.int64)
    grid = np.arange(t[0], t[-1] + 1)
    row = np.searchsorted(t, grid, side="right") - 1          # the newest row at each millisecond
    counts = np.rint(d[row, 1:9] * COUNTS_PER_UNIT).astype(np.int32)
    return counts, d[row, 9].astype(np.int32)


def features(counts):
    """The C66x computation, in float32: one envelope vector per HOP samples -> [n // HOP, 8]."""
    x = counts.astype(np.float32) * np.float32(COUNTS_TO_UNITS)
    n = (len(x) // HOP) * HOP
    z1 = np.zeros((len(SOS), 8), np.float32)
    z2 = np.zeros((len(SOS), 8), np.float32)
    power = np.zeros(8, np.float32)
    out = np.empty((n // HOP, 8), np.float32)
    for i in range(n):
        v = x[i]
        for s, (b0, b1, b2, a1, a2) in enumerate(SOS):
            w = b0 * v + z1[s]
            z1[s] = b1 * v - a1 * w + z2[s]
            z2[s] = b2 * v - a2 * w
            v = w
        power = power + ALPHA * (v * v - power)
        if i % HOP == HOP - 1:
            out[i // HOP] = np.sqrt(power)
    return out


def windows(feat, labels, stride):
    """Model inputs [m, STEPS, 8] and classes 0..5 for the windows with a settled label 1..6."""
    step_label = labels[HOP - 1::HOP][:len(feat)]              # the label at each vector's last sample
    X, y = [], []
    for end in range(STEPS, len(feat) + 1, stride):
        tail = step_label[end - SETTLED:end]
        if 1 <= tail[0] <= 6 and np.all(tail == tail[0]):
            X.append(feat[end - STEPS:end])
            y.append(tail[0] - 1)
    return np.array(X, np.float32).reshape(-1, STEPS, 8), np.array(y, np.int64)


def main():
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(os.path.join(out, "replay"), exist_ok=True)
    import owlog
    sets = {"train": ([], []), "val": ([], []), "test": ([], [])}
    for person in range(1, 37):
        name = "train" if person in TRAIN else "val" if person in VAL else "test"
        for k, path in enumerate(sorted(glob.glob(os.path.join(src, "%02d" % person, "*.txt")))):
            counts, labels = load(path)
            feat = features(counts)
            X, y = windows(feat, labels, stride=2 if name == "train" else 1)
            sets[name][0].append(X)
            sets[name][1].append(y)
            if name == "test":
                cols = {"emg%d" % (c + 1): counts[:, c].tolist() for c in range(8)}
                cols["label"] = labels.tolist()
                owlog.write(os.path.join(out, "replay", "person%02d_%d.owlog" % (person, k + 1)), FS, cols,
                            types={"label": "u32"})
            print("person %02d recording %d: %6.1f s, %5d windows (%s)" % (person, k + 1, len(counts) / FS, len(y), name),
                  flush=True)
    data = {}
    for name, (X, y) in sets.items():
        data["X_" + name], data["y_" + name] = np.concatenate(X), np.concatenate(y)
        print(name, data["X_" + name].shape, "per class:", np.bincount(data["y_" + name], minlength=6).tolist())
    print("feature range: max %.2f, mean %.3f" % (data["X_train"].max(), data["X_train"].mean()))
    np.savez_compressed(os.path.join(out, "windows.npz"), **data)


if __name__ == "__main__":
    main()
