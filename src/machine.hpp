#pragma once

#include "banditvm/program.hpp"

#include <optional>
#include <stdexcept>

namespace banditvm {

struct Frame {
    const Function& function;
    std::size_t id;
    std::vector<std::optional<Value>> locals;
    std::vector<Value> stack;
    std::size_t pc = 0;

    Frame(const Function& function, std::size_t id)
        : function(function), id(id), locals(function.params.size() + function.locals.size()) {}

    Value pop() {
        if (stack.empty()) throw std::runtime_error("operand stack underflow");
        auto value = stack.back();
        stack.pop_back();
        return value;
    }
};

enum class Status { running, halted, failed };

class Machine {
public:
    Machine(const Program& program, std::istream& input, std::ostream& output);
    void step();
    Status status() const { return status_; }
    // A step can add or remove frames. Only retain frame IDs across steps.
    const std::vector<Frame>& frames() const { return frames_; }
    const Frame& current() const { return frames_.back(); }

private:
    const Program& program_;
    std::istream& input_;
    std::ostream& output_;
    std::vector<Frame> frames_;
    std::size_t next_id_ = 0;
    Status status_ = Status::running;
};

void print_value(std::ostream& output, Value value);
void print_stack(std::ostream& output, const Frame& frame);

}  // namespace banditvm
