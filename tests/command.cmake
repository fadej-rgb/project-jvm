function(check_command name expected_code expected_output diagnostic)
    execute_process(
        COMMAND ${ARGN}
        INPUT_FILE "${input_file}"
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors
        RESULT_VARIABLE code
        TIMEOUT 10
    )
    if(NOT code STREQUAL expected_code OR NOT output STREQUAL expected_output
       OR NOT errors MATCHES "${diagnostic}")
        message(FATAL_ERROR "${name}: exit=${code}, stdout=[${output}], stderr=[${errors}]")
    endif()
endfunction()
