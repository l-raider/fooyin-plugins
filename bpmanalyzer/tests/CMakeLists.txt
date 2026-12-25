find_package(GTest REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Test)
include(GoogleTest)

# bpmanalyzer_add_test(<name> <sources...>)
#   Builds a GoogleTest executable linked against the plugin library and
#   registers each TEST with CTest. Widgets run on the offscreen platform.
function(bpmanalyzer_add_test name)
    add_executable(${name} ${ARGN} testmain.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(
        ${name} PRIVATE BPMANALYZER_TEST_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
                        BPMANALYZER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(${name} PRIVATE bpmanalyzer_lib Qt6::Test GTest::gtest)
    gtest_discover_tests(
        ${name}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        DISCOVERY_TIMEOUT 30
    )
endfunction()

bpmanalyzer_add_test(test_resultsmodel resultsmodeltest.cpp)
bpmanalyzer_add_test(test_dialog dialogtest.cpp testdecoder.h signalgen.h)
bpmanalyzer_add_test(test_metadatawriter metadatawritertest.cpp)
bpmanalyzer_add_test(test_worker workertest.cpp testdecoder.h signalgen.h)
bpmanalyzer_add_test(test_detectors detectortest.cpp signalgen.h)
bpmanalyzer_add_test(test_queenmary queenmarytest.cpp signalgen.h)
bpmanalyzer_add_test(test_beatthis_frontend beatthisfrontendtest.cpp synth.h btfixture.h)
bpmanalyzer_add_test(test_beatthis_model beatthismodeltest.cpp synth.h btfixture.h)
bpmanalyzer_add_test(test_beatthis_detector beatthisdetectortest.cpp synth.h btfixture.h signalgen.h)
bpmanalyzer_add_test(test_worker_detectors workerdetectortest.cpp testdecoder.h signalgen.h synth.h)
bpmanalyzer_add_test(test_settings settingstest.cpp testdecoder.h signalgen.h synth.h)

bpmanalyzer_add_test(test_benchdecode benchdecodetest.cpp ../tools/benchdecode.h)
target_include_directories(test_benchdecode PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../tools)

# The plugin must load in fooyin's Flatpak runtime (glibc 2.32 or older).
# Not under coverage: --coverage -O0 links symbols the release build avoids.
find_program(OBJDUMP_EXECUTABLE objdump)
if(OBJDUMP_EXECUTABLE AND NOT BPMANALYZER_COVERAGE)
    add_test(
        NAME Plugin.GlibcRequirementFitsTheFlatpak
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${OBJDUMP_EXECUTABLE} -DPLUGIN=$<TARGET_FILE:bpmanalyzer> -DMAX=2.32 -P
                ${CMAKE_CURRENT_SOURCE_DIR}/checkglibc.cmake
    )
endif()

if(BPMANALYZER_COVERAGE)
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
