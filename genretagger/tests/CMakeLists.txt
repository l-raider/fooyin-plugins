find_package(GTest REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Test)
include(GoogleTest)

# The tests find ONNX Runtime like the plugin does: next to their own file.
configure_file(${ORT_RUNTIME_DIR}/libonnxruntime.so ${CMAKE_CURRENT_BINARY_DIR}/onnxruntime/libonnxruntime.so COPYONLY)

# genretagger_add_test(<name> <sources...>)
#   Builds a GoogleTest executable linked against the plugin library and
#   registers each TEST with CTest. Widgets run on the offscreen platform.
function(genretagger_add_test name)
    add_executable(${name} ${ARGN} testmain.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(
        ${name} PRIVATE GENRETAGGER_TEST_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
                        GENRETAGGER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(${name} PRIVATE genretagger_lib Qt6::Test GTest::gtest)
    gtest_discover_tests(
        ${name}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        DISCOVERY_TIMEOUT 30
    )
endfunction()

genretagger_add_test(test_onnxmodel onnxmodeltest.cpp)
genretagger_add_test(test_audioinput audioinputtest.cpp)
genretagger_add_test(test_genres genrestest.cpp)
genretagger_add_test(test_fieldchange fieldchangetest.cpp)
genretagger_add_test(test_modelstore modelstoretest.cpp)
genretagger_add_test(test_settings settingstest.cpp)
genretagger_add_test(test_worker workertest.cpp testaudio.h testdecoder.h)
genretagger_add_test(test_genretagwriter genretagwritertest.cpp)
genretagger_add_test(test_resultsmodel resultsmodeltest.cpp)
genretagger_add_test(test_dialog dialogtest.cpp testaudio.h testdecoder.h)

# Writes real files with fooyin's tag writer. Fooyin does not install the
# header for it, so this needs the source tree next to this repository.
set(FOOYIN_SOURCE_DIR ${PROJECT_SOURCE_DIR}/../../fooyin)
find_package(PkgConfig)
if(PkgConfig_FOUND)
    pkg_check_modules(TAGLIB IMPORTED_TARGET taglib)
endif()
if(TARGET PkgConfig::TAGLIB AND EXISTS "${FOOYIN_SOURCE_DIR}/src/core/engine/input/taglibparser.h")
    genretagger_add_test(test_tagroundtrip tagroundtriptest.cpp)
    target_include_directories(test_tagroundtrip PRIVATE ${FOOYIN_SOURCE_DIR}/src)
    target_link_libraries(test_tagroundtrip PRIVATE PkgConfig::TAGLIB)
else()
    message(STATUS "Tag round trip test: not built (needs TagLib and fooyin's source in ../fooyin)")
endif()

# The plugin must load in fooyin's Flatpak runtime (glibc 2.32 or older), and
# without ONNX Runtime. Not under coverage: --coverage -O0 links symbols the
# release build avoids.
find_program(OBJDUMP_EXECUTABLE objdump)
if(OBJDUMP_EXECUTABLE AND NOT GENRETAGGER_COVERAGE)
    add_test(
        NAME Plugin.GlibcRequirementFitsTheFlatpak
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${OBJDUMP_EXECUTABLE} -DPLUGIN=$<TARGET_FILE:genretagger> -DMAX=2.32 -P
                ${CMAKE_CURRENT_SOURCE_DIR}/checkglibc.cmake
    )
    add_test(
        NAME Plugin.OnnxRuntimeGlibcRequirementFitsTheFlatpak
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${OBJDUMP_EXECUTABLE} -DPLUGIN=${ORT_RUNTIME_DIR}/libonnxruntime.so -DMAX=2.32 -P
                ${CMAKE_CURRENT_SOURCE_DIR}/checkglibc.cmake
    )
    add_test(
        NAME Plugin.DoesNotLinkOnnxRuntime
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${OBJDUMP_EXECUTABLE} -DPLUGIN=$<TARGET_FILE:genretagger> -P
                ${CMAKE_CURRENT_SOURCE_DIR}/checknoonnxlink.cmake
    )
endif()

if(GENRETAGGER_COVERAGE)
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
