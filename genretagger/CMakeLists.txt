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

option(GENRETAGGER_BUILD_TESTS "Build the genretagger unit tests" ON)
option(GENRETAGGER_COVERAGE "Instrument genretagger code for coverage (gcov)" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PluginArch.cmake)

# Keeps newer glibc symbol versions of sqrtf and friends out of the plugin;
# see bpmanalyzer/CMakeLists.txt.
add_compile_options(-fno-math-errno)

find_package(Fooyin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Concurrent Network Widgets)

# ---------------------------------------------------------------------------
# ONNX Runtime (MIT): the official prebuilt library, downloaded once per build
# directory. The plugin does not link it: it loads onnxruntime/libonnxruntime.so
# beside itself at run time (src/onnx/onnxruntimelibrary.cpp), so that it still
# loads and can explain itself when the library is missing.
# ---------------------------------------------------------------------------
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    message(FATAL_ERROR "The Genre Tagger is only set up for ONNX Runtime on x86-64 Linux.")
endif()
set(ORT_VERSION 1.32.0)
set(ORT_NAME onnxruntime-linux-x64-${ORT_VERSION})
set(ORT_ARCHIVE ${CMAKE_BINARY_DIR}/${ORT_NAME}.tgz)
set(ORT_DIR ${CMAKE_BINARY_DIR}/${ORT_NAME})
if(NOT EXISTS "${ORT_DIR}/lib/libonnxruntime.so.${ORT_VERSION}")
    message(STATUS "Downloading ONNX Runtime ${ORT_VERSION} (13 MB)")
    file(
        DOWNLOAD https://github.com/microsoft/onnxruntime/releases/download/v${ORT_VERSION}/${ORT_NAME}.tgz
        ${ORT_ARCHIVE}
        EXPECTED_HASH SHA256=bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503
        TLS_VERIFY ON
    )
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E tar xzf ${ORT_ARCHIVE} WORKING_DIRECTORY ${CMAKE_BINARY_DIR} RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Could not unpack ${ORT_ARCHIVE}")
    endif()
endif()

# The folder that has to stay next to the plugin. A real file, not a link:
# fooyin's plugin bundles cannot contain links.
set(ORT_RUNTIME_DIR ${CMAKE_BINARY_DIR}/onnxruntime)
configure_file(${ORT_DIR}/lib/libonnxruntime.so.${ORT_VERSION} ${ORT_RUNTIME_DIR}/libonnxruntime.so COPYONLY)
configure_file(${ORT_DIR}/LICENSE ${ORT_RUNTIME_DIR}/LICENSE COPYONLY)
configure_file(${ORT_DIR}/ThirdPartyNotices.txt ${ORT_RUNTIME_DIR}/ThirdPartyNotices.txt COPYONLY)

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
    src/onnx/onnxruntimelibrary.h
    src/onnx/onnxruntimelibrary.cpp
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
set_target_properties(genretagger_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(genretagger_lib PRIVATE -Wall -Wextra)
endif()
target_include_directories(genretagger_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_include_directories(genretagger_lib SYSTEM PRIVATE ${ORT_DIR}/include)
target_link_libraries(
    genretagger_lib PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Network Qt6::Widgets
)

create_fooyin_plugin(
    genretagger
    JSON_IN src/genretagger.json.in
    DEPENDS genretagger_lib
    SOURCES src/genretaggerplugin.h
            src/genretaggerplugin.cpp
)
install(DIRECTORY ${ORT_RUNTIME_DIR} DESTINATION ${FOOYIN_PLUGIN_INSTALL_DIR})

# One file for fooyin's plugin installer, with ONNX Runtime inside.
add_custom_target(
    genretagger_bundle
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_BINARY_DIR}/bundle
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/bundle/linux-x64
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:genretagger>
            ${CMAKE_BINARY_DIR}/bundle/linux-x64/fyplugin_genretagger.so
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${ORT_RUNTIME_DIR} ${CMAKE_BINARY_DIR}/bundle/linux-x64/onnxruntime
    COMMAND ${CMAKE_COMMAND} -E chdir ${CMAKE_BINARY_DIR}/bundle ${CMAKE_COMMAND} -E tar cf
            ${CMAKE_BINARY_DIR}/genretagger.fyplugin --format=zip linux-x64
    DEPENDS genretagger
    COMMENT "Creating genretagger.fyplugin"
    VERBATIM
)

# Benchmark: prints the model scores of files decoded by ffmpeg.
add_executable(genretagger_bench EXCLUDE_FROM_ALL tools/genretagger_bench.cpp)
target_link_libraries(genretagger_bench PRIVATE genretagger_lib)

if(GENRETAGGER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
