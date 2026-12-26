# ONNX Runtime (MIT) as static libraries, for the target onnxruntime_static.
#
# There is no official static build, so this compiles the source: once per
# compiler, into <repository>/build-onnxruntime, which all build directories
# share and --clean leaves alone. That takes about 15 minutes with 8 threads and needs
# Python 3.10 or newer. An interrupted build continues where it stopped.
#
# Sets ORT_DIR, with include/, lib/, LICENSE and ThirdPartyNotices.txt.

set(ORT_VERSION 1.32.0)
set(ORT_SHA256 8bb6dde72d89509b8c014a440bf113505d86af99e8f143da3de1a3feb8132561)
# Increase after changing the options below.
set(ORT_BUILD_REVISION 1)

set(ORT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../build-onnxruntime)
get_filename_component(ORT_ROOT ${ORT_ROOT} ABSOLUTE)
set(ORT_KEY ${ORT_VERSION}-${ORT_BUILD_REVISION}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION})
set(ORT_DIR ${ORT_ROOT}/${ORT_KEY})

function(genretagger_build_onnxruntime)
    set(source ${ORT_ROOT}/onnxruntime-${ORT_VERSION})
    set(build ${ORT_ROOT}/build-${ORT_KEY})
    set(archive ${ORT_ROOT}/onnxruntime-${ORT_VERSION}.tar.gz)

    # One build at a time; a second one then finds the result of the first.
    file(MAKE_DIRECTORY ${ORT_ROOT})
    file(LOCK ${ORT_ROOT}/lock GUARD FUNCTION)
    if(EXISTS "${ORT_DIR}")
        return()
    endif()

    if(NOT EXISTS "${source}")
        message(STATUS "Downloading the source of ONNX Runtime ${ORT_VERSION} (282 MB)")
        file(
            DOWNLOAD https://github.com/microsoft/onnxruntime/archive/refs/tags/v${ORT_VERSION}.tar.gz ${archive}
            EXPECTED_HASH SHA256=${ORT_SHA256}
            TLS_VERIFY ON
        )
        file(REMOVE_RECURSE ${ORT_ROOT}/unpack)
        file(ARCHIVE_EXTRACT INPUT ${archive} DESTINATION ${ORT_ROOT}/unpack)
        file(RENAME ${ORT_ROOT}/unpack/onnxruntime-${ORT_VERSION} ${source})
        file(REMOVE_RECURSE ${ORT_ROOT}/unpack)
        file(REMOVE ${archive})
    endif()

    # Some files take over 1 GB of memory to compile.
    cmake_host_system_information(RESULT jobs QUERY NUMBER_OF_LOGICAL_CORES)
    cmake_host_system_information(RESULT memory QUERY AVAILABLE_PHYSICAL_MEMORY)
    math(EXPR memory_jobs "${memory} / 1200")
    if(memory_jobs LESS jobs)
        set(jobs ${memory_jobs})
    endif()
    if(jobs LESS 1)
        set(jobs 1)
    endif()

    message(STATUS "Building ONNX Runtime ${ORT_VERSION} with ${jobs} jobs; this is needed only once")
    set(flags "-ffunction-sections -fdata-sections -fno-math-errno")
    execute_process(
        COMMAND
            ${CMAKE_COMMAND} -S ${source}/cmake -B ${build} -G Ninja -Wno-dev -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
            -DCMAKE_C_FLAGS=${flags} -DCMAKE_CXX_FLAGS=${flags} -DCMAKE_POSITION_INDEPENDENT_CODE=ON
            # Warnings of newer compilers must not stop the build.
            --compile-no-warning-as-error
            # Its own copies of protobuf, Abseil etc., not the system's shared ones.
            -DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=NEVER
            -Donnxruntime_BUILD_SHARED_LIB=OFF -Donnxruntime_BUILD_UNIT_TESTS=OFF
            # Decision trees and text generation, which no model here uses.
            -Donnxruntime_DISABLE_ML_OPS=ON -Donnxruntime_DISABLE_GENERATION_OPS=ON
        RESULT_VARIABLE result
    )
    if(result EQUAL 0)
        # "all" leaves out re2, which only a link of ONNX Runtime asks for.
        execute_process(
            COMMAND ${CMAKE_COMMAND} --build ${build} --parallel ${jobs} --target all re2 RESULT_VARIABLE result
        )
    endif()
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Could not build ONNX Runtime; run this again to continue the build in ${build}")
    endif()

    # Complete, or not there at all.
    set(staging ${ORT_ROOT}/staging)
    file(REMOVE_RECURSE ${staging})
    file(GLOB_RECURSE libraries ${build}/*.a)
    file(COPY ${libraries} DESTINATION ${staging}/lib)
    file(GLOB headers ${source}/include/onnxruntime/core/session/*.h ${source}/include/onnxruntime/core/session/*.inc)
    file(COPY ${headers} DESTINATION ${staging}/include)
    file(COPY ${source}/LICENSE ${source}/ThirdPartyNotices.txt DESTINATION ${staging})
    file(RENAME ${staging} ${ORT_DIR})
    file(REMOVE_RECURSE ${build})
endfunction()

if(NOT EXISTS "${ORT_DIR}")
    genretagger_build_onnxruntime()
endif()

find_package(Threads REQUIRED)
file(GLOB ORT_LIBRARIES ${ORT_DIR}/lib/*.a)
add_library(onnxruntime_static INTERFACE)
target_include_directories(onnxruntime_static SYSTEM INTERFACE ${ORT_DIR}/include)
# A group, because the libraries refer to each other. Its symbols stay inside
# the plugin: fooyin or another plugin may bring its own protobuf. Its assembly
# files do not say that they need no executable stack, which glibc refuses to
# load. Not target_link_options(): these would not get past genretagger_lib.
target_link_libraries(
    onnxruntime_static INTERFACE -Wl,--exclude-libs,ALL -Wl,--gc-sections -Wl,-z,noexecstack -Wl,--start-group
                                 ${ORT_LIBRARIES} -Wl,--end-group Threads::Threads ${CMAKE_DL_LIBS}
)
