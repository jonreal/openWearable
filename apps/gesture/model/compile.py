#!/usr/bin/env python3
"""Compile the trained gesture model for the C7x and check what quantisation costs.

    python3 compile.py <work dir> [bits]

Reads gesture.onnx, gesture_calib.npy and gesture_test.npz (train.py). Compiles with TI's
edgeai-tidl-tools (release 11_02_20_00, device J721E), calibrating on real windows from
the training set, then runs the compiled network in TI's PC emulation on test windows and
compares its decisions with the float model's and with the labels.

Written to <work dir>/gesture_artifacts/; the two files the board loads are
    subgraph_0_tidl_net.bin   -> apps/gesture/gesture_net.bin
    subgraph_0_tidl_io_1.bin  -> apps/gesture/gesture_io.bin
"""
import os
import shutil
import sys

import numpy as np
import onnxruntime as rt

work = sys.argv[1]
bits = int(sys.argv[2]) if len(sys.argv) > 2 else 8
art, model = work + "/gesture_artifacts", work + "/gesture.onnx"
shutil.rmtree(art, ignore_errors=True)
os.makedirs(art)

calib = np.load(work + "/gesture_calib.npy")
opts = {
    "tidl_tools_path": os.environ["TIDL_TOOLS_PATH"], "artifacts_folder": art,
    "tensor_bits": bits, "accuracy_level": 1, "debug_level": 1,
    "advanced_options:calibration_frames": len(calib), "advanced_options:calibration_iterations": 8,
    "advanced_options:add_data_convert_ops": 3,      # float input and output; required on 11.02
}
so = rt.SessionOptions()
so.log_severity_level = 3
so.graph_optimization_level = rt.GraphOptimizationLevel.ORT_DISABLE_ALL   # TI: required for transformers
sess = rt.InferenceSession(model, providers=["TIDLCompilationProvider", "CPUExecutionProvider"],
                           provider_options=[opts, {}], sess_options=so)
name, shape = sess.get_inputs()[0].name, tuple(sess.get_inputs()[0].shape)
for frame in calib:
    sess.run(None, {name: frame.reshape(shape)})
del sess
print("artifacts:", sorted(os.listdir(art)), flush=True)
print("nodes offloaded:", open(art + "/allowedNode.txt").read().split()[:4], flush=True)

# the compiled network in TI's PC emulation, on test windows
test = np.load(work + "/gesture_test.npz")
pick = np.random.RandomState(0).choice(len(test["X"]), min(1000, len(test["X"])), replace=False)
s = rt.InferenceSession(model, providers=["TIDLExecutionProvider", "CPUExecutionProvider"],
                        provider_options=[{"tidl_tools_path": os.environ["TIDL_TOOLS_PATH"], "artifacts_folder": art}, {}],
                        sess_options=so)
out = np.array([s.run(None, {name: test["X"][i].reshape(shape)})[0].reshape(-1) for i in pick])
ref, labels = test["scores"][pick], test["y"][pick]
print("RESULT %d-bit on %d test windows: accuracy %.3f (float model on the same windows: %.3f)"
      % (bits, len(pick), (out.argmax(1) == labels).mean(), (ref.argmax(1) == labels).mean()))
print("RESULT same decision as the float model: %.3f; largest score difference %.3f"
      % ((out.argmax(1) == ref.argmax(1)).mean(), np.abs(out - ref).max()))
np.savez_compressed(work + "/gesture_check.npz", X=test["X"][pick[:8]], float_scores=ref[:8], tidl_scores=out[:8],
                    labels=labels[:8])
