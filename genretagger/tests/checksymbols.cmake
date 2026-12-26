# Fails when the plugin needs ONNX Runtime as a separate file, or exports its
# symbols or those of its libraries, which could then mix with another copy in
# fooyin: run with -DOBJDUMP=... -DPLUGIN=....
execute_process(COMMAND ${OBJDUMP} -p ${PLUGIN} OUTPUT_VARIABLE headers RESULT_VARIABLE result)
execute_process(COMMAND ${OBJDUMP} -T ${PLUGIN} OUTPUT_VARIABLE symbols RESULT_VARIABLE symbols_result)
if(NOT result EQUAL 0 OR NOT symbols_result EQUAL 0)
    message(FATAL_ERROR "objdump failed on ${PLUGIN}")
endif()
if(headers MATCHES "NEEDED +lib(onnx|proto|absl)[^\n]*")
    message(FATAL_ERROR "the plugin needs ${CMAKE_MATCH_0}")
endif()
string(REGEX MATCH "[^\n]*(OrtGetApiBase|onnxruntime|8protobuf|4absl)[^\n]*" exported "${symbols}")
if(exported)
    message(FATAL_ERROR "the plugin exports or imports ${exported}")
endif()
