# tidl/ow/src — provenance

The sources the Makefile compiles into the firmware's application objects. Files that originate
from TI keep their BSD-3-Clause headers. TI sources are from Processor SDK RTOS J721E 11.02.02.04.

| File | Origin | openWearable change |
|---|---|---|
| `ow_c7x_tidl.c` | openWearable | The platform layer: scratch pools, the persistent allocation arena, the A72 ↔ C7x mailbox and the create-once / invoke-many service loop `ow_c7x_tidl_run()`. |
| `platform_defines.h` | openWearable | Build configuration. `L4_MEM_SIZE` must equal the size of `s_l4[]` in `ow_c7x_tidl.c`. |
| `ow_sciclient_abi3.c` | openWearable wrapper around TI `pdk/packages/ti/drv/sciclient/src/sciclient/sciclient.c` | Compiles TI's file unmodified with `SCICLIENT_FIRMWARE_ABI_MAJOR` set to 3, for boards whose boot firmware reports TISCI ABI 3.x. Linked ahead of `sciclient.ae71`. |
| `main.c` | TI `vision_apps/platform/j721e/rtos/c7x_1/main.c` | The application task runs `ow_c7x_tidl_run()` in place of `appInit(); appRun();` (the resource-table reference is kept). The shared DDR region is mapped non-cacheable for the mailbox. |
| `tidl_rt.c` | TI `c7x-mma-tidl/ti_dl/test/src/tidl_rt.c` | The engine lock and unlock callbacks disable and restore interrupts. TI's test version leaves them as no-ops and overwrites the L1/L2/L3 scratch memory on unlock, which corrupts a running inference. A cache write-back precedes `algProcess`. Progress markers are written to the mailbox. The include of `tidl_forceNegativeTest.h` uses the include path instead of a path relative to TI's source tree. |

Compiled from the SDK in place, unmodified: `ti_mem_manager.c`
(`c7x-mma-tidl/arm-tidl/rt/test/src/`), `ipc_trace.c` (`vision_apps/platform/j721e/rtos/`) and
the C7x / FreeRTOS `app_utils` sources listed in the Makefile.

## Notes for maintainers
- **Tensor pitch.** `ow_c7x_tidl.c` sets `pitch[TIDL_CHANNEL_PITCH]` on the input and output
  tensors. When a network's own input and output are float (models compiled with
  `add_data_convert_ops = 3`), `tidl_rt.c` copies tensors with a `memcpy` whose length is
  multiplied by that field, and `TIDLRT_setTensorDefault` leaves it at -1.
- **Buffer size.** The input and output buffers hold 1024 floats each (`OW_N_IN_MAX`,
  `OW_N_OUT_MAX`). Larger buffers must be validated on hardware before the limit is raised.
- **Moving to a newer SDK.** Re-vendor `main.c` and `tidl_rt.c` from the new SDK and re-apply
  the changes in the table; take the SDK's `j721e_linker_freertos.cmd`; update the SDK paths and
  the library list in the Makefile; recompile every model with the matching edgeai-tidl-tools
  release; then repeat the verification in `../firmware/PROVENANCE.md`.
