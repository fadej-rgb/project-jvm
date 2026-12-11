#pragma once

#include "mephi_vm/program.hpp"

namespace mephi_vm {

// Checks reachable instructions in each decoded function. Throws std::runtime_error on failure.
void verify(const Program& program);

}  // namespace mephi_vm
