#include "assets/mesh.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <stdexcept>
namespace curved {
namespace {
struct V {
    float x, y, z;
    V operator+(V b) const {
        return {x + b.x, y + b.y, z + b.z};
    }
    V operator-(V b) const {
        return {x - b.x, y - b.y, z - b.z};
    }
    V operator*(float s) const {
        return {x * s, y * s, z * s};
    }
};
float length(V a) {
    return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}
V unit(V a) {
    const auto n = length(a);
    return n > 1e-8f ? a * (1 / n) : V{0, 1, 0};
}
V cross(V a, V b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
using Triangle = std::array<V, 3>;
using Polygon = std::vector<V>;
constexpr float edge_tolerance = 1e-6f;

float side_of(V a, V b, V point) {
    return cross(b - a, point - a).z;
}

std::vector<Triangle> triangulate(Polygon outline) {
    float area = 0;
    for (std::size_t i = 0; i < outline.size(); ++i)
        area += cross(outline[i], outline[(i + 1) % outline.size()]).z;
    if (area < 0)
        std::ranges::reverse(outline);
    std::vector<Triangle> triangles;
    while (outline.size() > 3) {
        bool cut = false;
        const auto size = outline.size();
        for (std::size_t i = 0; i < size && !cut; ++i) {
            const auto before = (i + size - 1) % size, after = (i + 1) % size;
            const Triangle ear{outline[before], outline[i], outline[after]};
            if (side_of(ear[0], ear[1], ear[2]) <= edge_tolerance)
                continue;
            bool occupied = false;
            for (std::size_t j = 0; j < size && !occupied; ++j)
                if (j != before && j != i && j != after) {
                    const auto point = outline[j];
                    occupied = side_of(ear[0], ear[1], point) >= -edge_tolerance &&
                               side_of(ear[1], ear[2], point) >= -edge_tolerance &&
                               side_of(ear[2], ear[0], point) >= -edge_tolerance;
                }
            if (!occupied) {
                triangles.push_back(ear);
                outline.erase(outline.begin() + i);
                cut = true;
            }
        }
        if (!cut)
            throw std::runtime_error("A gourd carving must be a simple polygon");
    }
    if (side_of(outline[0], outline[1], outline[2]) <= edge_tolerance)
        throw std::runtime_error("A gourd carving has a degenerate edge");
    triangles.push_back({outline[0], outline[1], outline[2]});
    return triangles;
}

bool overlaps_bounds(std::span<const V> polygon, const Triangle &cut) {
    for (auto axis : {&V::x, &V::y}) {
        const auto skin = std::ranges::minmax(polygon, {}, axis);
        const auto hole = std::ranges::minmax(cut, {}, axis);
        if (skin.max.*axis <= hole.min.*axis || hole.max.*axis <= skin.min.*axis)
            return false;
    }
    return true;
}

void subtract_cut(Polygon polygon, const Triangle &cut, std::vector<Polygon> &remainder) {
    if (!overlaps_bounds(polygon, cut)) {
        remainder.push_back(std::move(polygon));
        return;
    }
    // Preserve linear depth when splitting a skin triangle. Each outside
    // piece is disjoint, and the part inside all three cut edges is removed.
    for (unsigned edge = 0; edge < cut.size() && polygon.size() >= 3; ++edge) {
        const auto a = cut[edge], b = cut[(edge + 1) % cut.size()];
        Polygon inside, outside;
        auto previous = polygon.back();
        float prev_side = side_of(a, b, previous);
        for (const auto next : polygon) {
            const float next_side = side_of(a, b, next);
            if ((prev_side < 0) != (next_side < 0)) {
                const auto point = previous + (next - previous) * (prev_side / (prev_side - next_side));
                inside.push_back(point);
                outside.push_back(point);
            }
            (next_side < 0 ? outside : inside).push_back(next);
            previous = next;
            prev_side = next_side;
        }
        if (outside.size() >= 3)
            remainder.push_back(std::move(outside));
        polygon = std::move(inside);
    }
}

struct GourdSkin {
    const PartRecipe &part;
    V center;
    static float width(float y) {
        return std::pow(std::max(0.f, 1 - y * y), .43f);
    }
    float rib(float angle, float y) const {
        return .5f + .5f * std::cos(2 * part.sides * angle + .14f * y + .16f * std::sin(3 * angle));
    }
    float depth(float x, float y, float face) const {
        const float w = width(y), z = face * std::sqrt(std::max(0.f, w * w - x * x));
        return z * (.91f + .13f * rib(std::atan2(x, z), y));
    }
    V physical(V p) const {
        const float angle = std::atan2(p.x, p.z);
        const float shoulder = std::max(0.f, std::abs(p.y) - .57f);
        const float profile = p.y * (1 - shoulder * shoulder * (.06f + .27f * (1 - rib(angle, p.y))));
        return center + V{p.x * part.size[0], profile * part.size[1], p.z * part.size[2]};
    }
    Vertex vertex(V p, float face) const {
        const auto point = physical(p);
        // Differentiate along the sculpted surface for a continuous highlight
        // across the longitudinal ribs and across the triangulated carving.
        constexpr float d = .0025f;
        const float dx = depth(p.x + d, p.y, face) - depth(p.x - d, p.y, face);
        const float dy = depth(p.x, p.y + d, face) - depth(p.x, p.y - d, face);
        const auto n = std::abs(p.z) > .045f
            ? unit(V{-dx * face / part.size[0], -dy * face / part.size[1], 2 * d * face / part.size[2]})
            : unit(V{p.x / part.size[0], p.y / part.size[1], p.z / part.size[2]});
        const float upper = std::clamp(.52f + .47f * p.y - .16f * p.x, 0.f, 1.f);
        const float z = face * std::sqrt(std::max(0.f, width(p.y) * width(p.y) - p.x * p.x));
        const float lobe = rib(std::atan2(p.x, z), p.y);
        const float crevice = std::clamp(lobe * 1.72f, 0.f, 1.f);
        const float rind = std::lerp(.48f, 1.09f, crevice * crevice * (3 - 2 * crevice));
        const float wax = (.84f + .33f * upper + .025f * std::sin(p.x * 27 + p.y * 12)) * rind;
        return {point.x, point.y, point.z, n.x, n.y, n.z,
                std::min(1.f, part.color[0] * wax), part.color[1] * wax * (.75f + .4f * upper),
                part.color[2] * wax, part.tint, part.motion, static_cast<float>(part.finish), part.opacity};
    }
};

class Builder {
  public:
    explicit Builder(float maximum_edge) : maximum_edge_(maximum_edge) {}
    std::vector<Vertex> vertices;
    void triangle(V a, V b, V c, const PartRecipe &p, int level = 0) {
        const float ab = length(b - a), bc = length(c - b), ca = length(a - c);
        if (std::max({ab, bc, ca}) > maximum_edge_ && level < 5) {
            if (ab >= bc && ab >= ca) {
                const auto m = (a + b) * .5f;
                triangle(a, m, c, p, level + 1);
                triangle(m, b, c, p, level + 1);
            } else if (bc >= ca) {
                const auto m = (b + c) * .5f;
                triangle(a, b, m, p, level + 1);
                triangle(a, m, c, p, level + 1);
            } else {
                const auto m = (c + a) * .5f;
                triangle(a, b, m, p, level + 1);
                triangle(m, b, c, p, level + 1);
            }
            return;
        }
        const auto n = unit(cross(b - a, c - a));
        for (auto v : {a, b, c})
            vertices.push_back(
                {v.x, v.y, v.z, n.x, n.y, n.z, p.color[0], p.color[1], p.color[2], p.tint, p.motion,
                 static_cast<float>(p.finish), p.opacity});
    }
    void quad(V a, V b, V c, V d, const PartRecipe &p) {
        triangle(a, b, c, p);
        triangle(a, c, d, p);
    }
    void flame(V center, const PartRecipe &p) {
        // Two crossed, two-sided profiles keep the fire readable as the
        // camera moves around it. The fragment shader shapes their edges.
        constexpr std::array<std::array<float, 2>, 4> uv{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
        constexpr int order[] = {0, 1, 2, 0, 2, 3, 2, 1, 0, 3, 2, 0};
        const V up{0, p.size[1], 0};
        for (const V edge : {V{p.size[0] * .5f, 0, 0}, V{0, 0, p.size[2] * .5f}}) {
            const std::array corners{center - edge, center + edge, center + edge + up, center - edge + up};
            const auto normal = unit(cross(edge, up));
            for (const int i : order) {
                const auto point = corners[i];
                vertices.push_back({point.x, point.y, point.z, normal.x, normal.y, normal.z,
                                    p.color[0], p.color[1], p.color[2], p.tint, p.motion,
                                    static_cast<float>(p.finish), p.opacity, uv[i][0], uv[i][1]});
            }
        }
    }
    void beacon(V base, const PartRecipe &p) {
        constexpr int order[] = {0, 1, 2, 0, 2, 3};
        constexpr float tau = 2 * std::numbers::pi_v<float>;
        const V peak = base + V{0, p.size[1], 0};
        for (int i = 0; i < p.sides; ++i) {
            const float a = tau * i / p.sides, b = tau * (i + 1) / p.sides;
            const V edge_a{std::cos(a), 0, std::sin(a)}, edge_b{std::cos(b), 0, std::sin(b)};
            const std::array corners{base + edge_a * p.size[0], peak + edge_a * p.size[2],
                                     peak + edge_b * p.size[2], base + edge_b * p.size[0]};
            for (const int vertex : order) {
                const auto at = corners[vertex];
                const auto normal = vertex < 2 ? edge_a : edge_b;
                vertices.push_back({at.x, at.y, at.z, normal.x, normal.y, normal.z,
                                    p.color[0], p.color[1], p.color[2], p.tint, 0.,
                                    static_cast<float>(p.finish), p.opacity, vertex == 1 || vertex == 2 ? 1.f : 0.f, 0.f});
            }
        }
    }
    void canopy(V center, const PartRecipe &p) {
        constexpr int bands = 4;
        constexpr float pi = std::numbers::pi_v<float>;
        const auto [sx, sy, sz] = p.size;
        const float phase = .73f * center.x + 1.07f * center.y - .91f * center.z;
        auto point = [&](int ring, int side) {
            const float angle = 2 * pi * (side % p.sides) / p.sides;
            const float polar = pi * ring / bands;
            const float taper = std::sin(polar);
            const float lobe = .93f + .15f * std::cos(3 * angle + phase + polar * 1.55f) +
                               .075f * std::sin(5 * angle - phase - polar * 2.2f);
            return center + V{sx * (lobe * std::cos(angle) * taper + .085f * std::cos(polar + phase)),
                              sy * (std::cos(polar) + .12f * taper * std::sin(2 * angle + phase)),
                              sz * (lobe * std::sin(angle) * taper + .078f * std::sin(polar - phase))};
        };
        for (int ring = 0; ring < bands; ++ring)
            for (int side = 0; side < p.sides; ++side) {
                auto part = p;
                const float shade = .88f + .045f * (bands - ring) +
                                    .071f * std::sin(phase + side * 6.73f + ring * 2.57f);
                for (float &color : part.color)
                    color = std::min(1.f, color * shade);
                const auto a = point(ring, side), b = point(ring, side + 1);
                const auto c = point(ring + 1, side + 1), d = point(ring + 1, side);
                if (ring == 0)
                    triangle(a, c, d, part);
                else if (ring == bands - 1)
                    triangle(a, b, c, part);
                else
                    quad(a, b, c, d, part);
            }
    }
    void leaf(V root, const PartRecipe &p) {
        const V tip{p.end[0], p.end[1], p.end[2]};
        const auto axis = unit(tip - root);
        const auto side = unit(cross(axis, std::abs(axis.y) > .96f ? V{1, 0, 0} : V{0, 1, 0}));
        const auto face = cross(side, axis);
        auto section = [&](float t) {
            const float curve = std::sin(std::numbers::pi_v<float> * t);
            const auto spine = root + (tip - root) * t + face * (p.size[1] * curve);
            const auto edge = side * (p.size[0] * curve);
            return std::array{spine - edge, spine + face * (p.size[2] * curve), spine + edge};
        };
        const auto a = section(.32f), b = section(.69f);
        auto leaf_color = [&](float shade) {
            auto part = p;
            for (float &c : part.color)
                c = std::min(1.f, c * shade);
            return part;
        };
        const auto base = leaf_color(.85f), middle = leaf_color(1.f), end = leaf_color(1.11f);
        triangle(root, a[1], a[0], base);
        triangle(root, a[2], a[1], base);
        quad(a[0], a[1], b[1], b[0], middle);
        quad(a[1], a[2], b[2], b[1], middle);
        triangle(b[0], b[1], tip, end);
        triangle(b[1], b[2], tip, end);
    }
    void gourd(V center, const PartRecipe &part) {
        const GourdSkin skin{part, center};
        std::vector<Triangle> cuts;
        PartRecipe rim{Primitive::Triangle, {}, {}, {.26f, .090f, .029f}};
        PartRecipe flame{Primitive::Triangle, {}, {}, {1.f, .70f, .27f}};
        flame.finish = Finish::Candle;
        const auto at_depth = [&](V point, float inset) {
            point.z = skin.depth(point.x, point.y, 1) - inset;
            return skin.physical(point);
        };
        constexpr float recess = .21f;
        for (const auto &shape : part.carvings) {
            Polygon contour;
            for (const auto &[x, y] : shape)
                contour.push_back({x, y, 0});
            for (const auto &cut : triangulate(contour)) {
                cuts.push_back(cut);
                triangle(at_depth(cut[0], recess), at_depth(cut[1], recess), at_depth(cut[2], recess), flame);
            }
            for (std::size_t i = 0; i < contour.size(); ++i) {
                const auto from = contour[i], to = contour[(i + 1) % contour.size()];
                const int divisions = std::max(1, static_cast<int>(std::ceil(length(to - from) * 30)));
                for (int j = 0; j < divisions; ++j) {
                    const auto a = from + (to - from) * (static_cast<float>(j) / divisions);
                    const auto b = from + (to - from) * (static_cast<float>(j + 1) / divisions);
                    const auto outer_a = at_depth(a, -.006f), outer_b = at_depth(b, -.006f);
                    const auto inner_a = at_depth(a, recess + .013f), inner_b = at_depth(b, recess + .013f);
                    quad(outer_a, outer_b, inner_b, inner_a, rim);
                    quad(outer_b, outer_a, inner_a, inner_b, rim);
                }
            }
        }
        const auto put = [&](const Triangle &t, float face) {
            if (std::abs(side_of(t[0], t[1], t[2])) <= edge_tolerance)
                return;
            for (const auto point : t)
                vertices.push_back(skin.vertex(point, face));
        };
        const auto emit = [&](const Triangle &t, float face) {
            if (face < 0 || std::ranges::none_of(cuts, [&](const Triangle &cut) { return overlaps_bounds(t, cut); })) {
                put(t, face);
                return;
            }
            std::vector<Polygon> remaining{Polygon{t.begin(), t.end()}};
            for (const auto &cut : cuts) {
                std::vector<Polygon> next;
                for (auto &patch : remaining)
                    subtract_cut(std::move(patch), cut, next);
                remaining = std::move(next);
            }
            for (const auto &patch : remaining)
                for (std::size_t i = 1; i + 1 < patch.size(); ++i)
                    put({patch[0], patch[i], patch[i + 1]}, face);
        };
        constexpr int rows = 26;
        const int columns = part.sides * 12;
        constexpr float pi = std::numbers::pi_v<float>;
        const auto point = [&](int row, int column, float face) {
            const float y = -std::cos(pi * row / rows);
            const float x = -GourdSkin::width(y) * std::cos(pi * column / columns);
            return V{x, y, skin.depth(x, y, face)};
        };
        for (float face : {1.f, -1.f})
            for (int row = 0; row < rows; ++row)
                for (int column = 0; column < columns; ++column) {
                    const auto a = point(row, column, face), b = point(row, column + 1, face);
                    const auto c = point(row + 1, column + 1, face), d = point(row + 1, column, face);
                    emit(face > 0 ? Triangle{a, b, c} : Triangle{a, c, b}, face);
                    emit(face > 0 ? Triangle{a, c, d} : Triangle{a, d, c}, face);
                }
    }
    void part(const PartRecipe &p) {
        const V center{p.center[0], p.center[1], p.center[2]};
        const float sx = p.size[0], sy = p.size[1], sz = p.size[2];
        const float tau = 2 * std::numbers::pi_v<float>;
        if (p.primitive == Primitive::Canopy) {
            canopy(center, p);
        } else if (p.primitive == Primitive::Leaf) {
            leaf(center, p);
        } else if (p.primitive == Primitive::Flame) {
            flame(center, p);
        } else if (p.primitive == Primitive::Beacon) {
            beacon(center, p);
        } else if (p.primitive == Primitive::Triangle) {
            const V b{p.end[0], p.end[1], p.end[2]}, c{p.tip[0], p.tip[1], p.tip[2]};
            triangle(center, b, c, p);
            // Opaque batches draw without face culling. A coincident reverse
            // face then fights the first face after curved projection and
            // subdivision, visibly striping roof linings. Transparent batches
            // do cull faces and need both orientations for a two-sided sheet.
            if (p.opacity < 1.f)
                triangle(center, c, b, p);
        } else if (p.primitive == Primitive::Gourd) {
            gourd(center, p);
        } else if (p.primitive == Primitive::Box) {
            const auto corner = [&](float x, float z, bool top) {
                return V{x, (top ? .5f : -.5f) * sy + x * p.rise_x[top] + z * p.rise_z[top], z};
            };
            const float x = sx * .5f, z = sz * .5f;
            const V v[] = {corner(-x, -z, false), corner(x, -z, false), corner(x, -z, true), corner(-x, -z, true),
                           corner(-x, z, false), corner(x, z, false), corner(x, z, true), corner(-x, z, true)};
            const int faces[][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 4, 7, 3},
                                    {1, 2, 6, 5}, {3, 7, 6, 2}, {0, 1, 5, 4}};
            for (auto &f : faces)
                quad(center + v[f[0]], center + v[f[1]], center + v[f[2]], center + v[f[3]], p);
        } else if (p.primitive == Primitive::Roof) {
            const V a = center + V{-sx / 2, 0, -sz / 2}, b = center + V{sx / 2, 0, -sz / 2},
                    c = center + V{0, sy, -sz / 2}, d = center + V{-sx / 2, 0, sz / 2},
                    e = center + V{sx / 2, 0, sz / 2}, f = center + V{0, sy, sz / 2};
            auto gable = p;
            if (p.gable_color)
                gable.color = *p.gable_color;
            if (p.gable_finish)
                gable.finish = *p.gable_finish;
            triangle(a, c, b, gable);
            triangle(d, e, f, gable);
            quad(a, d, f, c, p);
            quad(b, c, f, e, p);
            if (p.lining_color) {
                auto lining = p;
                lining.color = *p.lining_color;
                lining.finish = Finish::Boards;
                const float inset = std::min(.085f, sx * .05f);
                const float end_inset = std::min(.075f, sz * .05f);
                const float thickness = std::min(.05f, sy * .2f);
                const float eave = sy * (2 * inset / sx) - thickness;
                const V left{inset, eave, end_inset}, right{-inset, eave, end_inset},
                        back_left{inset, eave, -end_inset}, back_right{-inset, eave, -end_inset},
                        front_peak{0, -thickness, end_inset}, back_peak{0, -thickness, -end_inset};
                quad(a + left, c + front_peak, f + back_peak, d + back_left, lining);
                quad(b + right, e + back_right, f + back_peak, c + front_peak, lining);
            }
        } else if (p.primitive == Primitive::Cone) {
            // With a square profile the radii describe half-widths, with
            // corners on the diagonals and faces along the recipe axes.
            const float phase = p.square_profile ? tau / 8 : 0.f;
            const float radius_scale = p.square_profile ? std::numbers::sqrt2_v<float> : 1.f;
            for (int j = 0; j < p.sides; ++j) {
                const float a = phase + tau * j / p.sides, b = phase + tau * (j + 1) / p.sides;
                const V v = center + V{sx * radius_scale * std::cos(a), 0, sx * radius_scale * std::sin(a)},
                        w = center + V{sx * radius_scale * std::cos(b), 0, sx * radius_scale * std::sin(b)},
                        u = center + V{sz * radius_scale * std::cos(a), sy, sz * radius_scale * std::sin(a)},
                        t = center + V{sz * radius_scale * std::cos(b), sy, sz * radius_scale * std::sin(b)};
                quad(v, u, t, w, p);
                triangle(center, v, w, p);
                triangle(center + V{0, sy, 0}, t, u, p);
            }
        } else if (p.primitive == Primitive::Beam) {
            const V end{p.end[0], p.end[1], p.end[2]},
                direction = unit(end - center),
                east = unit(cross(direction, std::abs(direction.y) > .95f ? V{1, 0, 0} : V{0, 1, 0})),
                north = cross(direction, east);
            auto ring = [&](V origin, float a) {
                return origin + east * (sx * std::cos(a)) + north * (sx * std::sin(a));
            };
            for (int j = 0; j < p.sides; ++j) {
                const float a = tau * j / p.sides, b = tau * (j + 1) / p.sides;
                quad(ring(center, a), ring(center, b), ring(end, b), ring(end, a), p);
                triangle(end, ring(end, a), ring(end, b), p);
            }
        } else {
            auto pt = [&](float a, float v) {
                return center +
                       V{sx * std::cos(a) * std::sin(v), sy * std::cos(v), sz * std::sin(a) * std::sin(v)};
            };
            for (int ring = 0; ring < p.latitude_bands; ++ring)
                for (int j = 0; j < p.sides; ++j) {
                    const float a = tau * j / p.sides, b = tau * (j + 1) / p.sides,
                                u = std::numbers::pi_v<float> * ring / p.latitude_bands,
                                v = std::numbers::pi_v<float> * (ring + 1) / p.latitude_bands;
                    quad(pt(a, u), pt(b, u), pt(b, v), pt(a, v), p);
                }
        }
    }
  private:
    float maximum_edge_;
};
} // namespace
std::vector<Vertex> evaluate_mesh(const VisualRecipe &recipe, MeshDetail detail) {
    Builder b(mesh_triangle_edge(detail));
    for (auto &p : recipe.parts)
        if(!p.collision_only)
            b.part(p);
    if (b.vertices.size() > 120000)
        throw std::runtime_error(recipe.id + ": generated mesh vertex budget exceeded");
    return std::move(b.vertices);
}
} // namespace curved
