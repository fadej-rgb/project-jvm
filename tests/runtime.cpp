#include "mephi_vm/program.hpp"
#include "mephi_vm/runtime.hpp"
#include "mephi_vm/verifier.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

// Keep a value on the caller's stack and in a local while the callee overwrites
// its first argument. SUB makes the order of the arguments observable.
void test_frames() {
    std::istringstream source(R"({
        "version": 1, "entry": 0, "functions": [
            {"name":"main", "params":[], "result":"void", "locals":["i64"], "code":[
                ["READ_I64"], ["STORE",0], ["PUSH_I64",100],
                ["LOAD",0], ["PUSH_I64",3], ["CALL",1],
                ["ADD"], ["PRINT"], ["LOAD",0], ["PRINT"], ["HALT"]
            ]},
            {"name":"difference", "params":["i64","i64"], "result":"i64", "locals":[], "code":[
                ["LOAD",0], ["LOAD",1], ["SUB"], ["STORE",0], ["LOAD",0], ["RET"]
            ]}
        ]
    })");
    const auto program = mephi_vm::load_program(source, "frames");
    mephi_vm::verify(program);
    std::istringstream input("  +10\n-2");
    std::ostringstream output, trace;
    mephi_vm::run(program, input, output, &trace);
    if (output.str() != "107\n10\n" ||
        trace.str().find("main:5 CALL [100, 10, 3]\ndifference:0 LOAD []\n") == std::string::npos ||
        trace.str().find("difference:5 RET [7]\nmain:6 ADD [100, 7]\n") == std::string::npos) {
        throw std::runtime_error("nested call corrupted the frame or trace:\n" + trace.str());
    }
    mephi_vm::run(program, input, output);
    if (output.str() != "107\n10\n95\n-2\n")
        throw std::runtime_error("unexpected output on reuse: " + output.str());
}

}  // namespace

int main() {
    try {
        test_frames();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
