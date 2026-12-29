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

<a href="screenshots/audiochecksum.png"><img src="screenshots/audiochecksum.png" alt="Audio Checksum results" width="66%"></a> <a href="screenshots/audiochecksum-settings.png"><img src="screenshots/audiochecksum-settings.png" alt="Audio Checksum settings" width="30%"></a>

### BPM Analyzer

- BPM scanner for selected tracks, accessible via **right-click → Utilities → BPM Analyzer…**.
- Three tempo detectors, selectable under **Settings → Plugins → BPM Analyzer → Detection**: Beat This! (neural, the default), Queen Mary (qm-dsp) and SoundTouch.
- Writes the result to the standard `BPM` tag. MP4 files store the nearest whole BPM in their native tempo field.
- Results window in the same style as the Fake Bitrate Detector: status icons (new, unchanged, changed, skipped, error), a "changed or failed only" filter, double/halve for the selected rows and CSV export (with the detector that produced each value).
- Configurable detector, analysis length, BPM precision and concurrency.

<a href="screenshots/bpmanalyzer.png"><img src="screenshots/bpmanalyzer.png" alt="BPM Analyzer results" width="66%"></a> <a href="screenshots/bpmanalyzer-settings.png"><img src="screenshots/bpmanalyzer-settings.png" alt="BPM Analyzer settings" width="30%"></a>

#### How the tempo is found

The first part of each track (60 s by default) is decoded and handed to the selected detector. Tempos outside 40–220 BPM, and tracks where the detector finds none, are reported as errors instead of a guess.

- **Beat This!** (default): a C++ port of the small0 model of [Beat This!](https://github.com/CPJKU/beat_this) (Foscarin, Schlüter, Widmer, "Beat This! Accurate beat tracking without DBN postprocessing", ISMIR 2024; MIT licence for code and weights, `bpmanalyzer/models/beatthis/`). The mono mix is resampled to 22 050 Hz, turned into a 128-band log-mel spectrogram, and a 2.1M-parameter convolution/transformer network marks the beats in 30-second passes; the tempo is 60 over the mean beat interval (intervals more than 10% from the median, i.e. missed or extra beats, are ignored). The port follows the official package stage by stage: log-mel within 1·10⁻⁴ of torchaudio, network outputs within 1·10⁻⁵ of PyTorch, the same beats on the test signals, and on 284 of 287 songs the same tempo as the official small0 within 0.5 BPM. A last pass that would add less than 7.4 s is skipped, so the default 60 s takes two passes (59.5 s analysed). About 1.8 s of CPU per track (one track per core runs in parallel).
- **Queen Mary**: the beat tracker of Queen Mary University of London's [qm-dsp](https://github.com/c4dm/qm-dsp) library as [Mixxx](https://mixxx.org) runs it (complex spectral difference onsets, comb filter bank and Viterbi decoding for the beat period, dynamic-programming beat tracking, Mixxx's constant-region tempo). About 0.2 s per track; it often settles on half or double the annotated tempo.
- **SoundTouch**: SoundTouch's `BPMDetect::getBpm()`, an autocorrelation of the beat envelope. The fastest, but the least accurate.

Measured with `bpmanalyzer/tools/bpmanalyzer_bench` (first 60 s; Acc1: within 4% of the annotated tempo; Acc2: also counting ×2, ×½, ×3 and ×⅓; none: no tempo in 40–220 BPM; CPU per track on a Ryzen 9 3900X, one core):

| Dataset | Beat This! Acc1 / Acc2 / none | Queen Mary Acc1 / Acc2 / none | SoundTouch Acc1 / Acc2 / none |
|---|---|---|---|
| Ballroom (698 × 30 s) ¹ | 95.8 / 96.0 / 0.0% | 67.2 / 91.4 / 0.0% | 33.8 / 49.7 / 34.5% |
| GiantSteps Tempo (664 × 2 min EDM, v2 annotations) | 85.8 / 93.4 / 1.7% | 38.9 / 57.7 / 0.3% | 52.7 / 57.8 / 11.7% |
| GTZAN (998 × 30 s, ten genres) | 80.3 / 91.5 / 4.2% | 69.2 / 89.3 / 0.4% | 32.6 / 53.3 / 26.2% |
| 287 songs: agrees with Beat This! final0 (the official 20M-parameter model) | 96.5% | 84.0% | 39.7% |
| CPU per track (60 s analysed) | 1.8 s | 0.20 s | 0.03 s |

¹ Ballroom is part of Beat This!'s training data, so its figure is optimistic; GTZAN is not (it is the model's test set), and GiantSteps Tempo was not used for training either. With the earlier 190 BPM ceiling Beat This! reported every Ballroom quickstep (195–215 BPM) as an error (84.8% Acc1).

Like the official package, small0 reads bare click tracks at 60 and 90 BPM at double time; Queen Mary reads 174 BPM clicks at half time. Neither happens much on music, but the double/halve buttons are there for the rest.

Earlier versions reported SoundTouch alone (and before that aggregated its list of individual beats, which also contains weak spurious beats about 120 ms apart; BPM tags written by those versions read 135–185 on most music and are worth re-analysing).

#### Third-party code

- [SoundTouch](https://codeberg.org/soundtouch/soundtouch) (LGPL-2.1), git submodule `bpmanalyzer/3rdparty/soundtouch`.
- [qm-dsp](https://github.com/c4dm/qm-dsp) (GPL-2.0-or-later; includes kissfft, BSD-3-Clause), git submodule `bpmanalyzer/3rdparty/qm-dsp`; the analyser follows Mixxx's `AnalyzerQueenMaryBeats` and `BeatUtils` (GPL-2.0-or-later).
- [Beat This!](https://github.com/CPJKU/beat_this) small0 (MIT, code and weights). `small0.onnx` holds the checkpoint's tensors, converted by `bpmanalyzer/tools/beatthis/export_weights.py`; SHA-256 `4d4021d2a6aa88a9124cc428893e78596eb08535daba7e5ba3c9bc89dda78f7b` (source checkpoint `6074be2c4d490c5f6101fcc374a1ec72ae93456e23bb6019783b849f5dc7d47b`).

### Key Analyzer

- Musical key detection for selected tracks, accessible via **right-click → Utilities → Key Analyzer…**.
- Shows keys in Camelot wheel notation (`8A`, `12B`), Open Key (`1m`, `5d`) or traditional notation (`Am`, `E`).
- Writes the key to the standard tag, where [Mixxx](https://mixxx.org) and other DJ software find it.
- Two detectors, selectable under **Settings → Plugins → Key Analyzer → Detection**: libkeyfinder (the default) and Queen Mary (qm-dsp).
- Results window in the same style as the BPM Analyzer. A button switches the selected rows to the relative major or minor key (`8A` ↔ `8B`). The context menu also moves keys one step round the wheel.
- Configurable detector, analysis length (the whole track by default), notation and concurrency. Tracks that already have a key are skipped by default; untick **Skip tracks that already have a key** to check them again or to convert them to another notation.

<a href="screenshots/keyanalyzer.png"><img src="screenshots/keyanalyzer.png" alt="Key Analyzer results" width="66%"></a> <a href="screenshots/keyanalyzer-settings.png"><img src="screenshots/keyanalyzer-settings.png" alt="Key Analyzer settings" width="30%"></a>

#### Which tags are written

| Format | Field | Read by Mixxx |
|---|---|---|
| MP3 (ID3v2) | `TKEY` | Yes |
| FLAC, Ogg, Opus | `INITIALKEY` | Yes |
| M4A/MP4 | `----:com.apple.iTunes:INITIALKEY` | No |
| APE, WavPack | `INITIALKEY` | No |

- FLAC, Ogg and Opus files that already have a `KEY` field get the same value there. It is never added, and MP3, APE and WavPack files keep theirs. Mixxx does the same.
- M4A files with a `KEY` field are not saved: fooyin 0.16.2 would store the old value of `KEY` instead of the new key. Remove `KEY` in the tag editor first.
- For M4A, Mixxx looks for `initialkey` in lowercase, which fooyin replaces with the uppercase name when it saves the file.
- The ID3v2 specification only knows traditional names for `TKEY`. Camelot and Open Key are common there and Mixxx reads them; choose traditional notation if another program does not.
- CUE tracks and chapters are analysed but not saved, because they share one file.
- **Same key, other notation** marks a stored `Am` where `8A` would be written. **Include notation conversions** decides whether Save rewrites those. Save covers all rows, also those hidden by the filter; the text above the buttons says how many files that is.
- A track that is playing is reported as saved at once, but fooyin writes its file when it no longer uses it, and does not report it if that fails. To be sure, use **Tagging → Reload tags from files** afterwards.
- fooyin cannot store a key that was removed earlier in the same session. The row then says **Not saved**: use **Reload tags from files** and save again.

#### Showing the key in the playlist

Add a column under **Settings → Playlist → Columns**:

| Setting | Value |
|---|---|
| Name | `Key` |
| Display Script | `$if3(%initialkey%,%key%,%initial key%)` |
| Sort Script | leave empty |
| Write Field | leave empty; an edit there would change only one of the fields |

The script shows the first field that has a value: `INITIALKEY` (this plugin, Mixxx, and `TKEY` in MP3), `KEY` (Rapid Evolution and others) or `INITIAL KEY` (foobar2000's foo_musical_key; neither this plugin nor Mixxx reads it). `%initialkey%` alone is enough if only this plugin or Mixxx writes the keys. The text is shown as stored, and Camelot keys sort in wheel order (`8A` before `10A`).

Searches:

- `initialkey = 8A OR key = 8A` finds a key in either field, even where the column shows a different one from `INITIALKEY`.
- `initialkey MISSING AND key MISSING` finds tracks without a key, including those that only have `INITIAL KEY`.

#### How the key is found

- **libkeyfinder** (default): [libkeyfinder](https://github.com/mixxxdj/libkeyfinder) sums up the notes of the whole track and compares them with key profiles made for electronic music.
- **Queen Mary**: the key detector of Queen Mary University of London's [qm-dsp](https://github.com/c4dm/qm-dsp), set up as in Mixxx. It follows the key over time, and the key that lasts longest wins. Unlike Mixxx, it skips silence, which would otherwise shift the keys after it, so results can differ on tracks with long silent parts.

Measured with `keyanalyzer/tools/keyanalyzer_bench` on [GiantSteps Key](https://github.com/GiantSteps/giantsteps-key-dataset) (604 two-minute previews of electronic music). The MIREX score also gives partial credit for closely related keys: 0.5 for the fifth above, 0.3 for the relative and 0.2 for the parallel key.

| | libkeyfinder | Queen Mary |
|---|---|---|
| Exactly right | 60.4% | 47.4% |
| MIREX score | 67.4% | 55.1% |
| Relative major/minor instead | 6.5% | 11.9% |
| A fifth above / below instead | 7.8 / 3.3% | 6.1 / 5.3% |
| Parallel major/minor instead | 5.6% | 5.8% |
| Unrelated key | 16.4% | 23.5% |
| MIREX score, first 60 s only | 63.5% | 51.8% |
| MIREX score, first 30 s only | 61.0% | 49.0% |
| CPU per two-minute preview, without decoding | 0.18 s | 0.09 s |

A shorter analysis length therefore costs accuracy, probably more on full tracks, whose intros often lack the harmony. Memory use hardly grows with the length of a track (about 2 MB per hour with libkeyfinder).

Both detectors name a key for anything audible, so results for drums, noise or speech are guesses. Tracks with less than one second above −70 dBFS are reported as errors, and so are sample rates below 8 kHz (libkeyfinder) or 22.05 kHz (Queen Mary).

#### Third-party code

- [libkeyfinder](https://github.com/mixxxdj/libkeyfinder) (GPL-3.0-or-later), git submodule `keyanalyzer/3rdparty/libkeyfinder`. It uses [FFTW](https://www.fftw.org) (GPL-2.0-or-later) from the system; fooyin's Flatpak includes it.
- [qm-dsp](https://github.com/c4dm/qm-dsp) (GPL-2.0-or-later; includes kissfft, BSD-3-Clause), shared with the BPM Analyzer. The detector and the key parser follow Mixxx's `AnalyzerQueenMaryKey` and `KeyUtils` (GPL-2.0-or-later).

### Genre Tagger

- Listens to the selected tracks and suggests genre, style and mood, accessible via **right-click → Utilities → Genre Tagger…**.
- Writes them to the standard tags. Genres are names that [MusicBrainz](https://musicbrainz.org/genres) lists; styles are the names of [Discogs](https://www.discogs.com).
- Results window in the same style as the Key Analyzer, with the new and the stored value of every tag side by side. Double-click a value to change it, or right-click to pick another suggestion. **Clear** leaves a tag as it is in the file; it never deletes one.
- Runs offline on the CPU, with two sets of neural networks that classify audio (no language models). They are downloaded once from the settings or when the first scan starts (21 MB, and 2.6 MB for mood). The download window and the settings show the folder; click it to open it.
- Configurable under **Settings → Plugins → Genre Tagger**: which tags to fill and with how many values, broader genres, the minimum scores, what to do with existing tags, and the number of threads.

<a href="screenshots/genretagger.png"><img src="screenshots/genretagger.png" alt="Genre Tagger results" width="54%"></a> <a href="screenshots/genretagger-settings.png"><img src="screenshots/genretagger-settings.png" alt="Genre Tagger settings" width="42%"></a>

#### Which tags are written

| Tag | MP3 | FLAC, Ogg, Opus | M4A | Shown by Mixxx |
|---|---|---|---|---|
| Genre | `TCON` | `GENRE` | `©gen` | Yes, several as `Deep House / Dub Techno` |
| Style | `TXXX:STYLE` | `STYLE` | `----:com.apple.iTunes:STYLE` | No |
| Mood | `TMOO` | `MOOD` | `----:com.apple.iTunes:MOOD` | No |

**Overwrite existing** replaces tags that have a value. Genre, style and mood each have their own switch, in the results window and in the settings. The table shows the old and the new values before you save. For the tags you do not overwrite, the settings offer three choices:

| Choice | Effect |
|---|---|
| **Fill in missing tags** (default) | Only empty tags are written. Tracks with nothing missing are not analysed |
| **Skip tracks that have a genre** | These tracks are not analysed at all, unless a tag is overwritten |
| **Add** | New values go after the old ones, up to the maximum number. The window shows only the additions |

**Broader genres** (off by default) writes only the kind of music to the genre: `House` instead of `Deep House`, `Metal` instead of `Black Metal`. There are 24 of them, and on electronic music, where neighbouring genres are easily confused, they are right far more often. The style keeps the exact name.

Good to know:

- What you change by hand is always written, whatever the choice.
- A file whose tags were changed in another program is not saved: fooyin does not notice such changes and would undo them. Use **Tagging → Reload tags from files**, then save again.
- MP3 files with only an ID3v1 tag are not saved. That old format only knows a fixed list of genres.
- If fooyin is set to write ID3v2.3, only the first genre and the style are saved. ID3v2.3 has no mood and no room for several genres, so moods and further genres that are already in a file are lost with every tag edit in fooyin.
- WMA files cannot store the style.
- CUE tracks and chapters are analysed but not saved, because they share one file.
- A track that is playing is reported as saved at once, but fooyin writes its file when it no longer uses it.
- Tracks whose genre or mood stayed empty are analysed again in the next scan.

#### How genre, style and mood are found

[Discogs-EffNet](https://essentia.upf.edu/models.html) gives each 2-second piece of a track a score for 400 Discogs styles. A small second model, trained on the genre tags of MTG-Jamendo, runs on its output. It knows fewer genres but tells kinds of music apart better: styles gain when it hears their kind of music more than usual. The averages over the track decide: the best two genres and the best four styles are used, if their scores reach a minimum (0.10 on a scale from 0 to 1; the settings can change it, also for every mood). Each Discogs style has a fixed MusicBrainz genre, for example `Prog Rock` → `Progressive Rock`. Where MusicBrainz has no such genre, a broader one is used (`Bayou Funk` → `Funk`) or none (`Soundtrack`). `Acid`, `Ghetto`, `Minimal` and `Tribal` become a house or a techno genre, depending on which of the two scores higher.

Five small models that run on the output of Discogs-EffNet each answer one question: happy, sad, aggressive, relaxed, party? At most two moods are used, and never two that contradict each other. **Treat moods as a suggestion**: they are subjective, these models were trained on a few hundred tracks each, and the result is one answer for the whole track.

Measured with `genretagger/tools/genretagger_bench`:

| | [MTG-Jamendo](https://github.com/MTG/mtg-jamendo-dataset), all kinds of music (233 tracks not used for training) | [GiantSteps Key](https://github.com/GiantSteps/giantsteps-key-dataset), electronic music (537 previews) |
|---|---|---|
| Best style is right | 66% (Discogs-EffNet alone: 61%) | 54% (51%) |
| One of the best two is right | 72% | 72% |
| One of the best five is right | 84% | 94% |
| Tracks with a style above the minimum | 93% | 99.6% |
| Best genre is right with **Broader genres** | 62% ¹ | 87% |

¹ Counted more strictly than the styles: on a track tagged as pop, the style `Pop Rock` is right, but its broad genre `Rock` is not.

On MTG-Jamendo "right" means the broad kind of music (rock, jazz, house…), on GiantSteps the Beatport genre, where neighbours such as house, deep house and tech house are easily confused. So check the results; the right one is usually among the five suggestions in the context menu.

For moods, the table shows how many tracks tagged with it on MTG-Jamendo get it from the model, and how many tagged with the opposite do:

| | Happy | Sad | Aggressive | Relaxed | Party |
|---|---|---|---|---|---|
| Minimum score | 0.40 | 0.75 | 0.50 | 0.85 | 0.70 |
| Tracks with this mood that reach it | 33% | 33–36% | 82% ¹ | 80–89% | 74% |
| Tracks with the opposite mood that reach it | 8% | 4–7% | 0% ¹ | 14–31% | 3% |

¹ No track is tagged as aggressive there; metal and punk stand in for it.

A two-minute track takes about 0.25 s with 8 threads of a Ryzen 9 3900X, including decoding, and memory use peaks at about 0.6 GB.

#### Third-party code and models

- [ONNX Runtime](https://onnxruntime.ai) 1.32 (MIT), built into the plugin. Its licence and third-party notices are shown by **Licences…** in the settings.
- Discogs-EffNet, the MTG-Jamendo genre model and the mood models by the [Music Technology Group](https://www.upf.edu/web/mtg), Universitat Pompeu Fabra: [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/), **for non-commercial use only**. They are not part of the plugin; it downloads them from essentia.upf.edu.
- The genre list is from MusicBrainz (CC0), 26 December 2026.
- The spectrogram follows [Essentia](https://essentia.upf.edu); its test data comes from NoShitTunes (CC0).

### Fake Bitrate Detector

- Detects "lossless" files that were made from lossy sources, lossy files whose bitrate was inflated by re-encoding, upsampled audio and padded bit depth. Accessible via **right-click → Utilities → Fake Bitrate Detector…**.
- Results table with verdict, cutoff frequency, wall steepness, estimated source encoder (e.g. *≈ MP3 128k*) and confidence; hover the verdict to see the evidence behind it.
- Spek-style spectrogram of the selected track under the table (**Show spectrogram** hides it; the choice is remembered), plus a standalone viewer via **right-click → Utilities → Spectrogram…** (channel, FFT size, window, palette, dB range, log frequency, encoder reference lines, zoom/pan, PNG export).
- Verdicts can be written to a configurable tag (default `LOSSLESS_CHECK`) and exported to CSV.
- Configurable analysis mode (full track or sampled), sensitivity, codec frame-grid check, the lossprint classifier (separately for lossless and for MP3/AAC files) and concurrency (one file per CPU core by default).

<a href="screenshots/fakebitrate.png"><img src="screenshots/fakebitrate.png" alt="Fake Bitrate Detector results" width="66%"></a> <a href="screenshots/fakebitrate-settings.png"><img src="screenshots/fakebitrate-settings.png" alt="Fake Bitrate Detector settings" width="30%"></a>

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

Walls close to the Nyquist frequency (above ~19.7 kHz, e.g. MP3 320k or Opus at ~20 kHz) need three, one of them a codec frame grid or the classifier: a mastering brick wall at 20 kHz looks exactly like an encoder lowpass, so without either such files are only reported as *Uncertain*. When both the frame grid and the classifier did read the file and found nothing, the wall is reported as *Band-limited* instead: in the test sets that pattern only ever came from genuine masters. A gradual drop is treated as a mastering roll-off. For lossy files the cutoff is compared with what the declared bitrate normally produces: a "320 kbps" MP3 that cuts off at 16.6 kHz was re-encoded from about 128 kbps. MP3 and AAC files are also checked with lossprint's bitrate estimate (see below). Upsampling is detected as a knee at the Nyquist frequency of a lower base rate (44.1/48/88.2/96 kHz), provided the content does not continue past it; padded bit depth from samples whose low bits are never used. Files above 48 kHz that show no upsampling but have little or no ultrasonic content are marked *Limited hi-res*. That is information rather than a warning, since a genuine recording can also end there. Bit depths between 16 bits and the declared depth (e.g. a 20-bit master in a 24-bit file) are mentioned in the details only.

**Codec frame grid.** Some encoders keep the whole band (LAME V0, Vorbis q6+, FFmpeg AAC at 256k+), so there is no wall to find. A lossy encoder still quantises many transform coefficients to exactly zero, and those zeros survive decoding: re-analyse the audio with the encoder's own transform at the same sample alignment and they come back as holes, while at any other alignment they smear away. The plugin reads 30 seconds of audio, picked from the least clipped parts of the track (clipping in loud masters fills the holes), with the AAC and Vorbis MDCT (all 1024 alignments) and the MP3 hybrid filterbank (all 576 granule alignments), and compares the hole rate at the best alignment with the median. Genuine audio reads about 1.3×; a grid at 2× counts as evidence, and at 3× it convicts on its own and names the codec family. This is the "inverse decoder" technique (Herre & Schug, AES 2000), with the calibration published by [FLAC_Detective](https://github.com/Guillain-RDCDE/FLAC_Detective). Opus is not covered, so Opus-sourced files are usually *Uncertain*.

**Quantizer steps.** Holes are fragile: a limiter or a slow gain change after decoding fills them. The plugin therefore also runs the requantization test from O. Derrien, "Detection of Genuine Lossless Audio Files: Application to the MPEG-AAC Codec" (JAES 67(3), 2019). MP3 and AAC decoders rebuild every coefficient as *q*<sup>4/3</sup> times a per-band scale, with integer *q*; at the encoder's alignment, |X|<sup>3/4</sup> of each scalefactor band therefore sits on an evenly spaced grid, whatever the overall gain. For each band and a dozen candidate scales, the rounding error is compared with that of uniform noise; the statistic is the share of bands that hit at the best alignment minus the median elsewhere. It is read on mid, side, left and right separately (joint stereo keeps the steps in mid/side, L/R stereo in left/right). Genuine audio reads at most about 0.04; 0.10 counts as evidence, 0.15 convicts on its own. It catches limited, exciter-treated and treble-grafted MP3s that the hole grid misses. 44.1 and 48 kHz only for AAC; 32, 44.1 and 48 kHz for MP3.

**lossprint classifier.** The plugin includes a C++ port of [lossprint](https://github.com/maxdjohnson/lossprint) 1.1 by Max Johnson, with its lossprint 1.0 model (MIT licence; `fakebitrate/models/lossprint/`). A 1.4M-parameter convolutional/recurrent network reads up to six 14.5-second windows from the middle of each lossless track as dual-resolution mid/side log spectrograms and returns the probability that the audio was lossy-decoded, the most likely encoder (MP3, AAC, Vorbis, Opus, WMA, MP2, Musepack) and its bitrate. A probability of 0.90 counts as evidence; 0.99 convicts a full-band file alone (this is what catches Opus, MP2 and time-stretched transcodes) and a walled one together with one more piece of evidence. A low probability never clears a file, since the classifier and the grid have different blind spots. In full-track mode the port reproduces the Rust tool's windows exactly; on 207 test files its probabilities agree within 5·10⁻⁷ and every verdict and encoder matches (`fakebitrate/tools/lossprint_score` prints output comparable with the Rust crate). It adds about 2.5 seconds of CPU time per track (one track per core runs in parallel) and can be turned off in the settings.

**lossprint on MP3 and AAC.** For lossy files only the classifier's bitrate estimate is used: it reads the bitrate the audio really carries, so a file re-encoded from a lower bitrate reads near the source bitrate. Below 80% of the declared bitrate (65% Conservative, 85% Aggressive) the file is reported as a *Fake bitrate*. This catches re-encodes whose cutoff is too close to the declared bitrate's, or too faint, to tell apart, such as MP3 192k → 320k or MP3 128k → AAC 256k. On 1,320 genuine LAME, FFmpeg AAC and FDK AAC encodes of 310 songs across genres (128–320 kbps, CBR and VBR) the estimate read 82–124% of the declared bitrate, apart from one FDK AAC file at 74%; on 1,010 re-encodes from 128–192 kbps it read 37–77%, plus two (81% and 93%) that only their cutoff reveals. Re-encodes from high-quality sources (Opus 160 such as YouTube audio, AAC 256, MP3 V0) read 80–106% and are not caught. The estimate also works the other way: an honest 320 kbps encode of a master that stops at 16 kHz has the cutoff of a re-encode, but lossprint still reads the full bitrate. From 85% of the declared bitrate (80% Conservative, 90% Aggressive) a cutoff-only *Fake bitrate* becomes *Uncertain*. Honest encodes of band-limited masters read 90–101%; of 71 re-encodes caught by their cutoff, all but the one at 93% read 81% or less. It has its own setting, on by default, and adds about 2.5 seconds per MP3/AAC track.

Known blind spots, found with `fakebitrate/tools/make_scenarios.sh` (adversarial variants of genuine tracks): a 20 kHz mastering brick wall reads *Uncertain* when the classifier is off or the track is too short for the frame grid; treble grafted back from the original fools the classifier but not the quantizer-step test, while time-stretching, speed changes and resampling fool the grid but not the classifier. Filtering a Vorbis transcode can hide it from the grid, and Vorbis caught only by its steps is named as AAC.

### ~~Shortcut Extender~~

- ~~Adds new shorcuts (hotkeys) under **Settings → Shortcuts → Shortcut Extender**.~~
  - ~~**Delete Currently Playing**: Deletes the currently playing/paused track's file (trashbin or permanent).~~

**Note:** This plugin is deprecated and will no longer be updated, as Fooyin 0.13.1 now includes the features it provided.
