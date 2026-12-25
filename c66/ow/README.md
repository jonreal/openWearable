# c66/ow — openWearable firmware for the two C66x DSP cores

A small firmware for each C66x core of the TDA4VM (BeagleBone AI-64): TI's RTOS start-up and
one openWearable service task, with no vision_apps framework. The task filters blocks of samples
the A72 passes through a shared mailbox (a biquad cascade and an envelope per channel, up to
8 channels x 256 samples per request) and keeps a heartbeat and a ping/pong word that show the
core is alive. The A72 side is `library/a72/src/dsp.c`; `apps/test-dsp` is the example app.

Built against Processor SDK RTOS J721E 11.02.02.04 with the C6000 compiler 8.3.7.

## Layout

| Path | Content |
|---|---|
| `src/main.c` | Entry: cache setup, `OS_init`, one task, `OS_start` |
| `src/ow_c66.c`, `src/ow_c66.h` | The framework: service task, request protocol, stop handling, mailbox layout |
| `src/c66loop.h`, `src/c66loop.c` | The per-app hooks and their default (band-pass + RMS envelope) |
| `src/ow_sciclient_abi3.c` | TI's `sciclient.c` compiled with the expected boot-firmware ABI major set to 3 |
| `src/app_mem_map.h` | Stub for a header TI's resource table includes |
| `linker/ow_c66_{1,2}.cmd` | Memory map and section placement per core |
| `firmware/ow_c66_{1,2}.out` | Prebuilt images |
| `kernel/` | Patch and build for the one Linux module that lets a C66x be stopped at run time |
| `host/ow_c66_peek.py` | Board-side check: status, heartbeat rate, ping/pong |
| `host/ow_c66_dsp.py` | Board-side check of the filter against the same arithmetic in Python |

## Cores and memory

| TI name | Linux remoteproc | Firmware carveout | Mailbox |
|---|---|---|---|
| C66x_1 | `j7-c66_0` (`4d80800000.dsp`) | `0xA8100000`, 15 MiB | `0xA8FF0000` |
| C66x_2 | `j7-c66_1` (`4d81800000.dsp`) | `0xA9100000`, 15 MiB | `0xA9FF0000` |

The carveouts and the reserved tick timers come from the board's device tree. The mailbox is the
top 64 KiB of each carveout; its blocks and the request protocol are described in `src/ow_c66.h`.

## Deploy and check (on the board)

```sh
make -C c66/ow install      # links the images as j7-c66_0-fw / j7-c66_1-fw; previous links kept as *.before-ow
reboot                      # the cores load their firmware at boot
python3 c66/ow/host/ow_c66_peek.py --ping
python3 c66/ow/host/ow_c66_dsp.py --core 1
```

Expected: both cores report `service task running`, about 100 beats and 1000 ticks per second,
a correct pong, and `PASS`; the filter check reports a difference from its reference below
`1e-3` (about `1e-5` in practice) and `PASS`.

To go back: restore each `/lib/firmware/j7-c66_N-fw.before-ow` link and reboot.

## Rebuild (x86-64 Linux host)

```sh
sh c66/ow/build-all.sh PSDK=/path/to/ti-processor-sdk-rtos-j721e-evm-11_02_02_04 CGT=/path/to/ti-cgt-c6000_8.3.7
```

builds the default image and the image of every app that has a `c66loop.c`, in a copy of the
repository on the build host; `make -C c66/ow` builds the default image alone. The build
compiles `src/` and the SDK's `ipc_trace.c`, and links the SDK's prebuilt OSAL, FreeRTOS
kernel, CSL and sciclient libraries for the C66x. Copy the resulting `.out` files back and
commit them.

**Which sources is a core running?** Every image carries a fingerprint of the sources it was
built from (`srchash.sh`: the framework, the linker scripts and the hooks file).
`host/ow_c66_peek.py` prints the fingerprint each core reports, `sh c66/ow/srchash.sh [apps/<app>]`
computes it from the tree, and the self-test fails when they differ, that is, when a
committed image was not rebuilt after its sources changed.

## An app's own C66x code

An app can replace the processing without touching the framework: it supplies the three hooks
of `src/c66loop.h` (`C66Init`, `C66Config`, `C66Process`) and a name in `apps/<app>/c66loop.c`.

```sh
make -C c66/ow APP=/path/to/apps/<app>      # on the x86-64 host: writes c66_1.out, c66_2.out into the app
```

The app's Makefile installs them as `j7-c66_{0,1}-<app>-fw.ow`. When the app starts with
`-p <core>`, the A72 library stops that core, loads the app's image and starts it, and prints
the name of the hooks the core now runs. An app without its own image gets the default one.
`apps/template` and `apps/test-dsp` are examples; this needs the module from `kernel/`.

## Notes

- **Boot firmware.** The RTOS start-up asks the board's boot firmware to route the tick-timer
  interrupt. The stock boot firmware reports TISCI ABI 3.1 and TI's library expects 4, so
  `ow_sciclient_abi3.c` relaxes that one check. Remove it if the boot firmware is updated.
- **Cache.** The C66x sets cacheability per 16 MiB block, so the mailbox shares a cached block
  with the code. The firmware writes back what it changes and invalidates what the A72 writes
  before reading it; blocks with different writers are on different cache lines.
- **Response time.** The service task looks at the mailbox once per RTOS tick (1 ms) while idle.
  After a request it stops sleeping and watches the mailbox continuously, so the next requests are
  served within a few microseconds; 100 ms without a request and it goes back to sleep. The
  first request after a pause can therefore take up to 1 ms.
- **Whole words only.** Because the firmware may read the command block at any moment, the
  A72 must write each 32-bit word in one store, and the request number last. In Python use a
  `memoryview(...).cast("I")`; `struct.pack_into("<I", ...)` stores byte by byte.
- **Start-up stages.** `stage` in the mailbox records how far start-up got (1 main, 2 `OS_init`
  returned, 3 task running); a value that stops short names the step that failed.
- **Loading.** The cores load their firmware at boot. With the module from `kernel/` installed
  they can also be stopped and restarted at run time through
  `/sys/class/remoteproc/remoteproc{0,1}/state`, to change firmware without a reboot. The
  firmware acknowledges Linux's shutdown message and powers the core down (`poll_stop_request`).
  Without that module a stop request leaves the core halted while Linux still lists it as
  running; reboot to recover.
- **Start-up after a restart.** The boot firmware keeps the tick-timer interrupt route across a
  core reset and refuses a second request for it. `ow_c66_os_init()` therefore replaces TI's
  `OS_init()`, makes the same two calls, and carries on when the route already exists. The
  mailbox records both results (`sci_init`, `irq_set`): 0 and 0 after a cold boot, 0 and -1
  after a restart.
- **Mailbox access from Linux.** `/dev/mem` maps the carveout as device memory: read and write it
  one aligned 32-bit word at a time. A multi-word copy raises a bus error.
- **Resource table.** TI's table (an rpmsg device and a trace buffer) is included unchanged for
  the Linux remoteproc driver. The firmware does not run an rpmsg service.
