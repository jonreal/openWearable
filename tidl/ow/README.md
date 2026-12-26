# tidl/ow — fleet-free C7x + MMA inference firmware (BeagleBone AI-64)

A firmware for the **C7x DSP + MMA** of the TDA4VM / J721E that runs TIDL neural-network inference
on its own: no `vision_apps` fleet, no TIOVX graph, no IPC framework. Linux on the A72 loads it
through remoteproc, places a compiled network and an input tensor in a shared-memory mailbox, and
reads the output tensor back. This is openWearable's on-device inference path.

| | Version |
|---|---|
| TI Processor SDK RTOS (J721E) | 11.02.02.04 |
| C7000 code generation tools (`cl7x`) | 5.0.0.LTS |
| edgeai-tidl-tools (model compiler) | `11_02_20_00`, device `J721E` |
| Board software | BeagleBoard.org Debian 12, stock boot firmware, openWearable device tree |

The firmware and the model artifacts must come from the same TIDL release. Artifacts compiled by
a different edgeai-tidl-tools release will not load.

## Layout
```
tidl/ow/
  Makefile     the whole firmware build (cl7x only)
  src/         firmware sources (see src/PROVENANCE.md for the origin of each file)
  linker/      linker command files
  firmware/    the prebuilt, committed firmware image
  host/        board-side tools (Python standard library only)
  models/      example networks, their compile scripts and compiled artifacts
```

## Where each step runs
| Step | Machine | Needs |
|---|---|---|
| Deploy and run | the board | nothing beyond this repository |
| Rebuild the firmware | x86_64 Linux | Processor SDK RTOS + C7000 CGT |
| Compile a model | x86_64 Linux | edgeai-tidl-tools (Docker), see `models/README.md` |

TI's C7000 compiler and model compiler are x86-only, which is why the firmware image and the
example artifacts are committed: the board needs no build host.

## Deploy
Installing the firmware changes what the C7x boots, and takes effect at the next reboot.
```bash
# on the board
make -C /root/openWearable/tidl/ow install      # symlinks firmware/ as /lib/firmware/j7-c71_0-fw
sync && reboot
cat /sys/class/remoteproc/remoteproc2/state     # running   (remoteproc2 = 64800000.dsp = C7x)
dmesg | grep "Booting fw image j7-c71"          # size 12548184
```

## Run
```bash
cd /root/openWearable
python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_tiny_net.bin tidl/ow/models/ow_tiny_io.bin
# C7x status=0  invoke#=1  output=[0.0000, 0.3141, 0.1257, 0.0389, 0.0000, 0.2034, 0.2513, 0.0000]
# float ref     =[0.0000, 0.3083, 0.1019, 0.0454, 0.0000, 0.2057, 0.2034, 0.0000]
# max |abs err| =0.0479  PASS
```
The tool stages the network and a ramp input, triggers the C7x and prints the output. For a model
with a different input or output size, pass the element counts:
```bash
python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_mlp32x4_net.bin tidl/ow/models/ow_mlp32x4_io.bin \
        --n-in 32 --n-out 4
python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_tiny_tf_net.bin tidl/ow/models/ow_tiny_tf_io.bin \
        --n-in 256 --n-out 4
```

**Changing the model needs no reboot.** The firmware creates the network on the first request and
keeps it for the inferences that follow. When the host stages another network it changes the model
number in the mailbox (`ow_c7x_infer.py` and the apps do this each time they start); the firmware
then deletes the network it holds and creates the staged one at the next request. `host/ow_peek.py`
shows the model number and how many networks have been created since boot.

From an openWearable app, pass the artifacts with `-n <net.bin> -i <io.bin>`; see
`apps/template` and `apps/test-transformer`. The app's `state.h` sets the model input and output
sizes (`N_FEAT`, `N_OUT`).

## Rebuild the firmware (x86_64 Linux)
1. Install TI Processor SDK RTOS J721E 11.02.02.04 and the C7000 CGT 5.0.0.LTS. Download
   locations are in [`../vision-apps/MANIFEST.md`](../vision-apps/MANIFEST.md).
2. Build:
   ```bash
   make -C tidl/ow PSDK=/path/to/ti-processor-sdk-rtos-j721e-evm-11_02_02_04 \
                   CGT=/path/to/ti-cgt-c7000_5.0.0.LTS
   ```
   Output: `firmware/vx_app_rtos_linux_c7x_1.out` (stripped). Record a rebuilt image in
   `firmware/PROVENANCE.md`.

The Makefile compiles the sources in `src/`, two single-file SDK helpers and a small set of SDK
`app_utils` sources, and links them against the SDK's prebuilt libraries (CSL, UDMA, sciclient,
OSAL, FreeRTOS kernel, MMALIB, TIDL). The SDK is used as installed; nothing in it is modified.

## How it works
**Boot.** The firmware reuses the C7x start-up from TI's `vision_apps` (MMU, cache, CLEC and DRU
setup) and replaces the application task with `ow_c7x_tidl_run()`.

**Service loop** (`src/ow_c7x_tidl.c`). After one-time sciclient and UDMA initialisation the
firmware waits for the mailbox `READY` flag. On the first request, and whenever the model number
has changed (after `TIDLRT_delete` of the network it holds), it calls `TIDLRT_create`; on
every request it binds the input and output tensors, calls `TIDLRT_invoke`, writes the output,
increments the invoke counter and sets `DONE`.

**Mailbox.** A DDR region at `0xB8000000`, mapped non-cacheable on the C7x and accessed from
Linux through `/dev/mem`:

| Offset | Field | Offset | Field |
|---|---|---|---|
| `0x00` | `READY` (A72 → C7x, `0xC7C7AA01`) | `0x40` | progress markers |
| `0x10` | `DONE` (C7x → A72, `0xC7C7DD01`) | `0x70` | invoke counter |
| `0x20` | `STATUS` (TIDL-RT return code) | `0x78` / `0x7C` | input / output element counts |
| `0x30` / `0x38` | network / IO descriptor length | `0x200` | firmware text log |
| `0x100000` | network (`net.bin`) | `0x2000000` | IO descriptor (`io.bin`) |
| `0x1C0` | model number (A72 → C7x; a change loads the staged network) | `0x1C4` | networks created since boot |
| `0x2100000` | input tensor (float32) | `0x2180000` | output tensor (float32) |

Input and output element counts of `0` select 16 and 8.

**Boot firmware compatibility.** The board's stock boot firmware reports TISCI ABI 3.1, while
TI's sciclient library expects ABI major 4. `src/ow_sciclient_abi3.c` builds TI's `sciclient.c`
with the expected major set to 3 and is linked ahead of the SDK library, so the board's boot
firmware does not need to be updated.

## Limits
- Input and output tensors are float32, up to **1024 elements** each.
- One input tensor and one output tensor.
- One network loaded at a time.
- Changing the C7x firmware requires a reboot.

## Debugging
- `host/ow_c7x_infer.py` prints the firmware's progress markers (`create_st`, `invoke_st`, …)
  and its text log, which show how far a failed run got.
- `host/ow_peek.py` prints the mailbox state without triggering anything.
- `host/ow_io.py [n]` samples the live input, output and invoke counter while an app is running.
- `host/ow_dru_dump.py` dumps the C7x DRU (DMA) registers.

The mailbox is ordinary DDR and keeps its contents across a warm reboot. Fields that the current
run has not written can hold values from an earlier boot.
