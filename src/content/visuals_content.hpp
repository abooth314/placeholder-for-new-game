#pragma once
#include "core/class_ability.hpp"
#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
struct Catalog;
class PackInputs;

// Prepared, bounded scalar bytecode. It reads presentation clocks only.
struct VisualScalar {
    enum class Code { Constant, T, Age, Radius, Index, Impact, Low, Blast, Trigger,
                      Add, Subtract, Multiply, Divide, Modulo, Negate, Sin, Cos, Min, Max, Choose, Ease };
    struct Instruction { Code code; double value = 0; };
    std::vector<Instruction> program{{Code::Constant, 0}};
};
struct VisualClock {
    double t = 0, age = 0, radius = 0, index = 0, impact = 0, low = 0, blast = 4, trigger = 3;
};
VisualScalar prepare_visual_scalar(std::string_view source);
double evaluate_visual_scalar(const VisualScalar &, const VisualClock &);

struct GestureHand { std::array<double, 3> offset{}, rotation{}; };
struct GesturePose { GestureHand right, left; double twist = 0, pitch = 0, bank = 0; };
struct GestureProfile {
    GesturePose preparation, release;
    double prepare_at = .24, release_at = .58;
    bool allow_staff_recovery = false;
};

enum class VisualOpKind { Ring, Rays, Particle, Stroke, Cross, Link, Surface };
struct VisualOp {
    VisualOpKind kind = VisualOpKind::Stroke;
    unsigned repeat = 1;
    std::array<VisualScalar, 3> a{}, b{}, color{};
    VisualScalar radius, y, size, width, rotation, sides, inner, outer, spokes, spark_rise, tail_fraction;
    std::array<VisualScalar, 3> spark_color{};
    std::string visual;
    bool facing = false, rim = false, spark_rim = false, ground = false;
};
struct SpellVisualRecipe {
    std::string id;
    bool envelope = true, field = false;
    std::vector<VisualOp> operations;
};
struct RuneGlyph {
    std::string id;
    std::string blast_tuning, trigger_tuning;
    double blast_radius = 4, trigger_radius = 3;
    std::vector<VisualOp> operations;
    std::array<float, 3> preview_rim{1,1,1}, preview_glyph{1,1,1},
        invalid_rim{1,1,1}, invalid_glyph{1,1,1}, active_rim{1,1,1}, active_glyph{1,1,1};
};
struct VisualBinding {
    std::string id, cast, impact, gesture, icon, rune, projection, fallback;
    unsigned legacy_kind = 0;
};
struct ProjectionStroke {
    enum class Kind { Polyline, Circle, Bezier } kind = Kind::Polyline;
    std::vector<std::array<float,2>> points;
    std::array<float,4> color{1,1,1,1};
    float width = 1;
    float minimum_width = 0, radius = 0;
    unsigned segments = 24;
    bool closed = false;
};
struct ProjectionRecipe {
    double anchor_height = 0;
    std::vector<ProjectionStroke> strokes;
};
struct VisualsContent {
    std::map<std::string, SpellVisualRecipe, std::less<>> effects;
    std::map<std::string, GestureProfile, std::less<>> gestures;
    std::map<std::string, VisualBinding, std::less<>> bindings;
    std::map<std::string, RuneGlyph, std::less<>> runes;
    std::map<std::string, ProjectionRecipe, std::less<>> projections;
    // Validated vector recipes, expanded to SVG once during preparation.
    std::map<std::string, std::string, std::less<>> icons;
    std::array<std::string, 256> legacy{};
    const VisualBinding *binding(std::string_view id, AbilityKind fallback = AbilityKind::None) const;
    const SpellVisualRecipe *effect(std::string_view id, AbilityKind fallback, AbilityStage stage) const;
    const GestureProfile *gesture(std::string_view id, AbilityKind fallback) const;
    const RuneGlyph *rune(std::string_view id = "core:rune_place") const;
    const ProjectionRecipe *projection(std::string_view id) const;
    const ProjectionRecipe *fallback(std::string_view id, bool portrait) const;
    std::string_view icon(std::string_view subject) const;
};
void prepare_visuals_content(Catalog &, PackInputs &);
std::string_view visual_binding_id(const Catalog &, std::string_view definition_id);
} // namespace curved
