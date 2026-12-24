# template — multi-core app skeleton (starting point)

The reference app and **the starting point for any new app**: brings up one of each
core in the `Init / Update / Cleanup` lifecycle — **PRU0, PRU1, R5F, A72** — with
optional **C7x + MMA** neural-net inference and optional **C66x** signal filtering.
Copy it and fill in the per-core hooks.

## What it does
- **PRU0/PRU1, R5F, A72** — each core runs the lifecycle and just increments its own
  counter (`pru0var`, `pru1var`, `r5fvar`). **No peripherals are wired** — it's a
  pure skeleton; add device bring-up in the hooks.
- **C7x** (optional) — runs a TIDL MLP (16 in → 8 out); the A72 bridges features in
  and predictions out.
- **C66x** (optional) — band-pass filters four channels taken from the PRU state ring
  and returns their envelopes; the A72 bridges samples in and envelopes out. The
  app's own C66x code (`c66loop.c`, prebuilt as `c66_1.out` / `c66_2.out`) is loaded
  onto the chosen core when the app starts.

## Run
```sh
cd library && make
cd apps/template && make
apps/bin/template                                         # cores only, NN off
apps/bin/template -n ow_tiny_net.bin -i ow_tiny_io.bin    # + C7x inference
apps/bin/template -p 1                                    # + C66x filtering (core 1 or 2)
```
- `-n <net.bin>` — C7x TIDL model  ·  `-i <io.bin>` — tensor/IO descriptor
- **`-n` requires `-i`.** Without them, NN is disabled and the cores still run.
- **`-n ... -i ... -p <core>` together run the whole chain:** PRU samples are filtered on
  the C66x and the last four envelope vectors (4 x 4 = 16 values) are the C7x model's input.
- `-p <core>` — C66x filtering on DSP core 1 or 2. Needs the `c66/ow` firmware on the DSP
  cores and the remoteproc module from `c66/ow/kernel`. `-n` and `-p` can be combined.
- `-c <name>` — settings from `config/<name>.json`, e.g. `-c default`. The file is one JSON
  object naming any of the app's parameters (the `ow_config[]` table in `format.c`); what it
  leaves out keeps its default. A wrong name or an out-of-range value stops the app.
- `-t <seconds>` — end the run after that time  ·  `-o <file>` — log the whole run to a file.
  Together they give an unattended run (no menu input needed).
- Ships `ow_tiny_net.bin` + `ow_tiny_io.bin`.  (`-v` debug rows, `-s` stats.)

## Use as a starting point
Copy `apps/template/` → `apps/<yourapp>/` and edit the hooks:

| File | Core | Fill in |
|------|------|---------|
| `pruloop.c` | PRU0/1 | real-time I/O + control |
| `r5floop.c` | R5F | real-time compute |
| `cpuloop.c` | A72 | orchestration |
| `nnloop.c` | C7x | model features / how the output is used |
| `dsploop.c` | A72 → C66x | channels to send, filter coefficients, where the envelopes go |
| `c66loop.c` | C66x | the processing itself; rebuild off-board with `make -C c66/ow APP=$PWD` |
| `uiloop.c` | A72 | menu, logging, `PruLoadParams` |
| `state.h` / `format.c` | — | shared-mem layout + log schema |
