# Writing an app (BeagleBone AI-64)

An openWearable app is a directory under `apps/` holding a few small files, one per
compute core, plus a description of the data they share. The library supplies everything
else: the real-time loops, loading firmware onto the cores, logging, telemetry, and the
bridges to the DSP and inference cores. This page explains how the pieces fit. The working
example is [`apps/template`](../apps/template/); start a new app by copying it.

```sh
cp -r apps/template apps/myapp
# in apps/myapp/Makefile: APP_NAME = myapp
make myapp            # from the repository root, on the board
apps/bin/myapp
```

## The cores and who does what

| Core | Role | Your file | Runs |
|---|---|---|---|
| PRU0, PRU1 | Deterministic I/O and control | `pruloop.c` | every tick of the loop timer |
| R5F | Real-time computation, bus peripherals (SPI, I2C) | `r5floop.c` | every Nth tick |
| C66x (2) | Signal processing on blocks of samples | `c66loop.c` | when the A72 hands it a block |
| C7x | Neural-network inference | a compiled model | when the A72 asks |
| A72 (Linux) | Start-up, menu, logging, telemetry, carrying data to and from the C66x and C7x | `uiloop.c`, `cpuloop.c`, `dsploop.c`, `nnloop.c` | not real-time |

The PRU loop is the clock of the system. Everything is counted in its ticks: the `frame`
counter in the state is the time base of the log, the telemetry and the event log.

## The shared data: `state.h`

`state.h` defines the three things every core agrees on:

- **`state_t`**: what the system *is* on one tick: sensor readings, outputs, counters. The
  PRU fills one per tick into a ring in shared memory. This is what gets logged and streamed.
- **`param_mem_t`**: the settings. The A72 writes them before the cores start.
- **`cpu_state_t`, `r5f_state_t`**: results the A72 and the R5F produce. The PRU copies them
  into each tick's `state_t`, so they are logged with everything else and the PRU can use them.

After changing `state.h`, just run `make`: every core's code is rebuilt.

## Each core's hooks

Every core follows the same lifecycle: `Init` once, `Update` repeatedly, `Cleanup` once.

**PRU** (`pruloop.c`), for each of PRU0 and PRU1:

```c
void Pru0Init(pru_mem_t* mem);
void Pru0UpdateState(const pru_view_t* view, pru_io_t* io);    // read sensors into io->s
void Pru0UpdateControl(const pru_view_t* view, pru_io_t* io);  // compute and drive outputs
void Pru0Cleanup(void);                                        // leave outputs safe
```

`view` is what a hook may read (parameters, counters); `io->s` is this tick's `state_t`.
Either PRU can own any peripheral: which core does what is the app's choice.

**R5F** (`r5floop.c`): the same four hooks as `R5f0Init` … `R5f0Cleanup`. List the bus
drivers it needs in the Makefile (`R5F_DRIVERS = mcspi_j721e.c gpio_j721e.c`).

**A72** (`cpuloop.c`): `CpuInit`, `CpuLoop`, `CpuCleanup`, for work that needs Linux and
does not need to be on time.

### Faults

Any real-time core that detects something wrong calls `ErrorRaise(code, context)`. Both
PRU loops then stop, every core's `Cleanup` runs, and the app exits with status 2 after
printing which core raised what. The same happens if the Linux app itself stops being alive. The app and the R5F each keep
a heartbeat that PRU0 checks every tick; if one stands still for 100 ms (the app crashed,
was killed, or is paused in a debugger) PRU0 raises the fault. An app that died cannot
report it, so the next app to start prints it.

Two rules follow:

- **`Cleanup` must leave hardware safe** (valves vented, motors off). It is what runs after a fault.
- **No wait may be unbounded.** A loop that waits for a device must give up after a set
  number of tries and raise a fault.

## Signal processing on a C66x (optional)

Run the app with `-p 1` or `-p 2` to use a DSP core. Two files are involved:

- **`dsploop.c`** (A72 side) says *what* to send: how many channels (`DspChannels`), where
  each sample comes from in the state (`DspSample`), how many samples make a block
  (`DspBlock`), the filter settings (`DspConfig`), and where the result goes (`DspPublish`).
- **`c66loop.c`** (C66x side) is the processing itself: `C66Init`, `C66Config`, and
  `C66Process(in, out, feature, n_ch, n_samp)`.

Every sample the PRU produces reaches the C66x once and in order. The block length sets how
often a fresh result comes back: small blocks suit control, larger ones block-based
processing. `c66loop.c` is compiled on an x86-64 Linux machine, because the C66x compiler
does not run on the board (see [`c66/ow/README.md`](../c66/ow/README.md)); the app's Makefile
installs the result and the library loads it onto the core when the app starts. An app
without a `c66loop.c` gets the default image (band-pass filter and envelope).

## Inference on the C7x (optional)

Run the app with `-n <net.bin> -i <io.bin>`. `nnloop.c` holds `NnForward`, which fills the
model's input, and `NnInterpret`, which is called with each output. The output is also
written into `cpu_state`, so it is logged and the PRU can act on it. Set the model's input
and output sizes as `N_FEAT` and `N_OUT` in `state.h`. The model runs every 2 ms, or at once
when your code calls `NnKick()` because new input has arrived. Compiling a model is covered
in [`tidl/ow/models/README.md`](../tidl/ow/models/README.md).

In the template, with both `-p` and `-n -i`, the C66x envelopes are the model's input: one
app runs PRU samples through DSP into inference.

## Settings: the parameter table and config files

`format.c` holds one table of the app's settings:

```c
const cfg_param_t ow_config[] = {
  //  name                type       where it lives                       count default min max
  { "loop_rate_hz",       CFG_U32,   offsetof(param_mem_t, fs_hz),        1,    1000,   10, 20000 },
  { "pressure_limit_kpa", CFG_FIX16, offsetof(param_mem_t, p_limit),      1,    40,     0,  60, CFG_LIVE },
};
```

- **Config files.** `-c <name>` applies `apps/<app>/config/<name>.json` on top of the
  defaults. A file is one JSON object naming what differs: `{ "pressure_limit_kpa": 35 }`.
  A name that is not in the table, or a value outside its range, stops the app.
- **Names carry the meaning.** JSON has no comments, so say what the number is and its unit.
- **`CFG_LIVE`** marks a setting that may also be changed while the app runs. Most settings
  are read once when the cores start; mark only those the real-time code reads every tick.

## The log schema: `format.c`

The second table in `format.c` lists which fields of `state_t` are logged, with their types.
The same table defines the log file, the telemetry stream and the `-v` debug screen, so a
field added there appears in all three.

## Running

| Option | Effect |
|---|---|
| `-c <name>` | settings from `config/<name>.json` |
| `-t <seconds>` | end the run after that time, through the normal clean-up |
| `-o <file>` | log the whole run to a file |
| `-u <host>` | stream telemetry to a host and accept commands from it |
| `-p <core>` | signal processing on C66x core 1 or 2 |
| `-n <net> -i <io>` | inference on the C7x |
| `-v` | print the state as text instead of showing the menu |

`-t` with `-o` gives an unattended run: no keyboard needed, which is how scripts and tests
run an app. Without them the app shows the menu defined in `uiloop.c`.

## What a recording contains

A recording is two files:

- **The data log**: a text header (date, loop rate, the settings in use, the list of fields)
  followed by one binary record per tick.
- **The event log**, `<file>.events`: one JSON line for each thing that happened at a moment:
  the start (with every setting), each change of a setting and whether it was applied, arm
  and disarm, a fault, the stop. Each line carries the `frame` number of the data log.

`utils/owlog.py` and `utils/owlog.m` read both in one call:

```python
import owlog
trial = owlog.read("datalog/my_trial")
trial["frame"], trial.config, trial.events
```

## Watching and controlling from a browser

Start the app with `-u <host>` and run the web console on that host
([`gui/webhub/README.md`](../gui/webhub/README.md)). What the page shows for your app is
declared in `apps/<app>/gui/dashboard.py`:

```python
from gui.webhub import Dashboard, TimePanel, Slider, Readout

def build():
    d = Dashboard(title="myapp", x="frame")
    d.add(TimePanel("Pressure", ["p_measured", "p_target"], y="kPa"))
    d.readout(Readout("dropped samples", "dsp_drops"))
    d.control(Slider("limit (kPa)", cmd="pressure_limit_kpa", echo="p_limit", lo=0, hi=60, step=1))
    return d
```

- **Plots and read-outs** name fields from the log schema.
- **Controls** name `CFG_LIVE` settings. They apply only while the page is ARMED, and the
  board refuses a value outside the setting's range.
- **Echo.** Nothing is acknowledged. For a control to show what the board applied, the PRU
  copies the setting into a state field each tick (`io->s->p_limit = view->p->p_limit`) and
  the control names that field as its `echo`. Copy the template's `armed` field the same way.
- **Record** starts and stops a recording on the board from the page.

## Checking your work

`make test` on the board builds every app and checks each core type with real firmware
([`test/README.md`](../test/README.md)). Run it after changing the library or a shared
header. `python3 test/latency.py` measures how long a sample takes to come back as a result.
