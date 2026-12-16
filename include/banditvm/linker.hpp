#pragma once

#include <filesystem>
#include <iosfwd>
#include <string_view>
#include <vector>

namespace banditvm {

void link_modules(const std::vector<std::filesystem::path>& inputs,
                  std::string_view entry, std::ostream& output);

}  // namespace banditvm
