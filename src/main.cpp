#include "mephi_vm/runtime.hpp"
#include "mephi_vm/verifier.hpp"

#include <iostream>

int main(int argc, char** argv) {
    const std::string_view command = argc > 1 ? argv[1] : "";
    const bool trace = command == "run" && argc == 4 && std::string_view(argv[2]) == "--trace";
    const bool verify_only = command == "verify" && argc == 3;
    const bool run_command = command == "run" && (argc == 3 || trace);
    if ((!verify_only && !run_command) || std::string_view(argv[argc - 1]).starts_with("--")) {
        std::cerr << "usage: vm verify <program.vm.json>\n"
                     "       vm run [--trace] <program.vm.json>\n";
        return 2;
    }
    const auto* path = argv[argc - 1];
    mephi_vm::Program program;
    try {
        program = mephi_vm::load_program(path);
    } catch (const std::exception& error) {
        std::cerr << "error[load] " << error.what() << '\n';
        return 1;
    }
    try {
        mephi_vm::verify(program);
    } catch (const std::exception& error) {
        std::cerr << "error[verify] " << path << ':' << error.what() << '\n';
        return 1;
    }
    if (verify_only) return 0;

    try {
        mephi_vm::run(program, std::cin, std::cout, trace ? &std::cerr : nullptr);
    } catch (const std::exception& error) {
        std::cerr << "error[runtime] " << path << ':' << error.what() << '\n';
        return 1;
    }
}
