#include "mephi_vm/runtime.hpp"

#include <iostream>

int main(int argc, char** argv) {
    const bool run_command = argc >= 2 && std::string_view(argv[1]) == "run";
    const bool trace = argc == 4 && std::string_view(argv[2]) == "--trace";
    if (!run_command || (argc != 3 && !trace) || std::string_view(argv[argc - 1]).starts_with("--")) {
        std::cerr << "usage: vm run [--trace] <program.vm.json>\n";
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
        mephi_vm::run(program, std::cin, std::cout, trace ? &std::cerr : nullptr);
    } catch (const std::exception& error) {
        std::cerr << "error[runtime] " << path << ':' << error.what() << '\n';
        return 1;
    }
}
