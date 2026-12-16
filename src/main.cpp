#include "banditvm/assembly.hpp"
#include "banditvm/linker.hpp"
#include "banditvm/runtime.hpp"
#include "banditvm/verifier.hpp"
#include "debugger.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

enum class ProgramCommand { run, verify, disassemble, debug };

int usage(bool help = false) {
    auto& out = help ? std::cout : std::cerr;
    if (help) out << "BanditVM | stack machine and bytecode tools\n\n";
    out << "usage: banditvm run [--trace] <program.bvm.json>\n"
                 "       banditvm debug [--input <file>] <program.bvm.json>\n"
                 "       banditvm verify <program.bvm.json>\n"
                 "       banditvm assemble [--module] <source.bvasm> -o <output>\n"
                 "       banditvm disassemble <program.bvm.json>\n"
                 "       banditvm link --entry <export> <module.bvo.json>... -o <program.bvm.json>\n";
    if (help) out << "\nIn debug mode stdin is for commands. Guest input defaults to EOF.\n"
                     "Compile with -g for Bandit source lines and variable names.\n";
    return help ? 0 : 2;
}

bool is_path(std::string_view argument) {
    return !argument.empty() && !argument.starts_with('-');
}

int handle_program(ProgramCommand command, const char* path, bool trace = false,
                   const char* input_path = nullptr) {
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

    if (command == ProgramCommand::debug) {
        std::ifstream input;
        if (input_path) {
            input.open(input_path);
            if (!input) {
                std::cerr << "error[debug] " << input_path << ": cannot open guest input\n";
                return 1;
            }
        }
        return banditvm::debug(program, path, input, std::cout, std::cin, std::cerr);
    }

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
    if (argc == 2 && (command == "--help" || command == "help")) return usage(true);
    if (command == "debug") {
        if (argc == 3 && is_path(argv[2]))
            return handle_program(ProgramCommand::debug, argv[2]);
        if (argc == 5 && is_path(argv[4])) {
            if (std::string_view(argv[2]) == "--input" && is_path(argv[3]))
                return handle_program(ProgramCommand::debug, argv[4], false, argv[3]);
            if (std::string_view(argv[3]) == "--input" && is_path(argv[2]))
                return handle_program(ProgramCommand::debug, argv[2], false, argv[4]);
        }
        return usage();
    }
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
