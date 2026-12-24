# c66/ow — openWearable firmware for the two C66x DSP cores

A small firmware for each C66x core of the TDA4VM (BeagleBone AI-64): TI's RTOS start-up and
one openWearable service task, with no vision_apps framework. Today the task is a heartbeat and
a ping/pong word in a mailbox shared with the A72. It is the base for DSP work (filtering,
feature extraction) on these cores.

Built against Processor SDK RTOS J721E 11.02.02.04 with the C6000 compiler 8.3.7.

## Layout

| Path | Content |
|---|---|
| `src/main.c` | Entry: cache setup, `OS_init`, one task, `OS_start` |
| `src/ow_c66.c`, `src/ow_c66.h` | The service task and the mailbox layout |
| `src/ow_sciclient_abi3.c` | TI's `sciclient.c` compiled with the expected boot-firmware ABI major set to 3 |
| `src/app_mem_map.h` | Stub for a header TI's resource table includes |
| `linker/ow_c66_{1,2}.cmd` | Memory map and section placement per core |
| `firmware/ow_c66_{1,2}.out` | Prebuilt images |
| `host/ow_c66_peek.py` | Board-side check: status, heartbeat rate, ping/pong |

## Cores and memory

| TI name | Linux remoteproc | Firmware carveout | Mailbox |
|---|---|---|---|
| C66x_1 | `j7-c66_0` (`4d80800000.dsp`) | `0xA8100000`, 15 MiB | `0xA8FFF000` |
| C66x_2 | `j7-c66_1` (`4d81800000.dsp`) | `0xA9100000`, 15 MiB | `0xA9FFF000` |

The carveouts and the reserved tick timers come from the board's device tree. The mailbox is the
top 4 KiB page of each carveout; its fields are described in `src/ow_c66.h`.

## Deploy and check (on the board)

```sh
make -C c66/ow install      # links the images as j7-c66_0-fw / j7-c66_1-fw; previous links kept as *.before-ow
reboot                      # the cores load their firmware at boot
python3 c66/ow/host/ow_c66_peek.py --ping
```

Expected: both cores report `service task running`, about 100 beats and 1000 ticks per second,
a correct pong, and `PASS`.

To go back: restore each `/lib/firmware/j7-c66_N-fw.before-ow` link and reboot.

## Rebuild (x86-64 Linux host)

```sh
make -C c66/ow PSDK=/path/to/ti-processor-sdk-rtos-j721e-evm-11_02_02_04 CGT=/path/to/ti-cgt-c6000_8.3.7
```

The build compiles `src/` and the SDK's `ipc_trace.c`, and links the SDK's prebuilt OSAL,
FreeRTOS kernel, CSL and sciclient libraries for the C66x.

## Notes

- **Boot firmware.** The RTOS start-up asks the board's boot firmware to route the tick-timer
  interrupt. The stock boot firmware reports TISCI ABI 3.1 and TI's library expects 4, so
  `ow_sciclient_abi3.c` relaxes that one check. Remove it if the boot firmware is updated.
- **Cache.** The C66x sets cacheability per 16 MiB block, so the mailbox shares a cached block
  with the code. The firmware writes its status block back to memory after each update and
  invalidates the command block before reading it; the two blocks are on different cache lines.
- **Start-up stages.** `stage` in the mailbox records how far start-up got (1 main, 2 `OS_init`
  returned, 3 task running); a value that stops short names the step that failed.
- **Resource table.** TI's table (an rpmsg device and a trace buffer) is included unchanged for
  the Linux remoteproc driver. The firmware does not run an rpmsg service.
