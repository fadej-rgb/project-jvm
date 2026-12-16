include("${CMAKE_CURRENT_LIST_DIR}/command.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/assembly-tests")
file(MAKE_DIRECTORY "${work}")
set(input_file "${work}/stdin.txt")
file(WRITE "${input_file}" "5\n")

set(program "${work}/branch.bvm.json")
check_command(assemble 0 "" "^$" "${VM}" assemble "${EXAMPLES}/branch.bvasm" -o "${program}")
check_command(run_branch 0 "true\n" "^$" "${VM}" run "${program}")
file(WRITE "${input_file}" "0\n")
check_command(run_other_branch 0 "false\n" "^$" "${VM}" run "${program}")

function(check_roundtrip name source expected_output)
    set(disassembled "${work}/${name}.bvasm")
    execute_process(
        COMMAND "${VM}" disassemble "${source}"
        OUTPUT_FILE "${disassembled}"
        ERROR_VARIABLE errors
        RESULT_VARIABLE code
        TIMEOUT 10
    )
    if(NOT code STREQUAL "0" OR NOT errors STREQUAL "")
        message(FATAL_ERROR "${name}: disassemble exit=${code}, stderr=[${errors}]")
    endif()
    set(roundtrip "${work}/${name}.bvm.json")
    check_command("${name} reassemble" 0 "" "^$" "${VM}" assemble "${disassembled}" -o "${roundtrip}")
    check_command("${name} run" 0 "${expected_output}" "^$" "${VM}" run "${roundtrip}")
    file(READ "${source}" original)
    file(READ "${roundtrip}" assembled)
    foreach(field IN ITEMS version entry functions)
        string(JSON expected GET "${original}" "${field}")
        string(JSON actual GET "${assembled}" "${field}")
        if(NOT expected STREQUAL actual)
            message(FATAL_ERROR "${name}: roundtrip changed ${field}")
        endif()
    endforeach()
endfunction()

file(WRITE "${input_file}" "5\n")
check_roundtrip(sum "${EXAMPLES}/sum.bvm.json" "15\n")

file(WRITE "${work}/quoted-source.bvm.json" [=[
{"version":1,"entry":1,"functions":[
    {"name":"имя;\"кавычки\"","params":[],"result":"i64","locals":[],
     "code":[["PUSH_I64",-9223372036854775808],["RET"]]},
    {"name":"main space","params":[],"result":"void","locals":[],
     "code":[["CALL",0],["PRINT"],["HALT"]]}
]}
]=])
check_roundtrip(quoted "${work}/quoted-source.bvm.json" "-9223372036854775808\n")

set(bad_source "${work}/bad.bvasm")
file(WRITE "${bad_source}" ".entry main\n.func main\n.result void\nJMP missing\n.end\n")
check_command(undefined_label 1 "" "error\\[assemble\\].*missing"
    "${VM}" assemble "${bad_source}" -o "${work}/bad.bvm.json")
file(WRITE "${bad_source}" ".entry main\n.func main\n.result void\nagain:\nagain:\nHALT\n.end\n")
check_command(duplicate_label 1 "" "error\\[assemble\\].*again"
    "${VM}" assemble "${bad_source}" -o "${work}/bad.bvm.json")
