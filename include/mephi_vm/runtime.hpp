#pragma once

#include "mephi_vm/program.hpp"
#include <iosfwd>

namespace mephi_vm {

void run(const Program& program, std::istream& input,
         std::ostream& output, std::ostream* trace = nullptr);

}
