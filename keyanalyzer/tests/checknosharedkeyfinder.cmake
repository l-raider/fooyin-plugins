# Fails when the plugin needs a shared libkeyfinder, which is not shipped with
# it: run with -DOBJDUMP=... -DPLUGIN=....
execute_process(COMMAND ${OBJDUMP} -p ${PLUGIN} OUTPUT_VARIABLE headers RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "objdump failed on ${PLUGIN}")
endif()
if(headers MATCHES "NEEDED +libkeyfinder")
    message(FATAL_ERROR "the plugin links libkeyfinder dynamically")
endif()
