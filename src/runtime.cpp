#include "banditvm/runtime.hpp"
#include "machine.hpp"

#include <charconv>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace banditvm {
namespace {

void check_type(Value value, Type type) {
    if ((type == Type::i64 && std::holds_alternative<std::int64_t>(value)) ||
        (type == Type::boolean && std::holds_alternative<bool>(value))) return;
    throw std::runtime_error("operand type mismatch");
}

template<class T>
T pop(Frame& frame) {
    auto value = frame.pop();
    const auto* typed = std::get_if<T>(&value);
    if (!typed) throw std::runtime_error("operand type mismatch");
    return *typed;
}

std::int64_t arithmetic(Opcode opcode, std::int64_t a, std::int64_t b) {
    constexpr auto low = std::numeric_limits<std::int64_t>::min();
    constexpr auto high = std::numeric_limits<std::int64_t>::max();
    switch (opcode) {
        case Opcode::add:
            if ((b > 0 && a > high - b) || (b < 0 && a < low - b)) break;
            return a + b;
        case Opcode::sub:
            if ((b > 0 && a < low + b) || (b < 0 && a > high + b)) break;
            return a - b;
        case Opcode::mul:
            if (a > 0 && ((b > 0 && a > high / b) || (b < 0 && b < low / a))) break;
            if (a < 0 && ((b > 0 && a < low / b) || (b < 0 && a < high / b))) break;
            return a * b;
        case Opcode::div:
            if (b == 0) throw std::runtime_error("division by zero");
            if (a == low && b == -1) throw std::runtime_error("division overflow");
            return a / b;
        default: throw std::logic_error("invalid arithmetic opcode");
    }
    throw std::runtime_error("integer overflow");
}

std::int64_t read_integer(std::istream& input) {
    std::string token;
    if (!(input >> token)) throw std::runtime_error("expected input token");
    std::string_view digits{token};
    if (digits.starts_with('+')) {
        digits.remove_prefix(1);
        if (digits.empty() || digits.front() < '0' || digits.front() > '9')
            throw std::runtime_error("invalid integer input");
    }
    std::int64_t value;
    const auto end = digits.data() + digits.size();
    const auto [ptr, error] = std::from_chars(digits.data(), end, value);
    if (ptr != end || error == std::errc::invalid_argument)
        throw std::runtime_error("invalid integer input");
    if (error == std::errc::result_out_of_range)
        throw std::runtime_error("input integer out of range");
    return value;
}

}  // namespace

void print_value(std::ostream& output, Value value) {
    if (const auto* boolean = std::get_if<bool>(&value)) {
        output << (*boolean ? "true" : "false");
    } else {
        output << std::get<std::int64_t>(value);
    }
}

void print_stack(std::ostream& output, const Frame& frame) {
    output << '[';
    for (std::size_t index = 0; index < frame.stack.size(); ++index) {
        if (index != 0) output << ", ";
        print_value(output, frame.stack[index]);
    }
    output << "]\n";
}

Machine::Machine(const Program& program, std::istream& input, std::ostream& output)
    : program_(program), input_(input), output_(output) {
    frames_.emplace_back(program.functions.at(program.entry), next_id_++);
}

void Machine::step() {
    if (status_ != Status::running) return;
    auto& frame = frames_.back();
    const auto& function = frame.function;
    const auto pc = frame.pc;
    try {
        if (pc >= function.code.size()) throw std::runtime_error("fell off end of function");
        const auto& [opcode, operand] = function.code[pc];
        ++frame.pc;
        switch (opcode) {
            case Opcode::push_i64:
                frame.stack.emplace_back(std::get<std::int64_t>(operand));
                break;
            case Opcode::push_bool:
                frame.stack.emplace_back(std::get<bool>(operand));
                break;
            case Opcode::load: {
                const auto& slot = frame.locals.at(std::get<std::size_t>(operand));
                if (!slot) throw std::runtime_error("uninitialized local");
                frame.stack.push_back(*slot);
                break;
            }
            case Opcode::store: {
                const auto slot = std::get<std::size_t>(operand);
                const auto type = slot < function.params.size()
                    ? function.params[slot] : function.locals.at(slot - function.params.size());
                const auto value = frame.pop();
                check_type(value, type);
                frame.locals.at(slot) = value;
                break;
            }
            case Opcode::add: case Opcode::sub: case Opcode::mul: case Opcode::div: {
                // Keep both operands available for inspection on overflow or division by zero.
                const auto size = frame.stack.size();
                if (size < 2) throw std::runtime_error("operand stack underflow");
                const auto a = std::get<std::int64_t>(frame.stack[size - 2]);
                const auto b = std::get<std::int64_t>(frame.stack[size - 1]);
                frame.stack[size - 2] = arithmetic(opcode, a, b);
                frame.stack.pop_back();
                break;
            }
            case Opcode::eq: {
                const auto b = frame.pop();
                const auto a = frame.pop();
                if (a.index() != b.index()) throw std::runtime_error("operand type mismatch");
                frame.stack.emplace_back(a == b);
                break;
            }
            case Opcode::lt: {
                const auto b = pop<std::int64_t>(frame);
                const auto a = pop<std::int64_t>(frame);
                frame.stack.emplace_back(a < b);
                break;
            }
            case Opcode::jmp:
                frame.pc = std::get<std::size_t>(operand);
                break;
            case Opcode::jmp_if_false:
                if (!pop<bool>(frame)) frame.pc = std::get<std::size_t>(operand);
                break;
            case Opcode::read_i64:
                frame.stack.emplace_back(read_integer(input_));
                break;
            case Opcode::print:
                print_value(output_, frame.pop());
                output_ << '\n';
                break;
            case Opcode::halt:
                if (frames_.size() != 1 || !frame.stack.empty())
                    throw std::runtime_error("HALT requires the entry frame and an empty stack");
                frame.pc = pc;
                status_ = Status::halted;
                return;
            case Opcode::call: {
                const auto& callee = program_.functions.at(std::get<std::size_t>(operand));
                Frame next(callee, next_id_++);
                for (std::size_t count = callee.params.size(); count > 0; --count) {
                    const auto value = frame.pop();
                    check_type(value, callee.params[count - 1]);
                    next.locals[count - 1] = value;
                }
                frames_.push_back(std::move(next));
                break;
            }
            case Opcode::ret: {
                if (frames_.size() == 1 || frame.stack.size() != 1)
                    throw std::runtime_error("RET requires a function frame and one value");
                const auto value = frame.pop();
                check_type(value, function.result);
                frames_[frames_.size() - 2].stack.push_back(value);
                frames_.pop_back();
                break;
            }
        }
    } catch (const std::exception& error) {
        status_ = Status::failed;
        frame.pc = pc;
        throw std::runtime_error(function.name + ":" + std::to_string(pc) + ": "
                                 + error.what() + source_suffix(function, pc));
    }
}

void run(const Program& program, std::istream& input, std::ostream& output, std::ostream* trace) {
    Machine machine(program, input, output);
    while (machine.status() == Status::running) {
        if (trace) {
            const auto& frame = machine.current();
            const auto opcode = frame.function.code.at(frame.pc).opcode;
            const auto& spec = instruction_set.at(static_cast<std::size_t>(opcode));
            *trace << frame.function.name << ':' << frame.pc << ' ' << spec.name << ' ';
            print_stack(*trace, frame);
        }
        machine.step();
    }
}

}  // namespace banditvm
