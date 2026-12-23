# tidl/ow/models — the hello-world nets + how TIDL artifacts are compiled

The C7x firmware is **model-agnostic** (it loads a compiled net at runtime over the mailbox).
This dir holds two minimal nets and the flow that produced their artifacts:

- a **fixed 16→8** hello-world (works on either firmware), and
- a **32→4** demonstrator that *proves the variable-size firmware* (runtime `INLEN`/`OUTLEN`).

## Which artifacts go with which firmware
Artifacts are tied to the TIDL release that compiled them. The `ow_*.bin` files in this directory
are compiled with edgeai-tidl-tools **11_02_20_00** for the current (PSDK 11.02) firmware. The
PSDK 10.1 artifacts are kept in `psdk-10.1/` for use with `firmware/*.psdk-10.1` / `.fixed-16x8`.

**Compile option required from 11.02:** `"advanced_options:add_data_convert_ops": 3`. Without it
calibration fails (`Invalid Error Type ... TIDLRT_invoke failed`) and the artifacts produce zeros.
It makes the net's own input and output float.

PC-emulation results for the same 16→8 weights with the 11.02 tools (max abs error vs float):
Conv1x1 8-bit 0.0479 · **Gemm (fully-connected) 8-bit 0.0058** · Conv1x1 16-bit 0.0465. Prefer a
real fully-connected layer over the Conv1x1 stand-in for new models.

## Files
**16→8 hello-world**
- `gen_tiny_mlp.py` — builds `[1,16,1,1] → Conv1x1(16→8)+bias → ReLU → [1,8,1,1]` (a 1×1 conv =
  fully-connected; TIDL maps it to the MMA). Fixed weights (`seed 0`) → a known float reference.
- `compile_tiny.py` — compiles the ONNX to TIDL artifacts (`tensor_bits=8`, `accuracy_level=1`, 8
  calibration frames).
- `ow_tiny_net.bin` (1.27 MB) / `ow_tiny_io.bin` (94 KB) — the compiled `subgraph_0_tidl_{net,io_1}.bin`.

**32→4 variable-size demonstrator**
- `gen_mlp32x4.py` — same Conv1x1 pattern at `[1,32,1,1] → Conv1x1(32→4) → ReLU → [1,4,1,1]`,
  `seed 0`. Input is the same ramp `host/ow_c7x_infer.py` sends, so its printed reference is what
  the board must reproduce.
- `compile_mlp32x4.py` — compiles it (same recipe).
- `ow_mlp32x4_net.bin` / `ow_mlp32x4_io.bin` — the compiled artifacts.

**Minimal transformer (256→4)**
- `gen_tiny_transformer.py` — PyTorch, fixed seed: input `[1,1,32,8]` (32 time steps × 8 channels),
  `Linear(8→16)` + positional embedding, one block of single-head self-attention + LayerNorm +
  feed-forward (ReLU) + LayerNorm, mean over time, `Linear(16→4)`. 2,948 parameters. Exports ONNX
  (opset 14) and, with the `opt` argument, runs **TI's ONNX model optimizer**
  (`tidl_onnx_model_optimizer.optimize`) on it.
- `compile_tiny_transformer.py [bits]` — compiles (`add_data_convert_ops=3`, `ORT_DISABLE_ALL`),
  then runs the artifacts in TI's PC emulation and prints the error against the float reference.
- `ow_tiny_tf_net.bin` (1.46 MB) / `ow_tiny_tf_io.bin` — the compiled artifacts.
```bash
docker exec $E tidl1102 python3 /home/root/gen_tiny_transformer.py 14 opt
docker exec $E tidl1102 python3 /home/root/compile_tiny_transformer.py 8
```
What mattered to get it through TIDL's importer:
- **Run TI's model optimizer first.** The raw PyTorch export is accepted node by node (all nodes
  assigned to the C7x) but the import then aborts with `All the input tensor dimensions has to be
  greater then zero ... Dim 3 is -1`. After the optimizer (it rewrites the per-token `MatMul+Add`
  linears into `Gemm` with reshapes) it compiles: **45 of 45 nodes offloaded, one subgraph.**
- Keep Softmax and LayerNorm on the last axis, tokens 4-D (`[1,1,T,D]`), no dynamic shapes.
- Results, fixed ramp input: float `[0.3718, -0.8467, 0.8627, -0.0671]`; TI PC emulation 8-bit
  `[0.3596, -0.8446, 0.8446, -0.0585]` (max abs err 0.018); **C7x on boneai64-0: identical to the
  PC emulation**, `invoke#` 1→2, run with `ow_c7x_infer.py … --n-in 256 --n-out 4`.
- With the PRUs: `apps/test-transformer`.

`ow_*_net.bin` / `ow_*_io.bin` are what `host/ow_c7x_infer.py` stages into the mailbox.

## How the artifacts were compiled (x86 + edgeai-tidl-tools, in the TIDL Docker container)
Artifact compile (like the firmware build) needs TI's x86 TIDL tools — it is **not** done on the
board. Reference flow (edgeai-tidl-tools **`11_02_20_00`**, **SOC `J721E`**, onnxruntime 1.23.0; the image is
built from `Dockerfile.ow` here, a CPU-only-torch variant of TI's Dockerfile, container `tidl1102`),
repo bind-mounted at `/home/root`:

```bash
# NOTE: docker exec does NOT source the container env -> you MUST pass LD_LIBRARY_PATH too,
# else the TIDL EP silently falls back to CPU ("libvx_tidl_rt.so: cannot open shared object file").
E="-e SOC=J721E -e TIDL_TOOLS_PATH=/home/root/tools/J721E/tidl_tools -e LD_LIBRARY_PATH=/home/root/tools/J721E/tidl_tools"
docker exec $E tidl1102 python3 /home/root/gen_mlp32x4.py       # -> mlp32x4.onnx + prints FLOAT REF
docker exec $E tidl1102 python3 /home/root/compile_mlp32x4.py   # -> mlp32x4_artifacts/subgraph_0_tidl_{net,io_1}.bin
# rename the two subgraph_0_* bins to ow_mlp32x4_net.bin / ow_mlp32x4_io.bin
# (compile must print PROVIDERS with 'TIDLExecutionProvider' and allowedNode.txt must show the
#  whole net in one subgraph -- a CPU fallback means it would NOT run on our fleet-free firmware.)
```

The 16→8 float reference: `y = [0, 0.3083, 0.1019, 0.0454, 0, 0.2057, 0.2034, 0]` (see
`host/ow_c7x_infer.py` `REF`).

## Variable-size proof on hardware (2026-06-25, boneai64-0, PSDK 10.1 firmware + artifacts)
The 32→4 model run on the **variable-size firmware** (`vx_app_rtos_linux_c7x_1.out`), first invoke
after a fresh boot, with the host staging `INLEN=32`/`OUTLEN=4`:

```bash
python3 tidl/ow/host/ow_c7x_infer.py tidl/ow/models/ow_mlp32x4_net.bin tidl/ow/models/ow_mlp32x4_io.bin \
        --n-in 32 --n-out 4
# create_st=0 invoke_st=0 status=0 invoke#=1
# output    = [0.0000, 0.0000, 0.7479, 0.0000]
# FLOAT REF = [0,      0,      0.7459, 0     ]   -> max|abs err| 0.0020 (int8 quant; ReLU zeros exact)
```

This confirms an off-size model (≠ 16/8) runs end-to-end with **no firmware rebuild** — the firmware
sized its mailbox copies from the staged `INLEN`/`OUTLEN`. Models with I/O > 1024 are not supported
without raising `OW_N_*_MAX` + a board re-validation (see `../README.md`).
