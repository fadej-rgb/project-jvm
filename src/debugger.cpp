#include "debugger.hpp"
#include "machine.hpp"

#include <algorithm>
#include <charconv>
#include <iostream>
#include <set>
#include <utility>

namespace banditvm {
namespace {

using Address = std::pair<std::string_view, std::size_t>;

constexpr std::string_view help_text =
    "step (s)          execute one instruction, entering calls\n"
    "next (n)          step over a call\n"
    "finish (f)        run until this frame returns\n"
    "continue (c)      run until a breakpoint, pause, error or halt\n"
    "break (b) TARGET  stop before function:pc, file:line or line (source needs -g)\n"
    "breakpoints       show all breakpoints\n"
    "delete TARGET     remove a breakpoint\n"
    "where / list      show the current instruction / nearby instructions\n"
    "frames            show call frames, newest first\n"
    "stack [N]         show operands of frame N (default 0)\n"
    "locals [N]        show typed slots of frame N (default 0)\n"
    "help / quit (q)   show commands / end session\n"
    "stdin is for commands. Guest input comes from --input FILE or is empty.\n";

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

std::size_t number(std::string_view text) {
    std::size_t value{};
    const auto end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end)
        throw std::invalid_argument("expected a nonnegative integer");
    return value;
}

class Session {
public:
    Session(const Program& program, Machine& machine, std::ostream& out)
        : program_(program), machine_(machine), out_(out) {}

    void where() const {
        if (machine_.status() == Status::halted) out_ << "halted ";
        if (machine_.status() == Status::failed) out_ << "failed ";
        out_ << "at ";
        instruction(current().function, current().pc);
    }

    bool command(std::string_view line) {
        line = trim(line);
        if (line.empty()) return true;
        const auto word = line.substr(0, line.find_first_of(" \t"));
        const auto arg = trim(line.substr(word.size()));
        if (word == "break" || word == "b" || word == "delete") {
            update_breakpoint(arg, word == "delete");
        } else if (word == "stack" || word == "locals") {
            const auto index = arg.empty() ? 0 : number(arg);
            const auto& frames = machine_.frames();
            if (index >= frames.size()) throw std::invalid_argument("no such frame");
            const auto& frame = frames[frames.size() - 1 - index];
            if (word == "locals") {
                locals(frame);
            } else {
                out_ << "stack ";
                print_stack(out_, frame);
            }
        } else if (!arg.empty()) {
            throw std::invalid_argument("unexpected argument");
        } else if (word == "quit" || word == "q") {
            return false;
        } else if (word == "help") {
            out_ << help_text;
        } else if (word == "where") {
            where();
        } else if (word == "list") {
            list();
        } else if (word == "frames") {
            const auto& frames = machine_.frames();
            for (std::size_t n = 0; n < frames.size(); ++n) {
                const auto& frame = frames[frames.size() - 1 - n];
                out_ << '#' << n << ' ';
                instruction(frame.function, frame.pc);
            }
        } else if (word == "breakpoints") {
            out_ << "breakpoints:";
            for (const auto& [name, pc] : breaks_) out_ << ' ' << name << ':' << pc;
            out_ << '\n';
        } else if (word == "step" || word == "s") {
            resume(Action::step);
        } else if (word == "next" || word == "n") {
            resume(Action::next);
        } else if (word == "continue" || word == "c") {
            resume(Action::run);
        } else if (word == "finish" || word == "f") {
            resume(Action::finish);
        } else {
            throw std::invalid_argument("unknown command, type help");
        }
        return true;
    }

private:
    enum class Action { step, next, run, finish };
    const Program& program_;
    Machine& machine_;
    std::ostream& out_;
    std::set<Address> breaks_;
    bool at_breakpoint_ = false;

    const Frame& current() const { return machine_.current(); }

    void instruction(const Function& function, std::size_t pc) const {
        const auto& op = function.code.at(pc);
        const auto& spec = instruction_set.at(static_cast<std::size_t>(op.opcode));
        out_ << function.name << ':' << pc << ' ' << spec.name;
        if (const auto* index = std::get_if<std::size_t>(&op.operand)) {
            out_ << ' ' << *index;
            if (op.opcode == Opcode::call) out_ << " <" << program_.functions[*index].name << '>';
        } else if (const auto* i = std::get_if<std::int64_t>(&op.operand)) {
            out_ << ' ' << *i;
        } else if (const auto* b = std::get_if<bool>(&op.operand)) {
            out_ << (*b ? " true" : " false");
        }
        out_ << source_suffix(function, pc) << '\n';
    }

    void list() const {
        const auto& function = current().function;
        const auto pc = current().pc;
        const auto end = std::min(pc + 5, function.code.size());
        for (auto i = pc > 4 ? pc - 4 : 0; i < end; ++i) {
            out_ << (i == pc ? '>' : ' ') << (breaks_.contains({function.name, i}) ? '*' : ' ') << ' ';
            instruction(function, i);
        }
    }

    void locals(const Frame& frame) const {
        const auto& function = frame.function;
        if (frame.locals.empty()) out_ << "locals []\n";
        for (std::size_t i = 0; i < frame.locals.size(); ++i) {
            const auto type = i < function.params.size() ? function.params[i]
                                                       : function.locals[i - function.params.size()];
            out_ << i;
            if (function.debug) {
                const auto& name = function.debug->names[i];
                if (name && name->start <= frame.pc && frame.pc < name->end)
                    out_ << ' ' << name->name;
            }
            out_ << (type == Type::i64 ? ": i64 = " : ": bool = ");
            if (frame.locals[i]) print_value(out_, *frame.locals[i]);
            else out_ << "<uninitialized>";
            out_ << '\n';
        }
    }

    Address address(std::string_view arg) const {
        if (arg.empty()) throw std::invalid_argument("expected function:pc or source line");
        const auto colon = arg.rfind(':');
        std::string_view source;
        const auto value = number(colon == arg.npos ? arg : arg.substr(colon + 1));
        if (colon != arg.npos) {
            const auto name = arg.substr(0, colon);
            const auto& functions = program_.functions;
            const auto fn = std::ranges::find(functions, name, &Function::name);
            if (fn != functions.end()) {
                if (value >= fn->code.size()) throw std::invalid_argument("pc out of range");
                // Store views into the loaded program, never into the command buffer.
                return {fn->name, value};
            }
            source = name;
        } else {
            const auto& debug = current().function.debug;
            if (!debug) throw std::invalid_argument("no source positions, compile with -g");
            source = debug->source;
        }
        bool found = false;
        for (const auto& fn : program_.functions) {
            if (!fn.debug || fn.debug->source != source) continue;
            found = true;
            const auto& positions = fn.debug->positions;
            for (std::size_t pc = 0; pc < positions.size(); ++pc) {
                if (std::cmp_equal(positions[pc].line, value)) return {fn.name, pc};
            }
        }
        if (!found) throw std::invalid_argument("unknown function or source file");
        throw std::invalid_argument("no instruction on this line");
    }

    void update_breakpoint(std::string_view arg, bool remove) {
        const auto target = address(arg);
        if (remove) {
            if (!breaks_.erase(target)) throw std::invalid_argument("no such breakpoint");
            if (target == Address{current().function.name, current().pc}) at_breakpoint_ = false;
        } else {
            breaks_.insert(target);
        }
        out_ << (remove ? "removed " : "set ") << target.first << ':' << target.second << '\n';
    }

    bool stop_here() {
        at_breakpoint_ = breaks_.contains({current().function.name, current().pc});
        if (at_breakpoint_) out_ << "breakpoint ";
        return at_breakpoint_;
    }

    void resume(Action action) {
        if (machine_.status() != Status::running) return where();
        // A continue from a breakpoint must execute that instruction exactly once.
        if (action == Action::run && !at_breakpoint_ && stop_here()) return where();
        const auto& frames = machine_.frames();
        std::optional<std::size_t> target;
        if (action == Action::next) {
            if (current().function.code[current().pc].opcode == Opcode::call)
                target = current().id;
            else
                action = Action::step;
        } else if (action == Action::finish && frames.size() > 1) {
            target = frames[frames.size() - 2].id;
        }
        at_breakpoint_ = false;
        // Yield control on long loops, without limiting the total lifetime of a session.
        constexpr std::size_t budget = 100'000;
        for (std::size_t steps = 0; steps < budget; ++steps) {
            if (frames.size() >= 1024 && current().function.code[current().pc].opcode == Opcode::call) {
                out_ << "debug frame limit reached, paused ";
                return where();
            }
            machine_.step();
            if (machine_.status() != Status::running || stop_here()) return where();
            if (action == Action::step || target == current().id) return where();
        }
        out_ << "paused after " << budget << " instructions ";
        where();
    }
};

}  // namespace

int debug(const Program& program, std::string_view path, std::istream& input,
          std::ostream& output, std::istream& commands, std::ostream& diagnostics) {
    Machine machine(program, input, output);
    Session session(program, machine, diagnostics);
    diagnostics << "BanditVM debugger | help for commands\n";
    session.where();
    std::string line;
    while (diagnostics << "bandit> " && std::getline(commands, line)) {
        try {
            if (!session.command(line)) break;
        } catch (const std::invalid_argument& error) {
            diagnostics << "error[debug] " << error.what() << '\n';
        } catch (const std::runtime_error& error) {
            diagnostics << "error[runtime] " << path << ':' << error.what() << '\n';
            session.where();
        }
    }
    return machine.status() == Status::failed ? 1 : 0;
}

}  // namespace banditvm
