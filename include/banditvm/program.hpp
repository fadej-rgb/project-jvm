#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace banditvm {

enum class Type { i64, boolean, void_ };
using Value = std::variant<std::int64_t, bool>;

enum class Opcode {
    push_i64, push_bool, load, store, add, sub, mul, div, eq, lt,
    jmp, jmp_if_false, read_i64, print, halt, call, ret
};

enum class OperandKind { none, i64, boolean, local, address, function };

struct InstructionSpec {
    Opcode opcode;
    std::string_view name;
    OperandKind operand;
};

inline constexpr std::array instruction_set{
    InstructionSpec{Opcode::push_i64, "PUSH_I64", OperandKind::i64},
    InstructionSpec{Opcode::push_bool, "PUSH_BOOL", OperandKind::boolean},
    InstructionSpec{Opcode::load, "LOAD", OperandKind::local},
    InstructionSpec{Opcode::store, "STORE", OperandKind::local},
    InstructionSpec{Opcode::add, "ADD", OperandKind::none},
    InstructionSpec{Opcode::sub, "SUB", OperandKind::none},
    InstructionSpec{Opcode::mul, "MUL", OperandKind::none},
    InstructionSpec{Opcode::div, "DIV", OperandKind::none},
    InstructionSpec{Opcode::eq, "EQ", OperandKind::none},
    InstructionSpec{Opcode::lt, "LT", OperandKind::none},
    InstructionSpec{Opcode::jmp, "JMP", OperandKind::address},
    InstructionSpec{Opcode::jmp_if_false, "JMP_IF_FALSE", OperandKind::address},
    InstructionSpec{Opcode::read_i64, "READ_I64", OperandKind::none},
    InstructionSpec{Opcode::print, "PRINT", OperandKind::none},
    InstructionSpec{Opcode::halt, "HALT", OperandKind::none},
    InstructionSpec{Opcode::call, "CALL", OperandKind::function},
    InstructionSpec{Opcode::ret, "RET", OperandKind::none},
};

struct Instruction {
    Opcode opcode;
    std::variant<std::monostate, std::int64_t, bool, std::size_t> operand;
};

struct SourcePosition {
    std::int64_t line;
    std::int64_t column;
};

struct LocalName {
    std::string name;
    std::size_t start;
    std::size_t end;
};

struct DebugInfo {
    std::string source;
    std::vector<SourcePosition> positions;
    std::vector<std::optional<LocalName>> names;
};

struct Function {
    std::string name;
    std::vector<Type> params;
    Type result;
    std::vector<Type> locals;
    std::vector<Instruction> code;
    std::optional<DebugInfo> debug;
};

struct Program {
    std::size_t entry;
    std::vector<Function> functions;
};

Program load_program(const std::filesystem::path& path);
Program load_program(std::istream& input, std::string_view source);
std::string source_suffix(const Function& function, std::size_t pc);

}  // namespace banditvm
