#!/usr/bin/env bash
# Builds plugins for fooyin's Flatpak and installs them there. The plugin files
# are also copied to each plugin's own build/ directory.
#
# A plugin loads only if it was built with the Qt version of the Flatpak or an
# older one (6.x plugins do not run on an older 6.y), and the distribution's Qt
# is often newer. So this builds in the KDE SDK that belongs to the installed
# Flatpak, downloading it when it is missing (over 1 GB, once per version).
#
# All plugins share one SDK and one copy of fooyin's development files, both
# reused until fooyin or the SDK's Qt changes:
#   build-flatpak/<version>/fooyin/     fooyin headers, libraries, CMake files
#   build-flatpak/<version>/<plugin>/   build directory of each plugin
#
# Usage (the plugins' build.sh calls this):
#   tools/build-flatpak.sh [options] PLUGIN...
#
#   --no-install        only build
#   --clean             rebuild the plugins from scratch
#   --portable          run on any x86-64 CPU (default: x86-64-v3, AVX2)
#   --debug             Debug build instead of Release
#   --dest DIR          install into DIR instead of the Flatpak's plugin directory
#   --ignore-version    build although ../fooyin is not the Flatpak's version
#
# Needs flatpak, the fooyin Flatpak and a fooyin checkout in ../fooyin.

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP=org.fooyin.fooyin
FOOYIN_SRC="${REPO_ROOT}/../fooyin"
DEST="${HOME}/.var/app/${APP}/.local/lib/fooyin/plugins"
MARCH="x86-64-v3"
BUILD_TYPE="Release"
IGNORE_VERSION=false
INSTALL=true
CLEAN=false
PLUGINS=()

fail() { echo "Error: $*" >&2; exit 1; }

while [[ $# -gt 0 ]]; do
    case "$1" in
        --no-install)     INSTALL=false ;;
        --clean)          CLEAN=true ;;
        --portable)       MARCH="" ;;
        --debug)          BUILD_TYPE="Debug" ;;
        --dest)           DEST="$2"; shift ;;
        --ignore-version) IGNORE_VERSION=true ;;
        --help|-h)        sed -n '2,25p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        -*)               fail "unknown option: $1" ;;
        *)                PLUGINS+=("$1") ;;
    esac
    shift
done
[[ ${#PLUGINS[@]} -gt 0 ]] || fail "name at least one plugin, e.g. bpmanalyzer"
for plugin in "${PLUGINS[@]}"; do
    [[ -f "${REPO_ROOT}/${plugin}/CMakeLists.txt" ]] || fail "no plugin named ${plugin}"
done

command -v flatpak >/dev/null || fail "flatpak is not installed"
flatpak info "${APP}" >/dev/null 2>&1 || fail "the fooyin Flatpak (${APP}) is not installed"
[[ -f "${FOOYIN_SRC}/CMakeLists.txt" ]] || fail "no fooyin checkout at ${FOOYIN_SRC}"
FOOYIN_SRC="$(cd "${FOOYIN_SRC}" && pwd)"

# ---- fooyin's C++ interface changes between versions ----
app_version="$(LC_ALL=C flatpak info "${APP}" | sed -nE 's/^ *Version: *//p')"
src_version="$(sed -nE 's/^[[:space:]]*VERSION[[:space:]]+([0-9]+\.[0-9]+\.[0-9]+)[[:space:]]*$/\1/p' "${FOOYIN_SRC}/CMakeLists.txt" | head -1)"
if [[ "${app_version}" != "${src_version}" && "${IGNORE_VERSION}" != true ]]; then
    fail "the Flatpak is fooyin ${app_version}, but ${FOOYIN_SRC} is ${src_version}.
Check out v${app_version} there, or pass --ignore-version to tools/build-flatpak.sh."
fi

# ---- The SDK that matches the Flatpak ----
SDK="$(flatpak info --show-sdk "${APP}")"
SDK_VERSION="${SDK##*/}"
if ! flatpak info "${SDK}" >/dev/null 2>&1; then
    scope=--system
    if flatpak remotes --user --columns=name | grep -qx flathub; then
        scope=--user
    fi
    echo "Downloading ${SDK}, which has the Qt version of the fooyin Flatpak."
    echo "This is over 1 GB, but needed only once for all plugins."
    flatpak install "${scope}" --noninteractive flathub "${SDK}"
fi

WORK="${REPO_ROOT}/build-flatpak/${SDK_VERSION}"
FOOYIN_DEV="${WORK}/fooyin"
mkdir -p "${WORK}"

in_sdk() {
    flatpak run --share=network --env=CCACHE_DISABLE=1 \
        --filesystem="${REPO_ROOT}" --filesystem="${FOOYIN_SRC}:ro" \
        --command="$1" "${SDK}" "${@:2}"
}

# ---- fooyin's development files, shared by all plugins ----
qt_version="$(in_sdk pkg-config --modversion Qt6Core)"
stamp="fooyin $(git -C "${FOOYIN_SRC}" rev-parse HEAD 2>/dev/null || echo "${src_version}"), Qt ${qt_version}"
if [[ "$(cat "${FOOYIN_DEV}/.stamp" 2>/dev/null)" != "${stamp}" ]]; then
    echo "Building fooyin's development files (${stamp}); this takes a few minutes..."
    rm -rf "${FOOYIN_DEV}" "${WORK}/fooyin-build"
    in_sdk cmake -S "${FOOYIN_SRC}" -B "${WORK}/fooyin-build" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${FOOYIN_DEV}" \
        -DINSTALL_HEADERS=ON -DBUILD_PLUGINS=OFF -DBUILD_TRANSLATIONS=OFF
    in_sdk cmake --build "${WORK}/fooyin-build"
    in_sdk cmake --install "${WORK}/fooyin-build" >/dev/null
    rm -rf "${WORK}/fooyin-build"
    echo "${stamp}" > "${FOOYIN_DEV}/.stamp"
fi

# ---- The plugins ----
for plugin in "${PLUGINS[@]}"; do
    echo "Building ${plugin} with Qt ${qt_version}..."
    build="${WORK}/${plugin}"
    [[ "${CLEAN}" == false ]] || rm -rf "${build}"
    in_sdk cmake -S "${REPO_ROOT}/${plugin}" -B "${build}" -G Ninja \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" -DCMAKE_PREFIX_PATH="${FOOYIN_DEV}" \
        -D"${plugin^^}_BUILD_TESTS=OFF" -DFOOYIN_PLUGINS_MARCH="${MARCH}"
    in_sdk cmake --build "${build}"
done

# The Genre Tagger needs the onnxruntime folder next to it.
has_onnxruntime() { [[ -d "${WORK}/$1/onnxruntime" ]]; }

# Load each plugin in the Flatpak itself before replacing an installed one:
# fooyin only logs "Unknown error" for a plugin it cannot load.
for plugin in "${PLUGINS[@]}"; do
    library="${WORK}/${plugin}/fyplugin_${plugin}.so"
    flatpak run --filesystem="${WORK}:ro" --env=LD_LIBRARY_PATH=/app/lib/fooyin:/app/lib \
        --command=python3 "${APP}" -c 'import ctypes, os, sys; ctypes.CDLL(sys.argv[1], mode=os.RTLD_NOW)' \
        "${library}" || fail "${plugin} does not load in the Flatpak; nothing was replaced."
    if has_onnxruntime "${plugin}"; then
        flatpak run --filesystem="${WORK}:ro" --command=python3 "${APP}" \
            -c 'import ctypes, os, sys; ctypes.CDLL(sys.argv[1], mode=os.RTLD_NOW).OrtGetApiBase' \
            "${WORK}/${plugin}/onnxruntime/libonnxruntime.so" ||
            fail "ONNX Runtime does not load in the Flatpak; nothing was replaced."
    fi
done

# Replace by renaming: a running fooyin keeps its old copy intact.
place_file() {
    install -m "$1" "$2" "$3/.$(basename "$2").new"
    mv -f "$3/.$(basename "$2").new" "$3/$(basename "$2")"
}
place() {
    mkdir -p "$2"
    if has_onnxruntime "$1"; then
        mkdir -p "$2/onnxruntime"
        place_file 755 "${WORK}/$1/onnxruntime/libonnxruntime.so" "$2/onnxruntime"
        place_file 644 "${WORK}/$1/onnxruntime/LICENSE" "$2/onnxruntime"
        place_file 644 "${WORK}/$1/onnxruntime/ThirdPartyNotices.txt" "$2/onnxruntime"
    fi
    place_file 755 "${WORK}/$1/fyplugin_$1.so" "$2"
}

# Where a plugin is installed. One that consists of several files gets the
# folder fooyin's own installer would use, so that fooyin can remove all of it.
install_dir() {
    if has_onnxruntime "$1"; then
        echo "${DEST}/l-raider.$1"
    else
        echo "${DEST}"
    fi
}

for plugin in "${PLUGINS[@]}"; do
    place "${plugin}" "${REPO_ROOT}/${plugin}/build"
    echo "Built ${REPO_ROOT}/${plugin}/build/fyplugin_${plugin}.so"
    if has_onnxruntime "${plugin}"; then
        # One file with everything, for sharing.
        in_sdk cmake --build "${WORK}/${plugin}" --target "${plugin}_bundle" >/dev/null
        place_file 644 "${WORK}/${plugin}/${plugin}.fyplugin" "${REPO_ROOT}/${plugin}/build"
        echo "Built ${REPO_ROOT}/${plugin}/build/${plugin}.fyplugin"
    fi
done

if [[ "${INSTALL}" == true ]]; then
    for plugin in "${PLUGINS[@]}"; do
        place "${plugin}" "$(install_dir "${plugin}")"
        echo "Installed $(install_dir "${plugin}")/fyplugin_${plugin}.so"
    done
    echo "Restart fooyin to load the new version."
else
    echo "To install, run build.sh --install-flatpak."
fi
