#!/usr/bin/env bash
# Generates adversarial test files for the Fake Bitrate Detector.
#
# Every scenario starts from a genuine lossless source, takes a clip from the
# middle, and writes "<source>__<scenario>.flac". Scenarios named "genuine_*"
# are lossless (the detector must pass them); "fake_*" went through a lossy
# encoder and then some post-processing that might hide it.
#
# Usage: make_scenarios.sh OUTDIR SOURCE.flac [SOURCE.flac ...]
#   CLIP_SECONDS=40   length of each clip
#   ONLY=pattern      only scenarios whose name matches (grep -E)
#
# Needs ffmpeg with libmp3lame, libvorbis, libopus, libfdk_aac and libtwolame;
# scenarios whose encoder is missing are skipped.

set -euo pipefail

OUT="${1:?output directory}"
shift
CLIP="${CLIP_SECONDS:-40}"
ONLY="${ONLY:-.}"
mkdir -p "${OUT}"
TMP="$(mktemp -d)"
trap 'rm -rf "${TMP}"' EXIT

ff() { ffmpeg -nostdin -v error -y "$@"; }

# encode SRC EXT ARGS... -> decoded 44.1 kHz float WAV at $TMP/dec.wav
encode() {
    local src="$1" ext="$2"
    shift 2
    ff -i "${src}" "$@" "${TMP}/enc.${ext}"
    ff -i "${TMP}/enc.${ext}" -c:a pcm_f32le "${TMP}/dec.wav"
}

# finish FILTER [OUTARGS...]: dec.wav -> FLAC (16-bit unless OUTARGS say otherwise)
finish() {
    local filter="$1" name="$2"
    shift 2
    if [[ -n "${filter}" ]]; then
        ff -i "${TMP}/dec.wav" -af "${filter}" -c:a flac -sample_fmt s16 "$@" "${OUT}/${name}.flac"
    else
        ff -i "${TMP}/dec.wav" -c:a flac -sample_fmt s16 "$@" "${OUT}/${name}.flac"
    fi
}

# Steep white noise above HZ at LEVEL dB, mixed in (fills the band above a wall).
noise_above() {
    local hz="$1" level="$2"
    echo "[0:a]anull[m];anoisesrc=color=white:amplitude=1:sample_rate=44100:duration=${CLIP}:seed=11,highpass=f=${hz}:poles=2,highpass=f=${hz}:poles=2,highpass=f=${hz}:poles=2,volume=${level}dB,aformat=channel_layouts=stereo[n];[m][n]amix=inputs=2:normalize=0"
}

run() {
    local name="$1"
    shift
    if ! grep -qE "${ONLY}" <<<"${name}"; then
        return 0
    fi
    if "$@" 2>"${TMP}/err"; then
        echo "  ok   ${name}"
    else
        echo "  skip ${name}: $(head -c 160 "${TMP}/err" | tr '\n' ' ')"
    fi
}

for source in "$@"; do
    base="$(basename "${source}" .flac | tr -c 'A-Za-z0-9\n' '_' | sed 's/__*/_/g; s/_$//' | cut -c1-28)"
    duration="$(ffprobe -v error -show_entries format=duration -of csv=p=0 "${source}")"
    start="$(awk -v d="${duration}" -v c="${CLIP}" 'BEGIN { s = (d - c) / 2; print (s > 0 ? s : 0) }')"
    src="${TMP}/src.wav"
    ff -ss "${start}" -t "${CLIP}" -i "${source}" -c:a pcm_s24le "${src}"
    echo "${base} (clip at ${start}s)"
    p="${base}__"

    # ---- Genuine controls: lossless processing only ----
    run "${p}genuine_orig" ff -i "${src}" -c:a flac -sample_fmt s16 "${OUT}/${p}genuine_orig.flac"
    run "${p}genuine_resampled48k" ff -i "${src}" -af aresample=48000 -c:a flac -sample_fmt s16 "${OUT}/${p}genuine_resampled48k.flac"
    run "${p}genuine_shibata_dither" ff -i "${src}" -af "volume=-3dB,aresample=osf=s16:dither_method=shibata" -c:a flac "${OUT}/${p}genuine_shibata_dither.flac"
    run "${p}genuine_limited" ff -i "${src}" -af "alimiter=limit=0.7:level=false" -c:a flac -sample_fmt s16 "${OUT}/${p}genuine_limited.flac"
    run "${p}genuine_lowpass19k" ff -i "${src}" -af "lowpass=f=19000:poles=2,lowpass=f=19000:poles=2" -c:a flac -sample_fmt s16 "${OUT}/${p}genuine_lowpass19k.flac"
    # A mastering brick wall at 20 kHz (linear phase), right where Opus cuts off.
    run "${p}genuine_brickwall20k" ff -i "${src}" -af "firequalizer=gain='if(lt(f,20000),0,-120)':delay=0.02:fft2=on" -c:a flac -sample_fmt s16 "${OUT}/${p}genuine_brickwall20k.flac"

    # ---- Baselines ----
    run "${p}fake_mp3_192" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 192k && finish '' '${p}fake_mp3_192'"
    run "${p}fake_mp3_v0" eval "encode '${src}' mp3 -c:a libmp3lame -q:a 0 && finish '' '${p}fake_mp3_v0'"

    # ---- Hiding the grid: resampling, tempo, nonlinear processing ----
    run "${p}fake_mp3_192_resampled48k" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 192k && finish aresample=48000 '${p}fake_mp3_192_resampled48k'"
    run "${p}fake_mp3_v0_roundtrip48k" eval "encode '${src}' mp3 -c:a libmp3lame -q:a 0 && finish 'aresample=48000,aresample=44100' '${p}fake_mp3_v0_roundtrip48k'"
    run "${p}fake_mp3_v0_tempo" eval "encode '${src}' mp3 -c:a libmp3lame -q:a 0 && finish 'atempo=1.002' '${p}fake_mp3_v0_tempo'"
    run "${p}fake_mp3_v0_limited" eval "encode '${src}' mp3 -c:a libmp3lame -q:a 0 && finish 'alimiter=limit=0.7:level=false' '${p}fake_mp3_v0_limited'"
    run "${p}fake_mp3_v0_gain" eval "encode '${src}' mp3 -c:a libmp3lame -q:a 0 && finish 'volume=-2.5dB' '${p}fake_mp3_v0_gain'"
    run "${p}fake_aac256_roundtrip48k" eval "encode '${src}' m4a -c:a aac -b:a 256k && finish 'aresample=48000,aresample=44100' '${p}fake_aac256_roundtrip48k'"
    run "${p}fake_vorbis_q6_roundtrip48k" eval "encode '${src}' ogg -c:a libvorbis -q:a 6 && finish 'aresample=48000,aresample=44100' '${p}fake_vorbis_q6_roundtrip48k'"
    run "${p}fake_mp3_320_fullband" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 320k -cutoff 22000 && finish '' '${p}fake_mp3_320_fullband'"

    # ---- Hiding the wall: noise, dither, exciters ----
    run "${p}fake_mp3_192_hfnoise" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 192k && ff -i '${TMP}/dec.wav' -filter_complex '$(noise_above 18800 -62)' -c:a flac -sample_fmt s16 '${OUT}/${p}fake_mp3_192_hfnoise.flac'"
    run "${p}fake_mp3_128_hfnoise_loud" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 128k && ff -i '${TMP}/dec.wav' -filter_complex '$(noise_above 16700 -45)' -c:a flac -sample_fmt s16 '${OUT}/${p}fake_mp3_128_hfnoise_loud.flac'"
    run "${p}fake_mp3_192_shibata" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 192k && ff -i '${TMP}/dec.wav' -af 'volume=-3dB,aresample=osf=s16:dither_method=shibata' -c:a flac '${OUT}/${p}fake_mp3_192_shibata.flac'"
    run "${p}fake_mp3_128_exciter" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 128k && finish 'aexciter=amount=3:drive=8:freq=7500:ceil=20000' '${p}fake_mp3_128_exciter'"
    run "${p}fake_mp3_192_broadnoise" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 192k && ff -i '${TMP}/dec.wav' -filter_complex '[0:a]anull[m];anoisesrc=color=pink:amplitude=1:sample_rate=44100:duration=${CLIP}:seed=5,volume=-50dB,aformat=channel_layouts=stereo[n];[m][n]amix=inputs=2:normalize=0' -c:a flac -sample_fmt s16 '${OUT}/${p}fake_mp3_192_broadnoise.flac'"
    # Spectral "repair": lossy below 16 kHz, the original above it.
    run "${p}fake_mp3_128_hfgraft" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 128k && ff -i '${TMP}/dec.wav' -i '${src}' -filter_complex '[0:a]lowpass=f=16000:poles=2,lowpass=f=16000:poles=2[l];[1:a]highpass=f=16000:poles=2,highpass=f=16000:poles=2[h];[l][h]amix=inputs=2:normalize=0' -c:a flac -sample_fmt s16 '${OUT}/${p}fake_mp3_128_hfgraft.flac'"

    # ---- Codecs and paths not covered by the grid ----
    run "${p}fake_opus_128" eval "encode '${src}' opus -c:a libopus -b:a 128k && finish aresample=44100 '${p}fake_opus_128'"
    # A YouTube-style rip kept at Opus's native 48 kHz.
    run "${p}fake_opus_160_48k" eval "encode '${src}' opus -c:a libopus -b:a 160k && ff -i '${TMP}/enc.opus' -c:a flac -sample_fmt s16 '${OUT}/${p}fake_opus_160_48k.flac'"
    run "${p}fake_opus_192" eval "encode '${src}' opus -c:a libopus -b:a 192k && finish aresample=44100 '${p}fake_opus_192'"
    run "${p}fake_heaac_64" eval "encode '${src}' m4a -c:a libfdk_aac -profile:a aac_he -b:a 64k && finish aresample=44100 '${p}fake_heaac_64'"
    run "${p}fake_heaacv2_48" eval "encode '${src}' m4a -c:a libfdk_aac -profile:a aac_he_v2 -b:a 48k && finish aresample=44100 '${p}fake_heaacv2_48'"
    run "${p}fake_fdk_vbr5" eval "encode '${src}' m4a -c:a libfdk_aac -vbr 5 && finish '' '${p}fake_fdk_vbr5'"
    run "${p}fake_mp2_384" eval "encode '${src}' mp2 -c:a libtwolame -b:a 384k && finish '' '${p}fake_mp2_384'"
    run "${p}fake_mp3_192_speed" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 192k && finish 'asetrate=44541,aresample=44100' '${p}fake_mp3_192_speed'"
    run "${p}fake_mp3_128_hires" eval "encode '${src}' mp3 -c:a libmp3lame -b:a 128k && ff -i '${TMP}/dec.wav' -filter_complex '$(noise_above 16700 -70),aresample=96000' -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 '${OUT}/${p}fake_mp3_128_hires.flac'"
done
