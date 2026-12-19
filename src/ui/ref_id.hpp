#pragma once
#include "sim/entities.hpp"
#include <charconv>
#include <cstdio>
#include <string>
#include <string_view>

namespace curved {
inline std::string format_ref_id(RefId ref) {
    char text[2 + 2 * sizeof(RefId) + 1];
    std::snprintf(text, sizeof(text), "0x%llX", static_cast<unsigned long long>(ref));
    return text;
}

inline bool parse_ref_id(std::string_view token, RefId &ref) {
    int base = 10;
    if (token.starts_with("0x") || token.starts_with("0X")) {
        base = 16;
        token.remove_prefix(2);
    }
    if (token.empty() || token.front() == '-' || token.front() == '+')
        return false;
    const auto end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, ref, base);
    return parsed.ec == std::errc{} && parsed.ptr == end && ref != 0;
}
} // namespace curved
