#include "view/spell_art.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
std::vector<SpellDraw> sample_spell_art(const SpellVisualRecipe &recipe, VisualClock clock, double fade) {
    std::vector<SpellDraw> out;
    out.reserve(128);
    const auto emit = [&](SpellDraw command) { if (out.size() < 1024) out.push_back(std::move(command)); };
    const double envelope = recipe.envelope ? std::clamp(fade, 0., 1.) : 1.;
    if (envelope <= 0) return out;
    for (const auto &op : recipe.operations) {
        for (unsigned repetition = 0; repetition < op.repeat; ++repetition) {
            clock.index = repetition;
            const auto value = [&](const VisualScalar &scalar) { return evaluate_visual_scalar(scalar, clock); };
            const auto point = [&](const std::array<VisualScalar,3> &v) {
                return std::array<double,3>{std::clamp(value(v[0]),-24.,24.),std::clamp(value(v[1]),-24.,24.),std::clamp(value(v[2]),-24.,24.)};
            };
            const auto color = [&](const std::array<VisualScalar,3> &v) {
                return std::array<float,3>{static_cast<float>(std::clamp(value(v[0]),0.,1.)),
                    static_cast<float>(std::clamp(value(v[1]),0.,1.)),static_cast<float>(std::clamp(value(v[2]),0.,1.))};
            };
            SpellDraw draw; draw.kind = op.kind; draw.a = point(op.a); draw.b = point(op.b);
            draw.color = color(op.color); draw.spark_color = color(op.spark_color);
            draw.radius = std::clamp(value(op.radius),0.,12.); draw.width = std::clamp(value(op.width),0.,8.) * envelope;
            draw.size = std::clamp(value(op.size),0.,4.) * envelope; draw.rotation = value(op.rotation);
            draw.sides = static_cast<int>(std::clamp(value(op.sides),3.,128.));
            draw.spokes = static_cast<int>(std::clamp(value(op.spokes),0.,static_cast<double>(draw.sides)));
            draw.spark_rise = std::clamp(value(op.spark_rise),-4.,4.);
            draw.spark_expression = &op.spark_rise;
            draw.tail_fraction = std::clamp(value(op.tail_fraction),0.,1.);
            draw.ground = op.ground;
            draw.visual = op.visual; draw.facing = op.facing; draw.rim = op.rim; draw.spark_rim = op.spark_rim;
            const double y = std::clamp(value(op.y),-12.,12.);
            const auto stroke = [&](std::array<double,3> a, std::array<double,3> b) {
                auto command = draw; command.kind = VisualOpKind::Stroke; command.a = a; command.b = b; emit(command);
            };
            constexpr double turn = 2 * std::numbers::pi;
            if (op.kind == VisualOpKind::Ring) {
                for (int segment = 0; segment < draw.sides; ++segment) {
                    const double a = draw.rotation + turn * segment / draw.sides, b = draw.rotation + turn * (segment + 1) / draw.sides;
                    stroke({draw.a[0]+draw.radius*std::cos(a),draw.a[1]+y,draw.a[2]+draw.radius*std::sin(a)},
                           {draw.a[0]+draw.radius*std::cos(b),draw.a[1]+y,draw.a[2]+draw.radius*std::sin(b)});
                }
            } else if (op.kind == VisualOpKind::Rays) {
                const double inner = std::clamp(value(op.inner),0.,12.), outer = std::clamp(value(op.outer),0.,12.);
                for (int segment = 0; segment < draw.sides; ++segment) {
                    clock.index = segment;
                    const auto offset = point(op.b);
                    const double a = draw.rotation + turn * segment / draw.sides;
                    stroke({std::cos(a)*inner,y,std::sin(a)*inner},
                           {std::cos(a)*outer+offset[0],y+offset[1],std::sin(a)*outer+offset[2]});
                }
            } else if (op.kind == VisualOpKind::Cross) {
                // Cross size is authored separately from particle size.
                const double size = std::clamp(value(op.size),0.,4.);
                stroke({-size,y,0},{size,y,0}); stroke({0,y-size,0},{0,y+size,0});
            } else if (op.kind == VisualOpKind::Link || op.kind == VisualOpKind::Surface) {
                draw.a[1] = y; draw.b[1] = y; emit(draw);
            } else if (op.kind == VisualOpKind::Particle) {
                if (draw.size > 0) { draw.size = std::max(.01,draw.size); emit(draw); }
            } else if (draw.width > 0) emit(draw);
        }
    }
    return out;
}
} // namespace curved
