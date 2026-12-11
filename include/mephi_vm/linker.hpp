#pragma once

#include <filesystem>
#include <iosfwd>
#include <string_view>
#include <vector>

namespace mephi_vm {

void link_modules(const std::vector<std::filesystem::path>& inputs,
                  std::string_view entry, std::ostream& output);

}  // namespace mephi_vm
