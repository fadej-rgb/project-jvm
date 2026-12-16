#pragma once

#include "banditvm/program.hpp"

namespace banditvm {

// Checks reachable instructions in each decoded function. Throws std::runtime_error on failure.
void verify(const Program& program);

}  // namespace banditvm
