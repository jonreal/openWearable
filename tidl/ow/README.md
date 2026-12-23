# tidl — C7x + MMA TIDL inference firmware (J721E / TDA4VM, BeagleBone AI-64)

A **fleet-free** firmware for the **C7x DSP + MMA** that runs TIDL neural-network inference with
**no vision_apps fleet** (no TIOVX graph, no IPC framework, no cpu-sync barrier). The A72 (Linux)
loads it via remoteproc, pushes input features + a compiled net into a shared-memory mailbox, and
reads the output tensor back. This is openWearable's on-device ML inference path — the home of the
EMG transformer to come.

> **Why its own top-level dir (not `library/`)?** The C7x is the **only** core whose firmware
> cannot be built on the board: TI's C7000 codegen (`cl7x`) is x86-only, and the build needs the
> multi-GB TI PSDK. So this firmware is **built off-board on an x86 Linux host and committed as a
> prebuilt binary**; the board just installs it (`make install`) + loads it. (The on-board-buildable cores — PRU now,
> C66/R5F later — live in `library/`.) Everything openWearable *can* own lives here; only TI's SDK
> + compilers stay external, pinned in [`tidl/vision-apps/MANIFEST.md`](../tidl/vision-apps/MANIFEST.md).

## Layout
```
tidl/ow/
  README.md            ← you are here (the full runbook)
  Makefile             the WHOLE build — cl7x only, no fleet/concerto (see "Rebuild" below)
  src/                 the 4 sources compiled into the firmware (+ provenance)
    ow_c7x_tidl.c        OW platform layer: scratch pools, 32MB arena, the A72<->C7x mailbox,
                         and ow_c7x_tidl_run() (the create-once / invoke-many service loop)
    platform_defines.h   OW build config (L4_MEM_SIZE must match s_l4[] in ow_c7x_tidl.c)
    main.c               vendored c7x boot (OW: appMain runs ow_c7x_tidl_run; mailbox non-cacheable)
    tidl_rt.c            vendored TIDL device runtime (OW: the scratch-corruption fix)
    PROVENANCE.md        origin + change for each file
  linker/              the 2 linker scripts the Makefile uses + j721e_c7x_lnk.cmd (Path-X, future)
  firmware/            the prebuilt, committed deploy artifact (vx_app_rtos_linux_c7x_1.out)
  host/                A72 board-side tools (run on the board, pure stdlib — no numpy)
    ow_c7x_infer.py      stage net+input, trigger, read output, compare to ref
    ow_dru_dump.py       read the C7x DRU registers via /dev/mem (debug); `watch` mode
  models/              the hello-world MLP + how its TIDL artifacts are compiled
```

## The two-host model
| Step | Where | Needs |
|---|---|---|
| **Rebuild firmware** | x86_64 Linux | TI PSDK-RTOS 11.02.02.04 + **only** the C7000 CGT (`cl7x` 5.0.0.LTS) |
| **Compile a model** | x86_64 Linux | edgeai-tidl-tools (Docker) — see `models/README.md` |
| **Deploy + run** | the board (A72) | nothing extra — `make -C tidl/ow install`, reboot |

---

## The committed firmwares — which is which
`firmware/` holds prebuilt, ready-to-deploy C7x ELFs. All are the same design (fleet-free TIDL,
create-once/run-many). **A firmware only runs model artifacts compiled by the matching
edgeai-tidl-tools release** — the PSDK 11.02 image uses `models/*.bin`, the PSDK 10.1 images use
`models/psdk-10.1/*.bin`.

| File | I/O sizing | size | sha256 (head) | Use |
|---|---|---|---|---|
| **`vx_app_rtos_linux_c7x_1.out`** | **variable, ≤1024** in/out (host stages `INLEN`/`OUTLEN`; `0`→ defaults to 16/8) | 12548184 | `95351fa8` | **Current.** Built on **PSDK-RTOS 11.02.02.04**. This is what `make` outputs. |
| `vx_app_rtos_linux_c7x_1.out.psdk-10.1` | variable, ≤1024 (same contract) | 12103880 | `f7fdfa27` | The previous image, built on PSDK-RTOS 10.01.00.04. Kept for rollback. |
| `vx_app_rtos_linux_c7x_1.out.fixed-16x8` | fixed **16→8** only (compile-time) | 12103880 | `5865138c` | Legacy / reference (PSDK 10.1). The first hardware-proven fleet-free image. |

> The variable-size image is capped at 1024 floats/buffer **on purpose** — a 16384 (64 KB) buffer
> hard-stalls `TIDLRT_invoke` on this silicon (see the ⚠️ under "Per-model I/O sizes" below and
> `src/PROVENANCE.md`). Both ELFs are byte-size-identical because 1024-float buffers don't grow the
> image vs the 16/8 ones.

## Quick start — deploy the prebuilt firmware (no x86 host needed)
The repo is checked out on the board at `/root/openWearable`, and both firmwares are committed, so
deploy is one `make install` + reboot. **This swaps the C7x firmware — a board state change; get the
usual go-ahead first.**
```bash
# on the board (A72) -- recommended (variable-size) image:
make -C /root/openWearable/tidl/ow install      # -> j7-c71_0-fw = vx_app_rtos_linux_c7x_1.out
#   ...or the legacy fixed-16x8 image (manual override, no make target):
# ln -sf /root/openWearable/tidl/ow/firmware/vx_app_rtos_linux_c7x_1.out.fixed-16x8 /lib/firmware/j7-c71_0-fw
sync && reboot
# after it comes back, confirm the C7x is up:
cat /sys/class/remoteproc/remoteproc2/state     # -> running   (remoteproc2 = 64800000.dsp = C7x)
dmesg | grep "Booting fw image j7-c71"          # size 12548184 = our image
```
Then run an inference (default 16/8 tiny MLP):
```bash
cd /root/openWearable
python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_tiny_net.bin tidl/ow/models/ow_tiny_io.bin
# -> C7x status=0  output=[...]  float ref=[...]  max|abs err|=0.0479  PASS
```

### Running a different model (variable-size firmware) — one model per boot
The variable-size firmware reads each model's I/O size from the host, so a different model (e.g. the
32→4 demonstrator) just needs its own `net.bin`/`io.bin` + `--n-in`/`--n-out`:
```bash
python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_mlp32x4_net.bin tidl/ow/models/ow_mlp32x4_io.bin \
        --n-in 32 --n-out 4
# -> C7x status=0  invoke#=1  output=[0.0000, 0.0000, 0.7479, 0.0000]
#    float ref (gen_mlp32x4.py) = [0, 0, 0.7459, 0]   (int8 quant; the 3 ReLU zeros are exact)
```

> ⚠️ **One model per boot (create-once).** The firmware creates the network on the **first** kick
> after boot and caches it for the whole boot (load-once / run-many). Back-to-back invokes of the
> *same* model are fine (`invoke#` climbs). But to switch models you **must reboot the C7x first** —
> staging a different `net.bin` without a reboot is silently ignored, and you get the
> *previously-created* net's output on truncated input (measured: `tiny → mlp32x4` with no reboot
> gives `[0,0,0.1705,0.3500]`, **not** the 32→4 result). So to run both, the sequence is:
> **`tiny → reboot → mlp32x4`** (or vice-versa) — each model must be the first one created after a boot.

Restore the stock resnet-capable fleet at any time: `ln -sf vx_app_rtos_linux_c7x_1.out.ow
/lib/firmware/j7-c71_0-fw` (if that backup is present) + reboot.

---

## Rebuild the firmware (x86 host) — one `make`, `cl7x` only
No fleet build, no concerto, no R5F/C66/A72 toolchains. `make` compiles our 4 sources + two
single-file SDK helpers + the exact C71/FreeRTOS `app_utils` sources, and links the SDK's
**prebuilt** libs (CSL, udma, dmautils, sciclient, osal, FreeRTOS kernel, mmalib, TIDL).
One exception, kept explicit: `src/ow_sciclient_abi3.c` rebuilds TI's `sciclient.c` with the
expected TISCI ABI major lowered from 4 to 3, because the board's stock boot firmware (TIFS
10.0.1) speaks ABI 3.1. It is linked ahead of `sciclient.ae71`, so the SDK itself is never
patched. (On PSDK 10.1 this was done by patching and rebuilding the SDK library in place.)

1. **Install** the TI PSDK-RTOS 11.02.02.04 + the **C7000 CGT 5.0.0.LTS** (only that compiler is
   needed; see [`tidl/vision-apps/MANIFEST.md`](../tidl/vision-apps/MANIFEST.md)).
2. **Build:**
   ```bash
   make -C tidl/ow/ PSDK=/path/to/ti-processor-sdk-rtos-j721e-evm-11_02_02_04
   #   (or edit the PSDK/CGT defaults at the top of tidl/ow/Makefile, then just: make -C tidl/ow/)
   ```
   Output: `tidl/ow/firmware/vx_app_rtos_linux_c7x_1.out` (stripped). Commit the updated ELF + note it
   in `firmware/PROVENANCE.md`. The Makefile encodes the exact cl7x flags + the trimmed link line
   (only the libs the firmware actually references); rerun it whenever `src/` changes.

> The optional **fleet** build (`tidl/vision-apps/build-firmware.sh`) is a *separate* path — it stands
> up the full vision_apps fleet for the resnet/onnxruntime sanity check. Our firmware does **not**
> depend on it.

## Compile a model (x86 host)
See [`models/README.md`](models/README.md). In short: `gen_tiny_mlp.py` builds the ONNX,
`compile_tiny.py` compiles it to `subgraph_0_tidl_net.bin` + `..._io_1.bin` via the edgeai-tidl-tools
Docker container (edgeai-tidl-tools `11_02_20_00`, SOC `J721E`); rename to `ow_tiny_net.bin` /
`ow_tiny_io.bin`. Models **must** be compiled with `advanced_options:add_data_convert_ops = 3`.

---

## How it works
**Boot (Path-Y).** We reuse vision_apps' proven C7x boot (`platform/j721e/rtos/c7x_1/main.c`:
MMU/cache/CLEC/DRU-QoS init, all working on this board) and only swap the `appMain` task body —
`appInit(); appRun();` (the fleet chain) becomes `ow_c7x_tidl_run()`. `main()` still runs
`appC7xClecInitDru()` + `setup_dru_qos()` (DRU→C7x event routing), so the DMA path is fully wired.

**Runtime.** `ow_c7x_tidl_run()` (in `src/ow_c7x_tidl.c`): init once (`appSciclientInit` →
`appUdmaInit` → `gUdmaDrvObjPtr`), then a **service loop** — wait for the mailbox `READY` flag,
`TIDLRT_create` on the first kick (engine + MMA + DRU channels init; all 16 IALG memrecs allocate
from our 32 MB DDR arena), then per kick bind float IO tensors → `TIDLRT_invoke` (`algProcess`, the
MMA compute) → write the output tensor, bump the invoke counter, clear `READY`, set `DONE`. The net
is created once and reused (load-once / run-many); a different net needs a reboot.

**A72↔C7x DDR mailbox** @ `0xB8000000`, mapped **non-cacheable** (MAIR4) so the A72 `/dev/mem`
(O_SYNC) sees it coherently with zero cache management:

| Offset | Field | Offset | Field |
|---|---|---|---|
| `0x00` | `READY` (A72→C7x, `0xC7C7AA01`) | `0x40` | `OW_DBG[]` progress markers (10 words) |
| `0x10` | `DONE` (C7x→A72, `0xC7C7DD01`)  | `0x70` | `INVOKES` (C7x→A72 invoke counter) |
| `0x20` | `STATUS` (TIDLRT return code)   | `0x78`/`0x7C` | `INLEN`/`OUTLEN` (A72→C7x I/O element counts; `0`=default 16/8) |
| `0x30` | `NETLEN` / `0x38` `IOLEN`       | `0x200` | firmware text log ring |
| `0x100000` | `NET` (compiled net.bin)  | `0x2000000`/`0x2100000`/`0x2180000` | `IO` / `INPUT` / `OUTPUT` |

**Per-model I/O sizes — no firmware rebuild.** The firmware sizes its mailbox float copies from
`INLEN`/`OUTLEN` (staged by the host like `NETLEN`/`IOLEN`), bounded by static buffers
(`OW_N_*_MAX`, **1024** each — see below). A new model with I/O ≤ that needs only a fresh
`net.bin`/`io.bin` + reboot. `0` (or a host that never writes them) falls back to the historical
**16→8** contract, so old callers keep working. Run a non-default size with `ow_c7x_infer.py
net.bin io.bin --n-in N --n-out M`.

> ⚠️ **Why the cap is 1024, not bigger.** A 16384-float (64 KB) `s_in`/`s_out` was validated on
> hardware to **hard-stall `TIDLRT_invoke`** (create still succeeds; `algProcess` never returns) —
> a large contiguous cacheable I/O buffer trips some engine/erratum assumption. At 1024 (4 KB) the
> firmware builds byte-size-identical to the proven 16/8 image and runs clean. Raising `OW_N_*_MAX`
> requires **re-validation on the board**, not just a recompile.

## Debug
- **Read-only mailbox views:** `host/ow_peek.py` dumps flags, probes, firmware log and output
  without triggering anything; `host/ow_io.py [n]` samples live INPUT/OUTPUT/INVOKES while an
  app is running. The mailbox is DDR and survives a warm reboot, so stale values from an earlier
  boot are possible in anything `ow_c7x_infer.py` has not just cleared.
- **Progress + result:** `ow_c7x_infer.py` prints the `OW_DBG` markers (`enter`, `create_st`,
  `pre_invoke`, `invoke_st`, …) and the firmware text log — so a hang tells you exactly how far it got.
- **DMA state:** `python3 tidl/ow/host/ow_dru_dump.py [label]` dumps the C7x DRU registers from the A72
  via `/dev/mem` (global CFG, queues, per-channel CHRT/CHNRT/CHATOMIC, CAUSE). `… watch` polls for
  enabled channels mid-transfer. This is how the `algProcess` stall was isolated — see
  `notes/milestone-1-hetero/C7X-TIDL-RT-RECON.md`.

## The bug that took ~14 board cycles (now fixed)
`algProcess` used to hang. Root cause: TI's `tidl_rt.c` is a **test harness** whose `pFxnUnLock`
callback `memset`s `0xDA` over the L1/L2/L3 scratch on every engine critical-section exit
("code to corrupt buffers"), wiping the live MMA/DRU stream scratch mid-inference. The fix lives in
the vendored `src/tidl_rt.c` (real `HwiP_disable/restore`, memset removed — mirrors the production
`vx_tidl_target.c`); see `src/PROVENANCE.md`. Full forensics (register diff vs the stock fleet,
source diff) in the recon note.

## Upgrading to a new TI SDK
`port/ow-main.patch` and `port/ow-tidl_rt.patch` are our changes as diffs against TI's vanilla
files (currently PSDK 11.02.02.04). To move to a newer SDK: copy TI's new
`vision_apps/platform/j721e/rtos/c7x_1/main.c` and `c7x-mma-tidl/ti_dl/test/src/tidl_rt.c` into
`src/`, apply the two patches, copy TI's new `j721e_linker_freertos.cmd`, update the paths and the
library list in the Makefile, rebuild, **recompile every model with the matching
edgeai-tidl-tools**, then re-run the board test. Things that bit us going 10.1 → 11.02:
the `-DPDK` define, renamed TIDL libraries, the `add_data_convert_ops` compile option, and a
`pitch` field TI's runtime reads once the model's I/O is float (set in `ow_c7x_tidl.c`).

## Status & limitations
- ✅ Fleet-free C7x TIDL inference verified on hardware, reproducible across reboots.
- ✅ **Multi-invoke**: the service loop runs back-to-back inferences without a reboot (the host tool
  prints `invoke#`).
- ⚠️ `max|abs err| 0.0479` is int8 quantization (ReLU zeros match exactly) — tighten with better
  calibration when accuracy matters.
- `linker/j721e_c7x_lnk.cmd` is for the **future Path-X lean firmware** (hand-written boot, no
  FreeRTOS/vision_apps); Path-Y (this firmware) does not use it.
