include("${CMAKE_CURRENT_LIST_DIR}/command.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/linker-tests")
file(MAKE_DIRECTORY "${work}")
set(input_file "${work}/stdin.txt")
file(WRITE "${input_file}" "21\n")

set(app "${work}/app.vmo.json")
set(math "${work}/math.vmo.json")
set(linked "${work}/demo.vm.json")
check_command(assemble_app 0 "" "^$" "${VM}" assemble --module "${EXAMPLES}/app.vmasm" -o "${app}")
check_command(assemble_math 0 "" "^$" "${VM}" assemble --module "${EXAMPLES}/math.vmasm" -o "${math}")
check_command(link_two_modules 0 "" "^$" "${VM}" link --entry app.main "${app}" "${math}" -o "${linked}")
check_command(run_linked 0 "42\n" "^$" "${VM}" run "${linked}")
check_command(link_reversed 0 "" "^$" "${VM}" link --entry app.main "${math}" "${app}" -o "${linked}")
check_command(run_reversed 0 "42\n" "^$" "${VM}" run "${linked}")
check_command(unresolved_import 1 "" "error\\[link\\].*math\\.twice"
    "${VM}" link --entry app.main "${app}" -o "${linked}")

file(READ "${math}" math_json)
string(JSON duplicate_module SET "${math_json}" module "\"duplicate\"")
file(WRITE "${work}/duplicate.vmo.json" "${duplicate_module}")
check_command(duplicate_export 1 "" "error\\[link\\].*math\\.twice"
    "${VM}" link --entry app.main "${app}" "${math}" "${work}/duplicate.vmo.json" -o "${linked}")

file(READ "${app}" app_json)
string(JSON bad_import SET "${app_json}" imports 0 params 0 "\"bool\"")
file(WRITE "${work}/bad-signature.vmo.json" "${bad_import}")
check_command(wrong_signature 1 "" "error\\[link\\].*math\\.twice"
    "${VM}" link --entry app.main "${work}/bad-signature.vmo.json" "${math}" -o "${linked}")
check_command(missing_entry 1 "" "error\\[link\\].*missing\\.main"
    "${VM}" link --entry missing.main "${app}" "${math}" -o "${linked}")
check_command(output_preserved 0 "42\n" "^$" "${VM}" run "${linked}")
