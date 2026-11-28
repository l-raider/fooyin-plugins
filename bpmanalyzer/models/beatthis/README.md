# Beat This! small0 weights

`small0.onnx` holds the weights of the small0 checkpoint of Beat This!
(Foscarin, Schlüter, Widmer: "Beat This! Accurate beat tracking without DBN
postprocessing", ISMIR 2024; https://github.com/CPJKU/beat_this), used by the
BPM Analyzer's Beat This! detector (`src/detectors/beatthis/`, a C++ port of
the preprocessing, model and minimal postprocessor).

- Source: https://cloud.cp.jku.at/public.php/dav/files/7ik4RrBKTS273gp/small0.ckpt
  (SHA-256 `6074be2c4d490c5f6101fcc374a1ec72ae93456e23bb6019783b849f5dc7d47b`)
- Converted with `tools/beatthis/export_weights.py`: the float32 tensors of
  the checkpoint's state dict as ONNX initializers, without a graph.
  SHA-256 of `small0.onnx`:
  `4d4021d2a6aa88a9124cc428893e78596eb08535daba7e5ba3c9bc89dda78f7b`
  (checked again when the plugin loads the weights)
- Licence: MIT (code and weights), see `LICENSE`.

The file is compiled into the plugin with `#embed`.
