#!/usr/bin/env python3
# openWearable minimal transformer for the fleet-free C7x path.
#   input  [1, 1, T=32, C=8]  (32 time steps of 8 channels = 256 floats; an EMG-window stand-in)
#          4-D on purpose: TIDL's importer could not size the attention MatMul when the tokens
#          were 3-D [1, T, D] ("Dim 3 is -1"); with a leading singleton channel it can.
#   embed  Linear(8->16) + learned positional embedding
#   block  single-head self-attention (MatMul, Softmax over the last axis) + residual + LayerNorm
#          feed-forward Linear(16->32) -> ReLU -> Linear(32->16)          + residual + LayerNorm
#   head   mean over time -> Linear(16->4)
#   output [1, 4]
# Fixed seed -> fixed weights -> a known float reference for the ramp input ow_c7x_infer.py sends.
# Written to stay inside TIDL's documented transformer support (docs/vision_transformers.md):
# Softmax and LayerNorm on the last axis only, MatMul attention, no dynamic shapes.
import math, sys, numpy as np, torch, torch.nn as nn

T, C, D, F, O = 32, 8, 16, 32, 4
OPSET = int(sys.argv[1]) if len(sys.argv) > 1 else 14

class TinyTransformer(nn.Module):
    def __init__(self):
        super().__init__()
        self.embed = nn.Linear(C, D)
        self.pos = nn.Parameter(torch.randn(1, 1, T, D) * 0.1)
        self.q, self.k, self.v, self.proj = nn.Linear(D, D), nn.Linear(D, D), nn.Linear(D, D), nn.Linear(D, D)
        self.ln1, self.ln2 = nn.LayerNorm(D), nn.LayerNorm(D)
        self.ff1, self.ff2 = nn.Linear(D, F), nn.Linear(F, D)
        self.head = nn.Linear(D, O)
    def forward(self, x):                       # x: [1, 1, T, C]
        h = self.embed(x) + self.pos            # [1, 1, T, D]
        att = torch.softmax(torch.matmul(self.q(h), self.k(h).transpose(2, 3)) * (1.0 / math.sqrt(D)), dim=-1)
        h = self.ln1(h + self.proj(torch.matmul(att, self.v(h))))
        h = self.ln2(h + self.ff2(torch.relu(self.ff1(h))))
        return self.head(h.mean(dim=2).reshape(1, D))   # mean over time -> [1, D] -> [1, O]

torch.manual_seed(0)
m = TinyTransformer().eval()
n_in = T * C
x = ((torch.arange(n_in, dtype=torch.float32) / n_in) - 0.5).reshape(1, 1, T, C)   # same ramp as the host tool
with torch.no_grad():
    y = m(x)
torch.onnx.export(m, x, "/home/root/tiny_tf.onnx", opset_version=OPSET, input_names=["input"],
                  output_names=["output"], do_constant_folding=True, dynamo=False)
import onnx
from onnx import shape_inference
mm = shape_inference.infer_shapes(onnx.load("/home/root/tiny_tf.onnx")); onnx.checker.check_model(mm)
onnx.save(mm, "/home/root/tiny_tf.onnx")
if len(sys.argv) > 2 and sys.argv[2] == "opt":
    # TI's ONNX model optimizer (edgeai-tidl-tools/model-tools/tidl-onnx-model-optimizer): rewrites
    # attention / layernorm / matmul patterns into the forms TIDL's importer expects.
    from tidl_onnx_model_optimizer import optimize
    onnx.save(mm, "/home/root/tiny_tf_raw.onnx")
    optimize(model="/home/root/tiny_tf_raw.onnx", out_model="/home/root/tiny_tf.onnx")
    mm = onnx.load("/home/root/tiny_tf.onnx")
    import onnxruntime as ort
    yo = ort.InferenceSession("/home/root/tiny_tf.onnx", providers=["CPUExecutionProvider"]).run(None, {mm.graph.input[0].name: x.numpy().reshape([d.dim_value for d in mm.graph.input[0].type.tensor_type.shape.dim])})[0]
    print("optimized model: input shape", [d.dim_value for d in mm.graph.input[0].type.tensor_type.shape.dim],
          "max|opt - torch| =", float(np.abs(yo.reshape(-1) - y.numpy().reshape(-1)).max()))
np.save("/home/root/tiny_tf_x.npy", x.numpy()); np.save("/home/root/tiny_tf_yref.npy", y.numpy())
ops = {}
for n in mm.graph.node: ops[n.op_type] = ops.get(n.op_type, 0) + 1
np.set_printoptions(precision=4, suppress=True)
print("value_info tensors with shapes:", len(mm.graph.value_info))
print("opset", OPSET, "ops:", dict(sorted(ops.items())))
print("params:", sum(p.numel() for p in m.parameters()))
print("FLOAT REF y =", y.numpy().reshape(-1))
