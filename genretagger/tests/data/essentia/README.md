# Reference data from Essentia

Synthetic test signals and what Essentia 2.1-beta6-dev (`essentia-tensorflow` 2.1b6.dev1389) makes of them. Taken from
NoShitTunes (`crates/nst-audio/tests/fixtures`, CC0). Raw little-endian values, row by row.

| File | Shape | Content |
|---|---|---|
| `clip16k_a.f32` | 96000 | 6 s, 16 kHz mono: tones, chirp and noise |
| `clip44k_b.s16` | 264600 × 2 | 6 s, 44.1 kHz stereo: kick, hat and bass |
| `*.mel.f32` | 376 or 377 × 96 | Log-mel frames, after `MonoLoader(sampleRate=16000, resampleQuality=4)` |
| `*.act_allpatches.f32` | 5 × 400 | Discogs-EffNet's style scores of each full 128-frame patch, 62 frames apart |
