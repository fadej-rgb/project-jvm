#include "banditvm/program.hpp"
#include "json_input.hpp"

#include <algorithm>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <unordered_set>

namespace banditvm {
namespace {

using Json = nlohmann::json;

std::int64_t integer(const Json& value) {
    if (!value.is_number_integer() ||
        (value.is_number_unsigned() &&
         value.get<std::uint64_t>() > std::numeric_limits<std::int64_t>::max())) {
        throw std::runtime_error("expected an i64 integer");
    }
    return value.get<std::int64_t>();
}

std::size_t index(const Json& value, std::size_t limit) {
    const auto number = integer(value);
    if (number < 0 || static_cast<std::uint64_t>(number) >= limit) {
        throw std::runtime_error("index out of range");
    }
    return static_cast<std::size_t>(number);
}

Type type(const Json& value, bool allow_void) {
    if (value == "i64") return Type::i64;
    if (value == "bool") return Type::boolean;
    if (allow_void && value == "void") return Type::void_;
    throw std::runtime_error("invalid type");
}

const Json::array_t& array(const Json& value) {
    return value.get_ref<const Json::array_t&>();
}

std::vector<Type> types(const Json& value) {
    std::vector<Type> result;
    for (const auto& item : array(value)) {
        result.push_back(type(item, false));
    }
    return result;
}

Instruction decode_instruction(const Json& encoded, std::size_t slots,
                               std::size_t code_size, std::size_t function_count,
                               std::size_t entry) {
    const auto& fields = array(encoded);
    if (fields.empty() || !fields.front().is_string()) {
        throw std::runtime_error("expected an instruction name");
    }
    const auto& name = fields.front().get_ref<const std::string&>();
    const auto spec = std::ranges::find(instruction_set, name, &InstructionSpec::name);
    if (spec == instruction_set.end()) {
        throw std::runtime_error("unknown instruction " + name);
    }
    const auto arity = spec->operand == OperandKind::none ? 1u : 2u;
    if (fields.size() != arity) {
        throw std::runtime_error("wrong number of operands for " + name);
    }
    switch (spec->operand) {
        case OperandKind::none: return {spec->opcode, std::monostate{}};
        case OperandKind::i64: return {spec->opcode, integer(fields[1])};
        case OperandKind::boolean: return {spec->opcode, fields[1].get<bool>()};
        case OperandKind::local: return {spec->opcode, index(fields[1], slots)};
        case OperandKind::address: return {spec->opcode, index(fields[1], code_size)};
        case OperandKind::function: {
            const auto target = index(fields[1], function_count);
            if (target == entry) throw std::runtime_error("cannot call the entry function");
            return {spec->opcode, target};
        }
    }
    throw std::logic_error("invalid operand kind");
}

DebugInfo decode_debug(const Json& data, const Function& function) {
    DebugInfo info;
    info.source = data.at("source").get<std::string>();
    if (info.source.empty()) throw std::runtime_error("empty source name");
    const auto& positions = array(data.at("positions"));
    if (positions.size() != function.code.size())
        throw std::runtime_error("expected one source position per instruction");
    for (const auto& entry : positions) {
        const auto& pair = array(entry);
        if (pair.size() != 2) throw std::runtime_error("expected [line, column]");
        const auto line = integer(pair[0]);
        const auto column = integer(pair[1]);
        if (line < 1 || column < 1) throw std::runtime_error("invalid source position");
        info.positions.push_back({line, column});
    }
    info.names.resize(function.params.size() + function.locals.size());
    for (const auto& item : array(data.at("locals"))) {
        auto& slot = info.names[index(item.at("slot"), info.names.size())];
        if (slot) throw std::runtime_error("duplicate local slot");
        auto name = item.at("name").get<std::string>();
        const auto start = index(item.at("start"), positions.size());
        const auto end = index(item.at("end"), positions.size() + 1);
        if (name.empty() || start >= end) throw std::runtime_error("invalid local name or scope");
        slot = LocalName{std::move(name), start, end};
    }
    return info;
}

Program decode_program(const Json& document) {
    if (integer(document.at("version")) != 1) {
        throw std::runtime_error("unsupported program version");
    }
    const auto& functions = array(document.at("functions"));
    Program program{index(document.at("entry"), functions.size()), {}};
    std::unordered_set<std::string> names;
    for (std::size_t id = 0; id < functions.size(); ++id) {
        const auto& encoded = functions[id];
        auto name = encoded.at("name").get<std::string>();
        if (name.empty() || !names.insert(name).second) {
            throw std::runtime_error("empty or duplicate function name");
        }
        const bool is_entry = id == program.entry;
        Function function{name, types(encoded.at("params")),
                          type(encoded.at("result"), is_entry),
                          types(encoded.at("locals")), {}, std::nullopt};
        if (is_entry && (!function.params.empty() || function.result != Type::void_)) {
            throw std::runtime_error(name + ": entry must have signature () -> void");
        }
        const auto& code = array(encoded.at("code"));
        if (code.empty()) throw std::runtime_error(name + ": empty function");
        for (std::size_t pc = 0; pc < code.size(); ++pc) {
            try {
                function.code.push_back(decode_instruction(
                    code[pc], function.params.size() + function.locals.size(),
                    code.size(), functions.size(), program.entry));
            } catch (const std::exception& error) {
                throw std::runtime_error(name + ":" + std::to_string(pc) + ": " + error.what());
            }
        }
        if (encoded.contains("debug")) {
            try {
                function.debug = decode_debug(encoded.at("debug"), function);
            } catch (const std::exception& error) {
                throw std::runtime_error(name + ": debug: " + error.what());
            }
        }
        program.functions.push_back(std::move(function));
    }
    return program;
}

}  // namespace

std::string source_suffix(const Function& function, std::size_t pc) {
    if (!function.debug || pc >= function.debug->positions.size()) return {};
    const auto& pos = function.debug->positions[pc];
    return " (" + function.debug->source + ":" + std::to_string(pos.line)
         + ":" + std::to_string(pos.column) + ")";
}

Program load_program(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error(path.string() + ": cannot open program");
    return load_program(input, path.string());
}

Program load_program(std::istream& input, std::string_view source) {
    try {
        return decode_program(read_json(input));
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string(source) + ": " + error.what());
    }
}

}  // namespace banditvm
