cmake_minimum_required(VERSION 3.14)

project(
    audiochecksum
    VERSION 0.1.0
    DESCRIPTION "Audio checksum plugin for fooyin"
    HOMEPAGE_URL "https://github.com/l-raider/fooyin-plugins"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)

option(AUDIOCHECKSUM_BUILD_TESTS "Build the audiochecksum unit tests" ON)
option(AUDIOCHECKSUM_COVERAGE "Instrument audiochecksum code for coverage (gcov)" OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/PluginArch.cmake)

if(AUDIOCHECKSUM_COVERAGE)
    # Atomic counters: the scanner runs instrumented code on many threads.
    add_compile_options(--coverage -fprofile-update=atomic -O0 -g)
    add_link_options(--coverage)
endif()

find_package(Fooyin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Concurrent Widgets)

# Everything but the plugin entry point, as a static library so the tests can
# exercise the classes outside the plugin module.
add_library(
    audiochecksum_lib STATIC
    src/audiochecksumdefs.h
    src/audiochecksumresult.h
    src/audiochecksumcancellation.h
    src/flacstreaminfo.h
    src/flacstreaminfo.cpp
    src/audiochecksumworker.h
    src/audiochecksumworker.cpp
    src/audiochecksumscanner.h
    src/audiochecksumscanner.cpp
    src/audiochecksumstyle.h
    src/audiochecksumstyle.cpp
    src/audiochecksumresultsmodel.h
    src/audiochecksumresultsmodel.cpp
    src/audiochecksumcsv.h
    src/audiochecksumcsv.cpp
    src/audiochecksumresults.h
    src/audiochecksumresults.cpp
    src/audiochecksumplugin_settings.h
    src/audiochecksumplugin_settings.cpp
)
set_target_properties(audiochecksum_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(audiochecksum_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_link_libraries(audiochecksum_lib PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Widgets)

create_fooyin_plugin(
    audiochecksum
    JSON_IN src/audiochecksum.json.in
    DEPENDS audiochecksum_lib
    SOURCES src/audiochecksumplugin.h
            src/audiochecksumplugin.cpp
)

if(AUDIOCHECKSUM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
