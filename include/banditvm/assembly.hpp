#pragma once

#include "banditvm/program.hpp"

#include <iosfwd>

namespace banditvm {

void assemble(const std::filesystem::path& input, const std::filesystem::path& output,
              bool as_module = false);
void disassemble(const Program& program, std::ostream& output);

}  // namespace banditvm
