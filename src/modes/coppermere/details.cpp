#include "modes/coppermere/battlefield.hpp"
#include "modes/coppermere/fences.hpp"
#include "modes/coppermere/hydrology.hpp"
#include <cmath>
#include <numbers>

namespace curved::coppermere {
namespace {
struct Detail {
    const char *visual, *name;
    Location at;
    double yaw, scale;
};

#include "detail_placements.inc"
} // namespace

void Battlefield::place_details() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    struct Fence {
        std::array<h3::Vec, 2> ends;
        h3::Vec position;
        std::string visual;
        double yaw, scale;
    };
    std::vector<Fence> fences;
    for (const auto &detail : details) {
        if (std::string_view(detail.visual) != "farm_fence") continue;
        const auto at = surface(detail.at);
        const auto fit = fit_fence(terrain, at, detail.yaw, detail.scale, 3.1, "coppermere:farm_fence");
        const double half = 3.1 * detail.scale;
        fences.push_back({{space.ground(space.offset(fit.position, -half, -half * fit.grade, 0., detail.yaw)),
                           space.ground(space.offset(fit.position, half, half * fit.grade, 0., detail.yaw))},
                          fit.position, fit.visual, detail.yaw, detail.scale});
    }
    // Source-fitted panels can be slightly staggered. Join mutually nearest
    // ends only below a standing body's diameter, leaving usable openings.
    const auto end_at = [&](std::size_t i) -> h3::Vec & { return fences[i / 2].ends[i % 2]; };
    const std::size_t end_count = fences.size() * 2;
    std::vector<std::size_t> nearest(end_count, end_count);
    for (std::size_t i = 0; i < end_count; ++i) {
        double best = .80;
        for (std::size_t j = 0; j < end_count; ++j) {
            if (i / 2 == j / 2) continue;
            const double distance = space.dist(end_at(i), end_at(j));
            if (distance < best) { best = distance; nearest[i] = j; }
        }
    }
    for (std::size_t i = 0; i < end_count; ++i) {
        const auto j = nearest[i];
        if (j >= end_count || j <= i || nearest[j] != i) continue;
        const auto joint = space.interpolate(end_at(i), end_at(j), .5);
        end_at(i) = joint;
        end_at(j) = joint;
    }
    std::vector<h3::Vec> fence_ends;
    for (auto &fence : fences) {
        const auto center = space.interpolate(fence.ends[0], fence.ends[1], .5);
        fence.yaw = heading(center, fence.ends[1]) - std::numbers::pi * .5;
        fence.scale = space.dist(fence.ends[0], fence.ends[1]) / 6.2;
        const auto fit = fit_fence(terrain, terrain.surface(center), fence.yaw, fence.scale, 3.1,
                                   "coppermere:farm_fence");
        fence.position = fit.position;
        fence.visual = fit.visual;
        const auto half = 3.1 * fence.scale;
        for (const double side : {-1., 1.})
            fence_ends.push_back(space.offset(fit.position, side * half, side * half * fit.grade, 0., fence.yaw));
    }
    std::size_t fence_index = 0;
    for (const auto &detail : details) {
        auto at = surface(detail.at);
        auto yaw = detail.yaw, scale = detail.scale;
        std::string visual = std::string("coppermere:") + detail.visual;
        if (std::string_view(detail.visual) == "farm_fence") {
            const auto &fence = fences[fence_index++];
            at = fence.position;
            visual = fence.visual;
            yaw = fence.yaw;
            scale = fence.scale;
        } else if (std::string_view(detail.visual) == "fence_post") {
            // The source-derived posts sit approximately half a panel beyond
            // the native rails. Join only nearby ends; isolated gate markers
            // remain in place and no additional rail closes an opening.
            double nearest = 2.25;
            const auto original = at;
            auto joined = at;
            for (const auto end : fence_ends) {
                const double distance = space.dist(space.ground(original), space.ground(end));
                if (distance < nearest) {
                    nearest = distance;
                    joined = terrain.surface(end);
                }
            }
            at = joined;
        }
        add(visual, detail.name, at, yaw, scale);
        if (std::string_view(detail.name) == "Hay wagon") {
            add("coppermere:hay", "Wagon hay", space.offset(at, 0, 1.20, -.25, detail.yaw), detail.yaw,
                detail.scale * .98);
        }
    }
    for (std::size_t i = 0; i < camp_tunnels.size(); ++i) {
        const auto &mouth = camp_tunnels[i];
        const auto at = mouth.floor.native(space);
        add("coppermere:tunnel_portal", "Rear camp tunnel", at, mouth.yaw);
        add("coppermere:camp_lamp", "Tunnel lantern", space.offset(at, 4.8, 0., 1.15, mouth.yaw),
            mouth.yaw, .83);
    }
    for (const auto &fall : cascades) {
        const auto base = fall.pool.native(space);
        add(fall.visual, fall.name, base,
            heading(space.ground(base), space.ground(fall.toward.native(space))), fall.scale);
    }
    // Driftwood follows its local surveyed surface, independently of the bed.
    constexpr Detail driftwood[]{
        {"fallen_log", "Driftwood", {-99.80, 2.51, 2.10}, 1.94, 1.17},
        {"fallen_log", "Driftwood", {80.96, 1.27, 2.10}, -.38, 1.07},
        {"fallen_log", "Driftwood", {40.75, -112.58, 2.10}, 2.78, 1.24},
    };
    for (const auto &log : driftwood) {
        auto at = log.at;
        at.height = water_elevation(-at.east, at.north) - .24 * log.scale;
        add("coppermere:fallen_log", log.name, at.native(space), log.yaw, log.scale);
    }
}
} // namespace curved::coppermere
