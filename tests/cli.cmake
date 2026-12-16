function(check_run name program input expected_output expected_code diagnostic)
    set(input_file "${CMAKE_CURRENT_BINARY_DIR}/${name}.stdin")
    file(WRITE "${input_file}" "${input}\n")
    execute_process(
        COMMAND "${VM}" run ${ARGN} "${program}"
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

check_run(sum "${EXAMPLES}/sum.bvm.json" 5 "15\n" 0 "^$")
check_run(sum_negative "${EXAMPLES}/sum.bvm.json" -1 "0\n" 0 "^$")
check_run(branch_true "${EXAMPLES}/branch.bvm.json" 1 "true\n" 0 "^$")
check_run(branch_false "${EXAMPLES}/branch.bvm.json" 0 "false\n" 0 "^$")
check_run(factorial "${EXAMPLES}/factorial.bvm.json" 5 "120\n" 0 "^$")
check_run(trace "${EXAMPLES}/factorial.bvm.json" 5 "120\n" 0 "factorial:0 LOAD" --trace)
check_run(bad_input "${EXAMPLES}/sum.bvm.json" abc "" 1 "invalid integer input")
check_run(input_exhausted "${EXAMPLES}/sum.bvm.json" "" "" 1 "expected input token")
check_run(input_range "${EXAMPLES}/sum.bvm.json" 9223372036854775808 "" 1 "input integer out of range")
check_run(overflow "${EXAMPLES}/factorial.bvm.json" 21 "" 1 "integer overflow")
check_run(loop_trace "${EXAMPLES}/sum.bvm.json" 5 "15\n" 0 "main:16 JMP" --trace)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/invalid-json.bvm.json" "{")
check_run(invalid_json "${CMAKE_CURRENT_BINARY_DIR}/invalid-json.bvm.json" "" "" 1 "error\\[load\\]")

function(check_program name instructions category diagnostic)
    set(program "${CMAKE_CURRENT_BINARY_DIR}/${name}.bvm.json")
    file(WRITE "${program}" "{\"version\":1,\"entry\":0,\"functions\":[{\"name\":\"main\",\"params\":[],\"result\":\"void\",\"locals\":[],\"code\":[${instructions}]}]}")
    check_run("${name}" "${program}" "" "" 1 "error\\[${category}\\].*${diagnostic}")
endfunction()

check_program(unknown_opcode [=[["NOPE"]]=] load "unknown instruction")
check_program(missing_operand [=[["PUSH_I64"]]=] load "wrong number of operands")
check_program(underflow [=[["PRINT"],["HALT"]]=] verify "operand stack underflow")
check_program(zero_division [=[["PUSH_I64",1],["PUSH_I64",0],["DIV"],["PRINT"],["HALT"]]=] runtime "division by zero")
check_program(division_overflow [=[["PUSH_I64",-9223372036854775808],["PUSH_I64",-1],["DIV"],["PRINT"],["HALT"]]=] runtime "division overflow")
check_program(add_overflow [=[["PUSH_I64",9223372036854775807],["PUSH_I64",1],["ADD"],["PRINT"],["HALT"]]=] runtime "integer overflow")
check_program(sub_overflow [=[["PUSH_I64",-9223372036854775808],["PUSH_I64",1],["SUB"],["PRINT"],["HALT"]]=] runtime "integer overflow")

execute_process(COMMAND "${VM}" run --trace OUTPUT_VARIABLE output ERROR_VARIABLE errors
    RESULT_VARIABLE code TIMEOUT 5)
if(NOT code STREQUAL "2" OR NOT output STREQUAL "" OR NOT errors MATCHES "^usage:")
    message(FATAL_ERROR "usage: exit=${code}, stdout=[${output}], stderr=[${errors}]")
endif()
