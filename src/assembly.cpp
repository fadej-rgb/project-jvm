#include "banditvm/assembly.hpp"
#include "banditvm/verifier.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace banditvm {
namespace {

using Json = nlohmann::json;
using Words = std::span<const std::string>;
using Symbols = std::unordered_map<std::string, std::size_t>;

struct Location {
    const std::filesystem::path& path;
    std::size_t line;

    [[noreturn]] void fail(std::string_view reason) const {
        throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + std::string(reason));
    }
};

struct ParsedInstruction {
    const InstructionSpec& spec;
    std::string operand;
    std::size_t line;
};

struct ParsedFunction {
    std::string name;
    std::size_t line;
    std::optional<std::vector<std::string>> params;
    std::optional<std::string> result;
    std::optional<std::vector<std::string>> locals;
    std::vector<ParsedInstruction> code;
    Symbols labels;
};

struct Symbol {
    std::string name;
    std::size_t line;
};

struct Export {
    std::string name;
    Symbol function;
};

struct Source {
    std::optional<Symbol> entry;
    std::optional<Symbol> module;
    std::vector<ParsedFunction> functions;
    Symbols function_indices;
    Json imports = Json::array();
    Symbols import_indices;
    std::vector<Export> exports;
    Symbols export_indices;
};

bool is_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

std::vector<std::string> tokenize(std::string_view line, Location location) {
    std::vector<std::string> words;
    while (!line.empty()) {
        if (is_space(line.front())) {
            line.remove_prefix(1);
            continue;
        }
        if (line.front() == ';') break;
        std::size_t length = 0;
        if (line.front() == '"') {
            length = 1;
            while (length < line.size() && line[length] != '"') {
                if (line[length] == '\\') ++length;
                ++length;
            }
            if (length >= line.size()) location.fail("unterminated quoted name");
            ++length;
            if (length < line.size() && !is_space(line[length]) && line[length] != ';') {
                location.fail("expected whitespace after quoted name");
            }
            try {
                words.push_back(Json::parse(line.substr(0, length)).get<std::string>());
            } catch (const Json::exception&) {
                location.fail("invalid quoted name");
            }
        } else {
            while (length < line.size() && !is_space(line[length]) && line[length] != ';') {
                ++length;
            }
            words.emplace_back(line.substr(0, length));
        }
        line.remove_prefix(length);
    }
    return words;
}

void expect_words(Words words, std::size_t count, Location location) {
    if (words.size() != count) location.fail("wrong number of operands for " + words.front());
}

std::string parse_type(const std::string& word, Location location, bool allow_void = false) {
    if (word == "i64" || word == "bool" || (allow_void && word == "void")) return word;
    location.fail("unknown type " + word);
}

std::vector<std::string> parse_types(Words words, Location location) {
    std::vector<std::string> types;
    for (const auto& word : words) {
        types.push_back(parse_type(word, location));
    }
    return types;
}

void define(Symbols& symbols, const std::string& name, std::size_t value,
            std::string_view kind, Location location) {
    if (name.empty()) location.fail("empty " + std::string(kind) + " name");
    if (!symbols.emplace(name, value).second) {
        location.fail("duplicate " + std::string(kind) + " " + name);
    }
}

std::size_t lookup(const Symbols& symbols, const std::string& name,
                   std::string_view kind, Location location) {
    const auto target = symbols.find(name);
    if (target == symbols.end()) location.fail("undefined " + std::string(kind) + " " + name);
    return target->second;
}

void parse_instruction(ParsedFunction& function, Words words, Location location) {
    if (words.front().ends_with(':')) {
        const auto label = words.front().substr(0, words.front().size() - 1);
        define(function.labels, label, function.code.size(), "label", location);
        words = words.subspan(1);
        if (words.empty()) return;
    }
    const auto spec = std::ranges::find(instruction_set, words.front(), &InstructionSpec::name);
    if (spec == instruction_set.end()) location.fail("unknown instruction " + words.front());
    if (spec->operand == OperandKind::none) {
        expect_words(words, 1, location);
        function.code.emplace_back(*spec, std::string{}, location.line);
    } else {
        expect_words(words, 2, location);
        function.code.emplace_back(*spec, words[1], location.line);
    }
}

void parse_function_line(ParsedFunction& function, Words words, Location location) {
    const auto& directive = words.front();
    if (directive == ".params" || directive == ".locals") {
        auto& types = directive == ".params" ? function.params : function.locals;
        if (types) location.fail("duplicate " + directive);
        types = parse_types(words.subspan(1), location);
    } else if (directive == ".result") {
        if (function.result) location.fail("duplicate .result");
        expect_words(words, 2, location);
        function.result = parse_type(words[1], location, true);
    } else {
        parse_instruction(function, words, location);
    }
}

Source parse_source(std::istream& input, const std::filesystem::path& path, bool as_module) {
    Source source;
    bool in_function = false;
    std::size_t line_number = 0;
    std::string line;
    while (std::getline(input, line)) {
        const Location location{path, ++line_number};
        std::string_view text = line;
        if (line_number == 1 && text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
        const auto words = tokenize(text, location);
        if (words.empty()) continue;
        const auto& directive = words.front();
        if (in_function) {
            if (directive == ".end") {
                expect_words(words, 1, location);
                if (!source.functions.back().result) location.fail("expected .result");
                if (source.functions.back().code.empty()) location.fail("empty function");
                in_function = false;
            } else {
                parse_function_line(source.functions.back(), words, location);
            }
        } else if (directive == ".func") {
            expect_words(words, 2, location);
            define(source.function_indices, words[1], source.functions.size(), "function", location);
            source.functions.push_back({words[1], line_number, {}, {}, {}, {}, {}});
            in_function = true;
        } else if ((!as_module && directive == ".entry") || (as_module && directive == ".module")) {
            expect_words(words, 2, location);
            auto& symbol = as_module ? source.module : source.entry;
            if (symbol) location.fail("duplicate " + directive);
            if (words[1].empty()) location.fail("empty name in " + directive);
            symbol = Symbol{words[1], line_number};
        } else if (as_module && directive == ".import") {
            if (words.size() < 4 || words[words.size() - 2] != "->") {
                location.fail("expected .import name [parameters] -> result");
            }
            define(source.import_indices, words[1], source.imports.size(), "import", location);
            source.imports.push_back({
                {"name", words[1]},
                {"params", parse_types(Words(words).subspan(2, words.size() - 4), location)},
                {"result", parse_type(words.back(), location)},
            });
        } else if (as_module && directive == ".export") {
            expect_words(words, 3, location);
            define(source.export_indices, words[1], source.exports.size(), "export", location);
            source.exports.push_back({words[1], {words[2], line_number}});
        } else {
            location.fail("unexpected " + directive);
        }
    }
    const Location end{path, line_number + 1};
    if (input.bad()) end.fail("cannot read assembly source");
    if (in_function) end.fail("expected .end");
    if (source.functions.empty()) end.fail("expected at least one function");
    if (as_module && !source.module) end.fail("expected .module");
    if (!as_module && !source.entry) end.fail("expected .entry");
    return source;
}

template<class T>
T parse_integer(std::string_view operand, Location location) {
    T value{};
    const auto end = operand.data() + operand.size();
    const auto [next, error] = std::from_chars(operand.data(), end, value);
    if (error != std::errc{} || next != end) location.fail("invalid integer operand");
    return value;
}

Json encode_instruction(const ParsedInstruction& instruction, const ParsedFunction& function,
                        const Source& source, std::size_t slots, Location location) {
    const auto& [spec, operand, line] = instruction;
    Json encoded = Json::array({spec.name});
    switch (spec.operand) {
        case OperandKind::none:
            break;
        case OperandKind::i64:
            encoded.push_back(parse_integer<std::int64_t>(operand, location));
            break;
        case OperandKind::boolean:
            if (operand != "true" && operand != "false") location.fail("expected true or false");
            encoded.push_back(operand == "true");
            break;
        case OperandKind::local: {
            const auto slot = parse_integer<std::size_t>(operand, location);
            if (slot >= slots) location.fail("local slot out of range");
            encoded.push_back(slot);
            break;
        }
        case OperandKind::address: {
            const auto target = lookup(function.labels, operand, "label", location);
            if (target >= function.code.size()) location.fail("label does not identify an instruction");
            encoded.push_back(target);
            break;
        }
        case OperandKind::function: {
            const auto local = source.function_indices.find(operand);
            const auto imported = source.import_indices.find(operand);
            if (local != source.function_indices.end() && imported != source.import_indices.end()) {
                location.fail("ambiguous function " + operand);
            }
            if (local != source.function_indices.end()) {
                encoded.push_back(local->second);
            } else if (imported != source.import_indices.end()) {
                encoded.push_back({{"import", imported->second}});
            } else {
                location.fail("undefined function " + operand);
            }
            break;
        }
    }
    return encoded;
}

Json encode_source(const Source& source, const std::filesystem::path& path) {
    Json document = {{"version", 1}};
    document["functions"] = Json::array();
    const std::vector<std::string> no_types;
    for (const auto& function : source.functions) {
        const auto& params = function.params ? *function.params : no_types;
        const auto& locals = function.locals ? *function.locals : no_types;
        Json code = Json::array();
        for (const auto& instruction : function.code) {
            code.push_back(encode_instruction(instruction, function, source,
                                             params.size() + locals.size(), {path, instruction.line}));
        }
        document["functions"].push_back({
            {"name", function.name},
            {"params", params},
            {"result", *function.result},
            {"locals", locals},
            {"code", std::move(code)},
        });
    }
    if (source.module) {
        document["module"] = source.module->name;
        document["imports"] = source.imports;
        document["exports"] = Json::array();
        for (const auto& entry : source.exports) {
            const auto index = lookup(source.function_indices, entry.function.name, "function",
                                      {path, entry.function.line});
            document["exports"].push_back({{"name", entry.name}, {"function", index}});
        }
    } else {
        document["entry"] = lookup(source.function_indices, source.entry->name, "entry function",
                                   {path, source.entry->line});
    }
    return document;
}

std::string_view type_name(Type type) {
    switch (type) {
        case Type::i64: return "i64";
        case Type::boolean: return "bool";
        case Type::void_: return "void";
    }
    throw std::logic_error("unknown type");
}

void print_types(std::ostream& output, std::string_view directive, const std::vector<Type>& types) {
    output << directive;
    for (auto type : types) {
        output << ' ' << type_name(type);
    }
    output << '\n';
}

void print_instruction(std::ostream& output, const Instruction& instruction, const Program& program) {
    const auto& spec = instruction_set.at(static_cast<std::size_t>(instruction.opcode));
    output << "    " << spec.name;
    switch (spec.operand) {
        case OperandKind::none: break;
        case OperandKind::i64: output << ' ' << std::get<std::int64_t>(instruction.operand); break;
        case OperandKind::boolean: output << (std::get<bool>(instruction.operand) ? " true" : " false"); break;
        case OperandKind::local: output << ' ' << std::get<std::size_t>(instruction.operand); break;
        case OperandKind::address: output << " L" << std::get<std::size_t>(instruction.operand); break;
        case OperandKind::function: {
            const auto& name = program.functions.at(std::get<std::size_t>(instruction.operand)).name;
            output << ' ' << Json(name).dump();
            break;
        }
    }
    output << '\n';
}

}  // namespace

void assemble(const std::filesystem::path& input_path, const std::filesystem::path& output_path,
              bool as_module) {
    std::ifstream input(input_path);
    if (!input) throw std::runtime_error(input_path.string() + ": cannot open assembly source");
    const auto source = parse_source(input, input_path, as_module);
    const auto encoded = encode_source(source, input_path).dump(2);
    if (!as_module) {
        std::istringstream program_input(encoded);
        const auto program = load_program(program_input, input_path.string());
        try {
            verify(program);
        } catch (const std::runtime_error& error) {
            throw std::runtime_error(input_path.string() + ":" + error.what());
        }
    }
    input.close();
    std::ofstream output(output_path);
    if (!output) throw std::runtime_error(output_path.string() + ": cannot open output");
    output << encoded << '\n';
    output.close();
    if (!output) throw std::runtime_error(output_path.string() + ": cannot write output");
}

void disassemble(const Program& program, std::ostream& output) {
    output << ".entry " << Json(program.functions.at(program.entry).name).dump() << '\n';
    for (const auto& function : program.functions) {
        output << "\n.func " << Json(function.name).dump() << '\n';
        print_types(output, ".params", function.params);
        output << ".result " << type_name(function.result) << '\n';
        print_types(output, ".locals", function.locals);
        std::vector<bool> labels(function.code.size());
        for (const auto& instruction : function.code) {
            if (instruction.opcode == Opcode::jmp || instruction.opcode == Opcode::jmp_if_false) {
                labels.at(std::get<std::size_t>(instruction.operand)) = true;
            }
        }
        for (std::size_t pc = 0; pc < function.code.size(); ++pc) {
            if (labels[pc]) output << 'L' << pc << ":\n";
            print_instruction(output, function.code[pc], program);
        }
        output << ".end\n";
    }
    if (!output) throw std::runtime_error("cannot write disassembly");
}

}  // namespace banditvm
