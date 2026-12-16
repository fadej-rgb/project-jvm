#include "mephi_vm/linker.hpp"
#include "json_input.hpp"

#include "mephi_vm/program.hpp"
#include "mephi_vm/verifier.hpp"

#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace mephi_vm {
namespace {

using Json = nlohmann::json;

struct Import {
    std::string name;
    Json params;
    Json result;
};

struct Export {
    std::string name;
    std::size_t function;
};

struct Module {
    std::string source;
    std::string name;
    Json::array_t functions;
    std::vector<Import> imports;
    std::vector<Export> exports;
};

struct ExportTarget {
    std::size_t module;
    std::size_t function;
};

using ExportTable = std::unordered_map<std::string, ExportTarget>;

std::string name_field(const Json& record, const char* field) {
    auto name = record.at(field).get<std::string>();
    if (name.empty()) throw std::runtime_error(std::string(field) + " must not be empty");
    return name;
}

std::size_t checked_index(const Json& value, std::size_t limit, std::string_view kind) {
    if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0)
        || value.get<std::uint64_t>() >= limit) {
        throw std::runtime_error(std::string(kind) + " index out of range");
    }
    return value.get<std::size_t>();
}

bool value_type(const Json& type) {
    return type == "i64" || type == "bool";
}

Import read_import(const Json& record) {
    Import import{name_field(record, "name"), record.at("params"), record.at("result")};
    const auto& params = import.params.get_ref<const Json::array_t&>();
    for (const auto& param : params) {
        if (!value_type(param)) {
            throw std::runtime_error("invalid parameter type for import " + import.name);
        }
    }
    if (!value_type(import.result)) {
        throw std::runtime_error("invalid result type for import " + import.name);
    }
    return import;
}

Module load_module(const std::filesystem::path& path) {
    const auto source = path.string();
    try {
        std::ifstream input(path, std::ios::binary);
        if (!input) throw std::runtime_error("cannot open module");
        auto document = read_json(input);
        const auto& version = document.at("version");
        if (!version.is_number_integer() || version != 1) {
            throw std::runtime_error("unsupported module version");
        }

        Module module{source, name_field(document, "module"),
                      std::move(document.at("functions").get_ref<Json::array_t&>()), {}, {}};
        std::unordered_set<std::string> functions;
        for (const auto& function : module.functions) {
            auto name = name_field(function, "name");
            if (!functions.insert(name).second) {
                throw std::runtime_error("duplicate function name " + name);
            }
        }
        std::unordered_set<std::string> imports;
        for (const auto& record : document.at("imports").get_ref<const Json::array_t&>()) {
            auto import = read_import(record);
            if (!imports.insert(import.name).second) {
                throw std::runtime_error("duplicate import " + import.name);
            }
            module.imports.push_back(std::move(import));
        }
        for (const auto& record : document.at("exports").get_ref<const Json::array_t&>()) {
            module.exports.push_back({name_field(record, "name"),
                checked_index(record.at("function"), module.functions.size(), "export function")});
        }
        return module;
    } catch (const std::exception& error) {
        throw std::runtime_error(source + ": " + error.what());
    }
}

std::vector<std::size_t> resolve_imports(const Module& module, const std::vector<Module>& modules,
                                        const ExportTable& exports, const std::vector<std::size_t>& offsets) {
    std::vector<std::size_t> resolved;
    for (const auto& import : module.imports) {
        const auto match = exports.find(import.name);
        if (match == exports.end()) {
            throw std::runtime_error(module.source + ": unresolved import " + import.name);
        }
        const auto [module_id, function_id] = match->second;
        const auto& target = modules[module_id].functions[function_id];
        if (!target.contains("params") || !target.contains("result")
            || import.params != target.at("params") || import.result != target.at("result")) {
            throw std::runtime_error(module.source + ": signature mismatch for import " + import.name);
        }
        resolved.push_back(offsets[module_id] + function_id);
    }
    return resolved;
}

void relocate_calls(Json& function, const Module& module, std::size_t offset,
                    const std::vector<std::size_t>& imports) {
    auto& code = function.at("code").get_ref<Json::array_t&>();
    for (std::size_t pc = 0; pc < code.size(); ++pc) {
        auto& instruction = code[pc];
        if (!instruction.is_array() || instruction.empty() || instruction[0] != "CALL") continue;
        try {
            if (instruction.size() != 2) throw std::runtime_error("wrong number of operands for CALL");
            auto& operand = instruction[1];
            if (operand.is_object()) {
                if (operand.size() != 1 || !operand.contains("import")) {
                    throw std::runtime_error("expected a CALL import reference");
                }
                operand = imports[checked_index(operand.at("import"), imports.size(), "import")];
            } else {
                operand = offset + checked_index(operand, module.functions.size(), "local function");
            }
        } catch (const std::exception& error) {
            throw std::runtime_error(function.at("name").get<std::string>() + ":"
                                     + std::to_string(pc) + ": " + error.what());
        }
    }
}

}  // namespace

void link_modules(const std::vector<std::filesystem::path>& inputs,
                  std::string_view entry, std::ostream& output) {
    std::vector<Module> modules;
    std::vector<std::size_t> offsets;
    ExportTable exports;
    std::size_t function_count = 0;
    for (const auto& path : inputs) {
        auto module = load_module(path);
        for (const auto& symbol : module.exports) {
            if (!exports.emplace(symbol.name, ExportTarget{modules.size(), symbol.function}).second) {
                throw std::runtime_error(module.source + ": duplicate export " + symbol.name);
            }
        }
        offsets.push_back(function_count);
        function_count += module.functions.size();
        modules.push_back(std::move(module));
    }

    const auto entry_export = exports.find(std::string(entry));
    if (entry_export == exports.end()) {
        throw std::runtime_error("entry export not found: " + std::string(entry));
    }
    const auto [entry_module, entry_function] = entry_export->second;

    std::vector<std::vector<std::size_t>> resolved;
    for (const auto& module : modules) {
        resolved.push_back(resolve_imports(module, modules, exports, offsets));
    }

    Json::array_t functions;
    functions.reserve(function_count);
    std::unordered_set<std::string> names;
    for (std::size_t id = 0; id < modules.size(); ++id) {
        auto& module = modules[id];
        for (auto& function : module.functions) {
            const auto base = module.name + "." + function.at("name").get<std::string>();
            auto name = base;
            for (std::size_t suffix = 2; !names.insert(name).second; ++suffix) {
                name = base + "#" + std::to_string(suffix);
            }
            function["name"] = std::move(name);
            try {
                relocate_calls(function, module, offsets[id], resolved[id]);
            } catch (const std::exception& error) {
                throw std::runtime_error(module.source + ": " + error.what());
            }
            functions.push_back(std::move(function));
        }
    }
    const Json program{{"version", 1}, {"entry", offsets[entry_module] + entry_function},
                       {"functions", std::move(functions)}};
    const auto serialized = program.dump(2);
    std::istringstream validation{serialized};
    const auto decoded = load_program(validation, "linked program");
    verify(decoded);
    output << serialized << '\n';
    if (!output) throw std::runtime_error("cannot write linked program");
}

}  // namespace mephi_vm
