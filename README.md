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
- Results window in the same style as the Fake Bitrate Detector: status icons (match, mismatch, new, error), mismatches and errors sorted first, a "problems only" filter and CSV export.
- Configureable tag name for checksum data
- Configureable concurrency for file processing
- Currently only tested on FLAC and MP3 files.  

### BPM Analyzer

- BPM scanner for selected tracks, accessible via **right-click → Utilities → BPM Analyzer…**.
- Decodes audio directly and feeds samples into SoundTouch's BPMDetect engine.
- Writes the result to the standard `BPM` tag.
- Results window in the same style as the Fake Bitrate Detector: status icons (new, unchanged, changed, skipped, error), a "changed or failed only" filter, double/halve for the selected rows and CSV export.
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
- Configurable analysis mode (full track or sampled), sensitivity, codec frame-grid check, the lossprint classifier (separately for lossless and for MP3/AAC files) and concurrency (one file per CPU core by default).

#### How it works

The track is decoded and an averaged spectrum is built (Blackman-Harris, 8192-point FFT, quiet passages ignored). Lossy encoders remove everything above a fixed lowpass frequency, leaving a steep **wall** in the spectrum. A wall alone never convicts a file, because some genuine masters are band-limited too. A *Likely transcode* verdict needs the wall plus supporting evidence:

| Evidence | Meaning |
|---|---|
| Digital silence above the wall | Nothing but quantisation noise above the cutoff |
| Consistent across the track | The wall is present in (nearly) every loud 10-second segment |
| Encoder signature | The cutoff matches a known encoder lowpass (LAME, FFmpeg/FDK AAC, Vorbis, Opus) |
| Codec frame grid | The audio still carries an MP3, AAC or Vorbis encoder's zeroed coefficients, or MP3/AAC quantization steps (see below) |
| lossprint classifier | A small neural network recognises lossy-decoded audio (see below) |

The first three only show that the file went through a steep digital lowpass, which a 32 kHz or broadcast source, or a mastering filter, also leaves behind. So in 44.1 and 48 kHz files, where the codec tests can read the encoder's traces, at least one of the last two is required as well: a wall with a clean frame grid and a clean classifier reading is reported as *Uncertain* ("no MP3 or AAC traces"). Above 48 kHz a lossy source must have been resampled, which erases its frame grid, so there the wall still convicts with two of the others.

Walls close to the Nyquist frequency (above ~19.7 kHz, e.g. MP3 320k or Opus at ~20 kHz) need three, one of them a codec frame grid or the classifier: a mastering brick wall at 20 kHz looks exactly like an encoder lowpass, so without either such files are only reported as *Uncertain*. When both the frame grid and the classifier did read the file and found nothing, the wall is reported as *Band-limited* instead: in the test sets that pattern only ever came from genuine masters. A gradual drop is treated as a mastering roll-off. For lossy files the cutoff is compared with what the declared bitrate normally produces: a "320 kbps" MP3 that cuts off at 16.6 kHz was re-encoded from about 128 kbps. MP3 and AAC files are also checked with lossprint's bitrate estimate (see below). Upsampling is detected as a knee at the Nyquist frequency of a lower base rate (44.1/48/88.2/96 kHz); padded bit depth from samples whose low bits are never used.

**Codec frame grid.** Some encoders keep the whole band (LAME V0, Vorbis q6+, FFmpeg AAC at 256k+), so there is no wall to find. A lossy encoder still quantises many transform coefficients to exactly zero, and those zeros survive decoding: re-analyse the audio with the encoder's own transform at the same sample alignment and they come back as holes, while at any other alignment they smear away. The plugin reads 30 seconds of audio, picked from the least clipped parts of the track (clipping in loud masters fills the holes), with the AAC and Vorbis MDCT (all 1024 alignments) and the MP3 hybrid filterbank (all 576 granule alignments), and compares the hole rate at the best alignment with the median. Genuine audio reads about 1.3×; a grid at 2× counts as evidence, and at 3× it convicts on its own and names the codec family. This is the "inverse decoder" technique (Herre & Schug, AES 2000), with the calibration published by [FLAC_Detective](https://github.com/Guillain-RDCDE/FLAC_Detective). Opus is not covered, so Opus-sourced files are usually *Uncertain*.

**Quantizer steps.** Holes are fragile: a limiter or a slow gain change after decoding fills them. The plugin therefore also runs the requantization test from O. Derrien, "Detection of Genuine Lossless Audio Files: Application to the MPEG-AAC Codec" (JAES 67(3), 2019). MP3 and AAC decoders rebuild every coefficient as *q*<sup>4/3</sup> times a per-band scale, with integer *q*; at the encoder's alignment, |X|<sup>3/4</sup> of each scalefactor band therefore sits on an evenly spaced grid, whatever the overall gain. For each band and a dozen candidate scales, the rounding error is compared with that of uniform noise; the statistic is the share of bands that hit at the best alignment minus the median elsewhere. It is read on mid, side, left and right separately (joint stereo keeps the steps in mid/side, L/R stereo in left/right). Genuine audio reads at most about 0.04; 0.10 counts as evidence, 0.15 convicts on its own. It catches limited, exciter-treated and treble-grafted MP3s that the hole grid misses. 44.1 and 48 kHz only for AAC; 32, 44.1 and 48 kHz for MP3.

**lossprint classifier.** The plugin includes a C++ port of [lossprint](https://github.com/maxdjohnson/lossprint) 1.1 by Max Johnson, with its lossprint 1.0 model (MIT licence; `fakebitrate/models/lossprint/`). A 1.4M-parameter convolutional/recurrent network reads up to six 14.5-second windows from the middle of each lossless track as dual-resolution mid/side log spectrograms and returns the probability that the audio was lossy-decoded, the most likely encoder (MP3, AAC, Vorbis, Opus, WMA, MP2, Musepack) and its bitrate. A probability of 0.90 counts as evidence; 0.99 convicts a full-band file alone (this is what catches Opus, MP2 and time-stretched transcodes) and a walled one together with one more piece of evidence. A low probability never clears a file, since the classifier and the grid have different blind spots. In full-track mode the port reproduces the Rust tool's windows exactly; on 207 test files its probabilities agree within 5·10⁻⁷ and every verdict and encoder matches (`fakebitrate/tools/lossprint_score` prints output comparable with the Rust crate). It adds about 2.5 seconds of CPU time per track (one track per core runs in parallel) and can be turned off in the settings.

**lossprint on MP3 and AAC.** For lossy files only the classifier's bitrate estimate is used: it reads the bitrate the audio really carries, so a file re-encoded from a lower bitrate reads near the source bitrate. Below 80% of the declared bitrate (65% Conservative, 85% Aggressive) the file is reported as a *Fake bitrate*. This catches re-encodes whose cutoff is too close to the declared bitrate's, or too faint, to tell apart, such as MP3 192k → 320k or MP3 128k → AAC 256k. On 1,320 genuine LAME, FFmpeg AAC and FDK AAC encodes of 310 songs across genres (128–320 kbps, CBR and VBR) the estimate read 82–124% of the declared bitrate, apart from one FDK AAC file at 74%; on 1,010 re-encodes from 128–192 kbps it read 37–77%, plus two (81% and 93%) that only their cutoff reveals. Re-encodes from high-quality sources (Opus 160 such as YouTube audio, AAC 256, MP3 V0) read 80–106% and are not caught. The estimate also works the other way: an honest 320 kbps encode of a master that stops at 16 kHz has the cutoff of a re-encode, but lossprint still reads the full bitrate. From 85% of the declared bitrate (80% Conservative, 90% Aggressive) a cutoff-only *Fake bitrate* becomes *Uncertain*. Honest encodes of band-limited masters read 90–101%; of 71 re-encodes caught by their cutoff, all but the one at 93% read 81% or less. It has its own setting, on by default, and adds about 2.5 seconds per MP3/AAC track.

Known blind spots, found with `fakebitrate/tools/make_scenarios.sh` (adversarial variants of genuine tracks): a 20 kHz mastering brick wall reads *Uncertain* when the classifier is off or the track is too short for the frame grid; treble grafted back from the original fools the classifier but not the quantizer-step test, while time-stretching, speed changes and resampling fool the grid but not the classifier. Filtering a Vorbis transcode can hide it from the grid, and Vorbis caught only by its steps is named as AAC.

### ~~Shortcut Extender~~

~~- Adds new shorcuts (hotkeys) under **Settings → Shortcuts → Shortcut Extender**.~~  
~~  - **Delete Currently Playing**: Deletes the currently playing/paused track's file (trashbin or permanent).~~  

**Note:** This plugin is deprecated and will no longer be updated, as Fooyin 0.13.1 now includes the features it provided.
