# Building fooyin-plugins

## Requirements

- CMake 3.14+
- C++23 compiler (GCC 13+, Clang 16+; the Fake Bitrate Detector and the BPM Analyzer embed their models with `#embed`, which needs GCC 15+ or Clang 19+)
- Ninja (`ninja-build`)
- Qt 6.4+ development files
- fooyin **0.14.0 or newer** headers and CMake config (see below)
- Internet access while configuring (Genre Tagger only; it downloads ONNX Runtime)
- FFTW3 development files with the threads library (Key Analyzer only): `fftw-devel` / `libfftw3-dev`
- taglib-devel ffmpeg-devel (needed to build fooyin itself)

### Debian/Ubuntu dependencies

```bash
sudo apt install cmake ninja-build g++ qt6-base-dev libqt6svg6-dev libfftw3-dev
```

---

## Quick start (recommended — sibling fooyin checkout)

The build scripts look for a fooyin checkout next to this repository
(`../fooyin`). If found, they build fooyin with `-DINSTALL_HEADERS=ON` into
`../fooyin/build/install` and build the plugin against it:

```bash
git clone --recurse-submodules <repo-url>
git clone <fooyin-url> ../fooyin        # sibling checkout

cd fooyin-plugins/audiochecksum
./build.sh                              # builds fooyin if needed, then the plugin
```

The compiled plugin module is placed in `audiochecksum/build/`
(`fyplugin_audiochecksum.so`).

`bpmanalyzer` also needs its SoundTouch and qm-dsp submodules
(`bpmanalyzer/3rdparty/`); `build.sh` initialises them automatically when
missing (or run `git submodule update --init --recursive`):

```bash
cd fooyin-plugins/bpmanalyzer
./build.sh
```

`keyanalyzer` needs its libkeyfinder submodule (`keyanalyzer/3rdparty/`) and
shares `bpmanalyzer/3rdparty/qm-dsp`; its `build.sh` initialises both.

`genretagger` needs x86-64 Linux. CMake downloads ONNX Runtime (13 MB, checked by
SHA-256) into each new build directory. The build puts it into an `onnxruntime`
folder that has to stay next to `fyplugin_genretagger.so`:

```
genretagger/build/fyplugin_genretagger.so
genretagger/build/onnxruntime/libonnxruntime.so
```

To share the plugin, pack both into one file for fooyin's plugin installer
(**Settings → Plugins → Install**). `build-host` is the build directory next to
an installed Flatpak; use `build-flatpak/<version>/genretagger` for a bundle
that runs in the Flatpak:

```bash
cmake --build genretagger/build-host --target genretagger_bundle   # genretagger.fyplugin
```

### CPU level

The plugins are built for **x86-64-v3** (AVX2, FMA, BMI2: Intel Haswell /
AMD Excavator, 2013–2015, and newer) with `-O3`. That makes the Fake Bitrate
Detector about 8% faster. A v3 build stops with an "illegal instruction"
error on older CPUs; build those with `./build.sh --portable` (or
`-DFOOYIN_PLUGINS_MARCH=` with CMake). The setting lives in
`cmake/PluginArch.cmake` and also passes `-ffp-contract=off`, so results stay
bit-identical to a portable build.

All plugins build their tests by default (needs `gtest-devel` /
`libgtest-dev` and Qt6 Test). Every `build.sh` takes `--test` (build and run
the suite with ctest), `--coverage` (Debug + gcov build in `build-coverage/`,
runs the tests and writes a gcovr report to `build-coverage/coverage/index.html`;
needs `gcovr`) and `--no-tests` (plugin only). Extra `fakebitrate` options:

```bash
cd fooyin-plugins/fakebitrate
cmake --build build --target fakebitrate_bench   # accuracy benchmark CLI (uses ffmpeg)
```

The Key Analyzer's benchmark needs `ffmpeg` and a folder of annotated files such
as [GiantSteps Key](https://github.com/GiantSteps/giantsteps-key-dataset):

```bash
cd fooyin-plugins/keyanalyzer
cmake --build build --target keyanalyzer_bench
build/keyanalyzer_bench --algorithm keyfinder --threads 4 audio/*.mp3 > keyfinder.tsv
tools/keyanalyzer_score.py annotations/key keyfinder.tsv
```

Its tag round-trip tests write files with fooyin's own tag writer. They are only
built when TagLib's development files and the fooyin source in `../fooyin` are found.

The Genre Tagger's benchmark prints the scores of the models for files decoded by
`ffmpeg`; a script compares them with annotations
([GiantSteps Key](https://github.com/GiantSteps/giantsteps-key-dataset),
[MTG-Jamendo](https://github.com/MTG/mtg-jamendo-dataset)):

```bash
cd fooyin-plugins/genretagger
cmake --build build --target genretagger_bench
build/genretagger_bench MODEL_DIRECTORY audio/*.mp3 > scores.jsonl
tools/genretagger_score.py giantsteps annotations/genre scores.jsonl
```

Tests that need the real models are skipped unless they are found in
`~/.local/share/fooyin/genretagger/models` or in the directory named by
`GENRETAGGER_MODELS`. After a change to the genre mapping
(`tools/genretable/`), run `tools/make_genre_table.py`.

With the Flatpak installed, everything built with the system's Qt (`--test`,
`--prefix`, `--install`) goes to `build-host/` instead; use that directory for
the benchmarks too. `--test` then also builds the plugin for the Flatpak in
`build/`.

The real-codec round-trip test and `fakebitrate_bench` use `ffmpeg` from
`PATH`; the test is skipped when it is missing.

---

## Installing the plugin

### User install (no root required)

```bash
mkdir -p ~/.local/lib/fooyin/plugins
cp audiochecksum/build/fyplugin_audiochecksum.so ~/.local/lib/fooyin/plugins/
```

The Genre Tagger consists of several files; give it a folder of its own:

```bash
mkdir -p ~/.local/lib/fooyin/plugins/l-raider.genretagger
cp -r genretagger/build/fyplugin_genretagger.so genretagger/build/onnxruntime \
      ~/.local/lib/fooyin/plugins/l-raider.genretagger/
```

### System install via build script

```bash
cd audiochecksum
./build.sh --install   # writes to the fooyin plugin dir under CMAKE_INSTALL_PREFIX
```

---

## Build script options

Run from inside `audiochecksum/`, `bpmanalyzer/`, `fakebitrate/`, `genretagger/` or `keyanalyzer/`:

| Option | Description |
|---|---|
| *(none)* | Builds for fooyin's Flatpak when it is installed (see [Building for the Flatpak](#building-for-the-flatpak)); otherwise auto-detects fooyin: `../fooyin` checkout → `/usr/local` → `/usr` |
| `--prefix /path` | Build for the fooyin installed there, not for the Flatpak |
| `--install` | Install the plugin on the system after building |
| `--install-flatpak` | Build for the Flatpak and install into its plugin directory |
| `--debug` | Build in Debug mode (default: Release) |
| `--clean` | Delete the `build/` directory before configuring |
| `--help` | Show usage summary |

---

## Using a system-installed or custom fooyin

If fooyin is already installed with development headers
(`-DINSTALL_HEADERS=ON`), point `--prefix` at its install location:

```bash
# Example: fooyin installed to /usr/local
./build.sh --prefix /usr/local
```

To install fooyin from source with headers:

```bash
cmake -S fooyin -G Ninja -B /tmp/fooyin-build \
      -DINSTALL_HEADERS=ON \
      -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build /tmp/fooyin-build
sudo cmake --install /tmp/fooyin-build

cd audiochecksum
./build.sh --prefix /usr/local
```

> **Note:** The Flathub fooyin package does not include development headers.
> Use a fooyin checkout/install with headers, or build fooyin from source.

### Minimum fooyin version

The plugins require fooyin **0.14.0** or newer. fooyin 0.14 bumped the plugin
interface IID to `org.fooyin.fooyin.plugin/2` (`FOOYIN_PLUGIN_IID`), and
plugins built against older headers are rejected as incompatible (and vice
versa). Plugins must use the `FOOYIN_PLUGIN_IID` macro rather than a hardcoded
IID string. They also use `AudioDecoder::VerifyIntegrity` and the CUE segment
properties (`_CUE_INDEX01_SECTOR`/`_CUE_END_SECTOR`), added in 0.13.0.

---

## Developer notes

### Audio checksum and sample format packing

The FLAC STREAMINFO MD5 is computed over raw PCM samples packed at their
**native byte width** in little-endian order (see `format_input_()` in
[libFLAC/md5.c](https://github.com/xiph/flac/blob/master/src/libFLAC/md5.c)).
For 24-bit FLAC this means **3 bytes per sample**, tightly packed as
`[LSB, MID, MSB]` of the 24-bit value.

FFmpeg (used by fooyin's decoder) decodes 24-bit FLAC as `S24In32` — each
24-bit sample is stored **left-aligned** in a 32-bit word (`value << 8`).
On a little-endian machine the 4-byte layout is `[0x00, LSB, MID, MSB]`.

To match the FLAC reference, `S24In32` buffers must be repacked to 3
bytes/sample by **skipping byte 0** (the zero pad) and copying bytes 1–3
of each 32-bit word. Copying bytes 0–2 instead produces a wrong MD5 even
though it strips the right number of bytes.

The FLAC-canonical path handles `S16`↔16, `S24In32`↔24 and `S32`↔32.
For 8-bit FLAC it extracts the signed high byte from FFmpeg's `S16` output
or converts offset-binary `U8` to signed samples. Existing 8-bit checksum tags
can also match the PCM representation hashed by previous plugin versions.
Other depths (e.g. 20-bit FLAC, decoded as `S32`) fall back to the computed
`MD5 (S16)` value and are not compared against STREAMINFO.

---

## Plugin output location

After a successful build the plugin modules are at:

```
audiochecksum/build/fyplugin_audiochecksum.so
bpmanalyzer/build/fyplugin_bpmanalyzer.so
fakebitrate/build/fyplugin_fakebitrate.so
genretagger/build/fyplugin_genretagger.so (and genretagger/build/onnxruntime/)
keyanalyzer/build/fyplugin_keyanalyzer.so
```

fooyin loads plugins from (checked in order):

1. `~/.local/lib/fooyin/plugins/`  — per-user
2. `/usr/local/lib/fooyin/plugins/` — system-wide

The Flatpak build (`org.fooyin.fooyin`) instead searches
`~/.var/app/org.fooyin.fooyin/.local/lib/fooyin/plugins/` (the list is printed as
"Plugin search paths" when fooyin starts from a terminal).
`./build.sh --install-flatpak` installs there.

### Building for the Flatpak

A plugin only loads if it was built with the Flatpak's Qt version or an older
one. Distributions often ship a newer Qt (e.g. 6.12 when the Flatpak has 6.11);
fooyin then refuses the plugin with "couldn't be loaded: Unknown error".

When the fooyin Flatpak is installed, `./build.sh` therefore builds in the KDE
SDK that belongs to it and follows it to newer versions. It needs the
fooyin Flatpak and a fooyin checkout of the same version in `../fooyin`. The SDK
is downloaded when it is missing (over 1 GB). The first run also builds fooyin's
development files, which takes a few minutes. The plugins share both, in
`build-flatpak/`. To build several plugins at once:

```bash
tools/build-flatpak.sh audiochecksum bpmanalyzer fakebitrate genretagger keyanalyzer   # also installs; --no-install only builds
```
