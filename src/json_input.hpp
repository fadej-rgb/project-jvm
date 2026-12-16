#pragma once

#include <iosfwd>
#include <nlohmann/json_fwd.hpp>

namespace mephi_vm {

// Shared by the executable and object module readers.
nlohmann::json read_json(std::istream& input);

}  // namespace mephi_vm
