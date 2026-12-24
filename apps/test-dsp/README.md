# test-dsp — filtering on a C66x DSP core

Eight channels are taken from the PRU state ring, band-pass filtered on a C66x
core, and the per-channel envelopes are logged. Bring-up/test app for the
`c66/ow` firmware and the A72 bridge in `library/a72/src/dsp.c`.

The A72 thread passes every PRU sample to the C66x exactly once and in order, in
blocks of about 10 ms, so the filters on the C66x see one continuous stream. The
signal is synthetic (one sine per channel, generated from the PRU frame counter);
`dsploop.c` is the one file to change for real sensor channels or another filter.

## Requirements

Both C66x cores must be running the `c66/ow` firmware (`make -C c66/ow install`,
then reboot; check with `c66/ow/host/ow_c66_peek.py`).

## Build & run

```sh
cd library && make
cd apps/test-dsp && make
apps/bin/test-dsp -p 1           # -p 2 uses the second C66x core; -v for debug rows
```

`r` prints the envelopes. With the default 20-450 Hz band-pass they settle near
`0.04 0.50 0.71 0.71 0.71 0.71 0.50 0.11` for the 5, 20, 50, 100, 200, 300, 450
and 480 Hz channels; `drops` should stay 0 and `status` 0.
