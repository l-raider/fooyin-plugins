cmake_minimum_required(VERSION 3.21)

project(
    fakebitrate
    VERSION 0.1.0
    DESCRIPTION "Fake bitrate / fake lossless detector plugin for fooyin"
    HOMEPAGE_URL "https://github.com/l-raider/fooyin-plugins"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

option(FAKEBITRATE_BUILD_TESTS "Build the fakebitrate unit and integration tests" ON)
option(FAKEBITRATE_COVERAGE "Instrument fakebitrate code for coverage (gcov)" OFF)

find_package(Fooyin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Concurrent)

if(FAKEBITRATE_COVERAGE)
    # Atomic counters: the scanner and generator run instrumented code on many threads.
    add_compile_options(--coverage -fprofile-update=atomic -O0 -g)
    add_link_options(--coverage)
endif()

# ---------------------------------------------------------------------------
# Analysis core: pure C++ signal analysis. Depends only on Fooyin::Core for
# Dsp::RealFft and the window functions; no decoder or widget code.
# ---------------------------------------------------------------------------
add_library(
    fakebitrate_analysis STATIC
    src/analysis/analysistypes.h
    src/analysis/cellprofile.cpp
    src/analysis/cellprofile.h
    src/analysis/codecgrid.cpp
    src/analysis/codecgrid.h
    src/analysis/cutoffdetector.cpp
    src/analysis/cutoffdetector.h
    src/analysis/detectorparams.h
    src/analysis/encodertable.cpp
    src/analysis/encodertable.h
    src/analysis/hiresdetector.cpp
    src/analysis/hiresdetector.h
    src/analysis/mp3tables.h
    src/analysis/spectrumaccumulator.cpp
    src/analysis/spectrumaccumulator.h
    src/analysis/trackanalyzer.cpp
    src/analysis/trackanalyzer.h
    src/analysis/verdict.cpp
    src/analysis/verdict.h
)
target_include_directories(fakebitrate_analysis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
if(FAKEBITRATE_COVERAGE)
    # The codec-grid scan is ~20x slower unoptimised, enough to time out the
    # scanner and dialog tests; gcov still records its lines at -O2.
    # Plain counters: atomic ones in its inner loops serialise the scanner
    # threads. Hit counts may be racy there; line coverage is unaffected.
    set_source_files_properties(src/analysis/codecgrid.cpp PROPERTIES COMPILE_OPTIONS "-O2;-fprofile-update=single")
endif()
target_link_libraries(fakebitrate_analysis PUBLIC Fooyin::Core)

# ---------------------------------------------------------------------------
# Plugin library: decoding, scanning, spectrogram and UI. Kept as a static
# library so the tests can exercise every class outside the plugin module.
# ---------------------------------------------------------------------------
add_library(
    fakebitrate_lib STATIC
    src/fakebitratedefs.h
    src/fakebitratesettings.cpp
    src/fakebitratesettings.h
    src/scan/cancellation.h
    src/scan/fakebitratescanner.cpp
    src/scan/fakebitratescanner.h
    src/scan/fakebitrateworker.cpp
    src/scan/fakebitrateworker.h
    src/scan/trackpcmreader.cpp
    src/scan/trackpcmreader.h
    src/scan/trackresult.h
    src/spectrogram/axes.cpp
    src/spectrogram/axes.h
    src/spectrogram/palette.cpp
    src/spectrogram/palette.h
    src/spectrogram/spectrogramcontroller.cpp
    src/spectrogram/spectrogramcontroller.h
    src/spectrogram/spectrogramdata.cpp
    src/spectrogram/spectrogramdata.h
    src/spectrogram/spectrogramgenerator.cpp
    src/spectrogram/spectrogramgenerator.h
    src/spectrogram/spectrogramrenderer.cpp
    src/spectrogram/spectrogramrenderer.h
    src/spectrogram/spectrogramviewer.cpp
    src/spectrogram/spectrogramviewer.h
    src/spectrogram/spectrogramwidget.cpp
    src/spectrogram/spectrogramwidget.h
    src/ui/csvexport.cpp
    src/ui/csvexport.h
    src/ui/resultsdialog.cpp
    src/ui/resultsdialog.h
    src/ui/resultsmodel.cpp
    src/ui/resultsmodel.h
    src/ui/settingsdialog.cpp
    src/ui/settingsdialog.h
    src/ui/tagwriter.cpp
    src/ui/tagwriter.h
    src/ui/verdicttext.cpp
    src/ui/verdicttext.h
)
target_include_directories(fakebitrate_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(
    fakebitrate_lib
    PUBLIC
        fakebitrate_analysis
        Fooyin::Core
        Fooyin::Gui
        Qt6::Concurrent
        Qt6::Widgets
)

create_fooyin_plugin(
    fakebitrate
    JSON_IN src/fakebitrate.json.in
    DEPENDS fakebitrate_lib
    SOURCES
        src/fakebitrateplugin.cpp
        src/fakebitrateplugin.h
)

# Accuracy benchmark: runs the analysis core over files decoded by ffmpeg.
add_executable(fakebitrate_bench EXCLUDE_FROM_ALL tools/fakebitrate_bench.cpp tools/benchprobe.h)
target_link_libraries(fakebitrate_bench PRIVATE fakebitrate_analysis Qt6::Core)

if(FAKEBITRATE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
