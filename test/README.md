# test — board self-test

One command checks the whole platform on the BeagleBone AI-64. Run it on the board, as root,
from the repository root:

```sh
python3 test/selftest.py              # everything, about four minutes
python3 test/selftest.py --no-build   # skip rebuilding the library and the apps
python3 test/selftest.py chain c66    # only the named checks
```

It prints one `PASS` or `FAIL` line per check with the evidence, then a summary; the exit status
is the number of failed checks. It runs real firmware on every core type, so nothing else should
be using the board while it runs. No actuators are driven.

| Check | What must hold |
|---|---|
| `build` | the PRU library and every app in `apps/` build |
| `c66` | both C66x cores run the default image, answer a ping, and their filter output matches a Python reference |
| `c7x` | the tiny MLP on the C7x matches its float reference; a second model replaces it and the first comes back, without a reboot |
| `rate` | the PRU control loop runs at the rate it is asked for, and the cores stop when the app ends |
| `faults` | each fault injected by `apps/test-fault` stops the run with the right code and core |
| `watchdog` | the run stops with fault 8 when the Linux app is paused, and when it is killed the next start reports that fault |
| `config` | a JSON config file sets a parameter by name (the loop runs at the rate it asks for); a wrong name, an out-of-range value and malformed JSON each stop the app |
| `chain` | `apps/template` with `-n -i -p`: PRU samples become C66x envelopes become C7x outputs, none dropped |
| `perapp` | `apps/test-dsp` gets its own C66x image when it starts |
| `telemetry` | the template streams its state over UDP with no frame lost, and takes commands back: ignored while disarmed, applied and echoed while armed, refused when out of range; a log can be started and stopped from the host, its event log lists what happened in order, and the end of the run is reported |
| `latency` | a sample's C66x result reaches the PRU within 4 ms, and the chain's output is never older than 20 ms (`test/latency.py`) |

Requirements: the `c66/ow` firmware installed (`make -C c66/ow install`), the remoteproc module
from `c66/ow/kernel`, and the C7x firmware and models from `tidl/ow`.

Not covered: the first app run after a power-up (needs a reboot), bus timeouts on real hardware,
and anything that needs a peripheral attached (`test-hx711`, `test-pams`, `test-ads1299`,
`test-ads131m08` are built but not run).

`test/latency.py` on its own prints the full picture: how long a PRU sample takes to come back
as a C66x envelope and as a C7x output, measured in PRU ticks from a log of every tick.

After changing the library, a shared header or the build files, run the whole thing. Apps are
run unattended: `-t <seconds>` ends a run through its normal clean-up and `-o <file>` logs it.
