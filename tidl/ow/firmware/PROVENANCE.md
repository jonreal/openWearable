# tidl/ow/firmware — prebuilt C7x firmware

`vx_app_rtos_linux_c7x_1.out` is the committed, ready-to-deploy fleet-free C7x TIDL firmware. It
is checked in because the C7x toolchain is x86-only; the board deploys it by symlink
(`make -C tidl/ow install`) with no build host.

| | |
|---|---|
| Size | 12549080 bytes |
| sha256 | `5d81286f288f956e…` |
| Built by | `tidl/ow/Makefile` from `tidl/ow/src/` |
| SDK | TI Processor SDK RTOS J721E 11.02.02.04 (PDK `pdk_jacinto_11_02_02_10`, MMALIB `11_02_00_11`, TIDL `REL.PSDK.ANALYTICS.11.02.02.06`) |
| Compiler | C7000 CGT 5.0.0.LTS |
| Format | remoteproc-loadable C7x FreeRTOS ELF, stripped |
| Load addresses | resource table `0xB2100000`, boot `0xB2200000`, mailbox `0xB8000000` |
| Model artifacts | edgeai-tidl-tools `11_02_20_00` (see `../models/`) |

## Verification
On a BeagleBone AI-64 (BeagleBoard.org Debian 12, kernel 6.12.57-ti-arm64-r64, stock boot
firmware, openWearable device tree):

| Test | Result |
|---|---|
| `ow_tiny` (16 → 8), fixed input | status 0; output equals TI's PC emulation of the same artifacts; max abs error 0.0479 against the float reference |
| `ow_mlp32x4` (32 → 4), fixed input | status 0; output `[0, 0, 0.7479, 0]`, float reference `[0, 0, 0.7459, 0]` |
| `ow_tiny_tf` (256 → 4), fixed input | status 0; output equals TI's PC emulation; max abs error 0.0181 against the float reference |
| Repeated inference | invoke counter advances, outputs repeat |
| Changing the model without a reboot | 23 networks created in one boot (the three above, the models of three apps, and repeated swaps), each with status 0 and the expected output |
| `apps/template -n/-i` | about 460 inferences per second with PRU0, PRU1 and the R5F running |
| `apps/test-transformer -n/-i` | about 360 inferences per second with PRU0, PRU1 and the R5F running |

The two inference rates were measured with the previous image (`95351fa8…`, same sources apart
from the model-change handling) and not repeated.

Update this file whenever the image is rebuilt.
