cmake_minimum_required(VERSION 3.14)

project(
    genretagger
    VERSION 0.1.0
    DESCRIPTION "Genre Tagger plugin for fooyin"
    HOMEPAGE_URL "https://github.com/l-raider/fooyin-plugins"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
# For the static library and the resources in it, which end up in the plugin.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(GENRETAGGER_BUILD_TESTS "Build the genretagger unit tests" ON)
option(GENRETAGGER_COVERAGE "Instrument genretagger code for coverage (gcov)" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PluginArch.cmake)

# Keeps newer glibc symbol versions of sqrtf and friends out of the plugin;
# see bpmanalyzer/CMakeLists.txt.
add_compile_options(-fno-math-errno)

find_package(Fooyin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Concurrent Network Widgets)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    message(FATAL_ERROR "The Genre Tagger is only set up for ONNX Runtime on x86-64 Linux.")
endif()
include(cmake/OnnxRuntime.cmake)

if(GENRETAGGER_COVERAGE)
    # Atomic counters: scans are multithreaded.
    add_compile_options(--coverage -fprofile-update=atomic -O0 -g)
    add_link_options(--coverage)
endif()

# Everything but the plugin entry point, as a static library so the tests can
# exercise the classes outside the plugin module.
add_library(
    genretagger_lib STATIC
    src/analysis/classifier.h
    src/analysis/effnetclassifier.h
    src/analysis/effnetclassifier.cpp
    src/analysis/scoreaverage.h
    src/analysis/scoreaverage.cpp
    src/audio/melspectrogram.h
    src/audio/melspectrogram.cpp
    src/audio/patchextractor.h
    src/audio/patchextractor.cpp
    src/audio/resampler.h
    src/audio/resampler.cpp
    src/genredelegate.h
    src/genredelegate.cpp
    src/genretaggercancellation.h
    src/genretaggercsv.h
    src/genretaggercsv.cpp
    src/genretaggerdefs.h
    src/genretaggerplugin_settings.h
    src/genretaggerplugin_settings.cpp
    src/genretaggerresult.h
    src/genretaggerresult.cpp
    src/genretaggerresults.h
    src/genretaggerresults.cpp
    src/genretaggerresultsmodel.h
    src/genretaggerresultsmodel.cpp
    src/genretaggerscanner.h
    src/genretaggerscanner.cpp
    src/genretaggerstyle.h
    src/genretaggerstyle.cpp
    src/genretaggerworker.h
    src/genretaggerworker.cpp
    src/genre/genres.h
    src/genre/genres.cpp
    src/genre/genretable.h
    src/genre/genretable.cpp
    src/models/modelcatalogue.h
    src/models/modelcatalogue.cpp
    src/models/modelstore.h
    src/models/modelstore.cpp
    src/onnx/onnxmodel.h
    src/onnx/onnxmodel.cpp
    src/rules/fieldchange.h
    src/rules/fieldchange.cpp
    src/rules/moods.h
    src/rules/moods.cpp
    src/rules/scoredname.h
    src/tags/genretags.h
    src/tags/genretags.cpp
    src/tags/genretagwriter.h
    src/tags/genretagwriter.cpp
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(genretagger_lib PRIVATE -Wall -Wextra)
endif()
target_include_directories(genretagger_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(
    genretagger_lib PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Network Qt6::Widgets
                           PRIVATE onnxruntime_static
)

# ONNX Runtime's licence has to go wherever its code goes; the settings show it.
set_source_files_properties(${ORT_DIR}/LICENSE PROPERTIES QT_RESOURCE_ALIAS LICENSE)
set_source_files_properties(${ORT_DIR}/ThirdPartyNotices.txt PROPERTIES QT_RESOURCE_ALIAS ThirdPartyNotices.txt)
qt_add_resources(
    genretagger_lib genretagger_licences
    PREFIX /genretagger/onnxruntime
    FILES ${ORT_DIR}/LICENSE ${ORT_DIR}/ThirdPartyNotices.txt
)

create_fooyin_plugin(
    genretagger
    JSON_IN src/genretagger.json.in
    DEPENDS genretagger_lib
    SOURCES src/genretaggerplugin.h
            src/genretaggerplugin.cpp
)
# Stays loaded until fooyin ends: ONNX Runtime has exit handlers of its own.
# "defs": a missing library stops the build instead of the loading.
target_link_options(genretagger PRIVATE -Wl,-z,nodelete -Wl,-z,defs)

# Benchmark: prints the model scores of files decoded by ffmpeg.
add_executable(genretagger_bench EXCLUDE_FROM_ALL tools/genretagger_bench.cpp)
target_link_libraries(genretagger_bench PRIVATE genretagger_lib)

if(GENRETAGGER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
