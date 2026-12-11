cmake_minimum_required(VERSION 3.14)

project(
    bpmanalyzer
    VERSION 0.1.0
    DESCRIPTION "BPM Analyzer plugin for fooyin"
    HOMEPAGE_URL "https://github.com/l-raider/fooyin-plugins"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)

option(BPMANALYZER_BUILD_TESTS "Build the bpmanalyzer unit tests" ON)
option(BPMANALYZER_COVERAGE "Instrument bpmanalyzer code for coverage (gcov)" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PluginArch.cmake)

# No errno from maths functions: nothing reads it, and without this flag GCC
# keeps libm calls such as sqrtf just to set it. glibc 2.43 versioned sqrtf
# and friends, which would stop the plugin loading in older runtimes such as
# fooyin's Flatpak (glibc 2.32; see fakebitrate/CMakeLists.txt).
add_compile_options(-fno-math-errno)

find_package(Fooyin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Concurrent Widgets)

# ---------------------------------------------------------------------------
# SoundTouch — built from the git submodule at 3rdparty/soundtouch.
# We build it as a static library so the plugin bundle is self-contained and
# does not require SoundTouch to be installed on the host system.
# ---------------------------------------------------------------------------
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/soundtouch/CMakeLists.txt")
    message(FATAL_ERROR
        "SoundTouch submodule is not initialised.\n"
        "Run:  git submodule update --init --recursive\n"
        "inside the bpmanalyzer directory (or the repo root).")
endif()

# Disable options we do not need
set(SOUNDSTRETCH   OFF CACHE BOOL "Build soundstretch CLI utility" FORCE)
set(SOUNDTOUCH_DLL OFF CACHE BOOL "Build SoundTouchDLL C wrapper"  FORCE)
set(OPENMP         OFF CACHE BOOL "SoundTouch OpenMP support"       FORCE)

# Force static build and PIC for the submodule only, then restore the caller's
# BUILD_SHARED_LIBS so create_fooyin_plugin still produces a shared module.
set(_bpm_saved_shared_libs ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_subdirectory(3rdparty/soundtouch EXCLUDE_FROM_ALL)

set(BUILD_SHARED_LIBS ${_bpm_saved_shared_libs})
unset(_bpm_saved_shared_libs)

# Provide the namespaced alias expected by our source files
if(NOT TARGET SoundTouch::SoundTouch)
    add_library(SoundTouch::SoundTouch ALIAS SoundTouch)
endif()

# ---------------------------------------------------------------------------
# qm-dsp (Queen Mary DSP library, GPL-2.0-or-later) from the git submodule at
# 3rdparty/qm-dsp: only the onset detection function and TempoTrackV2 with
# what they include (phase vocoder, FFT, kissfft, MathUtilities).
# ---------------------------------------------------------------------------
set(QMDSP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/qm-dsp)
if(NOT EXISTS "${QMDSP_DIR}/dsp/tempotracking/TempoTrackV2.cpp")
    message(FATAL_ERROR
        "qm-dsp submodule is not initialised.\n"
        "Run:  git submodule update --init --recursive")
endif()
add_library(
    qmdsp STATIC EXCLUDE_FROM_ALL
    ${QMDSP_DIR}/dsp/onsets/DetectionFunction.cpp
    ${QMDSP_DIR}/dsp/phasevocoder/PhaseVocoder.cpp
    ${QMDSP_DIR}/dsp/tempotracking/TempoTrackV2.cpp
    ${QMDSP_DIR}/dsp/transforms/FFT.cpp
    ${QMDSP_DIR}/maths/MathUtilities.cpp
    ${QMDSP_DIR}/ext/kissfft/kiss_fft.c
    ${QMDSP_DIR}/ext/kissfft/tools/kiss_fftr.c
)
set_target_properties(qmdsp PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(qmdsp SYSTEM PUBLIC ${QMDSP_DIR})
target_include_directories(qmdsp PRIVATE ${QMDSP_DIR}/ext/kissfft ${QMDSP_DIR}/ext/kissfft/tools)
# qm-dsp's own build uses double-precision kissfft.
target_compile_definitions(qmdsp PRIVATE kiss_fft_scalar=double)

if(BPMANALYZER_COVERAGE)
    # Only the plugin's own code and tests: SoundTouch and qm-dsp (defined
    # above) stay optimised and uninstrumented. Atomic counters: the scanner
    # runs instrumented code on many threads.
    add_compile_options(--coverage -fprofile-update=atomic -O0 -g)
    add_link_options(--coverage)
endif()

# Everything but the plugin entry point, as a static library so the tests can
# exercise the classes outside the plugin module.
add_library(
    bpmanalyzer_lib STATIC
    src/bpmanalyzerdefs.h
    src/bpmanalyzerresult.h
    src/bpmanalyzercancellation.h
    src/bpmanalyzerworker.h
    src/bpmanalyzerworker.cpp
    src/detectors/tempodetector.h
    src/detectors/tempodetector.cpp
    src/detectors/soundtouchdetector.h
    src/detectors/soundtouchdetector.cpp
    src/detectors/queenmarydetector.h
    src/detectors/queenmarydetector.cpp
    src/detectors/beatthis/frontend.h
    src/detectors/beatthis/frontend.cpp
    src/detectors/beatthis/resampler.h
    src/detectors/beatthis/resampler.cpp
    src/detectors/beatthis/model.h
    src/detectors/beatthis/model.cpp
    src/detectors/beatthis/onnxweights.h
    src/detectors/beatthis/onnxweights.cpp
    src/detectors/beatthis/vecmath.h
    src/detectors/beatthis/postprocessor.h
    src/detectors/beatthis/postprocessor.cpp
    src/detectors/beatthisdetector.h
    src/detectors/beatthisdetector.cpp
    src/bpmanalyzerscanner.h
    src/bpmanalyzerscanner.cpp
    src/bpmanalyzerstyle.h
    src/bpmanalyzerstyle.cpp
    src/bpmanalyzerresultsmodel.h
    src/bpmanalyzerresultsmodel.cpp
    src/bpmanalyzercsv.h
    src/bpmanalyzercsv.cpp
    src/bpmanalyzerresults.h
    src/bpmanalyzerresults.cpp
    src/bpmanalyzerplugin_settings.h
    src/bpmanalyzerplugin_settings.cpp
)
set_target_properties(bpmanalyzer_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bpmanalyzer_lib PRIVATE -Wall -Wextra)
endif()
# Let the Beat This! kernels' AVX2 clones use fused multiply-adds.
set_source_files_properties(
    src/detectors/beatthis/model.cpp src/detectors/beatthis/resampler.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=fast"
)
# The Beat This! weights are compiled in with #embed (GCC 15+, Clang 19+).
set_property(
    SOURCE src/detectors/beatthis/model.cpp
    APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/models/beatthis/small0.onnx
)
target_include_directories(bpmanalyzer_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_link_libraries(
    bpmanalyzer_lib
    PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Widgets SoundTouch::SoundTouch qmdsp
)

create_fooyin_plugin(
    bpmanalyzer
    JSON_IN src/bpmanalyzer.json.in
    DEPENDS bpmanalyzer_lib
    SOURCES src/bpmanalyzerplugin.h
            src/bpmanalyzerplugin.cpp
)

# Tempo benchmark: runs the detectors over files decoded by ffmpeg.
add_executable(bpmanalyzer_bench EXCLUDE_FROM_ALL tools/bpmanalyzer_bench.cpp tools/benchdecode.h)
target_link_libraries(bpmanalyzer_bench PRIVATE bpmanalyzer_lib)

if(BPMANALYZER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
