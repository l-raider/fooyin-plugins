cmake_minimum_required(VERSION 3.14)

project(
    keyanalyzer
    VERSION 0.1.0
    DESCRIPTION "Key Analyzer plugin for fooyin"
    HOMEPAGE_URL "https://github.com/l-raider/fooyin-plugins"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)

option(KEYANALYZER_BUILD_TESTS "Build the keyanalyzer unit tests" ON)
option(KEYANALYZER_COVERAGE "Instrument keyanalyzer code for coverage (gcov)" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PluginArch.cmake)

# Keeps newer glibc symbol versions of sqrtf and friends out of the plugin;
# see bpmanalyzer/CMakeLists.txt.
add_compile_options(-fno-math-errno)

find_package(Fooyin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Concurrent Widgets)

# ---------------------------------------------------------------------------
# libkeyfinder (GPL-3.0-or-later) from the git submodule, as a static library
# without its tests. Its CMakeLists asks for CMake 3.5, where option() ignores
# normal variables: without CMP0077 it would build a shared library and
# download Catch2.
# ---------------------------------------------------------------------------
set(KEYFINDER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/libkeyfinder)
if(NOT EXISTS "${KEYFINDER_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "libkeyfinder submodule is not initialised.\n"
        "Run:  git submodule update --init --recursive")
endif()

set(_key_saved_shared_libs ${BUILD_SHARED_LIBS})
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_subdirectory(3rdparty/libkeyfinder EXCLUDE_FROM_ALL)

set(BUILD_SHARED_LIBS ${_key_saved_shared_libs})
unset(_key_saved_shared_libs)
unset(BUILD_TESTING)
unset(CMAKE_POLICY_DEFAULT_CMP0077)

# fftw_make_planner_thread_safe() lives in FFTW's threads library, which
# libkeyfinder does not link.
find_library(FFTW3_THREADS_LIBRARY NAMES fftw3_threads REQUIRED)

# ---------------------------------------------------------------------------
# qm-dsp (Queen Mary DSP library, GPL-2.0-or-later) from the BPM Analyzer's
# submodule: only the key detector with what it includes.
# ---------------------------------------------------------------------------
set(QMDSP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../bpmanalyzer/3rdparty/qm-dsp)
if(NOT EXISTS "${QMDSP_DIR}/dsp/keydetection/GetKeyMode.cpp")
    message(FATAL_ERROR
        "qm-dsp submodule (bpmanalyzer/3rdparty/qm-dsp) is not initialised.\n"
        "Run:  git submodule update --init --recursive")
endif()
add_library(
    qmdsp STATIC EXCLUDE_FROM_ALL
    ${QMDSP_DIR}/base/Pitch.cpp
    ${QMDSP_DIR}/dsp/chromagram/Chromagram.cpp
    ${QMDSP_DIR}/dsp/chromagram/ConstantQ.cpp
    ${QMDSP_DIR}/dsp/keydetection/GetKeyMode.cpp
    ${QMDSP_DIR}/dsp/rateconversion/Decimator.cpp
    ${QMDSP_DIR}/dsp/transforms/FFT.cpp
    ${QMDSP_DIR}/maths/MathUtilities.cpp
    ${QMDSP_DIR}/ext/kissfft/kiss_fft.c
    ${QMDSP_DIR}/ext/kissfft/tools/kiss_fftr.c
)
target_include_directories(qmdsp SYSTEM PUBLIC ${QMDSP_DIR})
target_include_directories(qmdsp PRIVATE ${QMDSP_DIR}/ext/kissfft ${QMDSP_DIR}/ext/kissfft/tools)
# qm-dsp's own build uses double-precision kissfft.
target_compile_definitions(qmdsp PRIVATE kiss_fft_scalar=double)

if(KEYANALYZER_COVERAGE)
    # Only the plugin's own code and tests; libkeyfinder and qm-dsp (above) stay
    # optimised and uninstrumented. Atomic counters: scans are multithreaded.
    add_compile_options(--coverage -fprofile-update=atomic -O0 -g)
    add_link_options(--coverage)
endif()

# Everything but the plugin entry point, as a static library so the tests can
# exercise the classes outside the plugin module.
add_library(
    keyanalyzer_lib STATIC
    src/musicalkey.h
    src/musicalkey.cpp
    src/keytags.h
    src/keytags.cpp
    src/keyanalyzerdefs.h
    src/keyanalyzerresult.h
    src/keyanalyzercancellation.h
    src/keyanalyzerworker.h
    src/keyanalyzerworker.cpp
    src/keyanalyzerscanner.h
    src/keyanalyzerscanner.cpp
    src/keyanalyzerstyle.h
    src/keyanalyzerstyle.cpp
    src/keytagwriter.h
    src/keytagwriter.cpp
    src/keyanalyzerresultsmodel.h
    src/keyanalyzerresultsmodel.cpp
    src/keyanalyzercsv.h
    src/keyanalyzercsv.cpp
    src/keyanalyzerresults.h
    src/keyanalyzerresults.cpp
    src/keyanalyzerplugin_settings.h
    src/keyanalyzerplugin_settings.cpp
    src/detectors/keydetector.h
    src/detectors/keydetector.cpp
    src/detectors/keyfinderdetector.h
    src/detectors/keyfinderdetector.cpp
    src/detectors/keyfindersetup.h
    src/detectors/keyfindersetup.cpp
    src/detectors/queenmarykeydetector.h
    src/detectors/queenmarykeydetector.cpp
)
set_target_properties(keyanalyzer_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(keyanalyzer_lib PRIVATE -Wall -Wextra)
endif()
target_include_directories(keyanalyzer_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_include_directories(keyanalyzer_lib SYSTEM PUBLIC ${KEYFINDER_DIR}/src)
target_link_libraries(
    keyanalyzer_lib
    PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Widgets keyfinder ${FFTW3_THREADS_LIBRARY} qmdsp
)

create_fooyin_plugin(
    keyanalyzer
    JSON_IN src/keyanalyzer.json.in
    DEPENDS keyanalyzer_lib
    SOURCES src/keyanalyzerplugin.h
            src/keyanalyzerplugin.cpp
)

# Key benchmark: runs a detector over files decoded by ffmpeg.
add_executable(keyanalyzer_bench EXCLUDE_FROM_ALL tools/keyanalyzer_bench.cpp)
target_link_libraries(keyanalyzer_bench PRIVATE keyanalyzer_lib)

if(KEYANALYZER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
