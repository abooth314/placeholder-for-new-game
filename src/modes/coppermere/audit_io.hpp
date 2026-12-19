#pragma once
#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace curved::coppermere::audit {
inline constexpr std::string_view input_header =
    "id,group,body,author_east,author_north,source_height,source_level,expected_wet";

struct Point {
    std::string original;
    int body = 0, expected_wet = -1;
    double east = 0., north = 0., source_height = 0., source_level = 0.;
};

template<class T> T number(const std::string &value) {
    T result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
        !std::isfinite(static_cast<double>(result)))
        throw std::runtime_error("Invalid finite numeric audit CSV field");
    return result;
}

inline std::vector<Point> read_points(const std::filesystem::path &path) {
    std::ifstream stream(path);
    if (!stream)
        throw std::runtime_error("Could not open terrain audit input");
    std::string line;
    const auto next = [&] {
        if (!std::getline(stream, line))
            return false;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.size() > 4096)
            throw std::runtime_error("Terrain audit CSV line exceeds bound");
        return true;
    };
    if (!next() || line != input_header)
        throw std::runtime_error("Unexpected terrain audit CSV header");
    std::vector<Point> points;
    while (next()) {
        if (points.size() == 100000)
            throw std::runtime_error("Terrain audit CSV exceeds 100000 rows");
        std::array<std::string, 8> fields;
        std::size_t offset = 0;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const auto comma = line.find(',', offset);
            if ((i + 1 < fields.size()) != (comma != std::string::npos))
                throw std::runtime_error("Terrain audit CSV requires exactly eight columns");
            fields[i] = line.substr(offset, comma == std::string::npos ? comma : comma - offset);
            offset = comma == std::string::npos ? line.size() : comma + 1;
        }
        if (fields[0].empty() || fields[1].empty() || fields[0].size() > 96 || fields[1].size() > 96)
            throw std::runtime_error("Invalid bounded audit ID/group");
        Point point;
        point.original = line;
        point.body = number<int>(fields[2]);
        point.east = number<double>(fields[3]);
        point.north = number<double>(fields[4]);
        point.source_height = number<double>(fields[5]);
        point.source_level = number<double>(fields[6]);
        point.expected_wet = number<int>(fields[7]);
        if (point.body < 0 || point.body > 19 || point.expected_wet < -1 || point.expected_wet > 1 ||
            std::abs(point.east) > 1000. || std::abs(point.north) > 1000.)
            throw std::runtime_error("Audit point is outside the bounded Coppermere input domain");
        points.push_back(std::move(point));
    }
    if (!stream.eof() || points.empty())
        throw std::runtime_error("Terrain audit CSV is empty or unreadable");
    return points;
}

inline std::ofstream output(const std::filesystem::path &path, const std::filesystem::path &input = {}) {
    if (!input.empty() && std::filesystem::weakly_canonical(path) == std::filesystem::weakly_canonical(input))
        throw std::runtime_error("Audit output must differ from input");
    std::ofstream stream(path);
    if (!stream)
        throw std::runtime_error("Could not open audit output");
    stream << std::setprecision(17);
    return stream;
}

void terrain(const std::filesystem::path &input, const std::filesystem::path &destination);
void liquid_faces(const std::filesystem::path &destination);
void grades(const std::filesystem::path &input, const std::filesystem::path &destination);
} // namespace curved::coppermere::audit
