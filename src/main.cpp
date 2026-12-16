#include "banditvm/assembly.hpp"
#include "banditvm/linker.hpp"
#include "banditvm/runtime.hpp"
#include "banditvm/verifier.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

enum class ProgramCommand { run, verify, disassemble };

int usage() {
    std::cerr << "usage: banditvm run [--trace] <program.bvm.json>\n"
                 "       banditvm verify <program.bvm.json>\n"
                 "       banditvm assemble [--module] <source.bvasm> -o <output>\n"
                 "       banditvm disassemble <program.bvm.json>\n"
                 "       banditvm link --entry <export> <module.bvo.json>... -o <program.bvm.json>\n";
    return 2;
}

bool is_path(std::string_view argument) {
    return !argument.empty() && !argument.starts_with('-');
}

int handle_program(ProgramCommand command, const char* path, bool trace = false) {
    banditvm::Program program;
    try {
        program = banditvm::load_program(path);
    } catch (const std::exception& error) {
        std::cerr << "error[load] " << error.what() << '\n';
        return 1;
    }
    if (command == ProgramCommand::disassemble) {
        try {
            banditvm::disassemble(program, std::cout);
        } catch (const std::exception& error) {
            std::cerr << "error[disassemble] " << path << ": " << error.what() << '\n';
            return 1;
        }
        return 0;
    }
    try {
        banditvm::verify(program);
    } catch (const std::exception& error) {
        std::cerr << "error[verify] " << path << ':' << error.what() << '\n';
        return 1;
    }
    if (command == ProgramCommand::verify) return 0;

    try {
        banditvm::run(program, std::cin, std::cout, trace ? &std::cerr : nullptr);
    } catch (const std::exception& error) {
        std::cerr << "error[runtime] " << path << ':' << error.what() << '\n';
        return 1;
    }
    return 0;
}

int handle_assembly(int argc, char** argv) {
    const bool module = argc == 6 && std::string_view(argv[2]) == "--module";
    const int source = module ? 3 : 2;
    if ((argc != 5 && !module) || !is_path(argv[source]) ||
        std::string_view(argv[source + 1]) != "-o" || !is_path(argv[source + 2])) {
        return usage();
    }
    try {
        banditvm::assemble(argv[source], argv[source + 2], module);
    } catch (const std::exception& error) {
        std::cerr << "error[assemble] " << error.what() << '\n';
        return 1;
    }
    return 0;
}

int handle_link(int argc, char** argv) {
    if (argc < 7 || std::string_view(argv[2]) != "--entry" || !is_path(argv[3]) ||
        std::string_view(argv[argc - 2]) != "-o" || !is_path(argv[argc - 1])) {
        return usage();
    }
    std::vector<std::filesystem::path> modules;
    for (int i = 4; i < argc - 2; ++i) {
        if (!is_path(argv[i])) return usage();
        modules.emplace_back(argv[i]);
    }
    const std::filesystem::path path = argv[argc - 1];
    try {
        std::ostringstream program;
        banditvm::link_modules(modules, argv[3], program);
        std::ofstream output(path);
        if (!output) throw std::runtime_error(path.string() + ": cannot open output");
        output << program.view();
        output.close();
        if (!output) throw std::runtime_error(path.string() + ": cannot write output");
    } catch (const std::exception& error) {
        std::cerr << "error[link] " << error.what() << '\n';
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string_view command = argv[1];
    if (command == "assemble") return handle_assembly(argc, argv);
    if (command == "link") return handle_link(argc, argv);
    if (command == "run" && argc == 4 && std::string_view(argv[2]) == "--trace" && is_path(argv[3])) {
        return handle_program(ProgramCommand::run, argv[3], true);
    }
    if (argc != 3 || !is_path(argv[2])) return usage();
    if (command == "run") return handle_program(ProgramCommand::run, argv[2]);
    if (command == "verify") return handle_program(ProgramCommand::verify, argv[2]);
    if (command == "disassemble") return handle_program(ProgramCommand::disassemble, argv[2]);
    return usage();
}
