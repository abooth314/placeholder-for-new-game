#include "world/terrain.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <future>
#include <limits>
#include <map>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace curved {
namespace {
double angle_fraction(h3::Vec p) {
    const double fraction = std::atan2(p.z, p.x) / (2 * std::numbers::pi);
    return fraction < 0 ? fraction + 1 : fraction;
}
} // namespace
void Terrain::build_rings() {
    // Uniform Klein cells become extremely long in physical metres near the
    // rim. Keep radial and circumferential steps short in the native metric.
    constexpr double turn = 2 * std::numbers::pi;
    const double spacing_scale = std::max(.5, feature_scale_);
    const int count = static_cast<int>(std::ceil(playable_radius_ / (3.0 * spacing_scale)));
    ring_spacing_ = playable_radius_ / count;
    std::vector<std::array<int, 2>> edges;
    auto add = [&](h3::Vec base) {
        const auto s = sample(base);
        nodes_.push_back({base, space_.lift(base, s.height), s, {}});
    };
    add(h3::origin());
    rings_.push_back({0, 1});
    for (int i = 1; i <= count; ++i) {
        const double radial = ring_spacing_ * i;
        if (recipe_.closed_ground && i == count) {
            const auto inner = rings_.back();
            const auto pole = static_cast<int>(nodes_.size());
            add({-1, 0, 0, 0});
            rings_.push_back({pole, 1});
            for (int j = 0; j < inner.count; ++j) {
                triangles_.push_back({{inner.first + j, inner.first + (j + 1) % inner.count, pole}});
                edges.push_back({inner.first + j, pole});
            }
            break;
        }
        const double perimeter = turn * space_.radius() * space_.sine(radial / space_.radius());
        const Ring outer{static_cast<int>(nodes_.size()),
                         std::max(6, static_cast<int>(std::ceil(perimeter / (2.8 * spacing_scale))))};
        const auto inner = rings_.back();
        rings_.push_back(outer);
        for (int j = 0; j < outer.count; ++j)
            add(space_.point(radial, turn * j / outer.count));
        for (int j = 0; j < outer.count; ++j)
            edges.push_back({outer.first + j, outer.first + (j + 1) % outer.count});
        if (i == 1) {
            for (int j = 0; j < outer.count; ++j) {
                triangles_.push_back({{0, outer.first + (j + 1) % outer.count, outer.first + j}});
                edges.push_back({0, outer.first + j});
            }
            continue;
        }
        int a = 0, b = 0;
        auto in = [&] { return inner.first + a % inner.count; };
        auto out = [&] { return outer.first + b % outer.count; };
        edges.push_back({in(), out()});
        // Stitch successive rings in increasing angle. Emit a native edge
        // once, independently of the pair of render triangles sharing it.
        while (a < inner.count || b < outer.count) {
            if (b < outer.count && (a == inner.count || (b + 1) * inner.count <= (a + 1) * outer.count)) {
                const int previous = out();
                ++b;
                triangles_.push_back({{in(), out(), previous}});
            } else {
                const int previous = in();
                ++a;
                triangles_.push_back({{previous, in(), out()}});
            }
            if (a < inner.count || b < outer.count)
                edges.push_back({in(), out()});
        }
    }
    connect_edges(edges);
}

void Terrain::clip_ground_rim() {
    const auto &layout = *recipe_.layout;
    const auto rim = [&](double east, double north) {
        const double ground = layout.ground_rim ? layout.ground_rim(east, north) : 1.;
        return layout.suspended_land ? std::min(ground, layout.suspended_land->rim(east, north)) : ground;
    };
    std::vector<std::array<double, 2>> chart;
    std::vector<double> values;
    chart.reserve(nodes_.size());
    values.reserve(nodes_.size());
    for (const auto &node : nodes_) {
        const auto p = space_.fermi_ground(node.base);
        chart.push_back(p);
        values.push_back(rim(p[0], p[1]));
    }
    std::map<std::pair<int, int>, int> cuts;
    const auto crossing = [&](int inside, int outside) {
        const auto [entry, inserted] = cuts.try_emplace(std::minmax(inside, outside), 0);
        if (inserted) {
            const auto &a = chart[inside], &b = chart[outside];
            double low = 0, high = 1;
            for (int i = 0; i < 16; ++i) {
                const auto t = (low + high) * .5;
                if (rim(std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t)) > 0.)
                    low = t;
                else
                    high = t;
            }
            // Leave this shared top/bottom vertex on the zero-thickness side.
            const auto base = space_.from_fermi(std::lerp(a[0], b[0], high), std::lerp(a[1], b[1], high));
            const auto s = sample(base);
            entry->second = static_cast<int>(nodes_.size());
            nodes_.push_back({base, space_.lift(base, s.height), s, {}});
        }
        return entry->second;
    };
    std::vector<Triangle> surface;
    surface.reserve(triangles_.size());
    for (const auto &triangle : triangles_) {
        std::array<int, 4> polygon{};
        std::size_t count = 0;
        for (int i = 0; i < 3; ++i) {
            const int a = triangle.nodes[i], b = triangle.nodes[(i + 1) % 3];
            const bool in_a = values[a] > 0., in_b = values[b] > 0.;
            if (in_a)
                polygon[count++] = a;
            if (in_a != in_b)
                polygon[count++] = in_a ? crossing(a, b) : crossing(b, a);
        }
        for (std::size_t i = 1; i + 1 < count; ++i)
            surface.push_back({{polygon[0], polygon[i], polygon[i + 1]}});
    }
    triangles_ = std::move(surface);
}

void Terrain::connect_edges(std::span<const std::array<int, 2>> edges) {
    constexpr unsigned max_lanes = 4;
    const auto lanes = std::clamp(std::thread::hardware_concurrency(), 1u, max_lanes);
    if (lanes == 1 || edges.size() < 2048) {
        for (const auto &[a, b] : edges)
            connect_nodes(a, b);
        return;
    }

    // Check the same native segments and distances in parallel. Publish edges
    // in their original order so route tie-breaking and replay stay stable.
    std::vector<std::optional<double>> lengths(edges.size());
    const auto check = [&](unsigned lane) {
        const auto end = edges.size() * (lane + 1) / lanes;
        for (auto i = edges.size() * lane / lanes; i < end; ++i)
            lengths[i] = edge_length(edges[i][0], edges[i][1]);
    };
    std::array<std::future<void>, max_lanes - 1> workers;
    for (unsigned lane = 1; lane < lanes; ++lane)
        workers[lane - 1] = std::async(std::launch::async | std::launch::deferred, check, lane);
    check(0);
    for (unsigned lane = 1; lane < lanes; ++lane)
        workers[lane - 1].get();
    for (std::size_t i = 0; i < edges.size(); ++i)
        if (lengths[i])
            add_edge(edges[i][0], edges[i][1], *lengths[i]);
}

void Terrain::join_structure_domains() {
    if (!recipe_.layout || recipe_.layout->structure_portals.empty())
        return;
    // These labels are a conservative admission domain for the later World
    // structure graph. No terrain edge or support is manufactured across water.
    for (const auto &portal : recipe_.layout->structure_portals) {
        std::array<int, 2> components{};
        for (unsigned side = 0; side < 2; ++side) {
            const auto p = surface(portal[side]);
            const int node = nearest(p);
            if (!legal(p) || !segment_legal(p, nodes_[node].point))
                throw std::invalid_argument("Structure portal has no legal terrain landing");
            components[side] = components_[node];
        }
        if (components[0] == components[1])
            continue;
        const int keep = std::min(components[0], components[1]),
                  replace = std::max(components[0], components[1]);
        for (auto &component : components_)
            if (component == replace)
                component = keep;
    }
}
template <class Project, class Unproject, class Candidate>
void Terrain::clip_opening(const std::array<double, 4> &opening, Project project, Unproject unproject,
                           Candidate candidate, std::vector<std::array<int, 3>> *rim) {
    struct Vertex {
        std::array<double, 2> coordinate;
        int id;
        unsigned edge_mask = 0;
    };
    using Polygon = std::vector<Vertex>;
    using Edge = std::pair<int, int>;
    constexpr double epsilon = 1e-8;
    const auto add_vertex = [&](const std::array<double, 2> &coord) {
        const auto base = unproject(coord);
        const auto sample_at_base = sample(base);
        const auto id = static_cast<int>(nodes_.size());
        nodes_.push_back({base, space_.lift(base, sample_at_base.height), sample_at_base, {}});
        return Vertex{coord, id};
    };
    const auto emit = [&](const Polygon &polygon, std::vector<Triangle> &result) {
        if (polygon.size() == 3) {
            result.push_back({{polygon[0].id, polygon[1].id, polygon[2].id}});
            return;
        }
        // A centre fan retains every collinear split on the boundary.
        std::array<double, 2> center{};
        for (const auto &point : polygon)
            for (int axis = 0; axis < 2; ++axis)
                center[axis] += point.coordinate[axis] / polygon.size();
        const int hub = add_vertex(center).id;
        for (std::size_t i = 0; i < polygon.size(); ++i)
            result.push_back({{hub, polygon[i].id, polygon[(i + 1) % polygon.size()].id}});
    };
    std::map<std::array<int, 3>, Vertex> hits;
    std::map<Edge, std::vector<Vertex>> edge_splits;
    std::map<std::size_t, std::vector<Triangle>> replacements;
    for (std::size_t index = 0; index < triangles_.size(); ++index) {
        const auto &triangle = triangles_[index];
        if (!candidate(triangle))
            continue;
        std::array<Vertex, 3> original;
        for (unsigned i = 0; i < 3; ++i) {
            const int id = triangle.nodes[i];
            original[i] = {project(nodes_[id].base), id, (1u << i) | (1u << ((i + 2) % 3))};
        }
        const auto [x0, x1] =
            std::minmax({original[0].coordinate[0], original[1].coordinate[0], original[2].coordinate[0]});
        const auto [z0, z1] =
            std::minmax({original[0].coordinate[1], original[1].coordinate[1], original[2].coordinate[1]});
        if (x1 <= opening[0] || x0 >= opening[1] || z1 <= opening[2] || z0 >= opening[3])
            continue;
        std::vector<Polygon> pieces;
        pieces.emplace_back(original.begin(), original.end());
        // Split both sides of each boundary so adjacent pieces also share
        // the segments introduced by subsequent boundaries.
        for (int edge = 0; edge < 4; ++edge) {
            const int axis = edge / 2;
            const double boundary = opening[edge];
            const auto side = [&](const Vertex &v) { return v.coordinate[axis] - boundary; };
            std::vector<Polygon> partition;
            for (auto &polygon : pieces) {
                const auto has_side = [&](double sign) {
                    return std::any_of(polygon.begin(), polygon.end(),
                                       [&](const Vertex &v) { return sign * side(v) > epsilon; });
                };
                if (!has_side(1) || !has_side(-1)) {
                    partition.push_back(std::move(polygon));
                    continue;
                }
                Polygon left, right;
                for (std::size_t i = 0; i < polygon.size(); ++i) {
                    const auto &first = polygon[i], &last = polygon[(i + 1) % polygon.size()];
                    const double f = side(first), l = side(last);
                    if (f <= epsilon)
                        left.push_back(first);
                    if (f >= -epsilon)
                        right.push_back(first);
                    if (!((f < -epsilon && l > epsilon) || (f > epsilon && l < -epsilon)))
                        continue;
                    const unsigned mask = first.edge_mask & last.edge_mask;
                    Edge endpoints = std::minmax(first.id, last.id);
                    if (mask) {
                        const auto i = std::countr_zero(mask);
                        endpoints = std::minmax(triangle.nodes[i], triangle.nodes[(i + 1) % 3]);
                    }
                    const auto [found, inserted] =
                        hits.try_emplace({endpoints.first, endpoints.second, edge});
                    if (inserted) {
                        const double t = f / (f - l);
                        auto coord = first.coordinate;
                        coord[axis] = boundary;
                        coord[1 - axis] = std::lerp(first.coordinate[1 - axis], last.coordinate[1 - axis], t);
                        found->second = add_vertex(coord);
                        if (mask)
                            edge_splits[endpoints].push_back(found->second);
                    }
                    auto hit = found->second;
                    hit.edge_mask = mask;
                    left.push_back(hit);
                    right.push_back(hit);
                }
                partition.push_back(std::move(left));
                partition.push_back(std::move(right));
            }
            pieces = std::move(partition);
        }
        auto &replacement = replacements[index];
        for (const auto &polygon : pieces) {
            const bool covered = std::all_of(polygon.begin(), polygon.end(), [&](const Vertex &v) {
                const auto [x, z] = v.coordinate;
                return x >= opening[0] - epsilon && x <= opening[1] + epsilon && z >= opening[2] - epsilon &&
                       z <= opening[3] + epsilon;
            });
            if (!covered) {
                emit(polygon, replacement);
            } else if (rim) {
                for (std::size_t i = 0; i < polygon.size(); ++i) {
                    const auto &first = polygon[i], &last = polygon[(i + 1) % polygon.size()];
                    for (int edge = 0; edge < 4; ++edge)
                        if (first.id != last.id &&
                            std::abs(first.coordinate[edge / 2] - opening[edge]) <= epsilon &&
                            std::abs(last.coordinate[edge / 2] - opening[edge]) <= epsilon)
                            rim->push_back({first.id, last.id, edge});
                }
            }
        }
    }
    std::vector<Triangle> clipped;
    clipped.reserve(triangles_.size() + 192);
    for (std::size_t index = 0; index < triangles_.size(); ++index) {
        if (const auto it = replacements.find(index); it != replacements.end()) {
            clipped.insert(clipped.end(), it->second.begin(), it->second.end());
            continue;
        }
        const auto &triangle = triangles_[index];
        const auto &n = triangle.nodes;
        const auto ab = edge_splits.find(std::minmax(n[0], n[1]));
        const auto bc = edge_splits.find(std::minmax(n[1], n[2]));
        const auto ca = edge_splits.find(std::minmax(n[2], n[0]));
        if (ab == edge_splits.end() && bc == edge_splits.end() && ca == edge_splits.end()) {
            clipped.push_back(triangle);
            continue;
        }
        Polygon polygon;
        const std::array splits_on_side{ab, bc, ca};
        for (int i = 0; i < 3; ++i) {
            const int a = n[i];
            polygon.push_back({project(nodes_[a].base), a});
            if (const auto it = splits_on_side[i]; it != edge_splits.end()) {
                auto splits = it->second;
                const auto start = nodes_[a].base;
                std::sort(splits.begin(), splits.end(), [&](const Vertex &first, const Vertex &last) {
                    return space_.distance_key(start, nodes_[first.id].base) <
                           space_.distance_key(start, nodes_[last.id].base);
                });
                polygon.insert(polygon.end(), splits.begin(), splits.end());
            }
        }
        emit(polygon, clipped);
    }
    triangles_ = std::move(clipped);
}
void Terrain::clip_crypt_openings() {
    for (const auto &ramp : crypt_passages_) {
        if (ramp.room != CryptRoom::Ramp)
            continue;
        const auto project = [&](h3::Vec base) { return crypt_ramp_coordinates(ramp, base); };
        const auto unproject = [&](const auto &coords) { return crypt_ramp_base(ramp, coords); };
        const auto candidate = [&](const Triangle &triangle) {
            return std::any_of(triangle.nodes.begin(), triangle.nodes.end(), [&](int id) {
                return space_.distance_key(nodes_[id].base, ramp.base) <=
                       space_.distance_limit(ramp.reach + 4);
            });
        };
        std::vector<std::array<int, 3>> rim;
        clip_opening({-crypt_shaft_half_width, crypt_shaft_half_width, .10, ramp.rim_station}, project,
                     unproject, candidate, &rim);
        // Close off the raw terrain edge behind the stone retaining walls and
        // above the lintel. Reuse the cut vertices to keep the grade watertight.
        const auto foot = [&](int id, int edge) {
            const auto &node = nodes_[id];
            const double station = project(node.base)[1];
            const double height = edge == 2
                                      ? space_.height(ramp.position) + 2.35
                                      : std::lerp(space_.height(ramp.position) - .14, ramp.rim_height - .12,
                                                  std::clamp(station / ramp.rim_station, 0., 1.));
            return space_.lift(node.base, std::min(height, node.sample.height));
        };
        for (const auto &[a, b, edge] : rim) {
            const auto top_a = nodes_[a].point, top_b = nodes_[b].point;
            const auto low_a = foot(a, edge), low_b = foot(b, edge);
            if (space_.dist(top_b, low_b) > .001)
                excavation_faces_.push_back({top_a, top_b, low_b});
            if (space_.dist(top_a, low_a) > .001)
                excavation_faces_.push_back({top_a, low_b, low_a});
        }
    }
}
void Terrain::clip_foundation_openings() {
    for (const auto &cut : excavations_) {
        if (!cut.recipe.open_to_surface)
            continue;
        // Two identical, opposite-facing cuts at the same site describe the
        // two mouths of one covered through-passage. Its inner opening edge
        // also continues into air below the ceiling; a full-height lining
        // there would paint an opaque wall across an otherwise open tunnel.
        const bool through_passage = cut.recipe.ceiling && std::any_of(
            excavations_.begin(), excavations_.end(), [&](const auto &other) {
                return &other != &cut && other.recipe.open_to_surface && other.recipe.ceiling == cut.recipe.ceiling &&
                       other.recipe.bottom == cut.recipe.bottom && other.recipe.bounds == cut.recipe.bounds &&
                       other.recipe.opening == cut.recipe.opening && space_.dist(cut.position, other.position) < .001 &&
                       space_.dot(cut.frame.north, other.frame.north) < -.999999;
            });
        const auto project = [&](h3::Vec point) { return excavation_coordinates(cut, point); };
        const auto unproject = [&](const auto &coord) { return excavation_ground(cut, coord); };
        const auto candidate = [&](const Triangle &triangle) {
            const auto a = nodes_[triangle.nodes[0]].base;
            const auto b = nodes_[triangle.nodes[1]].base;
            const auto c = nodes_[triangle.nodes[2]].base;
            const double reach = cut.reach + std::max(space_.dist(a, b), space_.dist(a, c));
            return space_.distance_key(cut.base, a) <= space_.distance_limit(reach);
        };
        std::vector<std::array<int, 3>> rim;
        clip_opening(cut.recipe.opening, project, unproject, candidate, cut.recipe.ceiling ? &rim : nullptr);
        // Use the clipped upper mesh edge itself so the entrance has no
        // opening between the stone lining and the terrain overhead.
        const auto up = space_.up(cut.position);
        const double origin_height = space_.height(cut.position);
        const auto foot = [&](int index, double level) {
            const auto &node = nodes_[index];
            const auto local_height = [&](h3::Vec p) { return space_.dot(space_.log(cut.position, p), up); };
            double high = node.sample.height;
            if (local_height(node.point) <= level)
                return node.point;
            double low = std::min(high, origin_height + level - cut.reach);
            for (int step = 0; step < 22; ++step) {
                const double middle = (low + high) * .5;
                if (local_height(space_.lift(node.base, middle)) > level)
                    high = middle;
                else
                    low = middle;
            }
            return space_.lift(node.base, (low + high) * .5);
        };
        for (const auto &[a, b, edge] : rim) {
            const double level = edge == 2 || (through_passage && edge == 3)
                                     ? *cut.recipe.ceiling - .06 : cut.recipe.bottom;
            const auto top_a = nodes_[a].point, top_b = nodes_[b].point;
            const auto low_a = foot(a, level), low_b = foot(b, level);
            if (space_.height(top_b) - space_.height(low_b) > .001)
                excavation_faces_.push_back({top_a, top_b, low_b});
            if (space_.height(top_a) - space_.height(low_a) > .001)
                excavation_faces_.push_back({top_a, low_b, low_a});
        }
    }
}
void Terrain::join_inner_navigation(int first) {
    // Join independent samples through actual short legal surface segments.
    // A blocked transition between meshes cannot fabricate a connector.
    for (int id = first; id < static_cast<int>(nodes_.size()); ++id) {
        const auto p = nodes_[id].base;
        if (!nodes_[id].sample.walkable || nodes_[id].edges.empty())
            continue;
        const int center = static_cast<int>(std::round(space_.dist(h3::origin(), p) / ring_spacing_));
        const double angle = angle_fraction(p);
        std::vector<std::pair<double, int>> candidates;
        for (int r = std::max(0, center - 1); r <= std::min(static_cast<int>(rings_.size()) - 1, center + 1);
             ++r) {
            const auto ring = rings_[r];
            const int sector = static_cast<int>(std::round(angle * ring.count));
            for (int offset = ring.count == 1 ? 0 : -1; offset <= (ring.count == 1 ? 0 : 1); ++offset) {
                const int target = ring.first + (sector + offset + ring.count) % ring.count;
                const double distance = space_.dist(p, nodes_[target].base);
                if (distance < 3.6 && nodes_[target].sample.walkable && !nodes_[target].edges.empty())
                    candidates.emplace_back(distance, target);
            }
        }
        std::sort(candidates.begin(), candidates.end());
        const auto edges = nodes_[id].edges.size();
        for (const auto &candidate : candidates) {
            connect_nodes(id, candidate.second);
            if (nodes_[id].edges.size() > edges)
                break;
        }
    }
}
int Terrain::nearest_ring(h3::Vec p, int component_id) const {
    const auto base = space_.ground(p);
    const double angle = angle_fraction(base);
    const int center =
        std::min(static_cast<int>(rings_.size()) - 1,
                 static_cast<int>(std::round(space_.dist(h3::origin(), base) / ring_spacing_)));
    int best = -1;
    double distance = std::numeric_limits<double>::infinity();
    auto consider = [&](int id) {
        if (id < 0 || components_[id] < 0 || (component_id >= 0 && components_[id] != component_id))
            return;
        const auto delta = nodes_[id].point - p;
        const auto score = space_.dot(delta, delta);
        if (score < distance || (score == distance && id < best)) {
            best = id;
            distance = score;
        }
    };
    if (inner_extent_ > 0) {
        const auto k = space_.chart(p);
        const int x = static_cast<int>(std::round((k[0] / inner_extent_ + 1) * .5 * (grid_ - 1))),
                  z = static_cast<int>(std::round((k[1] / inner_extent_ + 1) * .5 * (grid_ - 1)));
        for (int j = std::max(0, z - 1); j <= std::min(grid_ - 1, z + 1); ++j)
            for (int i = std::max(0, x - 1); i <= std::min(grid_ - 1, x + 1); ++i)
                consider(cells_[j * grid_ + i]);
    }
    for (int window : {1, 3, 6}) {
        for (int r = std::max(0, center - window);
             r <= std::min(static_cast<int>(rings_.size()) - 1, center + window); ++r) {
            const auto ring = rings_[r];
            const int sector = static_cast<int>(std::round(angle * ring.count));
            for (int offset = -window; offset <= window; ++offset)
                consider(ring.first + ((sector + offset) % ring.count + ring.count) % ring.count);
        }
        if (best >= 0)
            return best;
    }
    for (int id = 0; id < static_cast<int>(nodes_.size()); ++id)
        consider(id);
    if (best < 0)
        throw std::runtime_error("No traversable terrain node");
    return best;
}
} // namespace curved
