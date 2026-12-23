# tidl/ow/src — provenance

These are the four sources the Makefile compiles into the C7x firmware's "application" objects.
Two are openWearable's own; two are TI PSDK-RTOS files (currently **11.02.02.04**) we vendor **because we modify
them** (so there is no copy-from-SDK + patch step — the file here is the final source).

| File | Origin | openWearable change |
|---|---|---|
| `ow_c7x_tidl.c` | openWearable | — the platform layer: scratch pools, the 32 MB persistent-alloc arena, the A72↔C7x mailbox, and `ow_c7x_tidl_run()` (the create/invoke service loop). **Runtime I/O sizing:** the per-model input/output element counts arrive over the mailbox (`OW_MB_INLEN`/`OW_MB_OUTLEN` @ `0x78`/`0x7C`) instead of being compile-time `OW_N_IN`/`OW_N_OUT`, so a new model size needs only a fresh `net.bin`/`io.bin` + reboot — no firmware rebuild. `s_in`/`s_out` are sized to `OW_N_*_MAX` (**1024** — a 16384/64 KB buffer was HW-proven to hard-stall `TIDLRT_invoke`; 1024 builds identical to the proven 16/8 image) and the runtime count is bounds-checked; `0` falls back to the legacy 16/8 contract. |
| `platform_defines.h` | openWearable | — build config; `L4_MEM_SIZE` MUST equal `s_l4[]` in `ow_c7x_tidl.c` (24 MB). |
| `main.c` | PSDK `vision_apps/platform/j721e/rtos/c7x_1/main.c` | In `appMain`, replaced the fleet chain `appInit(); appRun();` with `ow_c7x_tidl_run()` (keeping the `appGetIpcResourceTable()` reference so `.resource_table` is retained); and remapped `DDR_SHARED_MEM` **non-cacheable** (MAIR4) for the A72 `/dev/mem` mailbox. |
| `tidl_rt.c` | PSDK `c7x-mma-tidl/ti_dl/test/src/tidl_rt.c` | **The fix:** TI's test harness wired the engine's `pFxnUnLock` to `memset(0xDA)` the L1/L2/L3 scratch on every critical-section exit ("code to corrupt buffers"), corrupting the live MMA/DRU stream mid-`algProcess`. Restored real `HwiP_disable/restore` and removed the memset (mirrors the production `vx_tidl_target.c`). See `notes/milestone-1-hetero/C7X-TIDL-RT-RECON.md`. |

Two more single-file TI helpers are compiled **from the SDK in place** (unmodified, so not vendored):
`ti_mem_manager.c` (`c7x-mma-tidl/arm-tidl/rt/test/src/`) and `ipc_trace.c`
(`vision_apps/platform/j721e/rtos/`). The C71/FreeRTOS `app_utils` sources are likewise compiled
from the SDK by the Makefile (see it for the exact list). TI files keep their original BSD-3-Clause
headers.

## PSDK 11.02 port (2026-12-23)
- `main.c`, `tidl_rt.c`: re-vendored from PSDK-RTOS 11.02.02.04 with the same openWearable changes
  re-applied. Our changes are kept as diffs against TI's vanilla 11.02 files in `../port/`
  (`ow-main.patch`, `ow-tidl_rt.patch`). TI's `main.c` did not change between 10.1 and 11.02;
  TI's `tidl_rt.c` did, and still contains the `0xDA` scratch-corruption code. One extra edit in
  `tidl_rt.c`: TI's new `#include "../../algo/inc/tidl_forceNegativeTest.h"` is relative to TI's
  source tree, so it is now `"tidl_forceNegativeTest.h"` with `-I$(TIDL)/ti_dl/algo/inc`.
- **`ow_sciclient_abi3.c` (new, openWearable):** compiles TI's `sciclient.c` unmodified with
  `SCICLIENT_FIRMWARE_ABI_MAJOR` overridden from 4 to 3, because the board's stock boot firmware
  (TIFS 10.0.1) answers TISCI ABI 3.1. Linked ahead of `sciclient.ae71`, so the library's copy of
  that one object is never pulled and the SDK is never patched. Verified in the link map.
- **`ow_c7x_tidl.c`:** sets `pitch[TIDL_CHANNEL_PITCH]` on the input and output tensors. With
  11.02 models (float I/O via `add_data_convert_ops=3`) TI's runtime takes a memcpy path whose
  length is multiplied by that field; `TIDLRT_setTensorDefault` leaves it at -1, which hung the
  firmware in `tidl_copyRTTensorToInBufs` before `algProcess`.
