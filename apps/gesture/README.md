# gesture — EMG gesture recognition across the cores

Eight EMG channels in, one of six hand gestures out, with every core doing its job:

| Core | What it does here |
|---|---|
| R5F | the EMG front end: delivers one 8-channel sample per tick (replayed from a recording for now) |
| PRU | the time base; each tick's state carries the sample, the envelopes and the decision |
| C66x | band-pass 20–450 Hz and an RMS envelope per channel; one vector of 8 envelopes every 25 ms |
| C7x | a small transformer (2,982 parameters) over the last 32 vectors (0.8 s): six scores |
| A72 | carries samples to the C66x and vectors to the C7x, logs, streams, serves the console |

The decision (`gesture`, 0–5: rest, fist, wrist flexion, wrist extension, radial deviation,
ulnar deviation) is in the PRU's state a few milliseconds after the samples it is based on.

## Run

```sh
make gesture
apps/bin/gesture -r <recording.owlog> -p 1 -n apps/gesture/gesture_net.bin -i apps/gesture/gesture_io.bin
```

- `-r` replays a recording as the EMG source and ends the run when it has been played
  (`library/common/include/replay.h`). Add `-o <file>` to log the run, `-u <host>` to watch it
  in the web console (`gui/dashboard.py`).
- `-p` is the C66x core, `-n`/`-i` the compiled model. The C7x firmware takes one model per
  boot: if another model has been run since the board started, reboot first.
- Settings (`format.c`, `config/default.json`): `c66_block_samples` is the hop between feature
  vectors; `emg_counts_to_units` scales raw counts for the filter and model.

To run from an ADS1299 instead of a recording, replace the `ReplayPop` call in `r5floop.c`
with the driver read used in `apps/test-ads1299`. Nothing downstream changes, but the model
has to be retrained on recordings from that hardware.

## The model and how it was checked

The model is trained on a public dataset, "EMG data for gestures" (UCI Machine Learning
Repository, id 481; Lobov et al., *Sensors* 2018, doi:10.3390/s18041122): 36 people wearing an
8-channel armband. 28 people are used for training, 4 for validation and 4 for testing, so
every test figure is for people the model has never seen. The dataset is not in this
repository; `model/prepare.py` reads it from where you downloaded it.

| | Accuracy on the 4 test people |
|---|---|
| Float model, offline | 88.1 % (5,172 windows) |
| Compiled 8-bit model in TI's PC emulation, offline | 87.0 % (1,000 of those windows) |
| **On the board, full pipeline, all 8 test recordings replayed** | **87.5 %** (126,946 scored ticks) |

Also measured on the board during those runs (476 s of signal):
- **From a block's last EMG sample to the decision that includes it reaching the PRU: 4 ms
  median, 5 ms at most.** One inference takes 0.8 ms on the C7x.
- No sample dropped between the R5F, the PRU and the C66x; no gap in the logs.
- The C7x's scores are identical to TI's PC emulation of the same compiled model, and the
  board's envelopes match the offline ones, so a difference in accuracy comes from the model
  and its quantisation, not from the pipeline.

Accuracy differs a lot between people (72 % to 100 % per recording); the model is small and
is meant to show the pipeline, not to be the best classifier for this dataset. A tick is
scored when the recording's label has been the same gesture for the last 0.4 s.

## Reproducing it (`model/`)

On an x86-64 Linux host with TI's edgeai-tidl-tools set up as in `tidl/ow/models/README.md`:

```sh
python3 prepare.py <dataset dir> out     # features exactly as the board computes them; test recordings as replay files
python3 train.py out                     # trains, prints the test accuracy, exports gesture.onnx
python3 compile.py out                   # compiles for the C7x, checks the 8-bit model in PC emulation
```

Copy `out/gesture_artifacts/subgraph_0_tidl_net.bin` and `subgraph_0_tidl_io_1.bin` here as
`gesture_net.bin` and `gesture_io.bin`, and `out/replay/*.owlog` to the board. Then, on the board:

```sh
python3 apps/gesture/model/evaluate.py <replay files>   # replays each one and scores the board's decisions
```
