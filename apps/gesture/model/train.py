#!/usr/bin/env python3
"""Train the gesture model and export it for the C7x.

    python3 train.py <work dir> [epochs]

Reads <work dir>/windows.npz (prepare.py). The network is the small transformer already
shown to run on the C7x (tidl/ow/models/gen_tiny_transformer.py) with six outputs:
    input  [1, 1, 32, 8]   32 time steps of 8 envelopes, oldest first
    embed  Linear(8 -> 16) + learned positional embedding
    block  single-head self-attention + residual + LayerNorm,
           feed-forward 16 -> 32 -> 16 + residual + LayerNorm
    head   mean over time -> Linear(16 -> 6): one score per gesture
The shapes and operators stay inside what TI's importer accepts for transformers (4-D
tokens, Softmax and LayerNorm on the last axis, MatMul attention, no dynamic shapes).

Written to <work dir>:
    gesture.onnx           the trained network (opset 14, passed through TI's ONNX optimizer)
    gesture_calib.npy      windows from the training set, for the quantisation calibration
    gesture_test.npz       the test windows, their labels and the float model's scores
"""
import math
import sys

import numpy as np
import torch
import torch.nn as nn

T, C, D, F, O = 32, 8, 16, 32, 6


class GestureNet(nn.Module):
    def __init__(self):
        super().__init__()
        self.embed = nn.Linear(C, D)
        self.pos = nn.Parameter(torch.randn(1, 1, T, D) * 0.1)
        self.q, self.k, self.v, self.proj = nn.Linear(D, D), nn.Linear(D, D), nn.Linear(D, D), nn.Linear(D, D)
        self.ln1, self.ln2 = nn.LayerNorm(D), nn.LayerNorm(D)
        self.ff1, self.ff2 = nn.Linear(D, F), nn.Linear(F, D)
        self.head = nn.Linear(D, O)

    def forward(self, x):                       # x: [B, 1, T, C]
        h = self.embed(x) + self.pos            # [B, 1, T, D]
        att = torch.softmax(torch.matmul(self.q(h), self.k(h).transpose(2, 3)) * (1.0 / math.sqrt(D)), dim=-1)
        h = self.ln1(h + self.proj(torch.matmul(att, self.v(h))))
        h = self.ln2(h + self.ff2(torch.relu(self.ff1(h))))
        return self.head(h.mean(dim=2).reshape(x.shape[0], D))   # mean over time -> [B, D] -> [B, O]


def accuracy(model, X, y):
    with torch.no_grad():
        return float((model(X).argmax(1) == y).float().mean())


def main():
    work = sys.argv[1]
    epochs = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    d = np.load(work + "/windows.npz")
    as_x = lambda a: torch.from_numpy(a).reshape(-1, 1, T, C)
    Xtr, ytr = as_x(d["X_train"]), torch.from_numpy(d["y_train"])
    Xva, yva = as_x(d["X_val"]), torch.from_numpy(d["y_val"])
    Xte, yte = as_x(d["X_test"]), torch.from_numpy(d["y_test"])

    torch.manual_seed(0)
    model = GestureNet()
    opt = torch.optim.Adam(model.parameters(), lr=3e-3)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, epochs)
    loss_fn = nn.CrossEntropyLoss()
    best, best_state = 0.0, None
    for epoch in range(epochs):
        model.train()
        order = torch.randperm(len(Xtr))
        for i in range(0, len(order), 256):
            idx = order[i:i + 256]
            opt.zero_grad()
            loss_fn(model(Xtr[idx]), ytr[idx]).backward()
            opt.step()
        sched.step()
        model.eval()
        val = accuracy(model, Xva, yva)
        if val > best:
            best, best_state = val, {k: v.clone() for k, v in model.state_dict().items()}
        if epoch % 5 == 4 or epoch == epochs - 1:
            print("epoch %3d  train %.3f  validation %.3f" % (epoch + 1, accuracy(model, Xtr[::8], ytr[::8]), val), flush=True)
    model.load_state_dict(best_state)
    model.eval()

    with torch.no_grad():
        scores = model(Xte).numpy()
    pred = scores.argmax(1)
    print("parameters:", sum(p.numel() for p in model.parameters()))
    print("TEST accuracy (people never seen in training): %.3f on %d windows (validation %.3f)"
          % ((pred == yte.numpy()).mean(), len(pred), best))
    confusion = np.zeros((O, O), int)
    for t, p in zip(yte.numpy(), pred):
        confusion[t, p] += 1
    print("confusion (rows = true gesture 0..5, columns = decided):")
    print(confusion)

    # export: batch 1, fixed shapes
    x1 = Xte[:1]
    torch.onnx.export(model, x1, work + "/gesture_raw.onnx", opset_version=14, input_names=["input"],
                      output_names=["output"], do_constant_folding=True, dynamo=False)
    import onnx
    from onnx import shape_inference
    m = shape_inference.infer_shapes(onnx.load(work + "/gesture_raw.onnx"))
    onnx.checker.check_model(m)
    onnx.save(m, work + "/gesture_raw.onnx")
    from tidl_onnx_model_optimizer import optimize       # TI: rewrites attention / layernorm for the importer
    optimize(model=work + "/gesture_raw.onnx", out_model=work + "/gesture.onnx")
    import onnxruntime as ort
    s = ort.InferenceSession(work + "/gesture.onnx", providers=["CPUExecutionProvider"])
    shape = [dim.dim_value for dim in onnx.load(work + "/gesture.onnx").graph.input[0].type.tensor_type.shape.dim]
    yo = s.run(None, {s.get_inputs()[0].name: x1.numpy().reshape(shape)})[0].reshape(-1)
    print("exported: input shape %s, max |onnx - torch| on one window = %.2e" % (shape, np.abs(yo - scores[0]).max()))

    rng = np.random.RandomState(0)
    np.save(work + "/gesture_calib.npy", Xtr[rng.choice(len(Xtr), 64, replace=False)].numpy())
    np.savez_compressed(work + "/gesture_test.npz", X=Xte.numpy(), y=yte.numpy(), scores=scores)


if __name__ == "__main__":
    main()
