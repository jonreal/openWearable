# openWearable library — layout

Per-core source/include separation, so each compute core builds with its own
toolchain against a single shared memory contract.

| Dir       | Core / role                                   | Compiler        | Output |
|-----------|-----------------------------------------------|-----------------|--------|
| `common/` | The cross-core contract (inter-core ABI): `mem_types.h`, `fix16.h`, `int64.h`. **One source of truth** — included by every core. | — | headers only |
| `a72/`    | Cortex-A72 / Linux app core: remoteproc loader, UI, logging, sensors. | `gcc` (per app) | linked into the app binary |
| `pru/`    | PRU-ICSSG firmware: real-time loop + drivers + filters. | `clpru` | `lib/libow_pru.a` (drivers) + per-app `pru{0,1}_main` |
| `r5f/`    | Cortex-R5F real-time control: main loop, start-up code; bus drivers come from `common/src`. | `arm-none-eabi-gcc` (per app) | per-app firmware |

Each core dir holds `include/` and `src/`. Linker command (`.cmd`) files live with
each **app**, not here — memory layouts are app-specific.

The library Makefile builds the PRU archive; apps add their per-core `*loop.c` hooks and
link only what they use (`apps/app.mk`). The C7x and C66x firmware are built on an x86-64
host and live outside this directory, in `tidl/ow` and `c66/ow`.
