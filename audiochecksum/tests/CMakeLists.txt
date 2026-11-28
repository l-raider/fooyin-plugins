find_package(GTest REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Test)
include(GoogleTest)

# audiochecksum_add_test(<name> <sources...>)
#   Builds a GoogleTest executable linked against the plugin library and
#   registers each TEST with CTest. Widgets run on the offscreen platform.
function(audiochecksum_add_test name)
    add_executable(${name} ${ARGN} testmain.cpp)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(${name} PRIVATE AUDIOCHECKSUM_TEST_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(${name} PRIVATE audiochecksum_lib Qt6::Test GTest::gtest)
    gtest_discover_tests(
        ${name}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        DISCOVERY_TIMEOUT 30
    )
endfunction()

audiochecksum_add_test(test_resultsmodel resultsmodeltest.cpp)
audiochecksum_add_test(test_dialog dialogtest.cpp)
audiochecksum_add_test(test_settingsdialog settingsdialogtest.cpp)
audiochecksum_add_test(test_worker workertest.cpp testsupport.h)
