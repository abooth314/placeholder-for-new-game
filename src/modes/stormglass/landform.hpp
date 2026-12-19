#pragma once
#include "world/terrain.hpp"
#include <string_view>

namespace curved::stormglass {
inline constexpr std::string_view title = "Stormglass Reach";
inline constexpr char session_id[] = "stormglass:reach";
inline constexpr int teams = 2;
inline constexpr double curvature = 256., void_height = -125.;
inline constexpr double source_scale = .65;
struct Site { double east, north, height; };
constexpr Site source(double x, double y, double z) {
    return {-(y - 1569.054688) * source_scale, (x - 2174.782227) * source_scale,
            (z - 1159.508506) * source_scale};
}
struct Landmark {
    const char *id, *name;
    Site building, court, graveyard;
    double yaw;
};
// WMO roots, historical delivery anchors and normal graveyards are separate.
// Source doorway axes differ by model: Mage +X outward; both elven towers
// and the small hut -Y outward; large hut -X outward. Recipe front is -Z.
inline const auto landmarks = authored_landscape_table("stormglass/authored/landform-hpp/landmarks", [] { return std::array{
    Landmark{"archive", "Lumen Archive", source(2284.8444,1732.07878,1190.37988),
             source(2284.48,1731.23,1189.99), source(2355.29785,1683.71399,1173.15369), -1.649336143},
    Landmark{"shattercourt", "Shattercourt", source(2302.73698,1387.33757,1194.98206),
             source(2286.56,1402.36,1197.11), source(2351.21997,1455.63000,1185.32996), 1.464812099},
    Landmark{"copperwake", "Copperwake", source(2046.33,1748.81,1190.02),
             source(2044.28,1729.68,1189.96), source(2013.06189,1677.23804,1182.12573), 0.},
    Landmark{"saffron", "Saffron Spire", source(2050.45573,1372.24382,1192.36292),
             source(2048.83,1393.65,1194.49), source(2012.40344,1455.41235,1172.20178), 1.474803218},
}; });
// Native order is NW, NE, SW, SE; the historical source enum is SW, SE, NE, NW.
// Keep the home pairs explicit so a presentation reorder cannot change AI duty.
inline constexpr std::array<std::array<int, 2>, teams> home_courts{{{0, 1}, {2, 3}}};
struct SpanPlan { const char *id, *name; Site first, last; double width; };
// Ordinary deck fits, independently tilted. WMO roots are below these decks.
inline const auto spans = authored_landscape_table("stormglass/authored/landform-hpp/spans", [] { return std::array{
    SpanPlan{"windcut", "Windcut Span", source(2099.,1737.,1169.5), source(2228.,1757.4,1151.5), 8.8},
    SpanPlan{"paleglass", "Paleglass Crossing", source(2116.,1380.,1163.2), source(2241.,1397.6,1179.), 8.8},
}; });
inline const auto launches = authored_landscape_table("stormglass/authored/landform-hpp/launches", [] { return std::array{source(2523.75610,1596.13025,1242.08444),
                                    source(1803.02087,1539.96704,1243.57370)}; });
inline const auto launch_landings = authored_landscape_table("stormglass/authored/landform-hpp/launch_landings", [] { return std::array{source(2447.,1588.75,1207.0), source(1880.,1541.0,1206.8)}; });
struct AnnexPlan { const char *id; Site origin; double yaw, floor, radius; };
inline const auto annex_plans = authored_landscape_table("stormglass/authored/landform-hpp/annex_plans", [] { return std::array{
    AnnexPlan{"ruined_hut_small",source(2341.52311,1405.86393,1209.22327),-1.082104136,-6.9,7.1},
    AnnexPlan{"ruined_hut_large",source(2261.68424,1358.48698,1210.60461),2.382374429,-11.8,10.2},
    AnnexPlan{"ruined_fragment",source(2329.39616,1410.77018,1203.55042),-3.80481777,0.,0.},
}; });
inline constexpr Site lens = source(2174.782227,1569.054688,1159.508506);
inline const auto neck_north = authored_landscape_table("stormglass/authored/landform-hpp/neck_north", [] { return std::array{lens,source(2210,1575,1158.52),source(2260,1570,1163.56),source(2335,1550,1171.57)}; });
inline const auto neck_south = authored_landscape_table("stormglass/authored/landform-hpp/neck_south", [] { return std::array{lens,source(2130,1570,1155.99),source(2070,1565,1160.57),source(2000,1560,1170.31)}; });
enum class Supply { Swiftness, Renewal, Fury };
inline constexpr unsigned landscape_enum_limit(std::type_identity<Supply>) { return 2; }
struct CachePlan { Site site; Supply type; };
inline const auto caches = authored_landscape_table("stormglass/authored/landform-hpp/caches", [] { return std::array{
    CachePlan{source(2283.70996,1748.87000,1189.70715),Supply::Renewal},
    CachePlan{source(2302.47656,1391.24487,1197.73645),Supply::Swiftness},
    CachePlan{source(2046.46265,1749.16663,1190.01050),Supply::Fury},
    CachePlan{source(2050.46826,1372.20203,1194.56348),Supply::Renewal},
}; });
double survey_height(double east, double north);
double land_rim(double east, double north);
double land_height(double east, double north);
MapRecipe field_recipe();
} // namespace curved::stormglass
