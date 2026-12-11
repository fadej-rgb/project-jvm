#include "mephi_vm/verifier.hpp"

#include <algorithm>
#include <deque>
#include <optional>
#include <stdexcept>

namespace mephi_vm {
namespace {

struct State {
    std::vector<Type> stack;
    std::vector<bool> initialized;

    Type pop() {
        if (stack.empty()) throw std::runtime_error("operand stack underflow");
        const auto type = stack.back();
        stack.pop_back();
        return type;
    }

    void pop(Type expected) {
        if (pop() != expected) throw std::runtime_error("operand type mismatch");
    }
};

std::runtime_error instruction_error(const Function& function, std::size_t pc,
                                     std::string_view message) {
    return std::runtime_error(function.name + ":" + std::to_string(pc) + ": " + std::string(message));
}

std::size_t operand_index(const Instruction& instruction) {
    const auto* index = std::get_if<std::size_t>(&instruction.operand);
    if (!index) throw std::runtime_error("expected an index operand");
    return *index;
}

Type local_type(const Function& function, std::size_t slot) {
    if (slot < function.params.size()) return function.params[slot];
    const auto index = slot - function.params.size();
    if (index >= function.locals.size()) throw std::runtime_error("local slot out of range");
    return function.locals[index];
}

void apply_instruction(const Program& program, std::size_t function_id,
                       const Instruction& instruction, State& state) {
    const auto& function = program.functions[function_id];
    switch (instruction.opcode) {
        case Opcode::push_i64:
        case Opcode::read_i64:
            state.stack.push_back(Type::i64);
            break;
        case Opcode::push_bool:
            state.stack.push_back(Type::boolean);
            break;
        case Opcode::load: {
            const auto slot = operand_index(instruction);
            const auto type = local_type(function, slot);
            if (!state.initialized[slot]) throw std::runtime_error("uninitialized local");
            state.stack.push_back(type);
            break;
        }
        case Opcode::store: {
            const auto slot = operand_index(instruction);
            state.pop(local_type(function, slot));
            state.initialized[slot] = true;
            break;
        }
        case Opcode::add:
        case Opcode::sub:
        case Opcode::mul:
        case Opcode::div:
            state.pop(Type::i64);
            state.pop(Type::i64);
            state.stack.push_back(Type::i64);
            break;
        case Opcode::eq: {
            const auto right = state.pop();
            state.pop(right);
            state.stack.push_back(Type::boolean);
            break;
        }
        case Opcode::lt:
            state.pop(Type::i64);
            state.pop(Type::i64);
            state.stack.push_back(Type::boolean);
            break;
        case Opcode::jmp:
            break;
        case Opcode::jmp_if_false:
            state.pop(Type::boolean);
            break;
        case Opcode::print:
            state.pop();
            break;
        case Opcode::halt:
            if (function_id != program.entry || !state.stack.empty()) {
                throw std::runtime_error("HALT requires the entry function and an empty stack");
            }
            break;
        case Opcode::call: {
            const auto target = operand_index(instruction);
            if (target >= program.functions.size()) {
                throw std::runtime_error("call target out of range");
            }
            if (target == program.entry) {
                throw std::runtime_error("cannot call the entry function");
            }
            const auto& callee = program.functions[target];
            for (auto parameter = callee.params.rbegin(); parameter != callee.params.rend(); ++parameter) {
                state.pop(*parameter);
            }
            state.stack.push_back(callee.result);
            break;
        }
        case Opcode::ret:
            if (function_id == program.entry || state.stack.size() != 1) {
                throw std::runtime_error("RET requires a non-entry function and exactly one value");
            }
            if (state.stack.back() != function.result) {
                throw std::runtime_error("RET result type mismatch");
            }
            break;
        default:
            throw std::runtime_error("unknown opcode");
    }
}

bool intersect_initialized(State& current, const State& incoming) {
    bool changed = false;
    for (std::size_t slot = 0; slot < current.initialized.size(); ++slot) {
        if (current.initialized[slot] && !incoming.initialized[slot]) {
            current.initialized[slot] = false;
            changed = true;
        }
    }
    return changed;
}

void verify_function(const Program& program, std::size_t function_id) {
    const auto& function = program.functions[function_id];
    if (function.code.empty()) throw instruction_error(function, 0, "empty function");
    std::vector<std::optional<State>> inputs(function.code.size());
    std::deque<std::size_t> worklist;
    const auto propagate = [&](std::size_t target, const State& incoming) {
        auto& current = inputs[target];
        if (!current) {
            current = incoming;
            worklist.push_back(target);
            return;
        }
        if (current->stack != incoming.stack) {
            throw instruction_error(function, target, "incompatible stack states at control-flow merge");
        }
        if (intersect_initialized(*current, incoming)) {
            worklist.push_back(target);
        }
    };

    State entry{{}, std::vector<bool>(function.params.size() + function.locals.size())};
    std::fill_n(entry.initialized.begin(), function.params.size(), true);
    propagate(0, entry);

    while (!worklist.empty()) {
        const auto pc = worklist.front();
        worklist.pop_front();
        auto state = *inputs[pc];
        const auto& instruction = function.code[pc];
        std::optional<std::size_t> jump;
        try {
            apply_instruction(program, function_id, instruction, state);
            if (instruction.opcode == Opcode::jmp || instruction.opcode == Opcode::jmp_if_false) {
                jump = operand_index(instruction);
                if (*jump >= function.code.size()) throw std::runtime_error("jump target out of range");
            }
        } catch (const std::runtime_error& error) {
            throw instruction_error(function, pc, error.what());
        }

        if (instruction.opcode == Opcode::halt || instruction.opcode == Opcode::ret) continue;
        if (jump) propagate(*jump, state);
        if (instruction.opcode == Opcode::jmp) continue;
        if (pc + 1 == function.code.size()) {
            throw instruction_error(function, pc, "fell off end of function");
        }
        propagate(pc + 1, state);
    }
}

}  // namespace

void verify(const Program& program) {
    if (program.entry >= program.functions.size()) {
        throw std::runtime_error("entry function out of range");
    }
    for (std::size_t id = 0; id < program.functions.size(); ++id) {
        verify_function(program, id);
    }
}

}  // namespace mephi_vm
