# openWearable web hub

Browser console for a running app. The board streams its state over UDP (start the app
with `-u <this-host>`); this host-side hub receives it (via `gui/scope.py`), serves a uPlot
page to any browser on the network — laptop or phone — and passes the page's controls back
to the board's command channel.

```
gui/
  scope.py              # ScopeListener — UDP ingest (reused)
  webhub/
    server.py           # aiohttp: ingest + /ws + serve web/
    commander.py        # controls -> the board's command channel (UDP 1501)
    dashboard.py        # Dashboard / TimePanel primitives + auto-layout
    web/                # generic vanilla + uPlot frontend (renders any dashboard)
apps/<app>/gui/
    dashboard.py        # thin per-app layout (build() -> Dashboard)
```

## Run

```sh
# synthetic source, no board needed:
python -m gui.webhub.server --selftest

# against a live board publishing to this host (board: app -u <this-host>):
python -m gui.webhub.server --app template --udp 1500 --http 8080
```

Open `http://<this-host>:8080` (find the host IP with `ipconfig getifaddr en0`). Apps with
no `apps/<app>/gui/dashboard.py` get a one-strip-per-field auto layout from the stream.

## Add a dashboard for an app

Create `apps/<app>/gui/dashboard.py` with a `build()` returning a `Dashboard`, referencing
the field names from that app's `format.c` schema. See `apps/template/gui/dashboard.py`.

## Recording, read-outs and run state

- **Record.** Type a trial name and press RECORD: the board starts a log in `datalog/<trial>`
  (relative to where the app was started) and STOP ends it. No name gives `trial_<date>_<time>`;
  an existing file is never overwritten. Beside it the board writes `<trial>.events`, one JSON
  line per event (start with all settings, each command and whether it was applied, arm,
  disarm, a fault, stop), each stamped with the PRU frame number of the data log. Recording does not need the console armed. The button
  shows what the board reports, not what was last pressed.
- **Read-outs.** A dashboard may declare `Readout(label, field, digits)`: the newest value of a
  field shown as a number, for things better read than plotted (a counter that should stay 0).
- **Run state.** A red banner appears when a core raises a fault, with the code and the core
  that raised it, and a grey one when the app on the board has ended.

The board sends this state five times a second in a STATUS frame alongside the data.

## Controls

A dashboard may declare sliders and toggles. They are sent to the board as `<name> <value>`
and are applied only while the console is **ARMED** (the button on the page); the board
starts disarmed and the hub disarms it when the browser disconnects. By default a name is
one of the app's parameters marked `CFG_LIVE` in its `format.c`, and the board refuses a
value outside that parameter's range. Nothing is acknowledged: the app echoes what it
applied, and `armed`, into its telemetry, and the page shows the echo.

Needs Python with `aiohttp` and `numpy` on the host (`pip install -r gui/webhub/requirements.txt`).
Run it from the repository root. Leave `--board` off: the hub learns the board's address
from the telemetry.
