#!/usr/bin/env python3
"""Board self-test for openWearable on the BeagleBone AI-64. Run on the board, as root:

    python3 test/selftest.py            everything (about three minutes)
    python3 test/selftest.py --no-build skip rebuilding the library and the apps
    python3 test/selftest.py chain c66  only the named checks

Each check prints PASS or FAIL with the evidence; the exit status is the number of failures.
It runs real firmware on every core type, so nothing else should be using the board. No
actuators are driven: the apps used are template, test-dsp and test-fault.

Checks:  build   library and every app build
         c66     both C66x cores alive (default image), filter output matches a reference
         c7x     C7x tiny-MLP inference matches its float reference; a second model can replace it
         rate    the PRU control loop runs at the rate it is asked for
         faults  every injected fault stops the run with the right report (apps/test-fault)
         chain   template: PRU samples -> C66x envelopes -> C7x model, no samples dropped
         perapp  an app's own C66x image is loaded when the app starts (apps/test-dsp)
"""
import glob, json, os, re, signal, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "apps", "bin")
RPROC = {"c66_1": "remoteproc0", "c66_2": "remoteproc1"}     # set from /sys at start
results = []


def sh(cmd, env=None, timeout=300):
    """Run a command; return (status, stdout, stderr)."""
    e = dict(os.environ, **(env or {}))
    p = subprocess.run(cmd, shell=isinstance(cmd, str), cwd=ROOT, env=e, stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    return p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")


def report(name, ok, detail):
    results.append((name, ok))
    print("%-4s %-7s %s" % ("PASS" if ok else "FAIL", name, detail))
    sys.stdout.flush()


def find_rproc():
    """Map the two C66x cores and the PRUs/R5F to their remoteproc nodes by device name."""
    want = {"4d80800000.dsp": "c66_1", "4d81800000.dsp": "c66_2", "b034000.pru": "pru0",
            "b038000.pru": "pru1", "5c00000.r5f": "r5f"}
    for d in glob.glob("/sys/class/remoteproc/remoteproc*"):
        name = open(d + "/name").read().strip()
        if name in want:
            RPROC[want[name]] = os.path.basename(d)


def state(core):
    return open("/sys/class/remoteproc/%s/state" % RPROC[core]).read().strip()


def last_row(text):
    """Last row of an app's -v debug output: tab-separated numbers, one row per logged state."""
    rows = [l for l in text.splitlines() if re.match(r"^\d+\t", l)]
    return [float(x) for x in rows[-1].split("\t") if x.strip() != ""] if rows else None


def cores_stopped():
    return all(state(c) == "offline" for c in ("pru0", "pru1"))


# ---------------------------------------------------------------------------------------------
def check_build():
    rc, out, err = sh("make -C library", timeout=600)
    failed = [] if rc == 0 else ["library"]
    apps = sorted(os.path.basename(os.path.dirname(m)) for m in glob.glob(ROOT + "/apps/*/Makefile"))
    for app in apps:
        rc, out, err = sh("make -C apps/%s" % app, timeout=600)
        if rc != 0 or not os.access(os.path.join(BIN, app), os.X_OK):
            failed.append(app)
    report("build", not failed, "%d apps" % len(apps) if not failed else "did not build: " + ", ".join(failed))


def load_default_c66(core):
    """Put the default C66x image on a core (an app may have left its own there)."""
    d = "/sys/class/remoteproc/%s" % RPROC["c66_%d" % core]
    default = "j7-c66_%d-fw" % (core - 1)
    if open(d + "/firmware").read().strip() == default and state("c66_%d" % core) == "running":
        return True
    try:
        if state("c66_%d" % core) == "running":
            open(d + "/state", "w").write("stop")
        open(d + "/firmware", "w").write(default)
        open(d + "/state", "w").write("start")
    except OSError:
        return False
    time.sleep(1.0)
    return state("c66_%d" % core) == "running"


def c66_sources():
    """{core: fingerprint} of the sources each running C66x image says it was built from."""
    rc, out, err = sh("python3 c66/ow/host/ow_c66_peek.py")
    return {int(c): h for c, h in re.findall(r"core (\d) runs .* built from sources (\S+)", out)}


def tree_sources(app=None):
    """The same fingerprint, computed from this tree (c66/ow/srchash.sh)."""
    rc, out, err = sh("sh c66/ow/srchash.sh" + (" apps/" + app if app else ""))
    return out.strip()


def check_c66():
    loaded = all(load_default_c66(c) for c in (1, 2))
    if not loaded:
        report("c66", False, "could not load the default image (is the module from c66/ow/kernel installed?)")
        return
    if not os.path.exists(os.path.join(ROOT, "c66/ow/host/ow_c66_peek.py")):
        report("c66", False, "c66/ow/host is missing from this checkout")
        return
    rc, out, err = sh("python3 c66/ow/host/ow_c66_peek.py --ping")
    alive = rc == 0 and out.strip().endswith("PASS")
    worst = []
    for core in (1, 2):
        rc, out, err = sh("python3 c66/ow/host/ow_c66_dsp.py --core %d" % core)
        m = re.search(r"output ([0-9.e+-]+), envelope ([0-9.e+-]+)", out)
        worst.append(float(m.group(1)) if (m and rc == 0) else float("inf"))
    built, want = c66_sources(), tree_sources()
    current = built.get(1) == want and built.get(2) == want        # the images match this tree's sources
    ok = alive and max(worst) < 1e-3 and current
    report("c66", ok, "both cores alive, ping ok, filter differs from the reference by at most %.1e; "
           "images built from this tree's sources (%s)" % (max(worst), want)
           if ok else "alive=%s, filter difference %s, images built from %s, this tree's sources are %s"
           % (alive, worst, built, want))


def check_c7x():
    rc, out, err = sh("python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_tiny_net.bin tidl/ow/models/ow_tiny_io.bin",
                      timeout=120)
    m = re.search(r"max \|abs err\| =([0-9.]+)\s+(PASS|FAIL)", out)
    ok = rc == 0 and m is not None and m.group(2) == "PASS"
    if not ok:
        report("c7x", False, "tiny MLP: " + (out + err).strip()[-120:])
        return
    # A second, different network in the same boot, then the first again: the firmware
    # replaces the loaded network when the host stages another.
    rc2, out2, err2 = sh("python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_mlp32x4_net.bin "
                         "tidl/ow/models/ow_mlp32x4_io.bin --n-in 32 --n-out 4", timeout=120)
    m2 = re.search(r"C7x status=0 .*output=\[([-0-9., ]+)\]", out2)
    y = [float(v) for v in m2.group(1).split(",")] if m2 else []
    swap = rc2 == 0 and len(y) == 4 and abs(y[2] - 0.7479) < 0.01 and max(abs(y[0]), abs(y[1]), abs(y[3])) < 0.01
    rc3, out3, err3 = sh("python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_tiny_net.bin tidl/ow/models/ow_tiny_io.bin",
                         timeout=120)
    m3 = re.search(r"max \|abs err\| =([0-9.]+)\s+(PASS|FAIL)", out3)
    back = rc3 == 0 and m3 is not None and m3.group(2) == "PASS"
    report("c7x", swap and back, "tiny MLP, max error %s; swapped to a second model (%s) and back (%s)"
           % (m.group(1), "ok" if swap else "FAILED: " + (out2 + err2).strip()[-80:], "ok" if back else "FAILED"))


def check_rate():
    seconds = 10
    rc, out, err = sh([os.path.join(BIN, "test-fault"), "-v", "-t", str(seconds)])
    row = last_row(out)
    if rc != 0 or row is None:
        report("rate", False, "test-fault -t %d ended with status %d" % (seconds, rc))
        return
    hz = row[0] / seconds                       # column 0 = frame; rows come every 96 frames
    ok = 970.0 <= hz <= 1005.0 and cores_stopped()
    report("rate", ok, "%.0f frames in %d s = %.0f Hz (asked for 1000); PRUs %s afterwards"
           % (row[0], seconds, hz, "offline" if cores_stopped() else "STILL RUNNING"))


def check_faults():
    # mode -> (error code, core) expected in the [FAULT] line; see apps/test-fault/README.md
    expect = {1: (7, "PRU1"), 2: (6, "PRU0"), 3: (6, "PRU1"), 4: (7, "R5F"), 5: (9, "PRU0")}
    bad = []
    for mode, (code, core) in expect.items():
        rc, out, err = sh([os.path.join(BIN, "test-fault"), "-t", "8"], env={"OW_FAULT": str(mode)})
        m = re.search(r"\[FAULT\] run stopped: code=(\d+) core=(\w+)", err)
        if not (rc == 2 and m and int(m.group(1)) == code and m.group(2) == core and cores_stopped()):
            bad.append("mode %d: status %d, %s" % (mode, rc, m.group(0) if m else "no [FAULT] line"))
    report("faults", not bad, "%d injected faults reported with the right code and core; PRUs offline after each"
           % len(expect) if not bad else "; ".join(bad))


def check_chain():
    rc, out, err = sh([os.path.join(BIN, "template"), "-v", "-t", "15", "-n", "apps/template/ow_tiny_net.bin",
                       "-i", "apps/template/ow_tiny_io.bin", "-p", "1"])
    row = last_row(out)
    if rc != 0 or row is None or len(row) < 22:
        report("chain", False, "template ended with status %d: %s" % (rc, err.strip()[-120:]))
        return
    # template log schema (apps/template/format.c): frame pru0var pru1var cpuvar nn_y0..7
    # nn_seq nn_stamp nn_status env1..4 dsp_drops dsp_status r5fvar
    nn_y, nn_status, env, drops, dsp_status = row[4:12], row[14], row[15:19], row[20], row[21]
    lo, hi = (0.02, 0.60, 0.60, 0.07), (0.08, 0.78, 0.78, 0.15)      # 5, 50, 200, 480 Hz channels
    env_ok = all(l <= e <= h for e, l, h in zip(env, lo, hi))
    nn_ok = nn_status == 0 and 0.36 <= nn_y[1] <= 0.50 and 0.32 <= nn_y[7] <= 0.44 and nn_y[2] == 0
    current = c66_sources().get(1) == tree_sources("template")     # the template's own C66x image is up to date
    ok = env_ok and nn_ok and drops == 0 and dsp_status == 0 and current
    report("chain", ok, "envelopes %s, model outputs y1=%.3f y7=%.3f, dropped samples %d%s"
           % (" ".join("%.2f" % e for e in env), nn_y[1], nn_y[7], drops,
              "" if current else "; the template's C66x image is NOT built from this tree's sources (rebuild it)"))


def check_perapp():
    rc, out, err = sh([os.path.join(BIN, "test-dsp"), "-v", "-t", "8", "-p", "2"])
    row = last_row(out)
    named = 'runs "test-dsp' in out
    if rc != 0 or row is None or len(row) < 14:
        report("perapp", False, "test-dsp ended with status %d: %s" % (rc, err.strip()[-120:]))
        return
    # test-dsp log schema: frame pru0var pru1var cpuvar env1..8 dsp_stamp dsp_blocks dsp_drops dsp_status r5fvar
    env, drops = row[4:12], row[14]
    mav = 0.58 <= env[3] <= 0.70                 # its own hooks give 2/pi = 0.637, not the default 0.707
    ok = named and mav and drops == 0
    current = c66_sources().get(2) == tree_sources("test-dsp")
    report("perapp", ok and current,
           'core 2 %s%s, 100 Hz envelope %.3f (its own hooks give 0.64, the default 0.71), dropped %d'
           % ("runs test-dsp's image" if named else "did NOT report test-dsp's image",
              ", built from this tree's sources" if current else ", but NOT built from this tree's sources (rebuild it)",
              env[3], drops))


def check_watchdog():
    # The real-time cores must stop when the Linux app stops being alive: PRU0 raises fault 8
    # when the app's heartbeat stands still for 100 ms.
    app = os.path.join(BIN, "test-fault")
    def start():
        p = subprocess.Popen([app, "-t", "30"], cwd=ROOT, stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
        time.sleep(5.0)                               # cores started and ticking
        return p
    # 1. the app is paused: when it is let go again it must find the fault and end with status 2
    p = start()
    p.send_signal(signal.SIGSTOP)
    time.sleep(0.5)
    p.send_signal(signal.SIGCONT)
    try:
        out, err = p.communicate(timeout=20)
    except subprocess.TimeoutExpired:
        p.kill()
        out, err = p.communicate()
    m = re.search(r"\[FAULT\] run stopped: code=(\d+) core=(\w+)", err)
    paused = p.returncode == 2 and m is not None and (int(m.group(1)), m.group(2)) == (8, "PRU0") and cores_stopped()
    # 2. the app is killed outright: nobody reports the fault, so the next start must
    p = start()
    p.kill()
    p.communicate()
    time.sleep(0.5)
    rc, out, err = sh([app, "-t", "2"])
    m = re.search(r"previous run ended with a fault: code=(\d+) core=(\w+)", out)
    killed = rc == 0 and m is not None and (int(m.group(1)), m.group(2)) == (8, "PRU0") and cores_stopped()
    gap = re.search(r"longest gap (\d+) ms \(A72\), (\d+) ms \(R5F\)", out)
    report("watchdog", paused and killed,
           "paused app: %s; killed app: %s; a healthy 2 s run saw gaps of %s ms (A72) and %s ms (R5F), limit 100"
           % ("run stopped with fault 8 from PRU0" if paused else "NOT stopped (status %s)" % p.returncode,
              "next start reported fault 8 from PRU0" if killed else "NOT reported",
              gap.group(1) if gap else "?", gap.group(2) if gap else "?"))


def check_config():
    # A config file sets parameters by name; a wrong name or value must stop the app.
    tmp = "/tmp/ow-selftest-config.json"
    def run(text, seconds=6):
        open(tmp, "w").write(text)
        return sh([os.path.join(BIN, "test-fault"), "-v", "-t", str(seconds), "-c", tmp])
    rc, out, err = run('{"loop_rate_hz": 500}')
    row = last_row(out)
    hz = row[0] / 6 if (rc == 0 and row) else 0.0
    half = 480.0 <= hz <= 503.0
    rc1, out1, err1 = run('{"loop_rate": 500}')
    rc2, out2, err2 = run('{"loop_rate_hz": 5}')
    rc3, out3, err3 = run('{"loop_rate_hz": 500,}')
    left_running = not cores_stopped()            # a refused start must not leave the PRUs loaded
    refused = (rc1 != 0 and "not a parameter" in err1 and rc2 != 0 and "outside its range" in err2
               and rc3 != 0 and "not a JSON object" in err3)
    rc4, out4, err4 = sh([os.path.join(BIN, "template"), "-t", "3", "-c", "default"])
    named = rc4 == 0 and "apps/template/config/default.json" in out4
    os.remove(tmp)
    ok = half and refused and named and cores_stopped() and not left_running
    report("config", ok, "loop_rate_hz 500 gives %.0f Hz; unknown name, out-of-range value and bad JSON %s; "
           "-c default %s%s" % (hz, "all refused" if refused else "NOT all refused (%d %d %d)" % (rc1, rc2, rc3),
                              "found in the app's config directory" if named else "NOT found",
                                "; PRUs LEFT RUNNING after a refused start" if left_running else ""))


def check_telemetry():
    # The template streams its state to this machine (-u) and takes commands back. Listen on
    # the loopback address, then walk through: a command while disarmed (must be ignored),
    # arm, the same command (must show up in the echo), an out-of-range value (must be
    # refused), disarm. No package beyond the standard library is needed here; the host-side
    # listener for real use is gui/scope.py.
    import socket, struct
    types = {"u8": "B", "i8": "b", "u16": "H", "i16": "h", "u32": "I", "i32": "i",
             "u64": "Q", "i64": "q", "f32": "f", "f64": "d", "fix16": "i"}
    rx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    rx.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    rx.bind(("127.0.0.1", 1500))
    rx.settimeout(0.2)
    tx = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    say = lambda line: tx.sendto((line + "\n").encode(), ("127.0.0.1", 1501))
    app = subprocess.Popen([os.path.join(BIN, "template"), "-t", "9", "-u", "127.0.0.1"], cwd=ROOT,
                           stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           universal_newlines=True)
    # (seconds after the first data frame, command); what the echo must show is checked below
    trial = "selftest_%d" % int(time.time())
    script = [(1.0, "setpoint 0.5"), (1.5, "record_start " + trial), (2.0, "arm 1"), (3.0, "setpoint 0.5"),
              (4.0, "setpoint 5"), (4.5, "record_stop"), (5.0, "arm 0")]
    rec, fields, rows, lost, last_seq, t0 = None, [], [], 0, None, None
    status = []                                              # (seconds, {key: value}) from STATUS frames
    deadline = time.time() + 40
    while app.poll() is None and time.time() < deadline:
        try:
            pkt = rx.recv(2048)
        except socket.timeout:
            continue
        if len(pkt) < 12 or pkt[:2] != b"OW":
            continue
        kind, seq = pkt[3], struct.unpack_from("<I", pkt, 8)[0]
        if kind == 1:                                        # SCHEMA frame: the '#fields:' text
            m = re.search(r"#fields:\s*(\S+)", pkt[12:].decode("ascii", "replace"))
            if m and rec is None:
                fields = [f.split(":") for f in m.group(1).split(",")]
                rec = struct.Struct("<" + "".join(types[t] for _, t in fields))
        elif kind == 2 and t0 is not None:                   # STATUS frame: "key=value ..."
            status.append((time.time() - t0, dict(t.split("=", 1) for t in pkt[12:].decode("ascii", "replace").split()
                                                  if "=" in t)))
        elif kind == 0 and rec is not None and len(pkt) >= 12 + rec.size:
            t0 = t0 or time.time()
            if last_seq is not None:
                lost += (seq - last_seq - 1) & 0xFFFFFFFF
            last_seq = seq
            v = dict(zip((n for n, _ in fields), rec.unpack_from(pkt, 12)))
            rows.append((time.time() - t0, v["armed"], v["setpoint"] / 65536.0))
            while script and rows[-1][0] >= script[0][0]:
                say(script.pop(0)[1])
    try:
        out, err = app.communicate(timeout=30)
    except subprocess.TimeoutExpired:
        app.kill()
        out, err = app.communicate()
    rx.close()
    tx.close()
    at = lambda t: min(rows, key=lambda r: abs(r[0] - t)) if rows else (0, -1, -1)   # the row nearest a time
    ignored  = at(1.8)[1:] == (0, 0.0)                       # disarmed: the command changed nothing
    armed    = at(2.8)[1] == 1
    applied  = armed and abs(at(3.8)[2] - 0.5) < 0.001
    refused  = abs(at(4.8)[2] - 0.5) < 0.001                 # 5 is outside -1..1: still 0.5
    disarmed = at(5.8)[1] == 0
    rate = len(rows) / rows[-1][0] if rows and rows[-1][0] > 0 else 0.0
    # recording asked for by the host: the status frames must say so, and the file must hold the data
    st_at = lambda t: min(status, key=lambda s: abs(s[0] - t))[1] if status else {}
    log_file = os.path.join(ROOT, st_at(3.0).get("file", "-"))
    recording = st_at(3.0).get("logging") == "1" and st_at(3.0).get("file", "").startswith("datalog/" + trial)
    stopped = st_at(5.5).get("logging") == "0"
    ended = bool(status) and status[-1][1].get("running") == "0"
    size = os.path.getsize(log_file) if recording and os.path.exists(log_file) else 0
    # its event log: one JSON line per event, stamped with the PRU frame, in the order things happened
    events = []
    if size and os.path.exists(log_file + ".events"):
        events = [json.loads(l) for l in open(log_file + ".events")]
        os.remove(log_file + ".events")
    kinds = [(e["event"], e.get("value")) for e in events]
    frames = [e["frame"] for e in events]
    logged = (kinds == [("start", None), ("arm", None), ("set", 0.5), ("refused", 5.0), ("stop", None)]
              and "loop_rate_hz" in events[0].get("config", {}) and frames == sorted(frames)
              and 2500 <= frames[-1] - frames[0] <= 3500)                 # recorded from 1.5 s to 4.5 s
    if size:
        os.remove(log_file)
    recorded = recording and stopped and size > 2000 * (rec.size if rec else 1)   # 3 s at 1 kHz, at least 2 s kept
    recorded = recorded and logged
    ok = (app.returncode == 0 and ignored and applied and refused and disarmed and lost == 0
          and 150 <= rate <= 250 and recorded and ended and cores_stopped())
    report("telemetry", ok, "%d frames at %.0f per second, %d lost; disarmed command %s, armed command %s, "
           "out-of-range value %s, disarm %s; remote recording %s (%d kB, event log %s); end of run %s"
           % (len(rows), rate, lost, "ignored" if ignored else "NOT ignored", "applied" if applied else "NOT applied",
              "refused" if refused else "NOT refused", "seen" if disarmed else "NOT seen",
              "started and stopped" if recorded else "FAILED", size // 1024,
              "correct" if logged else "WRONG: %s" % kinds, "reported" if ended else "NOT reported")
           if rows else "no telemetry frames received (app status %s): %s" % (app.returncode, (err or "")[-160:]))


def check_latency():
    # Template block length is 10 samples: a C66x result should be visible to the PRU within a
    # few ticks of its newest sample, and the chain's output never older than block + a few ticks.
    rc, out, err = sh("python3 test/latency.py --seconds 15", timeout=180)
    worst = {}
    for path, kind in (("C66x", "on arrival"), ("chain", "any tick")):
        m = re.search(r"%s\s+%s.*max\s+([0-9.]+) ms" % (path, kind), out)
        worst[path] = float(m.group(1)) if m else float("inf")
    ok = rc == 0 and "WARNING" not in out and worst["C66x"] <= 4.0 and worst["chain"] <= 20.0
    report("latency", ok, "sample to C66x result at most %.0f ms (limit 4), age of the chain's output at most %.0f ms (limit 20)"
           % (worst["C66x"], worst["chain"]) if rc == 0 else "latency.py failed: " + (out + err).strip()[-160:])


CHECKS = [("build", check_build), ("c66", check_c66), ("c7x", check_c7x), ("rate", check_rate),
          ("faults", check_faults), ("watchdog", check_watchdog), ("config", check_config), ("chain", check_chain), ("perapp", check_perapp),
          ("telemetry", check_telemetry), ("latency", check_latency)]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    skip_build = "--no-build" in sys.argv
    unknown = [a for a in args if a not in dict(CHECKS)]
    if unknown or "--help" in sys.argv or "-h" in sys.argv:
        print(__doc__)
        return 2 if unknown else 0
    if os.geteuid() != 0:
        print("run as root (the checks load firmware and read /dev/mem)")
        return 2
    find_rproc()
    for name, fn in CHECKS:
        if (args and name not in args) or (name == "build" and skip_build and not args):
            continue
        try:
            fn()
        except Exception as e:                   # a check that crashes is a failed check
            report(name, False, "%s: %s" % (type(e).__name__, e))
    failed = [n for n, ok in results if not ok]
    print("\n%d of %d checks passed%s" % (len(results) - len(failed), len(results),
                                          "" if not failed else "; FAILED: " + ", ".join(failed)))
    return len(failed)


if __name__ == "__main__":
    sys.exit(main())
