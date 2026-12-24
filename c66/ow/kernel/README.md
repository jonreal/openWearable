# c66/ow/kernel — remoteproc patch for stopping a C66x at run time

Linux 6.12 (TI) stops a remote core in three steps: it sends a shutdown message, waits for the
firmware's acknowledge, and then requires the core to report "waiting for interrupt" within
2 ms before it resets it. A C66x does not report that state (tried with `IDLE`, and with the
core powered down), so a stop always failed and firmware could only change at boot.

The patch lets the driver reset a C66x once its firmware has acknowledged the shutdown. Cores
that do report the state (R5F, C71x) keep the strict check. It changes one function,
`k3_rproc_stop()` in `drivers/remoteproc/ti_k3_common.c`, and is built as a replacement for the
`ti_k3_common` module only; the kernel image is not rebuilt.

## Build and install (on the board)

```sh
make -C c66/ow/kernel            # fetches the driver source for the running kernel, patches, builds
make -C c66/ow/kernel install    # /lib/modules/<kernel>/updates/ti_k3_common.ko; stock module untouched
reboot
```

To have the module rebuilt automatically whenever a new kernel is installed, register it with
DKMS instead of the plain install (`apt install dkms` first):

```sh
make -C c66/ow/kernel dkms-install
```

DKMS runs the same recipe, so each rebuild fetches the driver source for the new kernel's tag:
the board needs network access when a kernel is installed, and the new kernel's headers.

`make -C c66/ow/kernel uninstall` (or `dkms-uninstall`) and a reboot go back to the stock module. The source is
fetched from the BeagleBoard kernel tree at the tag of the running kernel (`v$(uname -r)`);
written for and tested on `6.12.57-ti-arm64-r64`. After a kernel update, run the build again:
if the patch no longer applies, the driver has changed and the patch needs a look.

## What it enables

```sh
echo stop  > /sys/class/remoteproc/remoteproc1/state     # j7-c66_1
cp new_firmware.out /lib/firmware/ow_c66_2.out
echo start > /sys/class/remoteproc/remoteproc1/state
```

The firmware side of the handshake is in `../src/ow_c66.c` (`poll_stop_request`). A firmware
that hangs cannot acknowledge, so it cannot be stopped this way: that still needs a reboot.
