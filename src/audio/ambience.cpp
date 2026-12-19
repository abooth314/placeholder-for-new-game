#include "audio/scene.hpp"
#include "view/scenery.hpp"
#include <cmath>

namespace curved {
void AudioScene::reset(const World &world) {
    *this = AudioScene{};
    actors_.reserve(limits::actors + limits::animals);
    near_actors_.reserve(limits::actors + limits::animals);
    squads_.reserve(limits::squads);
    flights_.reserve(limits::projectiles);
    candidates_.reserve(128);
    selected_.reserve(12);
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto *content = world.catalog().audio_content.get();
    if (!content) { epoch_ = world.epoch(); return; }
    const auto matches = [](const AudioPropRule &rule, std::string_view id) {
        return rule.visual.empty() || (rule.prefix ? id.starts_with(rule.visual) : id == rule.visual);
    };
    std::uint64_t emitted_props = 0;
    const auto add = [&](const AudioPropRule &rule, h3::Vec point, std::size_t index, std::string_view visual) {
        if (index % rule.index_stride || (rule.above_only && terrain.underground(point)) || props_.size() >= 65536) return;
        const auto id = rule.spot_budget ? 0x2000000000000000ull + emitted_props++ : 0x2100000000000000ull + props_.size();
        const auto alternate = rule.cue_overrides.find(visual);
        const std::string_view cue = alternate == rule.cue_overrides.end() ? rule.cue : alternate->second;
        const auto interval = rule.interval + (rule.interval_variants ? index % rule.interval_variants : 0);
        props_.push_back({{cue, point, id, rule.gain, rule.range, rule.priority}, interval, -1, index, &rule});
    };
    for (std::size_t index = 0; index < world.objects().size(); ++index) {
        const auto &object = world.objects()[index];
        const auto local = [&](const AudioPropRule &rule, std::array<double, 3> center = {}) {
            const auto &o = rule.offset;
            const double height = std::max(rule.minimum_height, object.height / object.scale * rule.height_fraction);
            return space.offset(object.position, (center[0] + o[0]) * object.scale,
                (center[1] + o[1] + height) * object.scale, (center[2] + o[2]) * object.scale, object.yaw);
        };
        const auto visual = world.catalog().visuals.find(object.base);
        if (visual != world.catalog().visuals.end()) for (const auto &light : visual->second.lights) {
            using E = VisualRecipe::Light::Emitter;
            using A = AudioPropRule::Anchor;
            const auto anchor = light.emitter == E::Torch ? A::Torch : light.emitter == E::Candle ? A::Candle : A::Lantern;
            if (light.emitter == E::None) continue;
            for (const auto &rule : content->props)
                if (rule.anchor == anchor && matches(rule, object.base))
                    add(rule, local(rule, {light.center[0], light.center[1], light.center[2]}), index, object.base);
        }
        for (const auto &rule : content->props)
            if (rule.anchor == AudioPropRule::Anchor::Object && matches(rule, object.base))
                add(rule, local(rule), index, object.base);
    }
    for (const auto &fort : world.fortresses()) if (fort.body.handle)
        for (const auto &rule : content->props) if (rule.anchor == AudioPropRule::Anchor::Fortress)
            add(rule, space.offset(fort.position, rule.offset[0], rule.offset[1], rule.offset[2], fort.yaw),
                static_cast<std::size_t>(-1), {});
    epoch_ = world.epoch();
}

void AudioScene::ambience(Audio &audio, const World &world, const Camera &listener, double time) {
    constexpr std::uint64_t area = 0x3000000000000000ull;
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const bool below = terrain.underground(listener.position);
    const auto in_range = [&](h3::Vec point, double distance) {
        return space.distance_key(point, listener.position) <= space.distance_limit(distance);
    };
    const auto *content = world.catalog().audio_content.get();
    if (!content) return;
    unsigned grove = 0, spots = 0;
    const auto bound_offer = [&](std::string_view binding, h3::Vec point, std::uint64_t source) {
        if (const auto emitter = audio.bound_emitter(binding, point, source)) offer(world, listener, *emitter);
    };
    for (auto &prop : props_) {
        if (prop.object_index < world.objects().size() && !world.objects()[prop.object_index].enabled)
            continue;
        auto source = prop.emitter;
        if (!in_range(source.point, source.range + 1.4))
            continue;
        const auto &rule = *prop.rule;
        if (rule.grove_radius > 0) grove += in_range(source.point, rule.grove_radius);
        if (prop.interval == 0) {
            offer(world, listener, source);
            continue;
        }
        if (rule.spot_budget && spots >= 5)
            continue;
        const double offset = rule.phase_jitter ? static_cast<double>((source.source * 2654435761u >> 12) & 1023) / 1024 : 0;
        const double phase = (time + rule.phase_seconds) / prop.interval + offset;
        const auto slot = static_cast<std::int64_t>(phase);
        if (prop.last == slot || phase - slot >= (rule.window_seconds ? rule.window / prop.interval : rule.window))
            continue;
        if (!in_range(source.point, source.range))
            continue;
        prop.last = slot;
        if (rule.spot_budget) ++spots;
        const auto origin = source.point;
        if (below && !rule.below_cue.empty()) source.cue = rule.below_cue;
        if (below && !rule.below_portal_role.empty()) {
            double nearest = 1e10;
            for (const auto &portal : props_) if (portal.rule->role == rule.below_portal_role &&
                (portal.object_index >= world.objects().size() || world.objects()[portal.object_index].enabled)) {
                const auto distance = space.dist(listener.position, portal.emitter.point);
                if (distance < nearest) { nearest = distance; source.point = portal.emitter.point; }
            }
        }
        const auto delay = rule.propagate ? static_cast<float>(space.dist(listener.position, origin) / 343) : 0.f;
        audio.emit({source.cue, source.point, source.gain, delay, 0, 0, source.range, source.priority, 1, true});
    }

    for (std::size_t i = 0; i < content->areas.size(); ++i) {
        const auto &rule = content->areas[i];
        if ((rule.underground && *rule.underground != below) ||
            (rule.crypt && *rule.crypt != terrain.recipe().crypt) ||
            (rule.grove && *rule.grove != (grove > 0)) ||
            (rule.material && *rule.material != world.ground_material(listener.position))) continue;
        bound_offer(rule.binding, rule.surface ? terrain.surface(listener.position) : listener.position, area + rule.source_offset);
    }

    if (content->rivers && terrain.recipe().rivers &&
        (!terrain.recipe().closed_ground || space.ground(listener.position).t > .28)) {
        const auto &river = *content->rivers;
        const auto [u, v, height] = space.fermi(listener.position);
        (void)height;
        for (int i = 0; i < terrain.recipe().rivers; ++i) {
            const double x = (i - (terrain.recipe().rivers - 1) * .5) * terrain.river_spacing();
            if (std::abs(u - x) > river.reach)
                continue;
            const auto cross = std::min_element(terrain.crossings().begin(), terrain.crossings().end(),
                [v](double a, double b) { return std::abs(a - v) < std::abs(b - v); });
            const bool by_bridge = cross != terrain.crossings().end() && std::abs(*cross - v) < river.crossing_reach;
            const auto key = area + 100 + i * 4;
            const double level = terrain.water_level();
            const auto center = space.from_fermi(x, by_bridge ? *cross : v, level + river.height);
            const auto channel = terrain.sample(center);
            if ((!channel.water && !channel.bridge) ||
                space.dist(h3::origin(), space.ground(center)) > terrain.playable_radius())
                continue;
            bound_offer(by_bridge ? river.bridge : river.current, center, key);
            const double bank_offset = terrain.recipe().water_level ? river.raised_bank_offset : river.bank_offset;
            const auto bank = space.from_fermi(x + (u >= x ? bank_offset : -bank_offset), v, level + river.bank_height);
            bound_offer(river.bank, bank, key + 1);
            if (by_bridge)
                bound_offer(river.eddy, space.from_fermi(x, *cross + (v >= *cross ? river.eddy_offset : -river.eddy_offset), level + river.height), key + 2);
        }
    }
    if (!terrain.recipe().crypt || content->wisp_binding.empty())
        return;
    for (std::size_t i = 0; i < wisps_.size(); ++i) {
        const auto wisp = wisp_pose(terrain, i, time);
        if (!wisp) {
            wisps_[i] = false;
            continue;
        }
        const auto *binding = audio_binding(content, content->wisp_binding);
        if (!wisps_[i] && binding && in_range(wisp->point, binding->range)) {
            audio.emit_bound(content->wisp_binding, wisp->point);
            wisps_[i] = true;
        }
    }
}
} // namespace curved
