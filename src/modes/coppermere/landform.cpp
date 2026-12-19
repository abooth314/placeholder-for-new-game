#include "modes/coppermere/landform.hpp"
#include "modes/coppermere/detail_landform.hpp"
#include "modes/coppermere/hydrology.hpp"
#include "modes/coppermere/grade_bounds.hpp"
#include "world/landscape_height_cache.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

namespace curved::coppermere {
namespace {
constexpr double water = main_water_level;
constexpr double ford_depth = 2.15;

struct Point {
    double east, north;
};

struct Yard {
    Location center;
    double width, depth, coverage;
};
const auto yards = authored_landscape_table("coppermere/authored/landform-cpp/yards", [] { return std::array{
    Yard{{-184.5, 130.0, 0.}, 28., 18., .98},
    Yard{{-19.0, -13.0, 0.}, 32., 19., .74},
    Yard{{-149.5, -123.5, 0.}, 25., 15., .71},
    Yard{{137.5, 116.5, 0.}, 26., 15., .93},
    Yard{{128., -156.0, 0.}, 18., 11., .50},
    Yard{camps[0].gate, 20., 10., .77},
    Yard{camps[1].gate, 20., 10., .77},
    Yard{camps[0].muster, 21., 13., .82},
    Yard{camps[1].muster, 21., 13., .82},
}; });

double sq(double x) {
    return x * x;
}

double smooth(double x) {
    x = std::clamp(x, 0., 1.);
    return x * x * (3. - 2. * x);
}

struct Segment {
    constexpr Segment(Point a, Point b)
        : a(a), b(b), de(b.east - a.east), dn(b.north - a.north), inverse_length(1. / (de * de + dn * dn)) {}

    double offset_sq(Point p, double &t) const {
        const double e = p.east - a.east, n = p.north - a.north;
        t = std::clamp((e * de + n * dn) * inverse_length, 0., 1.);
        return sq(e - t * de) + sq(n - t * dn);
    }

    bool near(Point p, double reach) const {
        return p.east >= std::min(a.east, b.east) - reach && p.east <= std::max(a.east, b.east) + reach &&
               p.north >= std::min(a.north, b.north) - reach && p.north <= std::max(a.north, b.north) + reach;
    }

    Point a, b;
    double de, dn, inverse_length;
};

struct Road {
    constexpr Road(Location a, Location b, double width)
        : line({a.east, a.north}, {b.east, b.north}), from(a.height), to(b.height), width(width) {}

    double reach() const {
        return width + 10.;
    }

    Segment line;
    double from, to, width;
};

Road landscape_record(std::type_identity<Road>, const LandscapeValue &v) {
    if(v.kind!=LandscapeValue::Kind::Array||v.array.size()!=3)throw std::runtime_error("Invalid prepared road plan");
    const auto a=landscape_detail::make<Location>(v.array[0]),b=landscape_detail::make<Location>(v.array[1]);
    const auto width=landscape_detail::make<double>(v.array[2]);
    if(width<=0||width>64||std::abs(a.east)>2048||std::abs(a.north)>2048||std::abs(b.east)>2048||std::abs(b.north)>2048)
        throw std::runtime_error("Prepared road plan outside native bounds");
    return Road(a,b,width);
}
LandscapeValue landscape_observe(const Road &v) {
    return landscape_detail::observed_members(Location{v.line.a.east,v.line.a.north,v.from},Location{v.line.b.east,v.line.b.north,v.to},v.width);
}

#include "landform_traces.inc"
#include "perimeter_survey.inc"

class RoadIndex {
  public:
    RoadIndex() {
        for (const auto &road : roads) {
            const auto &a = road.line.a;
            const auto &b = road.line.b;
            for (int n = cell(std::min(a.north, b.north) - road.reach(), south, rows);
                 n <= cell(std::max(a.north, b.north) + road.reach(), south, rows); ++n)
                for (int e = cell(std::min(a.east, b.east) - road.reach(), west, columns);
                     e <= cell(std::max(a.east, b.east) + road.reach(), west, columns); ++e)
                    cells_[n * columns + e].push_back(&road);
        }
    }

    const auto &near(Point p) const {
        return cells_[cell(p.north, south, rows) * columns + cell(p.east, west, columns)];
    }

  private:
    static constexpr int columns = 50, rows = 38;
    static constexpr double west = -408, south = -300, spacing = 16;

    static int cell(double value, double origin, int count) {
        return std::clamp(static_cast<int>((value - origin) / spacing), 0, count - 1);
    }

    std::array<std::vector<const Road *>, columns * rows> cells_;
};

struct RoadSample {
    double strength = 0, height = 0, trail = 0;
};

RoadSample road_at(Point p) {
    const auto &index = landscape_cached("coppermere/road-index", [] { return RoadIndex{}; });
    RoadSample result;
    double total = 0;
    for (const auto *road : index.near(p)) {
        double t;
        const double distance_sq = road->line.offset_sq(p, t);
        if (distance_sq >= sq(road->reach()))
            continue;
        const double distance = std::sqrt(distance_sq);
        const double strength =
            1 - smooth((distance - road->width * .60) / (road->reach() - road->width * .60));
        const double weight = strength / (1 + sq(distance_sq / 12.));
        result.height += weight * std::lerp(road->from, road->to, t);
        total += weight;
        result.strength = std::max(result.strength, strength);
        result.trail =
            std::max(result.trail, 1 - smooth((distance - road->width * .64) / (road->width * .50)));
    }
    if (total > 0)
        result.height /= total;
    return result;
}

using survey::monotone_grade;

double surveyed_grade(Point p) {
    const double e = std::clamp((p.east - survey::west) / survey::spacing, 0., double(survey::width - 1));
    const double n = std::clamp((p.north - survey::south) / survey::spacing, 0., double(survey::rows - 1));
    const int col = static_cast<int>(e), row = static_cast<int>(n);
    const auto row_grade = [&](int r) {
        return survey::station_grade(r,col,e-col);
    };
    return .1 * monotone_grade(row_grade(row - 1), row_grade(row), row_grade(row + 1), row_grade(row + 2),
                               n - row);
}

double outer_survey_grade(Point p, double fallback) {
    const double e = (p.east - outer_west) / outer_spacing;
    const double n = (p.north - outer_south) / outer_spacing;
    if (e < 0. || n < 0. || e > outer_columns - 1 || n > outer_rows - 1)
        return fallback;
    const int col = static_cast<int>(e), row = static_cast<int>(n);
    bool valid = true;
    const auto &rows = outer_heights.values();
    const auto row_grade = [&](int r) {
        const auto &values = rows[std::clamp(r, 0, outer_rows - 1)];
        const auto value = [&](int c) {
            const auto h = values[std::clamp(c, 0, outer_columns - 1)];
            valid &= h != -32768;
            return static_cast<double>(h);
        };
        return monotone_grade(value(col - 1), value(col), value(col + 1), value(col + 2), e - col);
    };
    const double grade = .1 * monotone_grade(row_grade(row - 1), row_grade(row), row_grade(row + 1),
                                             row_grade(row + 2), n - row);
    return valid ? grade : fallback;
}

double mill_hillside(Point p, double height) {
    constexpr double top = -70., bottom = -22.;
    constexpr double length = bottom - top;
    const double across = std::abs(p.east + 224.);
    if (across >= 27. || p.north <= top || p.north >= bottom)
        return height;
    // Continue the northbound grade across the hollow west of the cleft.
    const auto station = [&](double north) { return surveyed_grade({p.east, north}); };
    const double grade = monotone_grade(station(top - length), station(top), station(bottom),
                                        station(bottom + length), (p.north - top) / length);
    const double width = 1 - smooth((across - 13.) / 14.);
    const double ends = smooth((p.north - top) / 9.) * smooth((bottom - p.north) / 9.);
    return height + std::max(0., grade - height) * width * ends;
}

bool inside_outline(Point p, std::span<const Point> outline) {
    bool inside = false;
    for (std::size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++) {
        const auto a = outline[j], b = outline[i];
        if ((a.north > p.north) != (b.north > p.north) &&
            p.east < std::lerp(a.east, b.east, (p.north - a.north) / (b.north - a.north)))
            inside = !inside;
    }
    return inside;
}

// Interior faces of the rock masses around the surveyed basin. The starting
// halls and both camp graveyards sit inside the outer buttresses.
static const LandscapeTable<Point,43> perimeter_points{"coppermere/controls-landform-cpp/perimeter"};
const auto &rim_edges() {
    return landscape_cached("coppermere/landform/rim-edges",[] {
        const auto &perimeter=perimeter_points.values();
        std::vector<Segment> edges;
        edges.reserve(perimeter.size());
        for(std::size_t i=0,j=perimeter.size()-1;i<perimeter.size();j=i++)
            edges.emplace_back(perimeter[j],perimeter[i]);
        return edges;
    });
}

bool inside_boundary(double west, double north) {
    // This rectangle sits entirely inside the fitted perimeter.
    if (std::abs(west) < 210. && north > -164. && north < 170.)
        return true;
    const Point point{-west, north};
    const auto &perimeter = perimeter_points.values();
    if (!inside_outline(point, perimeter))
        return false;
    // Keep an actor's body inside the fitted rim instead of allowing its
    // center to approach the very edge of the polygon. Chart metres here are
    // an admission margin, not a replacement for physical surface distance.
    constexpr double margin = 1.25;
    for (const auto &edge : rim_edges()) {
        if (edge.near(point, margin)) {
            double fraction;
            if (edge.offset_sq(point, fraction) < margin * margin)
                return false;
        }
    }
    return true;
}

double perimeter_grade(Point p, double existing) {
    if (p.east >= -199. && p.east <= 199. && p.north >= -147. && p.north <= 151.)
        return existing;
    double distance_sq = sq(53.);
    const auto &perimeter = perimeter_points.values();
    for (const auto &edge : rim_edges()) {
        if (edge.near(p, 53.)) {
            double fraction;
            distance_sq = std::min(distance_sq, edge.offset_sq(p, fraction));
        }
    }
    // Terrain remains fitted to the original outline; the separate body
    // admission margin must not raise or carve a new ridge in this survey.
    const double distance = std::sqrt(distance_sq) * (inside_outline(p, perimeter) ? -1. : 1.);
    if (distance <= -42.) return existing;
    // The old additive ridge was not in the pinned client. Retain the inner
    // fitted terrain and blend onto the original ADT fans near the outer rim.
    // Roads, interaction pads, foundations and final water beds apply later.
    return std::lerp(existing, outer_survey_grade(p, existing), smooth((distance + 42.) / 25.));
}

double pad(Point p, Location at, double width, double depth, double h, double inner = .38) {
    if (std::abs(p.east - at.east) >= width || std::abs(p.north - at.north) >= depth)
        return h;
    const double d = std::hypot((p.east - at.east) / width, (p.north - at.north) / depth);
    return std::lerp(h, at.height, 1 - smooth((d - inner) / (1 - inner)));
}

double camp_approach(Point p, const Camp &camp, double height) {
    if (std::abs(p.east - camp.gate.east) > 74. || std::abs(p.north - camp.gate.north) > 35.)
        return height;
    const double north_scale = std::cosh(camp.gate.east / curvature_radius);
    const double dx = camp.road.east - camp.gate.east;
    const double dz = (camp.road.north - camp.gate.north) * north_scale;
    const double length = std::hypot(dx, dz);
    const double x = p.east - camp.gate.east;
    const double z = (p.north - camp.gate.north) * north_scale;
    const double along = (x * dx + z * dz) / length;
    const double bend_x = camp.bend.east - camp.road.east;
    const double bend_z = (camp.bend.north - camp.road.north) * north_scale;
    const double bend_length = (bend_x * dx + bend_z * dz) / length;
    const double turn = std::clamp((along - length) / bend_length, 0., 1.);
    const double across = std::abs((x * dz - z * dx - turn * (bend_x * dz - bend_z * dx)) / length);
    const double shoulder = std::lerp(10., 5., smooth((along - 3.) / (length - 3.)));
    const double run = smooth((along + 32.) / 10.) * (1 - smooth((turn - .72) / .28));
    const double width = 1 - smooth((across - shoulder) / 9.);
    double grade = std::lerp(camp.gate.height, camp.road.height, std::clamp(along / length, 0., 1.));
    if (along < 0.)
        grade = std::lerp(camp.gate.height, camp.muster.height, -along / 30.);
    else if (along > length)
        grade = std::lerp(camp.road.height, camp.bend.height, turn);
    // A continuous apron carries the whole opening onto the descending road.
    return std::lerp(height, grade, width * run);
}

struct HallFooting {
    h3::Vec ground, center;
    h3::Frame axes;
};

const auto &hall_footings() {
    static const h3::Space space(curvature_radius);
    const auto &footings = landscape_cached("coppermere/landform/footings/10748", [] {
        std::array<HallFooting, team_count> result;
        for (std::size_t i = 0; i < result.size(); ++i) {
            const auto &hall = camp_halls[i];
            const auto center = camp_hall_origin(space, hall);
            result[i] = {space.ground(center), center, space.frame(center, worksite_heading(space, hall))};
        }
        return result;
    });
    return footings;
}

double hall_footing_distance(const h3::Space &space, std::size_t team, h3::Vec ground) {
    const auto &hall = camp_halls[team];
    const auto &footing = hall_footings()[team];
    const auto offset = space.log(footing.center, ground);
    const double x = space.dot(offset, footing.axes.east), z = space.dot(offset, footing.axes.north);
    return std::hypot(std::max(0., std::abs(x) - hall.half_width), std::max({0., z - hall.front, -z - hall.back}));
}

double worksite_foundations(Point p, double height) {
    static const h3::Space space(curvature_radius);
    // The halls and farm buildings are two different two-row tables
    // of the same type. Alternating between them per height sample
    // evicts the table lookup memo twice. Retain their immutable views
    // in the same catalog cache as the frames and the backing vectors.
    struct Frames {
        h3::Vec center;
        h3::Frame mill, gallery;
        std::span<const Worksite> sites, buildings, halls;
    };
    const auto &frames = landscape_cached("coppermere/landform/worksite-frames", [] {
        const auto &sites = worksites.values();
        const auto center = sites[mill].center.native(space);
        return Frames{center, space.frame(center, worksite_heading(space, sites[mill])),
                      space.frame(space.ground(mine_gallery.native(space)), worksite_heading(space, sites[mine])),
                      sites, farm_outbuildings.values(), camp_halls.values()};
    });
    const auto &mill_center=frames.center;
    const auto &mill_axes=frames.mill;
    static const auto gallery_base = space.ground(mine_gallery.native(space));
    const auto &gallery_axes=frames.gallery;
    const auto apply = [&](const Worksite &site, bool mill_deck = false) {
        if (std::abs(p.east - site.center.east) > 42. || std::abs(p.north - site.center.north) > 42.)
            return;
        const double north_scale = std::cosh(site.center.east / curvature_radius);
        const double e = p.east - site.center.east, n = (p.north - site.center.north) * north_scale;
        const double de = site.entrance.east - site.center.east;
        const double dn = (site.entrance.north - site.center.north) * north_scale;
        const double length = std::hypot(de, dn);
        const double along = (e * de + n * dn) / length;
        const double across = (e * dn - n * de) / length;
        const double outside = std::hypot(std::max({0., along - site.front, -along - site.back}),
                                          std::max(0., std::abs(across) - site.half_width));
        double foundation = site.center.height;
        if (mill_deck && outside < site.blend) {
            const auto base = space.from_fermi(-p.east, p.north);
            // Intersect the ground normal with the same tilted log plane
            // used by the board deck. The grade sits just below the boards.
            for (int i = 0; i < 3; ++i) {
                const auto delta = space.log(mill_center, space.lift(base, foundation));
                foundation += .005 + mill_floor_pitch * space.dot(delta, mill_axes.north) -
                              space.dot(delta, mill_axes.up);
            }
        }
        height = std::lerp(foundation, height, smooth(outside / site.blend));
    };
    for (std::size_t i = 0; i < frames.sites.size(); ++i)
        apply(frames.sites[i], i == mill);
    for (const auto &site : frames.buildings)
        apply(site);
    for (std::size_t i = 0; i < frames.halls.size(); ++i) {
        const auto &hall = frames.halls[i];
        const double reach = i == 1 ? 28. : 24.;
        if (std::abs(p.east - hall.center.east) > reach || std::abs(p.north - hall.center.north) > reach)
            continue;
        const auto base = space.from_fermi(-p.east, p.north);
        const double outside = hall_footing_distance(space, i, base);
        // Keep the sill and the stair toe just above the local grade, then
        // blend into the surveyed hillside and the existing parade ground.
        height = std::lerp(hall.center.height - .12, height, smooth(outside / hall.blend));
    }
    if (std::abs(p.east - mine_gallery.east) < 42. && std::abs(p.north - mine_gallery.north) < 36.) {
        const auto offset = space.log(gallery_base, space.from_fermi(-p.east, p.north));
        const double x = space.dot(offset, gallery_axes.east), z = space.dot(offset, gallery_axes.north);
        const double shoulder = (1. - smooth((std::abs(x) - 9.5) / 8.)) *
                                (1. - smooth((-z - 32.) / 7.)) * smooth((-z - 2.4) / 4.3);
        const double cap = mine_gallery.height + 7.2 + 2.4 * smooth((-z - 10.) / 17.);
        height = std::lerp(height, std::max(cap, height), shoulder);
    }
    return height;
}

struct Shoulder {
    Point center;
    double width, depth, rise;
};
const LandscapeTable<Shoulder,27> shoulders{"coppermere/controls-landform-cpp/shoulders"};

// The many height probes in a lifted step usually see the same empty
// neighborhoods. Cull only disjoint authored bounds, then keep the original
// predicates and application order. Edge cells extend to infinity. The
// independent inspection path always visits all features.
struct ReliefCell {
    std::uint32_t rocks{};
    bool districts{}, camps{}, crossings{}, foundations{}, tunnels{};
};
class ReliefIndex {
    static constexpr int columns = 64, rows = 48;
    static constexpr double west = -384., south = -288., width = 12.;
    static int cell(double value, double origin, int count) {
        return static_cast<int>(std::clamp((value-origin)/width, 0., static_cast<double>(count-1)));
    }
    std::array<ReliefCell, columns*rows> cells_{};

    template<class Center, class Visit>
    void add(Center p, double dx, double dz, Visit visit) {
        // Leave a small numerical margin at exact bin boundaries.
        const int last = cell(p.east+dx+.01, west, columns), top = cell(p.north+dz+.01, south, rows);
        for (int n = cell(p.north-dz-.01, south, rows); n <= top; ++n)
            for (int e = cell(p.east-dx-.01, west, columns); e <= last; ++e)
                visit(cells_[n*columns+e]);
    }

  public:
    ReliefIndex() {
        const auto &ridges = shoulders.values();
        for (std::size_t i = 0; i < ridges.size(); ++i)
            add(ridges[i].center, std::abs(ridges[i].width), std::abs(ridges[i].depth),
                [i](ReliefCell &c){ c.rocks |= 1u << i; });
        for (const auto &site : districts) {
            const auto mark = [](ReliefCell &c){ c.districts = true; };
            add(site.flag, 10., 9., mark);
            add(site.yard, 21., 19., mark);
            add(site.pickup, 7., 7., mark);
        }
        for (const auto &camp : camps) {
            const auto mark = [](ReliefCell &c){ c.camps = true; };
            add(camp.gate, 74., 35., mark);
            add(camp.muster, 21., 16., mark);
            add(camp.yard, 15., 13., mark);
        }
        const auto building = [](ReliefCell &c){ c.foundations = true; };
        for (const auto &site : worksites) add(site.center, 42., 42., building);
        for (const auto &site : farm_outbuildings) add(site.center, 42., 42., building);
        for (const auto &hall : camp_halls) add(hall.center, 28., 28., building);
        add(mine_gallery, 42., 36., building);
        for (const auto &bridge : crossings)
            add(bridge.center, 26., 36., [](ReliefCell &c){ c.crossings = true; });
        for (const auto &mouth : camp_tunnels)
            add(mouth.floor, 14., 14., [](ReliefCell &c){ c.tunnels = true; });
    }
    const ReliefCell &near(Point p) const {
        return cells_[cell(p.north, south, rows)*columns + cell(p.east, west, columns)];
    }
};

double rock_shoulders(Point p, std::uint32_t nearby) {
    if (!nearby) return 0.;
    const auto &ridges = shoulders.values();
    double rise = 0;
    for (; nearby; nearby &= nearby-1) {
        const auto &shoulder = ridges[std::countr_zero(nearby)];
        const double x = p.east - shoulder.center.east, z = p.north - shoulder.center.north;
        if (std::abs(x) >= std::abs(shoulder.width) || std::abs(z) >= std::abs(shoulder.depth)) continue;
        const double e = x / shoulder.width, n = z / shoulder.depth;
        rise += shoulder.rise * sq(std::max(0., 1 - e * e - n * n));
    }
    return rise;
}

double broken_rock(Point p, double grade, bool inspect) {
    // Inspection always samples all four grades. A cell may bypass them
    // only when its entire finite-difference interval has zero exposure.
    if (!inspect) {
        static const survey::FlatExposure flat;
        if (flat(p.east,p.north))
            return 0.;
    }
    // The underlying survey resolves the ridges but smooths the individual
    // buttresses between its stations. Keep this relief on the steep faces.
    const double e = p.east, n = p.north;
    const double east_slope = (surveyed_grade({e + 2.5, n}) - surveyed_grade({e - 2.5, n})) / 5.;
    const double north_slope = (surveyed_grade({e, n + 2.5}) - surveyed_grade({e, n - 2.5})) /
                               (5. * std::cosh(e / curvature_radius));
    const double exposure = smooth((std::hypot(east_slope, north_slope) - .64) / .81);
    // Flat survey regions contribute no broken-rock relief. Avoid evaluating
    // the folds there; the final height receives the same zero contribution.
    if (exposure == 0.)
        return 0.;
    // Folds at two spacings break up the faces between survey stations.
    const double bands = .62 * std::sin(.16 * e + .105 * n + .85 * std::sin(.048 * n)) +
                         .38 * std::sin(.19 * e - .183 * n + .56 * std::cos(.071 * e));
    const double lobes = std::sin(.29 * e - .19 * n + 1.55 * bands);
    const double beds = std::sin(grade * .31 + e * .052 - n * .028);
    return exposure * (2.3 * bands + 1.03 * lobes + .47 * beds);
}

Point field_coordinates(Point p) {
    static const h3::Space space(curvature_radius);
    static const auto center = farm_field.native(space);
    static const auto frame = space.frame(center, field_yaw);
    const auto at = Location{p.east, p.north, farm_field.height}.native(space);
    const auto offset = space.log(center, at);
    return {space.dot(offset, frame.east), space.dot(offset, frame.north)};
}

double field_edges(Point local) {
    return smooth((field_half_width - std::abs(local.east)) / 2.) *
           smooth((field_half_depth - std::abs(local.north)) / 3.);
}

bool near_crop_field(Point p) {
    return std::abs(p.east - farm_field.east) < 30. && std::abs(p.north - farm_field.north) < 25.;
}

double between_crop_rows(Point local) {
    return .5 + .5 * std::cos(local.east * 2 * std::numbers::pi / row_spacing);
}

double field_furrows(Point p) {
    if (!near_crop_field(p))
        return 0.;
    const auto local = field_coordinates(p);
    return -.24 * field_edges(local) * between_crop_rows(local);
}

std::array<double, 2> ground_cover(double west, double north, double trail) {
    const Point p{-west, north};
    double cobbles = trail * .71;
    for (const auto &yard : yards) {
        const double x = std::abs(p.east - yard.center.east) / yard.width;
        const double z = std::abs(p.north - yard.center.north) / yard.depth;
        if (x >= 1. || z >= 1.)
            continue;
        cobbles = std::max(cobbles, yard.coverage * (1. - smooth((std::hypot(x, z) - .23) / .77)));
    }
    double soil = 0.;
    if (near_crop_field(p)) {
        const auto local = field_coordinates(p);
        soil = field_edges(local) * (.68 + .32 * between_crop_rows(local));
    }
    return {cobbles, soil};
}

double crossing_approaches(Point p, double height, bool after_water = false) {
    static const h3::Space space(curvature_radius);
    struct DeckFrame {
        h3::Vec center;
        h3::Frame frame;
        double end_height;
    };
    const auto &decks = landscape_cached("coppermere/landform/decks/19226", [] {
        std::array<DeckFrame, crossings.size()> result{};
        for (std::size_t i = 0; i < crossings.size(); ++i) {
            const auto &crossing = crossings[i];
            const auto center = crossing.center.native(space);
            const auto end = space.offset(center, 0, 0, crossing.half_span(), crossing.yaw);
            result[i] = {center, space.frame(center, crossing.yaw), space.height(end)};
        }
        return result;
    });
    const auto &bridges=crossings.values();
    for (std::size_t i = 0; i < bridges.size(); ++i) {
        const auto &crossing = bridges[i];
        if (after_water && !crossing.refit_dry_approach)
            continue;
        const auto &deck = decks[i];
        const auto c = crossing.center;
        if (std::abs(p.east - c.east) > 26. || std::abs(p.north - c.north) > 36.)
            continue;
        // Compare the landing and deck in the same tangent frame as the structure.
        const auto at = space.from_fermi(-p.east, p.north, c.height);
        const auto offset = space.log(deck.center, at);
        const double side = std::abs(space.dot(offset, deck.frame.east));
        const double run = std::abs(space.dot(offset, deck.frame.north));
        const double end = run - crossing.half_span();
        const double deck_half_width = crossing.half_width();
        const double apron_reach = deck_half_width + 6.;
        if (side < apron_reach && end > -3. && end < 13.) {
            const double shoulder = 1 - smooth((side - deck_half_width) / (apron_reach - deck_half_width));
            const double longitudinal = smooth((end + 3.) / 2.9) * (1 - smooth((end - 2.5) / 10.5));
            const double landing = deck.end_height - .045;
            // Restore the fitted dry approach after the source bed. A mask
            // also contains dry shore triangles; its ID cannot select this.
            // Submerged beds and the zero-depth contour stay untouched.
            double dry = 1.;
            if (after_water) {
                const double level = water_elevation(-p.east, p.north);
                dry = landing > level + .15 ? smooth((height - level - .15) / .85) : 0.;
            }
            height = std::lerp(height, landing, shoulder * longitudinal * dry);
        }
    }
    return height;
}

double height_at_impl(double west, double north, HeightAudit *trace) {
    const Point p{-west, north};
    static_assert(shoulders.size() < 32);
    constexpr ReliefCell all{(1u << shoulders.size())-1, true, true, true, true, true};
    const auto &near = trace || !std::isfinite(west) || !std::isfinite(north) ? all :
        landscape_cached("coppermere/landform/relief-index", [] { return ReliefIndex{}; }).near(p);
    const auto road = road_at(p);
    double height = road.height;
    // A fully weighted road replaces every preceding height contribution.
    // Keep the complete evaluation for the audit, which also observes those
    // intermediate stages, and for the blended shoulders of the road.
    if (road.strength != 1. || trace) {
        const double survey = perimeter_grade(p, surveyed_grade(p));
        const bool lake = water_region(west, north) > 0.;
        height = mill_hillside(p, survey) + rock_shoulders(p, near.rocks);
        if (road.strength < 1.) {
            const double relief = survey >= water + 15. || !lake
                                      ? 1. : smooth((survey - water - 3.) / 12.);
            if (relief > 0.)
                height += relief * broken_rock(p, survey, trace != nullptr);
        }
        height = dry_bank_grade(p.east, p.north, height);
    }
    const double bank_height = height;
    height = std::lerp(height, road.height, road.strength);
    height += field_furrows(p);
    const double road_height = height;
    if (near.crossings) height = crossing_approaches(p, height);
    const double crossing_height = height;
    height = pad(p, mine_cart_bench, 9., 7., height, .42);
    height = pad(p, {193., -155., 8.8}, 23., 15., height, .80);
    const double workpad_height = height;

    // These small pads keep interaction and spawning stable inside the
    // surveyed workyards. The surrounding slopes come from the grade.
    if (near.districts) for (const auto &district : districts) {
        height = pad(p, district.flag, 10., 9., height);
        height = pad(p, district.yard, 21., 19., height, .83);
        height = pad(p, district.pickup, 7., 7., height);
    }
    const double objective_height = height;
    if (near.camps) for (const auto &camp : camps) {
        height = pad(p, camp.muster, 21., 16., height, .52);
        height = pad(p, camp.yard, 15., 13., height);
        height = camp_approach(p, camp, height);
    }
    const double camp_height = height;
    if (near.foundations) height = worksite_foundations(p, height);
    const double foundation_height = height;
    if (near.tunnels) height = detail_height(p.east, p.north, height);
    const double detail_grade = height;
    height = water_bed(p.east, p.north, height);
    const double wet_grade = height;
    if (near.crossings) height = crossing_approaches(p, height, true);
    if (trace)
        *trace = {bank_height, road_height, crossing_height, workpad_height, objective_height,
                  camp_height, foundation_height, detail_grade, wet_grade, height};
    return height;
}

double height_at(double west, double north) {
    thread_local LandscapeHeightCache cache("CURVED_DISABLE_COPPERMERE_HEIGHT_CACHE");
    return cache.height(west, north, [&] { return height_at_impl(west, north, nullptr); });
}

double trail_at(double west, double north) {
    return road_at({-west, north}).trail;
}
double wading_depth(double west, double north) {
    return water_region(west, north) > 0. ? ford_depth : 0.;
}

double strip_center(double) {
    return 0.;
}

double grass_cover(double west, double north, double height) {
    const Point p{-west, north};
    const double trail = road_at(p).trail;
    const double level = water_elevation(west, north);
    if (trail > .47 || in_crop_field(p.east, north) ||
        (height <= level + .10 && water_region(west, north) > 0.))
        return 0.;
    const auto [paving, soil] = ground_cover(west, north, trail);
    if (paving > .43 || soil > .28)
        return 0.;
    for (const auto &district : districts) {
        if (std::hypot(p.east - district.flag.east, north - district.flag.north) < 4.3 ||
            std::hypot(p.east - district.yard.east, north - district.yard.north) < 3.1)
            return 0.;
    }
    for (const auto &worksite : worksites)
        if (std::abs(p.east - worksite.center.east) < worksite.half_width + .4 &&
            std::abs(north - worksite.center.north) < std::max(worksite.front, worksite.back) + .8)
            return 0.;
    for (const auto &hall : camp_halls)
        if (std::abs(p.east - hall.center.east) < 32. && std::abs(north - hall.center.north) < 32.) {
            static const h3::Space space(curvature_radius);
            if (in_camp_hall(space, space.from_fermi(west, north)))
                return 0.;
        }
    // Recurring clusters on meadow and verge ground, with thin edges and
    // breaks between them. Vary the band width and spacing by location.
    const double waves = .5 + .5 * std::sin(west * .31 + north * .17 + 1.6 * std::sin(north * .12)) *
                                   std::sin(north * .29 - west * .13);
    const double colony = smooth((waves - .31) / .51);
    const double wet_bank = (1. - smooth(std::abs(height - water) / 3.5)) * .18;
    const double verge = smooth(trail / .24) * (1. - smooth((trail - .24) / .23));
    return (.045 + .88 * colony + .24 * verge + wet_bank) * (1. - .78 * smooth(trail / .47));
}

std::array<float, 3> regional_color(double west, double north, double height, bool wet, bool road,
                                    std::array<float, 3> color) {
    if (wet || road)
        return color;
    const double east = -west;
    const float grain = static_cast<float>(.022 * std::sin(east * .031 + north * .026) +
                                            .011 * std::cos(east * .091 - north * .073));
    if (color[2] > .28f) {
        // Source views show warm gray bedrock with turf on the benches. Keep
        // the existing slope classification and use a regional observer tint.
        const std::array stone{.445f + grain, .458f + grain, .380f + grain};
        for (std::size_t i = 0; i < color.size(); ++i)
            color[i] = std::lerp(color[i], stone[i], .47f);
        return color;
    }
    // The worked southeastern ground and exposed mill meadow are drier than
    // sheltered banks. This is a procedural interpretation of dated views,
    // not a sample of source texture pixels or a uniform seasonal recolor.
    const double farm_dry = smooth((east - 62.) / 80.) * smooth((-north - 76.) / 65.);
    const double mill_dry = smooth((-east - 110.) / 70.) * smooth((-north - 112.) / 60.);
    const float dry = static_cast<float>(.22 * std::max(farm_dry, mill_dry) *
                                         (1. - smooth((height - 95.) / 45.)));
    const std::array pasture{.435f + grain, .438f + grain, .205f + grain * .5f};
    for (std::size_t i = 0; i < color.size(); ++i)
        color[i] = std::lerp(color[i], pasture[i], dry);
    return color;
}

std::vector<double> stations(double start, double stop, double spacing) {
    std::vector<double> axis;
    for (double value = start; value <= stop; value += spacing)
        axis.push_back(value);
    return axis;
}
} // namespace

bool in_camp_hall(const h3::Space &space, h3::Vec ground) {
    for (std::size_t i = 0; i < camp_halls.size(); ++i) {
        const auto &hall = camp_halls[i];
        const double radius = std::hypot(hall.half_width, std::max(hall.front, hall.back)) + 4.;
        if (-space.dot(hall_footings()[i].ground, ground) < space.distance_limit(radius) &&
            hall_footing_distance(space, i, ground) < .6)
            return true;
    }
    return false;
}

bool in_crop_field(double east, double north) {
    if (!near_crop_field({east, north}))
        return false;
    const auto [x, z] = field_coordinates({east, north});
    return std::abs(x) < field_half_width && std::abs(z) < field_half_depth;
}

std::string_view field_area(double east, double north) {
    // Legacy area labels follow chunk edges. The curved-world chart bends
    // those edges and leaves parent-area gaps between districts.
    const Point point{east, north};
    for (std::size_t i = 0; i < site_count; ++i)
        if (inside_outline(point, district_areas[i]))
            return districts[i].name;
    for (std::size_t i = 0; i < team_count; ++i)
        if (inside_outline(point, camp_areas[i]))
            return camp_halls[i].name;
    return title;
}

double worksite_heading(const h3::Space &space, const Worksite &site) {
    const auto center = space.ground(site.center.native(space));
    const auto axes = space.frame(center);
    const auto ray = space.log(center, space.ground(site.entrance.native(space)));
    return std::atan2(space.dot(ray, axes.east), space.dot(ray, axes.north));
}

h3::Vec mine_section_origin(const h3::Space &space, const MineSection &section) {
    const auto exterior = mine_gallery.native(space);
    const auto yaw = worksite_heading(space, worksites[mine]);
    const auto &first = mine_sections.front();
    const auto landing = space.offset(exterior, first.x, mine_lower_floor, first.z, yaw);
    const auto center = space.offset(exterior, section.x, mine_lower_floor, section.z, yaw);
    // A long exp step at negative height drifts down from the normal-height
    // datum. Seat every lower floor at the descent landing's height.
    return space.lift(space.ground(center), space.height(landing));
}

double mine_section_heading(const h3::Space &space, h3::Vec section) {
    return space.transport_yaw(mine_gallery.native(space), section, worksite_heading(space, worksites[mine]));
}

HeightAudit inspect_height(double native_east, double north) {
    HeightAudit trace{};
    height_at_impl(native_east, north, &trace);
    return trace;
}

MapRecipe field_recipe(bool grass_blades) {
    MapRecipe recipe;
    recipe.id = "coppermere:field";
    recipe.name = title;
    recipe.radius = 650;
    recipe.rivers = 1;
    recipe.water_level = water;
    recipe.grass = {.355f, .403f, .162f};
    recipe.water = {.155f, .29f, .285f};
    recipe.road_color = {.45f, .425f, .31f};
    recipe.fog_density = .00165;
    recipe.fog_color = {.475f, .581f, .627f};
    recipe.ambient_light = 1.04;
    recipe.underground_light = .46;
    recipe.daylight_sky = true;
    recipe.layout =
        TerrainLayout{.homes = {{-camps[0].muster.east, camps[0].muster.north},
                                {-camps[1].muster.east, camps[1].muster.north},
                                {-districts[stable].flag.east, districts[stable].flag.north}},
                      .height = height_at,
                      .trail = trail_at,
                      .strip = FermiStrip{strip_center, stations(-435, 465, 4.0), stations(-287, 297, 3.5)},
                      .shallow_depth = wading_depth,
                      .water_region = water_region,
                      .water_elevation = water_elevation,
                      .excavations = {{{-mine_gallery.east, mine_gallery.north, mine_gallery.height},
                                       worksite_heading(h3::Space(curvature_radius), worksites[mine]),
                                       {{-8.4, 8.4, -34., 5.}, {-7., 7., -7.6, 5.}, -3.3, 4.4}}},
                      .ground_cover = ground_cover,
                      .grass_cover = grass_cover,
                      .grass_blades = grass_blades,
                      .inside_boundary = inside_boundary,
                      .surface_color = regional_color};
    const h3::Space space(curvature_radius);
    recipe.layout->liquid_triangles = water_surfaces(space);
    recipe.layout->surface_detail = water_detail;
    recipe.layout->surface_detail_passes = 7;
    recipe.layout->parallel_terrain_sight = true;
    for (const auto &crossing : crossings) {
        const auto center = crossing.center.native(space);
        recipe.layout->structure_portals.push_back({
            space.ground(space.offset(center, 0, 0, -crossing.half_span() - 2., crossing.yaw)),
            space.ground(space.offset(center, 0, 0, crossing.half_span() + 2., crossing.yaw))});
    }
    for (std::size_t i = 1; i < mine_sections.size(); ++i) {
        const auto &section = mine_sections[i];
        const auto center = mine_section_origin(space, section);
        recipe.layout->excavations.push_back(
            {space.fermi(center), mine_section_heading(space, center),
             {.bounds = section.cut, .opening = {}, .bottom = -1.1,
              .ceiling = i == mine_sections.size() - 1 ? 10.1 : 7.4, .open_to_surface = false}});
    }
    for (const auto &mouth : camp_tunnels) {
        recipe.layout->excavations.push_back(
            {space.fermi(mouth.floor.native(space)), mouth.yaw,
             {.bounds = {-3.43, 3.43, -2.3, 3.1}, .opening = {-3.43, 3.43, -2.3, 3.1},
              .bottom = -.65, .ceiling = 5.65}});
        recipe.layout->excavations.push_back(
            {space.fermi(mouth.floor.native(space)), mouth.yaw,
             {.bounds = {-3.43, 3.43, -7.2, -2.2}, .opening = {},
              .bottom = -.65, .ceiling = 5.55, .open_to_surface = false}});
    }
    return retain_landscape(std::move(recipe));
}

} // namespace curved::coppermere
