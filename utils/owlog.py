#!/usr/bin/env python3
"""Read an openWearable trial: the data log, its settings and its event log.

    import owlog
    trial = owlog.read("datalog/my_trial")
    trial.fs_hz                 # loop rate from the header
    trial.config                # settings in use when recording began (a dict)
    trial.fields                # column names, in file order
    trial["frame"]              # one column (a numpy array if numpy is installed, else a list)
    trial.t                     # seconds since the first record, from the frame counter
    trial.events                # the event log: a list of dicts, each with "frame" and "event"
    trial.events_named("set")   # only the events of one kind
    trial.index_of(frame)       # row of a frame number (to place an event in the data)

    owlog.write(path, fs_hz, {"emg1": [...], "label": [...]})   # make a log from data

Run it as a program for a summary:   python3 utils/owlog.py datalog/my_trial

A log is an ASCII header ('#' lines: '#fs_hz:', '#config:', '#fields:', '#record_bytes:',
ending in '#DATA'), then fixed-size little-endian binary records. Fixed-point columns
(fix16, Q16.16) are returned as floats. The event log is the file <log>.events beside it:
one JSON object per line. Works with the Python standard library alone.
"""
import json
import os
import re
import struct
import sys

try:
    import numpy as np
except ImportError:                      # the board has no numpy; lists work everywhere
    np = None

_STRUCT = {"u8": "B", "i8": "b", "u16": "H", "i16": "h", "u32": "I", "i32": "i",
           "u64": "Q", "i64": "q", "f32": "f", "f64": "d", "fix16": "i"}
_NUMPY = {"u8": "<u1", "i8": "<i1", "u16": "<u2", "i16": "<i2", "u32": "<u4", "i32": "<i4",
          "u64": "<u8", "i64": "<i8", "f32": "<f4", "f64": "<f8", "fix16": "<i4"}


class Trial:
    """One recorded trial. Columns are read with trial["name"]."""

    def __init__(self, path, header, fields, types, columns, events):
        self.path = path
        self.header = header             # the ASCII header, as text
        self.fields = fields
        self.types = types               # {field: type name from the header}
        self._columns = columns
        self.events = events
        fs = re.search(r"^#fs_hz:\s*(\d+)", header, re.M)
        self.fs_hz = int(fs.group(1)) if fs else None
        cfg = re.search(r"^#+config:\s*(\{.*\})\s*$", header, re.M)
        self.config = json.loads(cfg.group(1)) if cfg else {}
        if not self.config and events and "config" in events[0]:
            self.config = events[0]["config"]

    def __getitem__(self, field):
        return self._columns[field]

    def __len__(self):
        return len(self._columns[self.fields[0]]) if self.fields else 0

    @property
    def t(self):
        """Seconds since the first record, from the frame counter and the loop rate."""
        frame = self._columns["frame"]
        if np is not None:
            return (frame - frame[0]).astype(float) / self.fs_hz
        return [(f - frame[0]) / self.fs_hz for f in frame]

    def gaps(self):
        """Number of places where the frame counter does not go up by exactly one."""
        frame = self._columns["frame"]
        if np is not None:
            return int((np.diff(frame.astype(np.int64)) != 1).sum())
        return sum(1 for i in range(1, len(frame)) if frame[i] != frame[i - 1] + 1)

    def index_of(self, frame):
        """Row of the record with this frame number (the nearest row if it was not logged)."""
        first = int(self._columns["frame"][0])
        return max(0, min(len(self) - 1, int(frame) - first))

    def events_named(self, kind):
        return [e for e in self.events if e.get("event") == kind]


def read(path):
    """Read a data log and, if it is there, its event log (<path>.events)."""
    raw = open(path, "rb").read()
    cut = raw.find(b"#DATA\n")
    if cut < 0:
        raise ValueError("%s: no #DATA line; not an openWearable log" % path)
    header, data = raw[:cut].decode("ascii", "replace"), raw[cut + 6:]
    m = re.search(r"^#fields:\s*(\S+)", header, re.M)
    size = re.search(r"^#record_bytes:\s*(\d+)", header, re.M)
    if not m or not size:
        raise ValueError("%s: header has no #fields or #record_bytes line" % path)
    pairs = [f.split(":") for f in m.group(1).split(",")]
    fields = [name for name, _ in pairs]
    types = dict(pairs)
    size = int(size.group(1))
    count = len(data) // size            # a log cut short mid-record loses only that record

    if np is not None:
        dtype = np.dtype([(name, _NUMPY[t]) for name, t in pairs])
        if dtype.itemsize != size:
            raise ValueError("%s: fields add up to %d bytes, header says %d" % (path, dtype.itemsize, size))
        rec = np.frombuffer(data, dtype=dtype, count=count)
        columns = {name: (rec[name] / 65536.0 if t == "fix16" else rec[name].copy()) for name, t in pairs}
    else:
        packer = struct.Struct("<" + "".join(_STRUCT[t] for _, t in pairs))
        if packer.size != size:
            raise ValueError("%s: fields add up to %d bytes, header says %d" % (path, packer.size, size))
        columns = {name: [] for name in fields}
        for off in range(0, count * size, size):
            for (name, t), v in zip(pairs, packer.unpack_from(data, off)):
                columns[name].append(v / 65536.0 if t == "fix16" else v)

    events = []
    if os.path.exists(path + ".events"):
        with open(path + ".events") as f:
            events = [json.loads(line) for line in f if line.strip()]
    return Trial(path, header, fields, types, columns, events)


def write(path, fs_hz, columns, types=None, config=None):
    """Write an openWearable log from data, e.g. to replay it on a board (-r <file>).

    columns: {name: sequence of values}, all the same length, written in that order.
    types:   {name: type}, from u8 i8 u16 i16 u32 i32 u64 i64 f32 f64 fix16; the default
             is i32. A fix16 column is given as ordinary numbers and stored as Q16.16.
    If there is no "frame" column, one counting from 0 is put first.
    """
    types = dict(types or {})
    names = list(columns)
    n = len(columns[names[0]])
    if "frame" not in columns:
        columns = dict({"frame": range(n)}, **columns)
        names = ["frame"] + names
        types["frame"] = "u32"
    kinds = [types.get(name, "i32") for name in names]
    packer = struct.Struct("<" + "".join(_STRUCT[k] for k in kinds))
    conv = [(lambda v: int(round(v * 65536.0))) if k == "fix16" else (float if k in ("f32", "f64") else int)
            for k in kinds]
    header = ("#openWearable-log v1\n#fs_hz: %d\n#config: %s\n#fields: %s\n#record_bytes: %d\n#DATA\n"
              % (fs_hz, json.dumps(config or {}), ",".join("%s:%s" % nk for nk in zip(names, kinds)), packer.size))
    cols = [columns[name] for name in names]
    with open(path, "wb") as f:
        f.write(header.encode("ascii"))
        for i in range(n):
            f.write(packer.pack(*[c(col[i]) for c, col in zip(conv, cols)]))


def summary(trial):
    """A few lines describing a trial, as text."""
    n = len(trial)
    out = ["%s: %d records, %.2f s at %s Hz, %d columns, %d gaps in the frame count"
           % (trial.path, n, (n / trial.fs_hz) if trial.fs_hz else 0.0, trial.fs_hz, len(trial.fields), trial.gaps())]
    out.append("settings: " + (json.dumps(trial.config) if trial.config else "(none in this file)"))
    if trial.events:
        first = int(trial["frame"][0])
        out.append("events:")
        for e in trial.events:
            rest = {k: v for k, v in e.items() if k not in ("frame", "time_s", "event", "config")}
            when = (e["frame"] - first) / trial.fs_hz if trial.fs_hz else 0.0
            out.append("  %8.3f s  frame %-8d %-8s %s" % (when, e["frame"], e["event"],
                                                          " ".join("%s=%s" % kv for kv in rest.items())))
    else:
        out.append("events: no event log beside this file")
    return "\n".join(out)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    print(summary(read(sys.argv[1])))
