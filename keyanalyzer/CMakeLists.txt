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

if(KEYANALYZER_COVERAGE)
    # Only the plugin's own code and tests; libkeyfinder (above) stays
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
    src/detectors/keyfindersetup.h
    src/detectors/keyfindersetup.cpp
)
set_target_properties(keyanalyzer_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(keyanalyzer_lib PRIVATE -Wall -Wextra)
endif()
target_include_directories(keyanalyzer_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_include_directories(keyanalyzer_lib SYSTEM PUBLIC ${KEYFINDER_DIR}/src)
target_link_libraries(
    keyanalyzer_lib
    PUBLIC Fooyin::Core Fooyin::Gui Qt6::Concurrent Qt6::Widgets keyfinder ${FFTW3_THREADS_LIBRARY}
)

create_fooyin_plugin(
    keyanalyzer
    JSON_IN src/keyanalyzer.json.in
    DEPENDS keyanalyzer_lib
    SOURCES src/keyanalyzerplugin.h
            src/keyanalyzerplugin.cpp
)

if(KEYANALYZER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
