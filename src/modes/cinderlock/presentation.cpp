#include "modes/cinderlock/presentation.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::cinderlock {
namespace {

constexpr std::array<float, 3> neutral{.93f, .88f, .77f}, trim{.93f, .64f, .37f};
constexpr std::uint64_t source_group = 0xC104000000000000ULL;
constexpr double tau = 2 * std::numbers::pi;

RailPose observed(const Cart &cart, const h3::Space &space, double alpha) {
    const auto point = space.interpolate(cart.previous.point, cart.pose.point, alpha);
    const auto yaw = cart.previous.yaw + alpha * std::remainder(cart.pose.yaw - cart.previous.yaw, tau);
    return {point, yaw};
}

} // namespace

void Presentation::step(Audio &audio, Match &match, const MotionHistory &motion, const Camera &listener) {
    auto &world = match.world();
    audio_.step(audio, world, motion, listener);
    audio.events(world.events());
    audio.sounds(world.sounds());
    world.clear_sounds();
    for (const auto &signal : match.notices()) {
        if (signal.signal == Signal::Result && signal.team < 0)
            audio.emit_bound("cinderlock:draw", signal.point);
        else
            audio.emit_mode("cinderlock", static_cast<std::size_t>(signal.signal), signal.point,
                signal.signal == Signal::Start ? match.player_team() == 1 : signal.team == 1);
    }
}

std::span<const AudioEmitter> Presentation::sources(Audio &audio, const Match &match,
                                                    const Battlefield &field, const MotionHistory &motion,
                                                    const Camera &listener, double alpha, bool paused) {
    sources_.clear();
    if (paused)
        return sources_;
    const auto &space = field.terrain.space();
    const auto offer = [&](std::string_view id, h3::Vec at, unsigned number) {
        if (const auto source = audio.bound_emitter(id, at, source_group + number);
            source && space.dist(at, listener.position) < source->range)
            sources_.push_back(*source);
    };
    offer("cinderlock:cavern", field.surface({-12., 4.}), 1);
    offer("cinderlock:sluice", field.surface(waterfall_site), 2);
    offer("cinderlock:slag", field.surface(lava_center), 3);
    for (std::size_t i = 0; i < field.points.size(); ++i)
        offer("cinderlock:points-idle", field.points[i], 8 + static_cast<unsigned>(i));
    for (std::size_t i = 0; i < field.terminals.size(); ++i)
        offer("cinderlock:cart-idle", field.terminals[i], 12 + static_cast<unsigned>(i));
    for (std::size_t i = 0; i < match.carts().size(); ++i)
        if (const auto &cart = match.carts()[i]; cart.active)
            offer("cinderlock:cart-walk", observed(cart, space, alpha).point, 20 + static_cast<unsigned>(i));
    const auto scene = audio_.sources(audio, match.world(), motion, listener, alpha, false);
    sources_.insert(sources_.end(), scene.begin(), scene.end());
    std::stable_sort(sources_.begin(), sources_.end(), [&](const auto &a, const auto &b) {
        const auto rank = [&](const AudioEmitter &candidate) {
            return candidate.gain *
                   std::max(0., 1. - space.dist(listener.position, candidate.point) / candidate.range);
        };
        return rank(a) > rank(b);
    });
    return sources_;
}

std::span<const SceneVisual> Presentation::visuals(const Match &match, const Battlefield &field,
                                                   const Camera &camera, double alpha) {
    const auto &space = field.terrain.space();
    const auto &factions = match.world().catalog().factions;
    visuals_.clear();
    for (const auto &cart : match.carts()) {
        if (!cart.active)
            continue;
        const auto pose = observed(cart, space, alpha);
        const int owner = cart.control.owner();
        const auto color = owner >= 0 ? factions[owner].color : neutral;
        visuals_.push_back({"cinderlock:ore_car", pose.point, pose.yaw, color});
        if (space.dist(camera.position, pose.point) > 31.)
            continue;
        constexpr unsigned marks = 40;
        for (unsigned i = 0; i < marks; ++i) {
            const double angle = tau * i / marks;
            const auto ground_point =
                space.offset(space.ground(pose.point), Rules::control_radius * std::sin(angle), 0,
                             Rules::control_radius * std::cos(angle));
            const auto wanted = space.lift(ground_point, space.height(pose.point));
            const auto floor = match.world().walking_surface(wanted, pose.point, .15);
            if (floor && std::abs(space.height(*floor) - space.height(pose.point)) <= Rules::control_height)
                visuals_.push_back({"cinderlock:ring_tick", *floor, angle + std::numbers::pi / 2, color});
        }
    }
    for (std::size_t i = 0; i < field.points.size(); ++i) {
        const auto &points = match.points()[i];
        const auto location = space.offset(field.points[i], 0., 1.25, 0.);
        const double start = points.branch ? .87 : -.87;
        const double amount =
            points.operator_body ? 1. - double(points.ends - match.now()) / Rules::points_cast : 0.;
        visuals_.push_back({"cinderlock:points_handle", location, std::lerp(start, -start, amount), trim});
    }
    for (std::size_t i = 0; i < field.shutters.size(); ++i) {
        bool seen = false;
        for (std::size_t j = 0; j < i; ++j)
            seen |= field.shutters[j] == field.shutters[i];
        if (seen)
            continue;
        double left = 0.;
        for (std::size_t j = i; j < field.shutters.size(); ++j)
            if (field.shutters[j] == field.shutters[i])
                left = std::max(left, match.shutter_remaining(j));
        if (left <= 0.)
            continue;
        const auto &prop = field.props[field.shutters[i]];
        const double fraction = std::clamp(std::min(left, 3. - left) / .56, 0., 1.);
        visuals_.push_back({"cinderlock:depot_shutter", space.offset(prop.position, 0., 4.3 * fraction, 0.),
                            prop.yaw, neutral});
    }
    for (std::size_t i = 0; i < field.tracks.overhead.size(); ++i) {
        const auto &track = field.tracks.overhead[i];
        const double progress = std::fmod(match.world().time() + i * 17., 85.) / 85.;
        const auto pose = track.sample(space, progress * track.length());
        visuals_.push_back({"cinderlock:ore_car", space.offset(pose.point, 0., .12, 0.), pose.yaw, trim});
        if (i == 0)
            visuals_.push_back(
                {"cinderlock:overhead_rider", space.offset(pose.point, 0., .12, 0.), pose.yaw, trim});
    }
    return visuals_;
}

} // namespace curved::cinderlock
