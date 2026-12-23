# tidl/ow/models — example networks and how they are compiled

The C7x firmware is model-agnostic: it loads a compiled network at run time. This directory holds
three small example networks, the scripts that generate and compile them, and the compiled
artifacts the board loads.

| Network | Input → output | Generator | Compile script | Artifacts |
|---|---|---|---|---|
| Tiny MLP | 16 → 8 | `gen_tiny_mlp.py` | `compile_tiny.py` | `ow_tiny_net.bin`, `ow_tiny_io.bin` |
| MLP, other size | 32 → 4 | `gen_mlp32x4.py` | `compile_mlp32x4.py` | `ow_mlp32x4_net.bin`, `ow_mlp32x4_io.bin` |
| Minimal transformer | 256 → 4 | `gen_tiny_transformer.py` | `compile_tiny_transformer.py` | `ow_tiny_tf_net.bin`, `ow_tiny_tf_io.bin` |

All three use fixed random weights (fixed seed), so each has a known float reference for the ramp
input that `host/ow_c7x_infer.py` sends. They exercise the pipeline; they are not trained models.

- **Tiny MLP:** `[1,16,1,1]` → 1×1 convolution (16 → 8) + bias → ReLU → `[1,8,1,1]`.
- **MLP, other size:** the same pattern at 32 → 4; shows that a model with a different input and
  output size runs without rebuilding the firmware.
- **Minimal transformer:** input `[1,1,32,8]` (32 time steps × 8 channels); linear embedding
  8 → 16 plus a learned positional embedding; one block of single-head self-attention, layer
  normalisation, a feed-forward layer with ReLU and a second layer normalisation; mean over time;
  linear head 16 → 4. 2,948 parameters.

## Compiling (x86_64 Linux)
Model compilation uses TI's edgeai-tidl-tools, release **`11_02_20_00`**, device **`J721E`**. It
runs on an x86_64 host, not on the board.

```bash
git clone --branch 11_02_20_00 https://github.com/TexasInstruments/edgeai-tidl-tools.git
cd edgeai-tidl-tools
docker build -f /path/to/openWearable/tidl/ow/models/Dockerfile.ow -t edgeai_tidl_tools_11_02 .
docker run -d --name tidl -w /home/root --shm-size=4096m \
    --mount source=$PWD,target=/home/root,type=bind edgeai_tidl_tools_11_02 sleep infinity
docker exec -e SOC=J721E tidl bash -c './scripts/setup/setup.sh --skip_cpp_deps --skip_data'
```
`Dockerfile.ow` is TI's `scripts/docker/Dockerfile` with a CPU-only PyTorch install.

Copy the generator and compile scripts into the clone (mounted at `/home/root`) and run them.
`docker exec` does not load the container's shell environment, so pass the variables explicitly;
without `LD_LIBRARY_PATH` the TIDL provider silently falls back to the CPU.

```bash
E="-e SOC=J721E -e TIDL_TOOLS_PATH=/home/root/tools/J721E/tidl_tools -e LD_LIBRARY_PATH=/home/root/tools/J721E/tidl_tools"

docker exec $E tidl python3 /home/root/gen_tiny_mlp.py               # tiny_mlp.onnx, prints the float reference
docker exec $E tidl python3 /home/root/compile_tiny.py               # tiny_artifacts/

docker exec $E tidl python3 /home/root/gen_tiny_transformer.py 14 opt    # opset 14, then TI's ONNX optimizer
docker exec $E tidl python3 /home/root/compile_tiny_transformer.py 8     # 8-bit; also runs TI's PC emulation
```
Each compile writes `subgraph_0_tidl_net.bin` and `subgraph_0_tidl_io_1.bin` to its artifacts
folder. Rename them to `<name>_net.bin` and `<name>_io.bin`.

### Requirements for a model to run on this firmware
- **Fully offloaded.** The compile must report every node assigned to the C7x in a single
  subgraph. A node left on the CPU cannot run here, because there is no ONNX Runtime on the
  target.
- **`"advanced_options:add_data_convert_ops": 3`.** This makes the network's own input and output
  float32, which is what the firmware exchanges. With release 11.02 it is also required for
  calibration to succeed.
- **One float32 input and one float32 output, at most 1024 elements each.**
- **Transformers:** run TI's ONNX model optimizer (`tidl_onnx_model_optimizer.optimize`) on the
  exported model before compiling, compile with ONNX Runtime graph optimisation disabled
  (`ORT_DISABLE_ALL`), and keep Softmax and LayerNorm on the last axis. `gen_tiny_transformer.py`
  and `compile_tiny_transformer.py` do all three.

## Expected results
Fixed ramp input, 8-bit artifacts, measured on the C7x. For the tiny MLP and the transformer the
C7x output is identical to TI's x86 emulation of the same artifacts.

| Network | Float reference | C7x output | Max abs error |
|---|---|---|---|
| Tiny MLP | `[0, 0.3083, 0.1019, 0.0454, 0, 0.2057, 0.2034, 0]` | `[0, 0.3141, 0.1257, 0.0389, 0, 0.2034, 0.2513, 0]` | 0.0479 |
| MLP 32 → 4 | `[0, 0, 0.7459, 0]` | `[0, 0, 0.7479, 0]` | 0.0020 |
| Minimal transformer | `[0.3718, -0.8467, 0.8627, -0.0671]` | `[0.3596, -0.8446, 0.8446, -0.0585]` | 0.0181 |

The error is 8-bit quantisation. A fully-connected (`Gemm`) layer quantises more accurately than
the 1×1-convolution form used in the two MLP examples: 0.0058 against 0.0479 for the same 16 → 8
weights.
