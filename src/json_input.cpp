#include "json_input.hpp"

#include <istream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace banditvm {

nlohmann::json read_json(std::istream& input) {
    // The JSON lexer treats a raw NUL as end of input, even before trailing data.
    std::string text;
    std::getline(input, text, '\0');
    if (input.bad()) throw std::runtime_error("cannot read JSON");
    if (!input.eof()) throw std::runtime_error("unexpected NUL byte in JSON");

    using Json = nlohmann::json;
    using Event = Json::parse_event_t;
    std::vector<std::unordered_set<std::string>> keys;
    return Json::parse(text, [&](int, Event event, Json& value) {
        if (event == Event::object_start) {
            keys.emplace_back();
        } else if (event == Event::object_end) {
            keys.pop_back();
        } else if (event == Event::key) {
            const auto& key = value.get_ref<const std::string&>();
            if (!keys.back().insert(key).second)
                throw std::runtime_error("duplicate JSON key " + value.dump());
        }
        return true;
    });
}

}  // namespace banditvm
