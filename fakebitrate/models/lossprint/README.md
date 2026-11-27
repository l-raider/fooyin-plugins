# lossprint 1.0 model

`model.onnx` is the lossprint 1.0 classifier by Max Johnson, used by the
Fake Bitrate Detector's lossprint check (`src/lossprint/`, a C++ port of the
Rust frontend and network at https://github.com/maxdjohnson/lossprint, v1.1).

- Source: https://huggingface.co/maxdj/lossprint/resolve/v1.0/model.onnx
- SHA-256: `ca86c67b4035485a9c1a3b3120b4a555cb7af87b4dd28837c46b297f82c48e7d`
  (the digest lossprint 1.1 pins in its `build.rs`; checked again when the
  plugin loads the model)
- Licence: MIT, see `LICENSE`. `MODEL_CARD.md` is the upstream model card.

The file is unmodified. It is embedded into the plugin as a Qt resource and
only its weight tensors (initializers) are read; the graph itself is
implemented in `src/lossprint/lossprintmodel.cpp`.
