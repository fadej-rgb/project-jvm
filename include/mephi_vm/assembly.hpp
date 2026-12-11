#pragma once

#include "mephi_vm/program.hpp"

#include <iosfwd>

namespace mephi_vm {

void assemble(const std::filesystem::path& input, const std::filesystem::path& output,
              bool as_module = false);
void disassemble(const Program& program, std::ostream& output);

}  // namespace mephi_vm
