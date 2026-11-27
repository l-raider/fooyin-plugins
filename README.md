# fooyin-plugins
Disclaimer: These plugins was made with LLM assistance.

Third-party plugins for the [Fooyin](https://github.com/fooyin/fooyin/) media player.

See [BUILD.md](BUILD.md) for build and installation instructions.

Plugin version number follows the Fooyin version number the plugins are compiled against.

## Plugins
Configurable under **Settings → Plugins → "plugin name"**. 

### Audio Checksum

- MD5 checksum scanner for selected tracks, accessible via **right-click → Utilities → Audio Checksum…**.  
- FLAC files are checked against the embedded STREAMINFO MD5.  
- Configureable tag name for checksum data
- Configureable concurrency for file processing
- Currently only tested on FLAC and MP3 files.  

### BPM Analyzer

- BPM scanner for selected tracks, accessible via **right-click → Utilities → BPM Analyzer…**.
- Decodes audio directly and feeds samples into SoundTouch's BPMDetect engine.
- Writes the result to the standard `BPM` tag.
- Configurable analysis length, BPM precision, concurrency, and aggregation method.

#### Aggregation methods

SoundTouch detects individual beat positions throughout the track and returns them as a list of timestamps with confidence strengths. The plugin converts each consecutive pair of beats into a BPM candidate:

$$\text{BPM} = \frac{60}{\Delta t \text{ (seconds between beats)}}$$

Because no two beats are perfectly spaced, there will be dozens or hundreds of slightly differing candidates. The aggregation method decides how those candidates are collapsed into a single reported value.

**Weighted Average** *(recommended)*  
Each candidate BPM is weighted by the mean *beat strength* of the two surrounding beats, as reported by SoundTouch. Stronger, more confident beats contribute more to the final result. This produces the most accurate value on most music because it naturally suppresses weak or ambiguous detections.

$$\text{BPM} = \frac{\sum_i w_i \cdot b_i}{\sum_i w_i}$$

**Mean** *(arithmetic average)*  
All candidate BPMs are summed and divided by their count, treating every beat interval equally regardless of detector confidence. Works well on very consistent, metronomic music (electronic, techno) but can be pulled off by outliers on live recordings or tracks with tempo drift.

**Median**  
Candidates are sorted and the middle value is taken. A handful of wildly wrong beat detections won't skew the result, making this a good choice for music with occasional irregular beats — jazz, live performances, or tracks where BPMDetect struggles with a section.

**Mode** *(most frequent integer BPM)*  
Candidates are rounded to the nearest integer BPM and binned by total weight. The bin with the highest accumulated weight wins, always producing a whole-number result. Best for libraries where you want clean round values and the music has a steady, fixed tempo.

### Fake Bitrate Detector

- Detects "lossless" files that were made from lossy sources, lossy files whose bitrate was inflated by re-encoding, upsampled audio and padded bit depth. Accessible via **right-click → Utilities → Fake Bitrate Detector…**.
- Results table with verdict, cutoff frequency, wall steepness, estimated source encoder (e.g. *≈ MP3 128k*) and confidence; hover the verdict to see the evidence behind it.
- Spek-style spectrogram of the selected track under the table, plus a standalone viewer via **right-click → Utilities → Spectrogram…** (channel, FFT size, window, palette, dB range, log frequency, encoder reference lines, zoom/pan, PNG export).
- Verdicts can be written to a configurable tag (default `LOSSLESS_CHECK`) and exported to CSV.
- Configurable analysis mode (full track or sampled), sensitivity, codec frame-grid check and concurrency (one file per CPU core by default).

#### How it works

The track is decoded and an averaged spectrum is built (Blackman-Harris, 8192-point FFT, quiet passages ignored). Lossy encoders remove everything above a fixed lowpass frequency, leaving a steep **wall** in the spectrum. A wall alone never convicts a file, because some genuine masters are band-limited too. A *Likely transcode* verdict needs the wall plus supporting evidence:

| Evidence | Meaning |
|---|---|
| Digital silence above the wall | Nothing but quantisation noise above the cutoff |
| Consistent across the track | The wall is present in (nearly) every loud 10-second segment |
| Encoder signature | The cutoff matches a known encoder lowpass (LAME, FFmpeg/FDK AAC, Vorbis, Opus) |
| Codec frame grid | The audio still carries an MP3, AAC or Vorbis encoder's zeroed coefficients, or MP3/AAC quantization steps (see below) |

Walls close to the Nyquist frequency (above ~19.7 kHz, e.g. MP3 320k or Opus at ~20 kHz) need three, one of them a codec frame grid: a mastering brick wall at 20 kHz looks exactly like an encoder lowpass, so without a grid such files are only reported as *Uncertain*. A gradual drop is treated as a mastering roll-off. For lossy files the cutoff is compared with what the declared bitrate normally produces: a "320 kbps" MP3 that cuts off at 16.6 kHz was re-encoded from about 128 kbps. Upsampling is detected as a knee at the Nyquist frequency of a lower base rate (44.1/48/88.2/96 kHz); padded bit depth from samples whose low bits are never used.

**Codec frame grid.** Some encoders keep the whole band (LAME V0, Vorbis q6+, FFmpeg AAC at 256k+), so there is no wall to find. A lossy encoder still quantises many transform coefficients to exactly zero, and those zeros survive decoding: re-analyse the audio with the encoder's own transform at the same sample alignment and they come back as holes, while at any other alignment they smear away. The plugin reads 30 seconds of audio, picked from the least clipped parts of the track (clipping in loud masters fills the holes), with the AAC and Vorbis MDCT (all 1024 alignments) and the MP3 hybrid filterbank (all 576 granule alignments), and compares the hole rate at the best alignment with the median. Genuine audio reads about 1.3×; a grid at 2× counts as evidence, and at 3× it convicts on its own and names the codec family. This is the "inverse decoder" technique (Herre & Schug, AES 2000), with the calibration published by [FLAC_Detective](https://github.com/Guillain-RDCDE/FLAC_Detective). Opus is not covered, so Opus-sourced files are usually *Uncertain*.

**Quantizer steps.** Holes are fragile: a limiter or a slow gain change after decoding fills them. The plugin therefore also runs the requantization test from O. Derrien, "Detection of Genuine Lossless Audio Files: Application to the MPEG-AAC Codec" (JAES 67(3), 2019). MP3 and AAC decoders rebuild every coefficient as *q*<sup>4/3</sup> times a per-band scale, with integer *q*; at the encoder's alignment, |X|<sup>3/4</sup> of each scalefactor band therefore sits on an evenly spaced grid, whatever the overall gain. For each band and a dozen candidate scales, the rounding error is compared with that of uniform noise; the statistic is the share of bands that hit at the best alignment minus the median elsewhere. It is read on mid, side, left and right separately (joint stereo keeps the steps in mid/side, L/R stereo in left/right). Genuine audio reads at most about 0.04; 0.10 counts as evidence, 0.15 convicts on its own. It catches limited, exciter-treated and treble-grafted MP3s that the hole grid misses. 44.1 and 48 kHz only for AAC; 32, 44.1 and 48 kHz for MP3.

Known blind spots, found with `fakebitrate/tools/make_scenarios.sh` (adversarial variants of genuine tracks): time-stretching or a speed change after decoding, and resampling to another rate, erase both the hole grid and the quantizer steps (a resampled lowpassed source is still caught by its wall); Opus and MP2 have no grid check, so such files are usually *Uncertain*; filtering a Vorbis transcode can hide it, and Vorbis caught only by its steps is named as AAC. For a second opinion on those, [lossprint](https://github.com/maxdjohnson/lossprint) (a neural classifier) catches Opus, MP2 and time-stretched files, while missing treble-grafted and exciter-treated ones that the step test catches.

### ~~Shortcut Extender~~

~~- Adds new shorcuts (hotkeys) under **Settings → Shortcuts → Shortcut Extender**.~~  
~~  - **Delete Currently Playing**: Deletes the currently playing/paused track's file (trashbin or permanent).~~  

**Note:** This plugin is deprecated and will no longer be updated, as Fooyin 0.13.1 now includes the features it provided.
