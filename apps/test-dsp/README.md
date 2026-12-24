# test-dsp — filtering on a C66x DSP core

Eight channels are taken from the PRU state ring, band-pass filtered on a C66x
core, and the per-channel envelopes are logged. Bring-up/test app for the
`c66/ow` firmware and the A72 bridge in `library/a72/src/dsp.c`, and the example
of an app with **its own C66x code**: `c66loop.c` here replaces the default RMS
envelope with a mean-absolute-value one, and its prebuilt images (`c66_1.out`,
`c66_2.out`) are loaded onto the chosen core when the app starts.

The A72 thread passes every PRU sample to the C66x exactly once and in order, in
blocks of about 10 ms, so the filters on the C66x see one continuous stream. The
signal is synthetic (one sine per channel, generated from the PRU frame counter).
`dsploop.c` (A72 side) chooses the channels and the filter coefficients;
`c66loop.c` (C66x side) is the processing itself. After changing `c66loop.c`,
rebuild the images on an x86-64 host: `make -C c66/ow APP=$PWD`.

## Requirements

The C66x cores boot the `c66/ow` firmware (`make -C c66/ow install`, then reboot),
and the remoteproc module from `c66/ow/kernel` is installed, so the app can swap
in its own image at start.

## Build & run

```sh
cd library && make
cd apps/test-dsp && make
apps/bin/test-dsp -p 1           # -p 2 uses the second C66x core; -v for debug rows
```

At start the app prints which image it loaded and what the core runs
(`test-dsp: band-pass + MAV`). `r` prints the envelopes: they settle near
`0.03 0.43 0.64 0.64 0.64 0.64 0.45 0.10` for the 5, 20, 50, 100, 200, 300, 450
and 480 Hz channels; `drops` should stay 0 and `status` 0.
