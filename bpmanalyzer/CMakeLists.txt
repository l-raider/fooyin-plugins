cmake_minimum_required(VERSION 3.14)

project(
    bpmanalyzer
    VERSION 0.1.0
    DESCRIPTION "BPM Analyzer plugin for fooyin"
    HOMEPAGE_URL "https://github.com/l-raider/fooyin-plugins"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)

option(BPMANALYZER_BUILD_TESTS "Build the bpmanalyzer unit tests" ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PluginArch.cmake)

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
target_include_directories(bpmanalyzer_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(
    bpmanalyzer_lib
    PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Widgets SoundTouch::SoundTouch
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
