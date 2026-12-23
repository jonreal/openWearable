# test-transformer — minimal transformer on the C7x, fed from the PRU

PRU0/PRU1, R5F and A72 run the template skeleton; the A72 slides a 32-step x 8-channel window
over the PRU state ring and the C7x runs a one-block transformer on it (256 in -> 4 out).

```sh
cd library && make
cd apps/test-transformer && make clean && make
apps/bin/test-transformer -n apps/test-transformer/ow_tiny_tf_net.bin -i apps/test-transformer/ow_tiny_tf_io.bin
```

- The model must be the **first one created after a boot** (reboot if another model ran).
- Model source + compile: `tidl/ow/models/gen_tiny_transformer.py`, `compile_tiny_transformer.py`.
- Window layout and the stand-in features: `nnloop.c`. Sizes: `TF_T`, `TF_C`, `N_OUT` in `state.h`.
- Watch it live from a second shell: `python3 tidl/ow/host/ow_io.py 6`.
