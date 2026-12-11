function(check_vm name expected_code diagnostic)
    execute_process(
        COMMAND "${VM}" ${ARGN}
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors
        RESULT_VARIABLE code
        TIMEOUT 5
    )
    if(NOT code STREQUAL expected_code OR NOT output STREQUAL ""
       OR NOT errors MATCHES "${diagnostic}")
        message(FATAL_ERROR "${name}: exit=${code}, stdout=[${output}], stderr=[${errors}]")
    endif()
endfunction()

function(write_program name functions)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${name}.vm.json"
        "{\"version\":1,\"entry\":0,\"functions\":[${functions}]}\n")
endfunction()

function(check_rejected name location command)
    set(diagnostic "^error\\[verify\\] [^\r\n]*:${location}: [^\r\n]+[\r\n]*$")
    set(program "${CMAKE_CURRENT_BINARY_DIR}/${name}.vm.json")
    check_vm("${name} (${command})" 1 "${diagnostic}" "${command}" ${ARGN} "${program}")
endfunction()

check_vm(valid_loop 0 "^$" verify "${EXAMPLES}/sum.vm.json")
check_vm(valid_branches 0 "^$" verify "${EXAMPLES}/branch.vm.json")
check_vm(valid_calls 0 "^$" verify "${EXAMPLES}/factorial.vm.json")

write_program(incompatible_stacks [=[
    {"name":"main","params":[],"result":"void","locals":[],"code":[
        ["PUSH_BOOL",true], ["JMP_IF_FALSE",4], ["PUSH_BOOL",true], ["JMP",5],
        ["PUSH_I64",7], ["PRINT"], ["HALT"]
    ]}
]=])
check_rejected(incompatible_stacks "main:5" verify)

# The longer path reaches LOAD after the shorter path initializes the slot.
# The verifier must revisit LOAD once the incoming state loses that guarantee.
write_program(lost_initialization [=[
    {"name":"main","params":[],"result":"void","locals":["i64"],"code":[
        ["PUSH_I64",123], ["PRINT"], ["PUSH_BOOL",true], ["JMP_IF_FALSE",9],
        ["PUSH_I64",7], ["STORE",0], ["LOAD",0], ["PRINT"], ["HALT"],
        ["JMP",10], ["JMP",11], ["JMP",12], ["JMP",6]
    ]}
]=])
check_rejected(lost_initialization "main:6" verify)
check_rejected(lost_initialization "main:6" run --trace)

write_program(wrong_return [=[
    {"name":"main","params":[],"result":"void","locals":[],"code":[["HALT"]]},
    {"name":"helper","params":[],"result":"i64","locals":[],"code":[
        ["PUSH_BOOL",true], ["RET"]
    ]}
]=])
check_rejected(wrong_return "helper:1" verify)

write_program(wrong_arguments [=[
    {"name":"main","params":[],"result":"void","locals":[],"code":[
        ["PUSH_BOOL",true], ["PUSH_I64",7], ["CALL",1], ["PRINT"], ["HALT"]
    ]},
    {"name":"helper","params":["i64","bool"],"result":"i64","locals":[],"code":[
        ["LOAD",0], ["RET"]
    ]}
]=])
check_rejected(wrong_arguments "main:2" verify)

write_program(unreachable_underflow [=[
    {"name":"main","params":[],"result":"void","locals":[],"code":[["HALT"],["PRINT"]]}
]=])
check_vm(unreachable_underflow 0 "^$" verify
    "${CMAKE_CURRENT_BINARY_DIR}/unreachable_underflow.vm.json")
