#!/usr/bin/env bash
# Build script for the keyanalyzer fooyin plugin.
#
# Prerequisites:
#   fooyin must be installed (or built) with -DINSTALL_HEADERS=ON so that
#   find_package(Fooyin) can locate the headers and cmake config files.
#   libkeyfinder and qm-dsp are built from the 3rdparty submodules (qm-dsp from
#   the one in bpmanalyzer/). FFTW3 must be installed (fftw-devel, libfftw3-dev).
#
#   Install fooyin with headers:
#     cmake -S /path/to/fooyin -G Ninja -B /tmp/fooyin-build \
#           -DINSTALL_HEADERS=ON -DCMAKE_INSTALL_PREFIX=/usr/local
#     cmake --build /tmp/fooyin-build
#     cmake --install /tmp/fooyin-build
#
# Usage:
#   ./build.sh                        # for fooyin's Flatpak if installed, else auto-detects fooyin
#   ./build.sh --prefix /usr/local    # for the fooyin installed there, not the Flatpak
#   ./build.sh --test                 # build and run the test suite (needs GoogleTest and Qt6 Test)
#   ./build.sh --coverage             # Debug + gcov build, run tests, print coverage
#   ./build.sh --no-tests             # do not build the tests
#   ./build.sh --portable             # run on any x86-64 CPU (default: x86-64-v3, AVX2)
#   ./build.sh --install              # also install plugin after building
#   ./build.sh --install-flatpak      # also install into the Flatpak's plugin directory
#   ./build.sh --debug                # Debug build instead of Release

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"
BUILD_TYPE="Release"
FOOYIN_PREFIX=""
DO_INSTALL=false
DO_INSTALL_FLATPAK=false
DO_TEST=false
DO_COVERAGE=false
BUILD_TESTS=ON
MARCH="x86-64-v3"
# Build directory used when building fooyin from the submodule
FOOYIN_SUBMODULE_BUILD="${REPO_ROOT}/../fooyin/build"

# ---- Argument parsing ----
while [[ $# -gt 0 ]]; do
    case "$1" in
        --prefix)
            FOOYIN_PREFIX="$2"
            shift 2
            ;;
        --test)
            DO_TEST=true
            shift
            ;;
        --coverage)
            DO_COVERAGE=true
            DO_TEST=true
            BUILD_TYPE="Debug"
            BUILD_DIR="${SCRIPT_DIR}/build-coverage"
            shift
            ;;
        --no-tests)
            BUILD_TESTS=OFF
            shift
            ;;
        --portable)
            MARCH=""
            shift
            ;;
        --install)
            DO_INSTALL=true
            shift
            ;;
        --install-flatpak)
            DO_INSTALL_FLATPAK=true
            shift
            ;;
        --debug)
            BUILD_TYPE="Debug"
            shift
            ;;
        --clean)
            echo "Removing build directory: ${BUILD_DIR}"
            rm -rf "${BUILD_DIR}"
            CLEAN=true
            shift
            ;;
        --help|-h)
            sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 1
            ;;
    esac
done

# ---- Ensure the libkeyfinder and qm-dsp submodules are initialised ----
if [[ ! -f "${SCRIPT_DIR}/3rdparty/libkeyfinder/CMakeLists.txt" ]] || \
   [[ ! -f "${REPO_ROOT}/bpmanalyzer/3rdparty/qm-dsp/dsp/keydetection/GetKeyMode.cpp" ]]; then
    echo "Initialising libkeyfinder and qm-dsp submodules..."
    git -C "${REPO_ROOT}" submodule update --init --recursive \
        -- "keyanalyzer/3rdparty/libkeyfinder" "bpmanalyzer/3rdparty/qm-dsp"
fi

# ---- Flatpak: built with its own Qt (see tools/build-common.sh) ----
source "${REPO_ROOT}/tools/build-common.sh"
FOR_FLATPAK=false
if targets_flatpak; then
    FOR_FLATPAK=true
    if [[ "${DO_TEST}" == false && "${DO_INSTALL}" == false ]]; then
        build_for_flatpak keyanalyzer
        exit 0
    fi
fi
# From here on the system's Qt is used. Next to a Flatpak, build/ holds the
# plugin for that, so keep the two apart.
if flatpak_installed && [[ "${DO_COVERAGE}" == false ]]; then
    BUILD_DIR="${SCRIPT_DIR}/build-host"
    [[ "${CLEAN:-false}" == false ]] || rm -rf "${BUILD_DIR}"
fi

# ---- Locate fooyin cmake config ----
CMAKE_EXTRA_ARGS=()

if [[ -n "${FOOYIN_PREFIX}" ]]; then
    CMAKE_EXTRA_ARGS+=("-UFooyin_DIR" "-DCMAKE_PREFIX_PATH=${FOOYIN_PREFIX}")
else
    # 1. Try building from the fooyin submodule if present
    FOOYIN_SUBMODULE="${REPO_ROOT}/../fooyin"
    if [[ -f "${FOOYIN_SUBMODULE}/CMakeLists.txt" ]]; then
        echo "Found fooyin submodule at: ${FOOYIN_SUBMODULE}"
        FOOYIN_INSTALL="${FOOYIN_SUBMODULE_BUILD}/install"
        source_version=$(sed -nE 's/^[[:space:]]*VERSION[[:space:]]+([0-9]+\.[0-9]+\.[0-9]+)[[:space:]]*$/\1/p' "${FOOYIN_SUBMODULE}/CMakeLists.txt")
        sdk_current=false
        for config in "${FOOYIN_INSTALL}"/lib*/cmake/fooyin/FooyinConfigVersion.cmake \
                      "${FOOYIN_INSTALL}"/lib/*/cmake/fooyin/FooyinConfigVersion.cmake; do
            if [[ -n "${source_version}" && -f "${config}" && -f "${config%Version.cmake}.cmake" ]] &&
               sdk_version=$(sed -nE 's/^set\(PACKAGE_VERSION "([^"]+)"\)$/\1/p' "${config}") &&
               [[ "${sdk_version}" == "${source_version}" ]]; then
                sdk_current=true
                break
            fi
        done
        if [[ "${sdk_current}" != true ]]; then
            echo "Building fooyin from submodule (this may take a while)..."
            cmake -S "${FOOYIN_SUBMODULE}" \
                  -B "${FOOYIN_SUBMODULE_BUILD}" \
                  -G Ninja \
                  -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
                  -DINSTALL_HEADERS=ON \
                  -DBUILD_PLUGINS=OFF \
                  -DBUILD_TRANSLATIONS=OFF \
                  -DCMAKE_INSTALL_PREFIX="${FOOYIN_SUBMODULE_BUILD}/install"
            cmake --build "${FOOYIN_SUBMODULE_BUILD}" -- -j"$(nproc)"
            cmake --install "${FOOYIN_SUBMODULE_BUILD}" \
                  --prefix "${FOOYIN_SUBMODULE_BUILD}/install"
        fi
        CMAKE_EXTRA_ARGS+=("-UFooyin_DIR" "-DCMAKE_PREFIX_PATH=${FOOYIN_SUBMODULE_BUILD}/install")
        echo "Using fooyin prefix: ${FOOYIN_SUBMODULE_BUILD}/install"
    else
        # 2. Fall back to common system install prefixes
        for try_prefix in /usr/local /usr; do
            if [[ -d "${try_prefix}/lib/cmake/fooyin" || -d "${try_prefix}/lib64/cmake/fooyin" ]]; then
                CMAKE_EXTRA_ARGS+=("-UFooyin_DIR" "-DCMAKE_PREFIX_PATH=${try_prefix}")
                echo "Found fooyin cmake config under: ${try_prefix}"
                break
            fi
        done
    fi
fi

COVERAGE_FLAG=OFF
[[ "${DO_COVERAGE}" == true ]] && COVERAGE_FLAG=ON

# ---- Configure ----
echo "Configuring (${BUILD_TYPE})..."
cmake -S "${SCRIPT_DIR}" \
      -B "${BUILD_DIR}" \
      -G Ninja \
      -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
      -DKEYANALYZER_BUILD_TESTS="${BUILD_TESTS}" \
      -DKEYANALYZER_COVERAGE="${COVERAGE_FLAG}" \
      -DFOOYIN_PLUGINS_MARCH="${MARCH}" \
      "${CMAKE_EXTRA_ARGS[@]}"

# ---- Build ----
echo "Building..."
cmake --build "${BUILD_DIR}" -- -j"$(nproc)"

if [[ "${DO_TEST}" == true ]]; then
    if [[ "${BUILD_TESTS}" != ON ]]; then
        echo "--test needs the tests; drop --no-tests." >&2
        exit 1
    fi
    if [[ "${DO_COVERAGE}" == true ]]; then
        find "${BUILD_DIR}" -name '*.gcda' -delete
        cmake --build "${BUILD_DIR}" --target coverage
        echo "HTML report: ${BUILD_DIR}/coverage/index.html"
    else
        echo "Running tests..."
        ctest --test-dir "${BUILD_DIR}" --output-on-failure -j"$(nproc)"
    fi
fi

echo ""
echo "Build complete. Plugin library is in:"
find "${BUILD_DIR}" -name "*.so" -o -name "*.dylib" -o -name "*.dll" 2>/dev/null | head -5

# ---- Install (optional) ----
if [[ "${DO_INSTALL}" == true ]]; then
    echo ""
    echo "Installing plugin..."
    cmake --install "${BUILD_DIR}"
    echo "Done."
fi

if [[ "${FOR_FLATPAK}" == true && ( "${DO_COVERAGE}" == false || "${DO_INSTALL_FLATPAK}" == true ) ]]; then
    build_for_flatpak keyanalyzer
    exit 0
fi

echo ""
echo "To load in fooyin, copy the .so to your plugin directory:"
echo "  ~/.local/lib/fooyin/plugins/                                           (user install; for the Flatpak use --install-flatpak)"
echo "  /usr/local/lib/fooyin/plugins/                                         (system install)"
