#pragma once

#include "banditvm/program.hpp"
#include <iosfwd>

namespace banditvm {

void run(const Program& program, std::istream& input,
         std::ostream& output, std::ostream* trace = nullptr);

}
