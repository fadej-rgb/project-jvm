#pragma once

#include "banditvm/program.hpp"

namespace banditvm {

// The caller verifies the program and keeps command input separate from guest input.
int debug(const Program& program, std::string_view path, std::istream& input,
          std::ostream& output, std::istream& commands, std::ostream& diagnostics);

}  // namespace banditvm
