# Fails when the plugin links ONNX Runtime, which would keep it from loading at
# all when that library is missing: run with -DOBJDUMP=... -DPLUGIN=....
execute_process(COMMAND ${OBJDUMP} -p ${PLUGIN} OUTPUT_VARIABLE headers RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "objdump failed on ${PLUGIN}")
endif()
if(headers MATCHES "NEEDED +libonnxruntime")
    message(FATAL_ERROR "the plugin links ONNX Runtime")
endif()
