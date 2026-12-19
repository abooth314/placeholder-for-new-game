#pragma once
#include "sim/limits.hpp"
#include "content/matches_content.hpp"
#include <array>
#include <cstdint>

namespace curved::cinderlock {

using Tick = std::uint64_t;
constexpr Tick seconds(unsigned value) {
    return static_cast<Tick>(value * 30);
}
static_assert(limits::step * 30 == 1.);

struct Rules {
    static constexpr int cap = 1500, delivery = 150;
    static constexpr Tick residual = seconds(2), replacement = seconds(8), wave = seconds(24);
    static constexpr Tick prepare = seconds(10), release_delay = 38, berth_open = seconds(3);
    static constexpr Tick points_cast = 75, points_cooldown = seconds(8), points_stagger = 18;
    static constexpr Tick fury_respawn = seconds(100), restoration_respawn = seconds(55);
    static constexpr Tick fury_duration = seconds(38), restoration_duration = seconds(10);
    static constexpr double control_radius = 9.8, control_height = 2.2, points_reach = 2.9;
    static constexpr int meter = 22500, ownership = 6750, death_swing = 4500;
    static constexpr int contested_step = 2 * meter / seconds(50), clear_step = 2 * meter / seconds(15);
    static constexpr std::array opening{Tick{0}, seconds(5), seconds(2)};
    static constexpr std::array<std::array<double, 2>, 3> route_seconds{
        {{181., 234.}, {97., 153.}, {129., 129.}}};
    static constexpr double approach_speed = 2.1;
};

struct RuntimeRules {
    int cap = Rules::cap;
    int delivery = Rules::delivery;
    int meter = Rules::meter;
    int ownership = Rules::ownership;
    int death_swing = Rules::death_swing;
    int contested_step = Rules::contested_step;
    int clear_step = Rules::clear_step;
    Tick residual = Rules::residual;
    Tick replacement = Rules::replacement;
    Tick wave = Rules::wave;
    Tick prepare = Rules::prepare;
    Tick release_delay = Rules::release_delay;
    Tick berth_open = Rules::berth_open;
    Tick points_cast = Rules::points_cast;
    Tick points_cooldown = Rules::points_cooldown;
    Tick points_stagger = Rules::points_stagger;
    Tick fury_respawn = Rules::fury_respawn;
    Tick restoration_respawn = Rules::restoration_respawn;
    Tick fury_duration = Rules::fury_duration;
    Tick restoration_duration = Rules::restoration_duration;
    double control_radius = Rules::control_radius;
    double control_height = Rules::control_height;
    double points_reach = Rules::points_reach;
    double approach_speed = Rules::approach_speed;
    std::array<Tick, 3> opening = Rules::opening;
    std::array<std::array<double, 2>, 3> route_seconds = Rules::route_seconds;
    explicit RuntimeRules(const Catalog &);
};

struct Control {
    std::array<unsigned, 2> occupants{};
    int pressure = 0;
    int threshold = Rules::ownership, bound = Rules::meter, death_award = Rules::death_swing;
    int contested_rate = Rules::contested_step, clear_rate = Rules::clear_step;
    int owner() const;
    void advance(int deaths);
};

struct Score {
    std::array<int, 2> totals{};
    bool complete = false;
    int winner = -1;
    int cap = Rules::cap;
    void add(const std::array<int, 2> &points);
};

} // namespace curved::cinderlock
