#pragma once
// Loading-boundary helper only. Public prepared audio types do not expose JSON.
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
inline nlohmann::json parse_audio_json(std::string_view text) {
    std::vector<std::set<std::string>> objects;
    return nlohmann::json::parse(text, [&](int, nlohmann::json::parse_event_t event, nlohmann::json &value) {
        using Event = nlohmann::json::parse_event_t;
        if (event == Event::object_start) objects.emplace_back();
        else if (event == Event::object_end) objects.pop_back();
        else if (event == Event::key && !objects.back().insert(value.get<std::string>()).second)
            throw std::runtime_error("Duplicate audio JSON field " + value.get<std::string>());
        return true;
    });
}
} // namespace curved
