#include "modes/valley/atlas.hpp"
#include "modes/valley/battlefield.hpp"
#include "modes/valley/landform.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <stdexcept>
#include <tuple>

namespace curved::valley {
namespace {

struct Point { double x, y; };
constexpr Point center{680., 782.};
constexpr double pixels_per_metre = .56;
constexpr const char *gold = "#ffc783", *bridge_blue = "#a4ddfc", *landmark_purple = "#dbc3ff";

Point chart(double east, double north) {
    return {center.x + east * pixels_per_metre, center.y - north * pixels_per_metre};
}

std::string xml(std::string_view value) {
    std::string escaped;
    for (const char c : value) {
        switch (c) {
        case '&': escaped += "&amp;"; break;
        case '<': escaped += "&lt;"; break;
        case '>': escaped += "&gt;"; break;
        case '"': escaped += "&quot;"; break;
        default: escaped += c; break;
        }
    }
    return escaped;
}

enum class Mark { Graveyard, Tower, Mine, General, Captain, Structure, Bridge, Landmark };

struct Feature {
    Point at;
    std::string name;
    Mark mark;
    int team;
};

const char *ink(const Feature &feature) {
    if (feature.mark == Mark::Bridge)
        return bridge_blue;
    if (feature.mark == Mark::Structure)
        return "#e2eaf2";
    if (feature.mark == Mark::Landmark)
        return landmark_purple;
    return feature.team == 0 ? "#8cc7ff" : feature.team == 1 ? "#ffa18d" : "#ffdb96";
}

void mark(std::ostream &out, Point at, Mark kind, const char *fill, double size) {
    out << "<g transform=\"translate(" << at.x << ' ' << at.y << ") scale(" << size
        << ")\" fill=\"" << fill << "\" stroke=\"#132338\" stroke-width=\"1.35\">";
    switch (kind) {
    case Mark::Graveyard: out << R"(<path d="M0 -7 7 0 0 7 -7 0Z"/>)"; break;
    case Mark::Tower: out << R"(<path d="M-7 -6h4v3h6v-3h4V7H-7Z"/>)"; break;
    case Mark::Mine: out << R"(<path d="M0 -7 7 6H-7Z"/>)"; break;
    case Mark::General: out << R"(<path d="M-8 -4 -4 -8 4 -8 8 -4 8 4 4 8 -4 8 -8 4Z"/><circle r="2.5" fill="#132338"/>)"; break;
    case Mark::Captain: out << R"(<circle r="6"/><path d="M-3 0h6M0 -3v6" fill="none"/>)"; break;
    case Mark::Bridge: out << R"(<path d="M-6 -4h12v8H-6Z"/><path d="M-6 0h12" fill="none"/>)"; break;
    case Mark::Structure: out << R"(<path d="M-6 1 0 -5 6 1V6H-6Z"/>)"; break;
    case Mark::Landmark: out << R"(<path d="M0 -8 2.8 -2.8 8 0 2.8 2.8 0 8 -2.8 2.8 -8 0 -2.8 -2.8Z"/>)"; break;
    }
    out << "</g>\n";
}

template<class EastAt>
void route(std::ostream &out, double begin, double end, const EastAt &east_at, const char *style) {
    out << "<polyline class=\"" << style << "\" points=\"";
    const int count = std::max(1, static_cast<int>(std::ceil((end - begin) / 2.)));
    for (int i = 0; i <= count; ++i) {
        const double north = std::lerp(begin, end, static_cast<double>(i) / count);
        const auto p = chart(east_at(north), north);
        out << p.x << ',' << p.y << ' ';
    }
    out << "\"/>\n";
}

void labels(std::ostream &out, std::vector<Feature> features, bool right) {
    std::stable_sort(features.begin(), features.end(), [](const auto &a, const auto &b) { return a.at.y < b.at.y; });
    std::vector<double> positions;
    double previous = 143.;
    for (const auto &feature : features) {
        previous = std::max(previous + 30., feature.at.y);
        positions.push_back(previous);
    }
    double next = 1390.;
    for (auto at = positions.rbegin(); at != positions.rend(); ++at) {
        *at = std::min(*at, next - 30.);
        next = *at;
    }
    const double rule = right ? 1004. : 356.;
    for (std::size_t i = 0; i < features.size(); ++i) {
        const auto &feature = features[i];
        const auto tint = ink(feature);
        const auto y = positions[i];
        out << "<path class=\"leader\" stroke=\"" << tint << "\" d=\"M" << feature.at.x << ' ' << feature.at.y
            << " L" << (right ? 954. : 406.) << ' ' << y << " H" << rule << "\"/>\n";
        mark(out, {rule + (right ? 14. : -14.), y}, feature.mark, tint, .74);
        out << "<text class=\"place\" x=\"" << rule + (right ? 29. : -29.) << "\" y=\"" << y + 5.
            << "\" text-anchor=\"" << (right ? "start" : "end") << "\">" << xml(feature.name) << "</text>\n";
    }
}

bool building(std::string_view visual) {
    constexpr std::array types{"core:castle", "core:house", "core:frontier_hall", "core:wayhouse",
                               "core:river_forge", "core:road_shrine", "core:caravan_lodge", "valley:gatehouse",
                               "valley:mine", "valley:mine_gallery", "valley:bunker", "core:watchtower",
                               "valley:southern_tower", "valley:southern_hall", "valley:grave_arch"};
    return std::find(types.begin(), types.end(), visual) != types.end();
}

void groves(std::ostream &out, const Battlefield &field) {
    struct Stand {
        double east = 0, north = 0;
        unsigned count = 0;
    };
    std::map<std::pair<int, int>, Stand> stands;
    constexpr std::array trees{"core:tree_pine", "valley:rime_pine", "valley:ridge_pine", "valley:shelf_fir"};
    for (const auto &prop : field.props) {
        if (!prop.enabled || std::find(trees.begin(), trees.end(), prop.visual) == trees.end())
            continue;
        const auto [east, north, height] = field.terrain.space().fermi(prop.position);
        auto &stand = stands[{static_cast<int>(std::floor(east / 34)), static_cast<int>(std::floor(north / 34))}];
        stand.east += east;
        stand.north += north;
        ++stand.count;
    }
    out << "<g aria-label=\"Pine groves\" fill=\"#244d54\" opacity=\".62\">\n";
    for (const auto &[cell, stand] : stands) {
        if (stand.count < 3)
            continue;
        const auto p = chart(stand.east / stand.count, stand.north / stand.count);
        out << "<path transform=\"translate(" << p.x << ' ' << p.y
            << ")\" d=\"M-5 4 -1 -3 3 4ZM0 2 3 -4 7 2Z\"/>\n";
    }
    out << "</g>\n";
}

} // namespace

void write_atlas(const Battlefield &field, const std::filesystem::path &path) {
    if (!path.parent_path().empty())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(1);
    out << R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1360 1536" role="img" aria-labelledby="title description">
<title id="title">Rimegate Valley tactical atlas</title>
<desc id="description">North-up chart of Rimegate Valley with roads, side trails, back passages, crossings, landmarks and objectives.</desc>
<defs>
  <pattern id="grid" width="56" height="56" x="8" y="-2" patternUnits="userSpaceOnUse">
    <path d="M56 0H0V56" fill="none" stroke="#7795ad" stroke-width=".6" opacity=".24"/>
  </pattern>
  <linearGradient id="water" x2="0" y2="1"><stop stop-color="#192d43"/><stop offset="1" stop-color="#142235"/></linearGradient>
  <style>
    text{font-family:Inter,'Segoe UI',sans-serif;fill:#e8eef4}
    .sub{font-size:17px;fill:#abc0d3}
    .place{font-size:17px;font-weight:600}
    .legend{font-size:17px}
    .leader{fill:none;stroke-width:1;opacity:.50}
    .road-base,.road,.shelf,.bridge,.passage-base,.passage{fill:none;stroke-linecap:round;stroke-linejoin:round}
    .road-base{stroke:#49342d;stroke-width:6.3}
    .road{stroke:#ffc783;stroke-width:3.4}
    .shelf{stroke:#74e2da;stroke-width:2.1;stroke-dasharray:4 3}
    .bridge{stroke:#a4ddfc;stroke-width:4.8}
    .passage-base{stroke:#30263e;stroke-width:5.3}
    .passage{stroke:#dbc3ff;stroke-width:2.9}
  </style>
</defs>
<rect width="1360" height="1536" fill="#101c2a"/>
<rect x="24" y="24" width="1312" height="1488" rx="17" fill="none" stroke="#314962"/>
<text x="58" y="83" font-size="46" font-family="Georgia,serif" font-weight="600">Rimegate Valley</text>
<text class="sub" x="60" y="119">Tactical atlas  ·  Northwatch Keep to Cinderhold</text>
<path d="M60 145H1300M60 1395H1300" stroke="#3a536b"/>
<rect x="412" y="170" width="536" height="1202" rx="12" fill="url(#water)" stroke="#3a536b"/>
<rect x="413" y="171" width="534" height="1200" rx="11" fill="url(#grid)"/>
<text class="legend" x="1266" y="71" text-anchor="middle">N</text>
<path d="M1266 81l-8 19 8 -4 8 4Z" fill="#cee9ff"/>
)SVG";
    const auto &space = field.terrain.space();
    const auto project = [&](h3::Vec point) {
        const auto [east, north, height] = space.fermi(point);
        return chart(east, north);
    };
    constexpr int rows = 212, columns = 50;
    out << "<g aria-label=\"Terrain relief\" shape-rendering=\"crispEdges\">\n";
    for (int row = 0; row < rows; ++row) {
        const double a = std::lerp(-north_limit, north_limit, static_cast<double>(row) / rows);
        const double b = std::lerp(-north_limit, north_limit, static_cast<double>(row + 1) / rows);
        for (int col = 0; col < columns; ++col) {
            const double x = std::lerp(-east_limit, east_limit, static_cast<double>(col) / columns);
            const double z = std::lerp(-east_limit, east_limit, static_cast<double>(col + 1) / columns);
            const double north = (a + b) * .5;
            const auto p = space.from_fermi(road_center(north) + (x + z) * .5, north);
            const auto sample = field.terrain.sample(p);
            const double altitude = std::clamp(sample.height / 177., 0., 1.);
            const double light = sample.walkable ? 1. : .77;
            const auto color = [&](int low, int high) { return static_cast<int>(std::lerp(low, high, altitude) * light); };
            const std::array points{chart(road_center(a) + x, a), chart(road_center(a) + z, a),
                                    chart(road_center(b) + z, b), chart(road_center(b) + x, b)};
            out << "<polygon points=\"";
            for (const auto &corner : points)
                out << corner.x << ',' << corner.y << ' ';
            if (sample.water)
                out << "\" fill=\"#3e7893\"/>\n";
            else
                out << "\" fill=\"rgb(" << color(89, 222) << ',' << color(120, 233) << ','
                    << color(143, 242) << ")\"/>\n";
        }
    }
    out << "</g>\n";
    groves(out, field);
    out << "<g aria-label=\"Roads and crossings\">\n";
    route(out, -1021, 1021, road_center, "road-base");
    route(out, -1021, 1021, road_center, "road");
    for (const double side : {-1., 1.}) {
        for (const bool east_bank : {false, true}) {
            const auto [first, last] = shelf_trail_stations(east_bank);
            route(out, side > 0 ? first : -last, side > 0 ? last : -first, [&](double north) {
                return road_center(north) + shelf_trail_offset(north, east_bank).value_or(0.);
            }, "shelf");
        }
        const auto bridge_approach = [&](double north) { return road_center(north) + side * frostbrook_bridge_east; };
        route(out, -20, 20, bridge_approach, "shelf");
        route(out, -7.4, 7.4, bridge_approach, "bridge");
    }
    for (const auto &trail : frostbrook_approaches())
        for (std::size_t i = 1; i < trail.size(); ++i) {
            const auto [ax, az] = trail[i - 1];
            const auto [bx, bz] = trail[i];
            route(out, std::min(az, bz), std::max(az, bz),
                  [&](double north) { return std::lerp(ax, bx, (north - az) / (bz - az)); }, "shelf");
        }
    for (const auto &passage : passages()) {
        out << "<g><title>" << xml(passage.name) << " passage</title>\n";
        const auto east_at = [&](double north) { return passage_section(passage, north).east; };
        route(out, passage.knots.front().north, passage.knots.back().north, east_at, "passage-base");
        route(out, passage.knots.front().north, passage.knots.back().north, east_at, "passage");
        out << "</g>\n";
    }
    out << "</g>\n";
    std::vector<Feature> left, right;
    const auto add = [&](h3::Vec position, std::string name, Mark kind, int team, bool annotate) {
        Feature feature{project(position), std::move(name), kind, team};
        out << "<g><title>" << xml(feature.name) << "</title>\n";
        mark(out, feature.at, kind, ink(feature), kind == Mark::Structure ? .54 : .86);
        out << "</g>\n";
        if (annotate) {
            const auto [east, north, height] = space.fermi(position);
            const bool right_side = kind == Mark::General || kind == Mark::Captain ? team == 1 :
                                     east - road_center(north) > 0;
            (right_side ? right : left).push_back(std::move(feature));
        }
    };
    for (const auto &object : field.props) {
        if (!object.enabled)
            continue;
        if (object.visual == "valley:bridge_deck") {
            add(object.position, space.fermi(object.position)[0] > 0 ? "East Frostbrook Bridge" : "West Frostbrook Bridge",
                Mark::Bridge, -1, true);
        } else if (building(object.visual)) {
            constexpr std::array names{"core:castle", "core:frontier_hall", "valley:gatehouse"};
            const bool major = std::find(names.begin(), names.end(), object.visual) != names.end();
            add(object.position, object.name, Mark::Structure, object.faction,
                major || object.name == "Frostbrook chapel" || object.name == "Crossing keeper's lodge" ||
                object.name == "Pine Shelf shelter" || object.name == "Long Ridge shelter");
        }
    }
    for (const auto &site : field.sites) {
        const auto kind = site.kind == SiteKind::Tower ? Mark::Tower :
                          site.kind == SiteKind::Mine ? Mark::Mine : Mark::Graveyard;
        add(site.flag, site.name, kind, site.owner, true);
    }
    for (const auto &passage : passages())
        add(field.landmark_point(passage), std::string(passage.name), Mark::Landmark, -1, true);
    for (int team = 0; team < team_count; ++team) {
        const auto &home = field.strongholds[team];
        add(home.general, team == 0 ? "Iron Banner general" : "Ashen Court general", Mark::General, team, true);
        add(home.captain, team == 0 ? "Iron Banner captain" : "Ashen Court captain", Mark::Captain, team, true);
    }
    labels(out, std::move(left), false);
    labels(out, std::move(right), true);
    out << R"SVG(<g class="legend">
  <path d="M62 1434h33" class="road"/>
  <text x="106" y="1440">Main road</text>
  <path d="M230 1434h33" class="shelf"/>
  <text x="274" y="1440">Side trail</text>
  <path d="M381 1434h33" class="passage"/>
  <text x="425" y="1440">Back passage</text>
  <path d="M543 1434h33" class="bridge"/>
  <text x="587" y="1440">Bridge deck</text>
  <path d="M708 1439l4 -7 4 7Zm5 -2 3 -6 4 6Z" fill="#83acae"/>
  <text x="728" y="1440">Pine grove</text>
  <text x="935" y="1440" class="sub">Scale along the north reference axis</text>
  <path d="M935 1460v8h112v-8" stroke="#d7e7f3" fill="none"/>
  <text x="1058" y="1470">200 m</text>
  <circle cx="1180" cy="1465" r="5" fill="#8cc7ff"/><text x="1192" y="1471">Iron</text>
  <circle cx="1242" cy="1465" r="5" fill="#ffa18d"/><text x="1254" y="1471">Ashen</text>
</g>
)SVG";
    for (const auto &[kind, name, x] : std::array{
             std::tuple{Mark::Graveyard, "Graveyard", 68.}, std::tuple{Mark::Tower, "Tower flag", 236.},
             std::tuple{Mark::Mine, "Mine flag", 388.}, std::tuple{Mark::Structure, "Structure", 553.},
             std::tuple{Mark::General, "General", 711.}, std::tuple{Mark::Landmark, "Landmark", 833.}}) {
        const auto tint = kind == Mark::Structure ? "#e2eaf2" : kind == Mark::Landmark ? landmark_purple : gold;
        mark(out, {x, 1467.}, kind, tint, .78);
        out << "<text class=\"legend\" x=\"" << x + 15. << "\" y=\"1473\">" << name << "</text>\n";
    }
    out << "</svg>\n";
    if (!out)
        throw std::runtime_error("Could not write the Rimegate Valley atlas");
}

} // namespace curved::valley
