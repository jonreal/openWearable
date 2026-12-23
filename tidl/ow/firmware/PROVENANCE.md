# tidl/ow/firmware — prebuilt C7x firmware (deploy artifacts)

Committed, ready-to-deploy openWearable fleet-free C7x TIDL firmwares. They are checked in (rather
than built on demand) because the C7x toolchain is x86-only — committing the ELF lets the board
**deploy by symlink with no build host** (see `../README.md`). Rebuild with `make -C tidl/ow/` on an
x86 host when the source changes.

| File | Built on | I/O sizing | sha256 (head) | Bytes |
|---|---|---|---|---|
| `vx_app_rtos_linux_c7x_1.out` | **PSDK-RTOS 11.02.02.04**, C7000 CGT 5.0.0.LTS | variable, ≤1024 in/out | `95351fa8` | 12548184 |
| `vx_app_rtos_linux_c7x_1.out.psdk-10.1` | PSDK-RTOS 10.01.00.04, C7000 CGT 4.1.0.LTS | variable, ≤1024 in/out | `f7fdfa27` | 12103880 |
| `vx_app_rtos_linux_c7x_1.out.fixed-16x8` | PSDK-RTOS 10.01.00.04, C7000 CGT 4.1.0.LTS | fixed 16→8 | `5865138c` | 12103880 |

**Each firmware needs model artifacts from the matching edgeai-tidl-tools release:** the 11.02 image
uses `../models/*.bin` (tools `11_02_20_00`); the two 10.1 images use `../models/psdk-10.1/*.bin`
(tools `10_01_00_02`).

## Common to all
- **Built by:** `tidl/ow/Makefile` (standalone — `cl7x` only, no fleet/concerto) from `tidl/ow/src/*`.
- **ELF:** ARM/remoteproc-loadable C7x FreeRTOS image, `strip7x`-stripped.
- **Boot:** entry `_c_int00_secure`, loads to the C7x DDR carveout (rsc-table @0xB2100000,
  boot @0xB2200000); IO via the A72↔C7x DDR mailbox @0xB8000000 (non-cacheable). TI's memory-map
  linker file is identical in 10.1 and 11.02, so the device tree is unchanged.
- **Behavior:** multi-invoke service loop (create-once / run-many); per-model I/O sizes arrive over
  the mailbox (`INLEN`/`OUTLEN`), capped at 1024 floats per buffer (see `../README.md` for why).
- **Boot firmware:** runs on the board's stock TIFS 10.0.1 (TISCI ABI 3.1). The ABI-major check is
  relaxed: in 11.02 by `src/ow_sciclient_abi3.c`; in 10.1 by a patched, rebuilt SDK library.

## The PSDK 11.02 image (`vx_app_rtos_linux_c7x_1.out`) — built 2026-12-23
- TIDL `REL.PSDK.ANALYTICS.11.02.02.06`, `pdk_jacinto_11_02_02_10`, `mmalib_11_02_00_11`.
- **Verified** on BeagleBone AI-64 (`boneai64-0`), kernel 6.12.57-ti-arm64-r64, 2026-12-23:
  - 16→8 tiny MLP, fixed input: `create_st=0 invoke_st=0 status=0`, output
    `[0, 0.3141, 0.1257, 0.0389, 0, 0.2034, 0.2513, 0]` — identical to TI's PC emulation of the same
    artifacts; `max|abs err| 0.0479` vs the float reference (int8 quantization). Back-to-back
    invokes pass (`invoke#` 1→2).
  - `apps/template -n/-i` (MLP fed from the PRU frame counter): about 460 inferences per second
    with PRU0, PRU1 and the R5F running; inputs and outputs change sample to sample.
- **Not yet verified on this image:** the 32→4 model on the board (artifacts are recompiled and
  committed, PC compile is clean); a rebuild-reproduces-the-hash check.
- A first 11.02 build (`f6c55443`) hung before `algProcess`; fixed by setting the tensor channel
  pitch in `ow_c7x_tidl.c` (see `../src/PROVENANCE.md`).

## The PSDK 10.1 images
- `…psdk-10.1` (was the bare name until 2026-12-23): verified 2026-06-25, tiny MLP
  `max|abs err| 0.0449`, and the 32→4 variable-size proof.
- `…fixed-16x8`: the first hardware-proven fleet-free image; fixed 16→8.

> Update this file alongside the ELFs whenever you rebuild (note any source/behavior change).
