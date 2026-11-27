find_package(GTest REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Test)
include(GoogleTest)

# fakebitrate_add_test(<name> <sources...>)
#   Builds a GoogleTest executable linked against the plugin library and
#   registers each TEST with CTest. Widgets run on the offscreen platform.
function(fakebitrate_add_test name)
    add_executable(${name} ${ARGN} testmain.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(
        ${name}
        PRIVATE
            FAKEBITRATE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
            FAKEBITRATE_TEST_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    )
    target_link_libraries(${name} PRIVATE fakebitrate_lib Qt6::Test GTest::gtest)
    gtest_discover_tests(
        ${name}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        DISCOVERY_TIMEOUT 30
    )
endfunction()

fakebitrate_add_test(test_cellprofile analysis/cellprofiletest.cpp)
fakebitrate_add_test(test_codecgrid analysis/codecgridtest.cpp)
fakebitrate_add_test(test_cutoffdetector analysis/cutoffdetectortest.cpp)
fakebitrate_add_test(test_encodertable analysis/encodertabletest.cpp)
fakebitrate_add_test(test_hiresdetector analysis/hiresdetectortest.cpp)
fakebitrate_add_test(test_spectrumaccumulator analysis/spectrumaccumulatortest.cpp)
fakebitrate_add_test(test_trackanalyzer analysis/trackanalyzertest.cpp)
fakebitrate_add_test(test_verdict analysis/verdicttest.cpp)
fakebitrate_add_test(test_lossprint lossprint/lossprinttest.cpp)
fakebitrate_add_test(test_settings fakebitratesettingstest.cpp)
fakebitrate_add_test(test_worker scan/workertest.cpp testdecoder.h)
fakebitrate_add_test(test_scanner scan/scannertest.cpp testdecoder.h)
fakebitrate_add_test(test_paletteaxes spectrogram/paletteaxestest.cpp)
fakebitrate_add_test(test_spectrogramdata spectrogram/spectrogramdatatest.cpp)
fakebitrate_add_test(test_spectrogramwidget spectrogram/spectrogramwidgettest.cpp testdecoder.h)
fakebitrate_add_test(test_verdicttext ui/verdicttexttest.cpp)
fakebitrate_add_test(test_results ui/resultstest.cpp testdecoder.h)

if(FAKEBITRATE_COVERAGE)
    find_program(GCOVR gcovr REQUIRED)
    add_custom_target(
        coverage
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
        COMMAND
            ${GCOVR} --root ${PROJECT_SOURCE_DIR} --filter ${PROJECT_SOURCE_DIR}/src/ --exclude-throw-branches --gcov-ignore-parse-errors=negative_hits.warn --gcov-ignore-parse-errors=suspicious_hits.warn_once_per_file
            --exclude-unreachable-branches --print-summary --txt ${CMAKE_BINARY_DIR}/coverage.txt --html-details
            ${CMAKE_BINARY_DIR}/coverage/index.html ${CMAKE_BINARY_DIR}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Running tests and collecting coverage"
    )
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/coverage)
endif()
