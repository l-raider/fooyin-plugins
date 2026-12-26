find_package(GTest REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Test)
include(GoogleTest)

# keyanalyzer_add_test(<name> <sources...>)
#   Builds a GoogleTest executable linked against the plugin library and
#   registers each TEST with CTest. Widgets run on the offscreen platform.
function(keyanalyzer_add_test name)
    add_executable(${name} ${ARGN} testmain.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(
        ${name} PRIVATE KEYANALYZER_TEST_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
                        KEYANALYZER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(${name} PRIVATE keyanalyzer_lib Qt6::Test GTest::gtest)
    gtest_discover_tests(
        ${name}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        DISCOVERY_TIMEOUT 30
    )
endfunction()

keyanalyzer_add_test(test_musicalkey musicalkeytest.cpp)
keyanalyzer_add_test(test_keyfindersetup keyfindersetuptest.cpp)
keyanalyzer_add_test(test_detectors detectortest.cpp signalgen.h)
keyanalyzer_add_test(test_keytags keytagstest.cpp)
keyanalyzer_add_test(test_worker workertest.cpp testdecoder.h signalgen.h)
keyanalyzer_add_test(test_resultsmodel resultsmodeltest.cpp)
keyanalyzer_add_test(test_settings settingstest.cpp)
keyanalyzer_add_test(test_dialog dialogtest.cpp testdecoder.h signalgen.h)

# Writes real files with fooyin's tag writer. Fooyin does not install the
# header for it, so this needs the source tree next to this repository.
set(FOOYIN_SOURCE_DIR ${PROJECT_SOURCE_DIR}/../../fooyin)
find_package(PkgConfig)
if(PkgConfig_FOUND)
    pkg_check_modules(TAGLIB IMPORTED_TARGET taglib)
endif()
if(TARGET PkgConfig::TAGLIB AND EXISTS "${FOOYIN_SOURCE_DIR}/src/core/engine/input/taglibparser.h")
    keyanalyzer_add_test(test_tagroundtrip tagroundtriptest.cpp)
    target_include_directories(test_tagroundtrip PRIVATE ${FOOYIN_SOURCE_DIR}/src)
    target_link_libraries(test_tagroundtrip PRIVATE PkgConfig::TAGLIB)
else()
    message(STATUS "Tag round trip test: not built (needs TagLib and fooyin's source in ../fooyin)")
endif()

# The plugin must load in fooyin's Flatpak runtime (glibc 2.32 or older).
# Not under coverage: --coverage -O0 links symbols the release build avoids.
find_program(OBJDUMP_EXECUTABLE objdump)
if(OBJDUMP_EXECUTABLE AND NOT KEYANALYZER_COVERAGE)
    add_test(
        NAME Plugin.GlibcRequirementFitsTheFlatpak
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${OBJDUMP_EXECUTABLE} -DPLUGIN=$<TARGET_FILE:keyanalyzer> -DMAX=2.32 -P
                ${CMAKE_CURRENT_SOURCE_DIR}/checkglibc.cmake
    )
    add_test(
        NAME Plugin.LinksKeyFinderStatically
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${OBJDUMP_EXECUTABLE} -DPLUGIN=$<TARGET_FILE:keyanalyzer> -P
                ${CMAKE_CURRENT_SOURCE_DIR}/checknosharedkeyfinder.cmake
    )
endif()

if(KEYANALYZER_COVERAGE)
    find_program(GCOVR gcovr REQUIRED)
    add_custom_target(
        coverage
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -j8
        COMMAND
            ${GCOVR} --root ${PROJECT_SOURCE_DIR} --filter ${PROJECT_SOURCE_DIR}/src/ --exclude-throw-branches --gcov-ignore-parse-errors=negative_hits.warn --gcov-ignore-parse-errors=suspicious_hits.warn_once_per_file
            --exclude-unreachable-branches --print-summary --txt ${CMAKE_BINARY_DIR}/coverage.txt --html-details
            ${CMAKE_BINARY_DIR}/coverage/index.html ${CMAKE_BINARY_DIR}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Running tests and collecting coverage"
    )
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/coverage)
endif()
