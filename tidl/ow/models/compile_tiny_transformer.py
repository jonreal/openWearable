#!/usr/bin/env python3
# Compile tiny_tf.onnx to TIDL artifacts (edgeai-tidl-tools 11_02_20_00), then run them in TIDL's
# PC emulation and compare with the float reference. Usage: compile_tiny_transformer.py [bits]
import os, shutil, sys, numpy as np, onnxruntime as rt
bits = int(sys.argv[1]) if len(sys.argv) > 1 else 8
art, mp = "/home/root/tiny_tf_artifacts", "/home/root/tiny_tf.onnx"
shutil.rmtree(art, ignore_errors=True); os.makedirs(art)
opts = {
    "tidl_tools_path": os.environ["TIDL_TOOLS_PATH"], "artifacts_folder": art,
    "tensor_bits": bits, "accuracy_level": 1, "debug_level": 1,
    "advanced_options:calibration_frames": 16, "advanced_options:calibration_iterations": 8,
    "advanced_options:add_data_convert_ops": 3,      # required on 11.02 (float I/O)
}
so = rt.SessionOptions(); so.log_severity_level = 3
so.graph_optimization_level = rt.GraphOptimizationLevel.ORT_DISABLE_ALL   # TI: required for transformers
sess = rt.InferenceSession(mp, providers=["TIDLCompilationProvider", "CPUExecutionProvider"],
                           provider_options=[opts, {}], sess_options=so)
inp = sess.get_inputs()[0]; shp = tuple(inp.shape)
x = np.load("/home/root/tiny_tf_x.npy"); yref = np.load("/home/root/tiny_tf_yref.npy").reshape(-1)
rng = np.random.RandomState(1)
sess.run(None, {inp.name: x})                                    # the test ramp itself
for f in range(15):                                              # + smooth random windows in the same range
    sess.run(None, {inp.name: np.clip(rng.randn(*shp) * 0.3, -0.5, 0.5).astype(np.float32)})
del sess
print("ARTIFACTS:", sorted(os.listdir(art)), flush=True)
print("allowedNode.txt:", open(art + "/allowedNode.txt").read().split()[:6], flush=True)
s = rt.InferenceSession(mp, providers=["TIDLExecutionProvider", "CPUExecutionProvider"],
                        provider_options=[{"tidl_tools_path": os.environ["TIDL_TOOLS_PATH"], "artifacts_folder": art}, {}], sess_options=so)
y = s.run(None, {s.get_inputs()[0].name: x})[0].reshape(-1)
np.set_printoptions(precision=4, suppress=True)
print("RESULT bits=%d PC TIDL y = %s" % (bits, y)); print("RESULT FLOAT REF  = %s" % yref)
print("RESULT max|abs err| = %.4f" % np.abs(y - yref).max(), flush=True)
