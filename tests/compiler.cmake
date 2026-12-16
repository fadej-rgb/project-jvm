include("${CMAKE_CURRENT_LIST_DIR}/command.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/compiler-tests")
file(MAKE_DIRECTORY "${work}")
set(input_file "${work}/stdin.txt")
file(WRITE "${input_file}" "5\n")
set(program "${work}/compiled.bvm.json")

check_command(compile_sum 0 "" "^$" "${PYTHON}" "${COMPILER}" "${EXAMPLES}/sum.bandit" -o "${program}")
check_command(verify_sum 0 "" "^$" "${VM}" verify "${program}")
check_command(run_sum 0 "15\n" "^$" "${VM}" run "${program}")
file(WRITE "${input_file}" "-1\n")
check_command(run_sum_negative 0 "0\n" "^$" "${VM}" run "${program}")

set(source "${work}/branches.bandit")
file(WRITE "${source}" [=[
fn choose(n: i64, flag: bool) -> i64 {
    if (flag) {
        let n: i64 = 2 + 3 * 4;
        return n;
    } else {
        return n / 2;
    }
}
main {
    let n: i64 = read();
    print(choose(n, n < 5));
    print(n);
}
]=])
check_command(compile_branches 0 "" "^$" "${PYTHON}" "${COMPILER}" "${source}" -o "${program}")
file(WRITE "${input_file}" "3\n")
check_command(run_if 0 "14\n3\n" "^$" "${VM}" run "${program}")
file(WRITE "${input_file}" "10\n")
check_command(run_else 0 "5\n10\n" "^$" "${VM}" run "${program}")

file(WRITE "${source}" [=[
main {
    print(false && (read() > 0));
    print(true || (read() > 0));
    print(read() > read());
    print(read() <= read());
    print(-9223372036854775808);
}
]=])
file(WRITE "${input_file}" "9 1 2 8\n")
check_command(compile_expressions 0 "" "^$" "${PYTHON}" "${COMPILER}" "${source}" -o "${program}")
check_command(run_expressions 0 "false\ntrue\ntrue\ntrue\n-9223372036854775808\n" "^$"
    "${VM}" run "${program}")

set(bad_source "${work}/bad.bandit")
function(check_source_error name text)
    file(WRITE "${bad_source}" "${text}")
    check_command("${name}" 1 "" "bad\\.bandit:[0-9]+:[0-9]+:"
        "${PYTHON}" "${COMPILER}" "${bad_source}" -o "${program}")
endfunction()
check_source_error(syntax "main { print(3) }")
check_source_error(unknown_name "main { print(unknown); }")
check_source_error(type_mismatch "main { let x: bool = 3; }")
check_source_error(missing_return "fn partial(x: bool) -> i64 { if (x) { return 1; } } main {}")
check_command(output_preserved 0 "false\ntrue\ntrue\ntrue\n-9223372036854775808\n" "^$"
    "${VM}" run "${program}")
