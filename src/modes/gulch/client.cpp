#include "modes/gulch/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"
#include "modes/gulch/audit.hpp"
#include "modes/gulch/details.hpp"
#include "app/combat_session.hpp"
#include "app/field_showcase.hpp"
#include "app/route_gpu.hpp"
#include "modes/gulch/route_fields.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "audio/scene.hpp"
#include "modes/gulch/hud.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"
#include <algorithm>
#include <backends/imgui_impl_opengl3.h>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace curved::gulch {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr double pi = std::numbers::pi;

std::optional<int> capture_count(std::string_view text) {
    if (text.empty())
        return {};
    int value = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end)
        return {};
    return value;
}

class Client {
  public:
    Client(AppRuntime &runtime, const Catalog &catalog, const Battlefield &field, const fs::path &assets,
           const fs::path &user, bool no_vsync, const CombatAiOptions &adaptive = {}, bool exhibition = false)
        : runtime_(runtime), catalog_(catalog), field_(field), assets_(assets), user_(user),
          no_vsync_(no_vsync), adaptive_(adaptive),
          loading_routes_(load_route_device(std::getenv("CURVED_CPU_ROUTES") == nullptr)),
          renderer_(catalog, field.terrain, false, field.props),
          audio_(catalog, assets, runtime.battle_audio_bank()) {
        // The battlefield atlas uses native west and north as its chart axes.
        camera_.reflected_chart = true;
        if (!user.empty())
            settings_.load(user / "settings.json", input_);
        saved_input_ = input_;
        if (adaptive_.mode)
            settings_.combat_ai_mode = *adaptive_.mode;
        if (exhibition) {
            saved_teams_ = settings_;
            field_teams(settings_, catalog_);
        }
        ensure_activate_binding();
        runtime_.set_presentation(settings_.graphics, user_.empty(), no_vsync_);
        renderer_.set_weather(Weather::Clear);
        audio_.master = settings_.master;
        audio_.effects = settings_.effects;
        audio_.ambience = settings_.ambience;
        audio_.muted = settings_.mute;
        focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        policy_.fixed_roster = true;
        policy_.destinations = runtime_.destinations;
        variables_ = {capture_variable(0, "gulch.moonwood.captures"),
                      capture_variable(1, "gulch.ember.captures"),
                      {"gulch.captures_to_win", "Positive whole number of captures required. -1 is unlimited.",
                       [this](const World &) { return std::to_string(match_->captures_to_win()); },
                       [this](World &, std::string_view text) {
                           const auto value = capture_count(text);
                           return value && match_->set_captures_to_win(*value);
                       }}};
        policy_.variables = variables_;
        policy_.possess = [this](Handle body) {
            if (!match_->take_control(body))
                return false;
            resume();
            return true;
        };
        policy_.release = [this] {
            overlays_.spectated = {};
            match_->watch();
            resume();
        };
        policy_.can_spectate = [this] {
            return match_->player_team() < 0 && match_->phase() != Phase::Complete;
        };
        reset();
        if (exhibition) {
            if (!combat_.error().empty() || !match_->world().adaptive_combat(0) || match_->world().adaptive_combat(1))
                throw std::runtime_error("Could not start trained Moonwood against Ember. " + combat_.error());
            match_->watch();
        }
    }

    bool run(const fs::path &output, double profile_seconds = 0) {
        if (profile_seconds > 0) {
            if (match_->phase() == Phase::Deployment) match_->watch();
            for (Tick tick = 0; tick < seconds(120) && match_->phase() != Phase::Complete; ++tick)
                match_->step();
            match_->world().clear_sounds();
            camera_.focus(field_.surface(0, 0), 40);
            camera_.pitch = .55;
        }
        auto previous = Clock::now();
        const auto started = previous;
        while (!quit_ && !title_) {
            const auto now = Clock::now();
            const double elapsed = std::chrono::duration<double>(now - previous).count();
            previous = now;
            const bool fast_forward = poll();
            if (quit_)
                break;
            if (fast_forward) {
                clear_input();
                controller_aim_ = false;
                auto &world = match_->world();
                quit_ = !runtime_.fast_forward(input_, audio_, world, combat_, [&] {
                    if (match_->phase() == Phase::Complete)
                        return false;
                    match_->step();
                    return true;
                });
                if (!quit_) {
                    accumulator_ = 0;
                    previous = Clock::now();
                    focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
                    motion_.clear();
                    scene_.reset(world);
                    signal_cursor_ = match_->objective_signals().sequence();
                    sync_camera();
                }
                continue;
            }
            runtime_.observe_frame(elapsed * 1000, match_->now(), match_->world().stats().last_tick_ms);
            runtime_.team_chat.advance(match_->world());
            begin_frame();
            advance(std::min(.10, elapsed));
            apply(draw());
            const bool finished = profile_seconds > 0 &&
                                  std::chrono::duration<double>(now - started).count() >= profile_seconds;
            if (finished) {
                fs::create_directories(output);
                Renderer::screenshot(output / "profile.bmp", width_, height_);
            }
            runtime_.swap();
            if (finished)
                break;
        }
        combat_.finish();
        runtime_.team_chat.finish();
        write_report(output);
        if (!user_.empty() && profile_seconds <= 0)
            save_settings();
        return title_;
    }

    bool capture_entry(const fs::path &output) {
        fs::create_directories(output);
        const auto frame = [&] { begin_frame(); apply(draw()); runtime_.swap(); };
        const auto capture = [&](const char *name) {
            frame(); begin_frame(); apply(draw());
            Renderer::screenshot(output / (std::string(name) + ".bmp"), width_, height_);
            runtime_.swap();
        };
        const auto activate = [&](const char *label) {
            const std::string_view action=label;
            if(action=="Character and team")runtime_.content_ui().enqueue({{"action","navigate"},{"value","deployment"}});
            else if(action.starts_with("Join "))runtime_.content_ui().enqueue({{"action","deployment-team"},{"value",catalog_.factions[0].id}});
            else if(action=="Return to title") {
                runtime_.content_ui().enqueue({{"action","leave"}});frame();
                runtime_.content_ui().enqueue({{"action","confirm-leave"}});
            } else throw std::runtime_error("Unknown external interface diagnostic action");
            frame();
        };
        capture("deployment");
        activate("Character and team");
        if (runtime_.content_ui().document() != "deployment")
            throw std::runtime_error("Gulch did not open Character and team");
        capture("deployment-character");
        activate(("Join " + catalog_.factions[0].name).c_str());
        if (!match_->world().possessed() || match_->player_team() != 0)
            throw std::runtime_error("Gulch menu did not join Moonwood");
        capture("joined-player");
        hud_.paused = true;
        hud_.menu_navigation.show(GameMenuPage::Root);
        capture("paused-player");
        activate("Return to title");
        if (!title_) throw std::runtime_error("Gulch did not activate Return to title");
        std::ofstream stream(output / "entry.json");
        stream << Json{{"normal_menu_entry",true},{"character_menu",true},{"joined_team",0},
                       {"possessed",true},{"return_to_title",true},
                       {"ui_activation","External presentation events and native admission; no physical device claim"}}.dump(2) << '\n';
        if (!stream) throw std::runtime_error("Could not write Gulch entry receipt");
        return true;
    }

    void capture(const fs::path &output, bool hud_only = false) {
        fs::create_directories(output);
        const auto &space = field_.terrain.space();
        auto files = Json::array();
        AuditCapture audit;
        const auto shot = [&](const char *name, bool hud = false) {
            if (!audit.wants(name))
                return;
            const auto file = std::string(name) + ".bmp";
            for (int pass = 0; pass < (hud ? 2 : 1); ++pass) {
                begin_frame();
                draw(!hud);
                if (!hud || pass == 1)
                    Renderer::screenshot(output / file, width_, height_);
                runtime_.swap();
            }
            files.push_back(file);
            audit.record(name, field_, match_->world(), camera_.view(space, double(width_) / height_), width_, height_, renderer_.stats());
        };
        if (hud_only) {
            match_->world().ai = false;
            apply({.join = 0});
            if (!match_->world().possessed())
                throw std::runtime_error("Could not join the Gulch HUD diagnostic");
            shot("hud-player", true);
            return;
        }
        shot("01-deployment", true);
        hud_.map = true;
        shot("02-battle-map", true);
        hud_.map = false;
        overview();
        camera_.yaw = pi + .03;
        camera_.pitch = 1.48;
        camera_.distance = 388;
        shot("03-overhead");
        // Source geographic north is about 4.3 degrees from the fitted flag
        // axis. Retain both views so a rotated chart is never read as a flip.
        camera_.yaw = pi - std::atan2(.9144 * 46.92, 566.28 * 624.4004 / std::hypot(624.4004, 46.92));
        shot("84-geographic-north");
        camera_.focus(field_.surface(0, 36), 177);
        camera_.yaw = pi + .035;
        camera_.pitch = .25;
        shot("04-midfield-north");
        camera_.focus(field_.surface(-17, -83), 111);
        camera_.yaw = .18;
        camera_.pitch = .34;
        shot("05-midfield-south");
        match_->world().ai = false;
        apply({.join = 0});
        shot("06-preparation", true);
        for (Tick i = 0; i < seconds(10); ++i)
            match_->step();
        const auto eye = [&](h3::Vec feet, h3::Vec toward, double pitch = 0.) {
            camera_.focus(space.offset(feet, 0., 1.66, 0.));
            camera_.first_person = true;
            camera_.yaw = field_.heading(feet, toward) + pi;
            camera_.pitch = pitch;
        };
        const auto player = match_->world().possessed();
        for (int team = 0; team < team_count; ++team) {
            const auto route = approach(team, Lane::Tunnel);
            const auto local = [&](double x, double y, double z) { return field_.hall_point(team, x, y, z); };
            eye(local(-6.5, hall::floor, -2.6), field_.flags[team], .11);
            shot(team == 0 ? "07-moonwood-flag-room" : "08-embermill-flag-room");
            eye(space.offset(field_.roof_point(team, 0), 0., 0., -3.5, speed_room_yaw(team, space)),
                field_.approach_point(team, Lane::Tunnel, 2), -.10);
            shot(team == 0 ? "09-moonwood-tunnel" : "10-embermill-tunnel");
            camera_.focus(local(-2., 3.9, 8.5), 49.);
            camera_.yaw = bases[team].yaw - .76;
            camera_.pitch = .58;
            shot(team == 0 ? "11-moonwood-approach" : "12-embermill-approach");
            // Inspect from the walked route: an orbit behind this forested
            // bend can put the diagnostic eye inside an unrelated tree crown.
            eye(field_.roof_point(team, 4), field_.roof_point(team, 6), .06);
            shot(team == 0 ? "17-moonwood-roof-path" : "18-embermill-roof-path");
            camera_.focus(local(-.4, 6.45, 8.0), 27.);
            camera_.yaw = bases[team].yaw + .58;
            camera_.pitch = 1.12;
            shot(team == 0 ? "19-moonwood-roof" : "20-embermill-roof");
            eye(field_.balconies[team], field_.flags[team], -.35);
            shot(team == 0 ? "23-moonwood-balcony" : "24-embermill-balcony");
            eye(local(-21.28, hall::floor, -.48), local(-15.85, hall::floor, 7.4), .16);
            shot(team == 0 ? "25-moonwood-lobby" : "26-embermill-lobby");
            eye(local(-7.5, hall::floor, -5.35), local(4.0, 2.3, 8.1), .12);
            shot(team == 0 ? "27-moonwood-passages" : "28-embermill-passages");
            eye(local(8.6, hall::floor, 15.0), local(14.3, hall::floor, 12.25), -.03);
            shot(team == 0 ? "29-moonwood-window" : "30-embermill-window");
            eye(field_.approach_point(team, Lane::Graveyard, 0), local(-20.6, 2.7, 8.4), .04);
            shot(team == 0 ? "31-moonwood-lobby-exterior" : "32-embermill-lobby-exterior");
            const auto mouth = tunnel_mouth_legs[team];
            const auto exit = field_.tunnel_mouths[team];
            eye(field_.surface(route[mouth + 1]), exit, .07);
            shot(team == 0 ? "33-moonwood-tunnel-mouth" : "34-embermill-tunnel-mouth");
            const auto chamber = speed_room_entries[team].native(space);
            const auto chamber_yaw = speed_room_yaw(team, space);
            const auto across_tunnel = space.offset(chamber, 1.82, 0., 0., chamber_yaw);
            eye(across_tunnel, space.offset(chamber, -8., 0., 0., chamber_yaw), -.075);
            shot(team == 0 ? "35-moonwood-speed-room" : "36-embermill-speed-room");
            const auto ramp = approach(team, Lane::Ramp);
            const auto ramp_entry = field_.surface(ramp[ramp_entry_leg]);
            camera_.focus(space.interpolate(exit, ramp_entry, .48), 43.);
            camera_.yaw = tunnel_cut(team).yaw + .35;
            camera_.pitch = .41;
            shot(team == 0 ? "37-moonwood-entrance-fork" : "38-embermill-entrance-fork");
            const double side = team == 0 ? 1. : -1.;
            const auto terrace_feet = field_.surface(side * 36., bases[team].hall.north - side * 29.);
            eye(terrace_feet, local(-21.9, 3.35, 10.2), .02);
            shot(team == 0 ? "39-moonwood-forecourt" : "40-embermill-forecourt");
            camera_.focus(local(3., 3.6, 8.1), 19.);
            camera_.yaw = bases[team].yaw + pi - .36;
            camera_.pitch = .25;
            shot(team == 0 ? "41-moonwood-balcony-and-passages" : "42-embermill-balcony-and-passages");
            eye(field_.approach_point(team, Lane::Tunnel, 2),
                field_.approach_point(team, Lane::Tunnel, tunnel_mouth_legs[team] - 1), .08);
            shot(team == 0 ? "49-moonwood-buried-tunnel" : "50-embermill-buried-tunnel");
            camera_.focus(space.offset(field_.approach_point(team, Lane::Tunnel, 2), 0., 10., 0.), 54.);
            camera_.yaw = bases[team].yaw - .30;
            camera_.pitch = 1.42;
            shot(team == 0 ? "51-moonwood-tunnel-hill" : "52-embermill-tunnel-hill");
            eye(local(-18.1, hall::roof_floor, 2.), local(-18.1, hall::roof_floor + .6, 17.), .025);
            shot(team == 0 ? "53-moonwood-upper-gallery" : "54-embermill-upper-gallery");
            eye(local(11.1, hall::roof_floor, 17.5), local(-16., hall::roof_floor + .8, 9.), .025);
            shot(team == 0 ? "55-moonwood-upper-court" : "56-embermill-upper-court");
            eye(field_.approach_point(team, Lane::Ramp, 3), local(-18.7, hall::connector_floor + 2., 19.), .015);
            shot(team == 0 ? "57-moonwood-upper-approach" : "58-embermill-upper-approach");
            eye(field_.approach_point(team, Lane::Ramp, 4), field_.approach_point(team, Lane::Ramp, 2), .04);
            shot(team == 0 ? "E0-moonwood-upper-gateway" : "E1-ember-upper-gateway");
            eye(field_.roof_point(team, 3), field_.roof_point(team, 5), .04);
            shot(team == 0 ? "E2-moonwood-roof-approach" : "E3-ember-roof-approach");
            camera_.focus(space.offset(field_.approach_point(team, Lane::Ramp, 3), 0., 2.3, 0.), 28.);
            camera_.yaw = field_.heading(field_.approach_point(team, Lane::Ramp, 3),
                                         field_.approach_point(team, Lane::Ramp, 2)) + .8;
            camera_.pitch = .35;
            shot(team == 0 ? "E4-moonwood-upper-foundations" : "E5-ember-upper-foundations");
        }
        eye(field_.hall_point(0, 8.35, hall::floor, 3.6), field_.hall_point(0, 8.35, 1.8, 8.1), .03);
        shot("D0-moonwood-twin-openings");
        const auto saw = space.offset(field_.approach_point(1, Lane::Ramp, 1), -6.2, 0., 2.0, bases[1].yaw);
        eye(space.offset(saw, 5.9, .17, 0., bases[1].yaw), space.offset(saw, 0., 1.5, 0., bases[1].yaw), .025);
        shot("D1-ember-saw-approach");
        eye(space.offset(saw, 1.5, .17, -.3, bases[1].yaw), space.offset(saw, -2., 1.5, -.45, bases[1].yaw), .01);
        shot("D2-ember-saw-interior");
        for (const std::size_t i : {2, 3}) {
            const auto p = field_.pickups[i];
            const double yaw = bases[supplies[i].team].yaw;
            const auto outside = field_.terrain.surface(space.offset(p, 6.1, 0., 11.4, yaw));
            eye(outside, space.offset(p, 0., 2.4, 0.), .06);
            shot(i == 2 ? "21-moonwood-restoration" : "22-embermill-restoration");
        }
        const auto pavilion = field_.surface(97., 181.);
        eye(field_.terrain.surface(space.offset(pavilion, 0., 0., -9., bases[0].yaw + .2)),
            space.offset(pavilion, 0., 4.0, 0.), -.055);
        shot("43-moonwood-graveyard-pavilion");
        eye(field_.surface(-68., -247.), space.offset(field_.surface(mill_yard), 0., 4., 0.), .02);
        shot("44-embermill-logging-yard");
        camera_.focus(field_.hall_point(0, 0., 6., -2.), 68.);
        camera_.yaw = bases[0].yaw - .70;
        camera_.pitch = .34;
        shot("45-moonwood-compound");
        camera_.focus(field_.hall_point(1, 0., 6., -2.), 68.);
        camera_.yaw = bases[1].yaw - .70;
        camera_.pitch = .34;
        shot("46-embermill-compound");
        eye(field_.surface(-70., 84.), space.offset(field_.surface(-57., 151.), 0., 8., 0.), -.025);
        shot("47-violet-forest");
        camera_.focus(space.offset(field_.surface(-15., -174.), 0., 5., 0.), 110.);
        camera_.yaw = .12;
        camera_.pitch = .32;
        shot("48-logging-terraces");
        const auto orbit_detail = [&](const char *name, h3::Vec focus, double distance, double yaw,
                                      double pitch = .42) {
            camera_.focus(space.offset(focus, 0., 1.8, 0.), distance);
            camera_.yaw = yaw;
            camera_.pitch = pitch;
            for (int attempt = 0; attempt < 24; ++attempt) {
                const auto view = camera_.view(space, double(width_) / height_);
                const double ground = space.height(field_.terrain.surface(view.position));
                if (space.height(view.position) >= ground + 1.7)
                    break;
                camera_.keep_above(space, ground + 1.7, double(width_) / height_);
            }
            shot(name);
        };
        orbit_detail("59-moonwood-graveyard", field_.yards[0], 29., bases[0].yaw + .55);
        orbit_detail("85-moonwood-east-gazebo", field_.surface(-55.7813, 271.0176), 30., -.8, .35);
        orbit_detail("86-east-camp-tents", field_.surface(-52., 173.), 24., .7, .40);
        orbit_detail("87-ember-camp-tents", field_.surface(46., -172.), 28., -.75, .40);
        orbit_detail("88-west-hollow-trunk", field_.surface(132.035, 19.446), 72., -.5, .38);
        orbit_detail("89-east-hollow-trunk", field_.surface(-167.402, 167.512), 74., .75, .38);
        orbit_detail("C0-moonwood-rear-roof", field_.hall_point(0, 0., 6., -2.), 68., bases[0].yaw + pi + .5, .72);
        orbit_detail("C1-ember-rear-roof", field_.hall_point(1, 0., 6., -2.), 68., bases[1].yaw + pi + .5, .72);
        for (int team = 0; team < team_count; ++team) {
            eye(field_.hall_point(team, 8.5, hall::floor, 13.), field_.hall_point(team, 14., 2.1, 9.5), -.04);
            shot(team == 0 ? "C2-moonwood-window-side" : "C3-ember-window-side");
        }
        eye(field_.surface(-55.7813, 271.0176), space.offset(field_.surface(-55.7813, 271.0176), 2., 9., 0.), .80);
        shot("C4-gazebo-underside");
        for (const auto &prop : field_.props)
            if (prop.enabled && prop.name == "Surveyed camp tent") {
                const auto feet = field_.terrain.surface(space.offset(prop.position, 0., 0., 1.8 * prop.scale, prop.yaw));
                eye(feet, space.offset(prop.position, -.7 * prop.scale, 1.3 * prop.scale, -1.7 * prop.scale, prop.yaw), -.30);
                const auto coordinates = space.fermi(prop.position);
                const std::string label = (prop.visual == "gulch:moon_camp_tent" ? "C5-moonwood-camp-" : "C6-ember-camp-") +
                    std::to_string(static_cast<int>(std::round(coordinates[0]))) + "-" +
                    std::to_string(static_cast<int>(std::round(coordinates[1]))) + "-interior";
                shot(label.c_str());
            }
        for (const auto &prop : field_.props)
            if (prop.enabled && prop.visual == "gulch:hollow_trunk") {
                orbit_detail(space.fermi(prop.position)[0] > 0 ? "C7-west-stump-cavity" : "C8-east-stump-cavity",
                    space.offset(prop.position, 0., 15. * prop.scale, 0.), 55., .45, 1.23);
            }
        orbit_detail("60-embermill-graveyard", field_.yards[1], 29., bases[1].yaw + .55);
        orbit_detail("61-moonwood-rear-camp", field_.surface(detail::rear_camp), 38., bases[0].yaw - .8, 1.18);
        eye(field_.surface(-103., 134.), space.offset(field_.surface(detail::forest_hollow), 0., 2., 0.), -.02);
        shot("62-moonwood-forest-hollow");
        constexpr std::array hut_backs{"75-moonwood-restoration-hut-rear", "76-embermill-restoration-hut-rear",
                                       "63-moonwood-fury-hut-rear", "64-embermill-fury-hut-rear"};
        constexpr std::array hut_rooms{"65-moonwood-restoration-hut-inside", "66-embermill-restoration-hut-inside",
                                       "67-moonwood-fury-hut-inside", "68-embermill-fury-hut-inside"};
        for (std::size_t i = 2; i < supplies.size(); ++i) {
            const auto p = field_.pickups[i];
            const auto yaw = bases[supplies[i].team].yaw;
            eye(field_.terrain.surface(space.offset(p, -6.7, 0., -8.5, yaw)),
                space.offset(p, 0., 2.2, -3.9, yaw), .06);
            shot(hut_backs[i - 2]);
            eye(space.offset(p, .9, 0., 2.35, yaw), space.offset(p, -.6, 1., -3.1, yaw), .025);
            shot(hut_rooms[i - 2]);
        }
        orbit_detail("69-embermill-sawmill-close", field_.surface(mill_yard), 23., -.49 + .60, .31);
        orbit_detail("70-embermill-sawmill-rear", field_.surface(mill_yard), 35., -.49 + pi - .60, .78);
        orbit_detail("71-embermill-west-hoist", field_.surface(-136.35, -254.56), 68., -.75, .40);
        orbit_detail("72-embermill-lower-hoist", field_.surface(-166.41, -178.17), 68., .64, .40);
        eye(field_.surface(-69., 26.), space.offset(field_.surface(detail::forest_crossroads), 0., 2., 0.), -.015);
        shot("73-moonwood-crossroads");
        eye(field_.surface(82., -3.), space.offset(field_.surface(detail::broken_cart), 0., 2., 0.), -.02);
        shot("74-midfield-cart-corner");
        eye(field_.approach_point(0, Lane::Ramp, 15),
            space.offset(field_.surface(detail::forest_hollow), 0., 4., 0.), -.02);
        shot("77-forest-side-track");
        eye(field_.surface(-87., -104.), space.offset(field_.surface(-103., -122.), 0., 4., 0.), -.01);
        shot("78-logging-side-track");
        constexpr std::array perimeter_sites{Site{165., 260., 0.}, Site{195., 95., 0.},
            Site{195., -95., 0.}, Site{165., -260., 0.}, Site{-165., -260., 0.},
            Site{-195., -95., 0.}, Site{-195., 95., 0.}, Site{-165., 260., 0.}};
        constexpr std::array perimeter_names{"90-perimeter-nw", "91-perimeter-w-north", "92-perimeter-w-south",
            "93-perimeter-sw", "94-perimeter-se", "95-perimeter-e-south", "96-perimeter-e-north", "97-perimeter-ne"};
        for (std::size_t i = 0; i < perimeter_sites.size(); ++i) {
            const auto p = field_.surface(perimeter_sites[i]);
            camera_.focus(p, 64.);
            camera_.yaw = field_.heading(p, field_.surface(0., 0.));
            camera_.pitch = .56;
            shot(perimeter_names[i]);
        }
        constexpr std::array sector_corners{Site{228.,354.,0.}, Site{228.,177.,0.}, Site{228.,0.,0.},
            Site{228.,-177.,0.}, Site{228.,-354.,0.}, Site{114.,-354.,0.}, Site{0.,-354.,0.}, Site{-114.,-354.,0.},
            Site{-228.,-354.,0.}, Site{-228.,-177.,0.}, Site{-228.,0.,0.}, Site{-228.,177.,0.},
            Site{-228.,354.,0.}, Site{-114.,354.,0.}, Site{0.,354.,0.}, Site{114.,354.,0.}};
        for (std::size_t i = 0; i < sector_corners.size(); ++i) {
            const auto a = sector_corners[i], b = sector_corners[(i + 1) % sector_corners.size()];
            const auto focus = field_.surface((a.west + b.west) * .42, (a.north + b.north) * .42);
            const auto name = "p" + std::string(i < 10 ? "0" : "") + std::to_string(i) + "-perimeter-sector";
            orbit_detail(name.c_str(), focus, 68., field_.heading(focus, field_.surface(0.,0.)), .70);
        }
        constexpr std::array powerup_views{"79-speed-pickup", "80-restoration-pickup", "81-fury-pickup"};
        for (std::size_t kind = 0; kind < powerup_views.size(); ++kind) {
            const auto p = field_.pickups[kind * 2];
            const double yaw = kind == 0 ? speed_room_yaw(0, space) : bases[0].yaw;
            eye(space.offset(p, 1.65, 0., 2.95, yaw), p, -.21);
            shot(powerup_views[kind]);
        }
        for (Tick tick = 0; tick < seconds(1); ++tick)
            match_->step();
        shot("82-fury-pickup-later");
        shot("83-fury-pickup-paused");
        if (!match_->world().teleport(player, field_.hall_point(1, 0, .17, -9.3)))
            throw std::runtime_error("Could not stage Gulch flag interaction");
        for (Tick i = 0; i < seconds(5); ++i)
            match_->step();
        settings_.character_first_person = false;
        previous_body_ = {};
        sync_camera();
        if (match_->flag_action(player) != FlagAction::Take)
            throw std::runtime_error("Gulch flag prompt did not become available");
        shot("13-take-flag", true);
        if (!match_->interact(player))
            throw std::runtime_error("Gulch flag interaction was rejected");
        shot("14-carrier", true);
        const auto console = capture_score_controls(output, shot, player);
        write_report(output, files, console);
        match_->set_captures_to_win(4);
        const auto prior_epoch = match_->world().epoch();
        auto &overlay = runtime_.console;
        overlay.set_open(true);
        SDL_strlcpy(overlay.command, "restart", sizeof(overlay.command));
        for (int frame = 0; frame < 3; ++frame) {
            begin_frame();
            draw();
            runtime_.swap();
        }
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        begin_frame();
        apply(draw());
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        runtime_.swap();
        if (overlay.open || match_->world().epoch() == prior_epoch || match_->now() != 0 ||
            match_->phase() != Phase::Deployment || match_->captures_to_win() != 4 || match_->scores() != std::array{0, 0})
            throw std::runtime_error("Gulch console restart did not reset the match and retain its capture target");
        shot("17-restarted-match", true);
        audit.write(output, field_, match_->world());
    }

  private:
    Json capture_score_controls(const fs::path &output, const auto &shot, Handle carrier) {
        auto &world = match_->world();
        auto &console = runtime_.console;
        auto commands = Json::array();
        const auto submit = [&](const std::string &command, std::string_view expected, bool accepted = true) {
            const auto result = console.buffer.submit(world, command, {}, policy_);
            if (result.success != accepted || result.text.find(expected) == std::string::npos)
                throw std::runtime_error("Unexpected Gulch console result for " + command + ": " + result.text);
            commands.push_back({{"command", command}, {"text", result.text}, {"success", result.success}});
            return result.text;
        };
        submit("setvar gulch.moonwood.captures 3", "= 3");
        if (match_->phase() != Phase::Complete || match_->winner() != 0)
            throw std::runtime_error("Gulch console did not resolve the finite match");
        submit("setvar gulch.captures_to_win -1", "= -1");
        submit("setvar gulch.ember.captures 2", "= 2");
        submit("setvar gulch.ember.captures -1", "Value rejected", false);
        submit("setvar gulch.moonwood.captures 2147483648", "Value rejected", false);
        submit("setvar gulch.captures_to_win 0", "Value rejected", false);
        submit("setvar gulch.captures_to_win 3.0", "Value rejected", false);
        submit("getvar gulch.moonwood.captures", "= 3");
        submit("getvar gulch.ember.captures", "= 2");
        submit("getvar gulch.captures_to_win", "= -1");
        console.buffer.lines.clear();
        const auto listed = submit("var", "gulch.captures_to_win = -1");
        if (listed.find("gulch.moonwood.captures = 3") == std::string::npos ||
            listed.find("gulch.ember.captures = 2") == std::string::npos)
            throw std::runtime_error("Gulch capture counters missing from var");
        console.set_open(true);
        shot("15-console", true);
        console.set_open(false);
        world.combat = false;
        if (!world.teleport(carrier, field_.hall_point(0, 0., .17, -9.8)))
            throw std::runtime_error("Could not stage the unlimited capture");
        match_->step();
        if (match_->phase() != Phase::Battle || match_->scores() != std::array{4, 2} ||
            match_->flags()[1].state != FlagState::Resetting)
            throw std::runtime_error("Unlimited Gulch match did not score past three");
        previous_body_ = {};
        sync_camera();
        shot("16-unlimited-capture", true);
        const auto result = Json{{"commands", std::move(commands)}, {"captures_after_score", match_->scores()}};
        std::ofstream receipt(output / "console.json");
        receipt << result.dump(2) << '\n';
        if (!receipt)
            throw std::runtime_error("Could not save Gulch console diagnostics");
        return Json{{"captures_after_score", match_->scores()}, {"commands", "console.json"}};
    }

    ConsoleVariable capture_variable(int team, std::string_view name) {
        return {name, "Current team captures. Enter a non-negative whole number.",
                [this, team](const World &) { return std::to_string(match_->scores()[team]); },
                [this, team](World &, std::string_view text) {
                    const auto value = capture_count(text);
                    return value && match_->set_captures(team, *value);
                }};
    }

    double aspect() const {
        return double(width_) / height_;
    }
    bool paused() const {
        return hud_.paused || runtime_.console.open || runtime_.feedback.open();
    }
    bool captured() const {
        return camera_.death_hold || paused() || hud_.map || hud_.scores || input_.binding() || chat_.open() || !focused_ ||
               match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete;
    }
    double alpha() const {
        return paused() ? 1. : std::clamp(accumulator_ / limits::step, 0., 1.);
    }

    void clear_input() {
        input_.clear();
        primary_tap_ = secondary_tap_ = ability_tap_ = false;
        class_taps_ = 0;
        match_->world().player_intent({.target = {}, .cancelled = true});
    }

    void overview() {
        camera_.focus(field_.surface(0, 12), 307);
        camera_.yaw = pi + .11;
        camera_.pitch = 1.09;
    }

    void configure_combat_ai() {
        runtime_.combat_models.use_profile(assets_, user_);
        if (!user_.empty())
            combat_.configure(match_->world(), assets_, user_, settings_, adaptive_, team_count);
        hud_.combat_ai_error = combat_.error();
    }

    void reset() {
        const int required = match_ ? match_->captures_to_win() : default_captures_to_win;
        combat_.finish();
        match_ = std::make_unique<Match>(catalog_, field_, settings_.spawn_rosters(catalog_.factions));
        if (loading_routes_.valid()) {
            const auto start = Clock::now();
            routes_ = loading_routes_.get();
            route_wait_ = std::chrono::duration<double>(Clock::now() - start).count();
        }
        prepare_routes(match_->world(), field_, routes_.compute.get());
        runtime_.team_chat.attach(match_->world(), user_);
        match_->set_captures_to_win(required);
        scene_.reset(match_->world());
        motion_.clear();
        audio_.clear_world();
        overlays_ = {};
        hud_ = {};
        configure_combat_ai();
        chat_.close();
        previous_body_ = {};
        signal_cursor_ = 0;
        camera_.map_radius = field_.terrain.playable_radius();
        camera_.far_distance = 1100;
        overview();
        accumulator_ = 0.;
        clear_input();
    }

    void resume() {
        hud_.paused = hud_.map = hud_.scores = false;
        hud_.menu_navigation.show(GameMenuPage::Root);
        runtime_.console.set_open(false);
        clear_input();
        sync_camera();
    }

    void menu() {
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            return;
        if (chat_.open())
            chat_.close();
        else if (runtime_.console.open)
            runtime_.console.set_open(false);
        else if (hud_.map || hud_.scores)
            hud_.map = hud_.scores = false;
        else if ((hud_.paused || match_->phase() == Phase::Deployment) && hud_.menu_navigation.back()) {
            // Return to the parent page before closing the menu.
        } else if (match_->phase() != Phase::Deployment && match_->phase() != Phase::Complete) {
            hud_.paused = !hud_.paused;
            hud_.menu_navigation.show(GameMenuPage::Root);
        }
        clear_input();
    }

    void toggle_panel(bool score) {
        if (runtime_.console.open || runtime_.feedback.open() || match_->phase() == Phase::Complete)
            return;
        if (score) {
            hud_.scores = !hud_.scores;
            hud_.map = false;
        } else {
            hud_.map = !hud_.map;
            hud_.scores = false;
        }
        clear_input();
    }

    void begin_frame() {
        drawable_size(runtime_.window(), &width_, &height_);
        width_ = std::max(1, width_);
        height_ = std::max(1, height_);
        runtime_.icons.prepare(catalog_);
        runtime_.new_frame();
        const auto size = ImGui::GetIO().DisplaySize;
        configure_hud_scale(hud_viewport_scale(size.x, size.y, settings_.ui_scale));
        ImGui::NewFrame();
    }

    bool poll() {
        input_.begin_frame();
        auto &world = match_->world();
        const auto window = runtime_.window();
        const auto &io = ImGui::GetIO();
        double dx = 0, dy = 0, zoom = 0;
        SDL_Event event;
        while (runtime_.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit_ = true;
                break;
            }
            if (input_.fast_forward_requested(event) && match_->phase() != Phase::Deployment &&
                match_->phase() != Phase::Complete)
                return true;
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                focused_ = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
                if (!focused_)
                    clear_input();
            }
            const auto route = runtime_.route_event(event, input_);
            if (route != AppRuntime::EventRoute::Scene) {
                if (route != AppRuntime::EventRoute::Consumed) {
                    chat_.close();
                    clear_input();
                }
                continue;
            }
            if (chat_.shortcut(event, input_, !captured() && world.possessed() && !io.WantTextInput)) {
                clear_input();
                continue;
            }
            if (input_.binding()) {
                const auto result = input_.rebind_event(event, saved_input_);
                if (result != RebindResult::Waiting) {
                    if (result != RebindResult::Cancelled) {
                        input_ = saved_input_;
                        ensure_activate_binding();
                        if (result == RebindResult::Changed && !user_.empty())
                            save_settings();
                    }
                    continue;
                }
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && focused_ && !io.WantTextInput) {
                const auto code = event.key.scancode;
                if (code == SDL_SCANCODE_ESCAPE || code == input_.binding(Action::Menu) ||
                    code == input_.binding(Action::Pause))
                    menu();
                else if (code == input_.binding(Action::Atlas))
                    toggle_panel(false);
                else if (code == input_.binding(Action::Council))
                    toggle_panel(true);
            }
            input_.event(event, captured() || io.WantTextInput);
            if (focused_ && !io.WantCaptureMouse && event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                event.button.button == SDL_BUTTON_LEFT &&
                (runtime_.console.open || (!captured() && match_->player_team() < 0))) {
                const auto spectator = spectator_view(world, overlays_.spectated, camera_,
                    settings_.character_first_person, aspect(), &motion_, alpha());
                const auto view = spectator ? spectator->camera : camera_.view(field_.terrain.space(), aspect());
                const auto hidden = spectator ? spectator->hidden : camera_.first_person ? world.possessed() : Handle{};
                overlays_.selected = pick_object(world, view, event.button.x, event.button.y,
                                                  io.DisplaySize.x, io.DisplaySize.y, hidden);
                if (runtime_.console.open) {
                    runtime_.console.select_target(world, overlays_.selected);
                    runtime_.console.focus = true;
                }
            }
            if (captured() || input_.down(Action::HudCursor) || (io.WantCaptureMouse && !window_relative_mouse(window)))
                continue;
            if (event.type == SDL_EVENT_MOUSE_MOTION &&
                (world.possessed() || (event.motion.state & SDL_BUTTON_RMASK))) {
                dx += event.motion.xrel;
                dy += event.motion.yrel;
            }
            if (event.type == SDL_EVENT_MOUSE_WHEEL)
                zoom += event.wheel.y;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
                primary_tap_ = true;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT)
                secondary_tap_ = true;
        }
        if (!captured() && !overlays_.spectated) {
            camera_.orbit(dx, dy, false, settings_.mouse_aim_sensitivity);
            camera_.zoom(zoom * .105, 4.4);
        }
        if (dx != 0 || dy != 0)
            controller_aim_ = false;
        return false;
    }

    void sync_camera() {
        auto &world = match_->world();
        if (hold_death_camera(camera_, world, previous_body_, alpha())) return;
        overlays_.sync_spectator(world);
        const auto &space = field_.terrain.space();
        if (const auto *actor = world.inspect(world.possessed())) {
            if (previous_body_ != actor->handle) {
                camera_.focus(actor->position, 7.0);
                camera_.yaw = actor->yaw + pi;
                camera_.pitch = .33;
                if (settings_.character_first_person)
                    camera_.toggle_first_person();
                previous_body_ = actor->handle;
            }
            camera_.set_mounted(actor->mount.phase != MountPhase::Foot);
            const auto pose = motion_.pose(world, actor->handle, alpha());
            const auto feet = pose ? pose->position : actor->position;
            const auto art = motion_.art(world, *actor, WeaponStyle::Blade, feet, alpha());
            const auto eye = camera_.first_person ? CameraRig::eye_height : CameraRig::orbit_height;
            const double art_time = world.time() - (1 - alpha()) * limits::step;
            camera_.track(space, activity_camera_target(space, *actor, feet, eye - sneak_crouch * art.crouch,
                                                       art_time, camera_.first_person), true);
        } else if (previous_body_) {
            if (match_->player_team() >= 0)
                camera_.focus(field_.yards[match_->player_team()], 23.);
            else
                camera_.focus(camera_.target, 23.);
            previous_body_ = {};
        }
    }

    void advance(double delta) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const auto pad = runtime_.gamepad.sample(captured(), bool(world.possessed()), camera_.free);
        overlays_.controller = runtime_.gamepad.name();
        if (pad_connected_ && !pad.connected)
            clear_input();
        pad_connected_ = pad.connected;
        if (focused_ && pad.hit(Action::Menu) && !input_.binding() && !runtime_.feedback.open())
            menu();
        if (focused_ && pad.hit(Action::Atlas) && !input_.binding())
            toggle_panel(false);
        const bool active = !captured() && !ImGui::GetIO().WantTextInput;
        const bool hud_cursor = active && input_.down(Action::HudCursor);
        const bool relative = active && bool(world.possessed()) && !hud_cursor;
        const auto window = runtime_.window();
        if (window_relative_mouse(window) != relative)
            set_window_relative_mouse(window, relative);
        if (!active)
            clear_input();
        if (paused() || match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete) {
            accumulator_ = 0.;
            return;
        }
        const auto down = [&](Action a) {
            return active && (input_.down(a) || pad.down[static_cast<unsigned>(a)]);
        };
        const auto hit = [&](Action a) { return active && (input_.pressed(a) || pad.hit(a)); };
        const double x = active ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
        const double z = active ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
        if (active && !overlays_.spectated) {
            camera_.orbit(pad.look_x * delta * 230., pad.look_y * delta * 190., false,
                          settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.4);
        }
        if (hit(Action::Possess)) {
            if (match_->player_team() >= 0) {
                overlays_.spectated = {};
                match_->watch();
            } else if (world.inspect(overlays_.selected))
                match_->take_control(overlays_.selected);
            sync_camera();
            clear_input();
            return;
        }
        if (hit(Action::FirstPerson) && (world.possessed() || overlays_.spectated)) {
            if (world.possessed()) {
                if (camera_.toggle_first_person())
                    settings_.character_first_person = camera_.first_person;
            } else
                settings_.character_first_person = !settings_.character_first_person;
            if (!user_.empty())
                save_settings();
        }
        if (world.possessed()) {
            if (hit(Action::Mount))
                world.queue_player_mount(world.possessed());
            if (hit(Action::Jump))
                world.jump(world.possessed());
            if (hit(Action::Activate) && !match_->interact(world.possessed()))
                world.interact_amenity(world.possessed());
            ability_tap_ |= hit(Action::Ability);
            secondary_tap_ |= hit(Action::Secondary);
            class_taps_ |= class_ability_taps(input_, pad);
        } else if (match_->player_team() < 0 && active) {
            if (hit(Action::Freecam) || hit(Action::Overview))
                overlays_.spectated = {};
            if (!overlays_.spectated) {
                if (hit(Action::Freecam))
                    camera_.toggle_free(space, aspect());
                if (camera_.free)
                    fly_camera(camera_, space, input_, pad, 62 * delta);
                else if (x || z) {
                    const double step = (down(Action::Sprint) ? 109. : 62.) * delta;
                    camera_.move(space, x * step, 0, z * step);
                    camera_.track(space, field_.terrain.surface(camera_.target));
                }
                if (hit(Action::Overview))
                    overview();
            }
        }
        const bool mouse = active && !hud_cursor && (relative || !ImGui::GetIO().WantCaptureMouse);
        const auto buttons = window_mouse(nullptr, nullptr);
        const bool primary = mouse && (buttons & SDL_BUTTON_LMASK);
        const bool secondary = down(Action::Secondary) || (mouse && (buttons & SDL_BUTTON_RMASK));
        if (!pad.connected || !active || primary || input_.down(Action::Ability) ||
            input_.down(Action::Secondary))
            controller_aim_ = false;
        else if (pad.aiming())
            controller_aim_ = true;
        accumulator_ = std::min(.4, accumulator_ + delta);
        const FrameStepBudget frame_budget;
        for (unsigned i = 0; accumulator_ + 1e-12 >= limits::step && i < limits::max_catchup &&
                             match_->phase() != Phase::Complete;
             ++i) {
            if (frame_budget.should_yield(i)) {
                ++simulation_budget_yields_;
                break;
            }
            if (const auto *actor = world.inspect(world.possessed()); actor && active) {
                const auto yaw = camera_.yaw_at(space, actor->position);
                world.player_intent({.east = CameraRig::movement_east(yaw, x, z, camera_.reflected_chart),
                                     .north = CameraRig::movement_north(yaw, x, z, camera_.reflected_chart),
                                     .primary = primary || primary_tap_,
                                     .ability = down(Action::Ability) || ability_tap_,
                                     .target = {},
                                     .facing_yaw = yaw + pi,
                                     .facing = true,
                                     .facing_pitch = camera_.aim_elevation(false),
                                     .sprint = down(Action::Sprint),
                                     .secondary = secondary || secondary_tap_,
                                     .controller_aim = controller_aim_, .extra_ability_taps = class_taps_,
                                     .blade_parallax = character_aim::parallax(camera_,world)});
            }
            motion_.begin_step(world);
            match_->step();
            motion_.end_step(world);
            combat_.checkpoint(world);
            scene_.step(audio_, world, motion_, spectator_listener(world, overlays_.spectated, camera_.view(space, aspect())));
            audio_.phase(match_->phase() == Phase::Complete ? "complete" : match_->phase() == Phase::Battle ? "battle" : "preparation");
        audio_.events(world.events());
            audio_.sounds(world.sounds());
            world.clear_sounds();
            primary_tap_ = secondary_tap_ = ability_tap_ = false;
            class_taps_ = 0;
            accumulator_ -= limits::step;
        }
        sync_camera();
        const auto *actor = world.inspect(world.possessed());
        const double zoom = actor && actor->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.;
        camera_.aim_zoom = std::lerp(camera_.aim_zoom, zoom, 1 - std::exp(-16 * delta));
    }

    HudRequest draw(bool scene_only = false) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        camera_.collision_distance = 1000.;
        if (world.possessed() && !camera_.first_person && !scene_only)
            camera_.collision_distance =
                world.camera_clearance(camera_.target, camera_.view(space, aspect()).position);
        const auto close = world.possessed() && !scene_only
                               ? camera_.obstructed_character_view(space, aspect(), false)
                               : std::nullopt;
        overlays_.sync_spectator(world);
        const auto spectator = spectator_view(world, overlays_.spectated, camera_, settings_.character_first_person,
                                               aspect(), &motion_, alpha());
        const auto view = spectator ? spectator->camera : close ? *close : character_aim::view(camera_,world,aspect());
        std::array<SceneVisual, team_count> visuals{};
        std::size_t count = 0;
        for (int owner = 0; owner < team_count; ++owner) {
            const auto &flag = match_->flags()[owner];
            const auto tint = catalog_.factions[owner].color;
            if (flag.state == FlagState::Dropped)
                visuals[count++] = {"gulch:flag", flag.point, 0., tint};
            if (flag.state == FlagState::Carried)
                if (const auto *actor = world.inspect(flag.carrier);
                    actor && world.visible_to_player(*actor, match_->player_team(), view.spectator)) {
                    const auto pose = motion_.pose(world, flag.carrier, alpha());
                    const auto point = pose ? pose->position : actor->position;
                    const auto yaw = pose ? pose->yaw : actor->yaw;
                    visuals[count++] = {"gulch:flag", space.offset(point, -.39, .74, -.47, yaw), yaw, tint};
                }
        }
        const bool eye = !scene_only && (spectator ? spectator->first_person : camera_.first_person || close.has_value());
        const auto hidden = spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
        renderer_.draw(world, view, width_, height_, settings_.graphics.scene, hidden,
                       &motion_, alpha(), eye, {}, match_->player_team(), std::span(visuals).first(count));
        if (scene_only) {
            ImGui::EndFrame();
            return {};
        }
        // A lost window focus suppresses input but does not hide the player HUD.
        overlays_.menu = paused() || hud_.map || hud_.scores || match_->phase() == Phase::Deployment ||
                         match_->phase() == Phase::Complete;
        draw_world_overlays(overlays_, world, view, runtime_.icons, settings_, runtime_.console.open,
                            &motion_, alpha(), match_->player_team(), &input_, false, spectator ? &*spectator : nullptr, {}, &runtime_);
        HudRequest request;
        const auto previous_graphics = settings_.graphics;
        if (!runtime_.console.open)
            request = draw_hud(hud_, settings_, *match_, field_, renderer_, view, overlays_, input_, runtime_);
        if (settings_.graphics != previous_graphics)
            runtime_.set_presentation(settings_.graphics, user_.empty(), no_vsync_);
        if (settings_.show_fps && !user_.empty())
            draw_fps(runtime_.frame_readout_ms(),0,&runtime_.content_ui());
        chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(), !paused() && !hud_.map && !hud_.scores && focused_);
        const auto command = draw_console(overlays_, world, settings_, runtime_.console, policy_);
        if (command.spectator_started) {
            if (match_->phase() == Phase::Deployment)
                match_->watch();
            resume();
        }
        quit_ |= command.quit;
        request.restart |= command.restart;
        if (!command.destination.empty()) {
            runtime_.travel_request = command.destination;
            request.title = true;
        }
        ImGui::Render();
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback("TIMBERLINE GULCH", settings_.ui_scale, [&] {
            auto data = feedback_battle(world, view, renderer_.stats(), audio_.stats(), overlays_.selected);
            data["settings"] = feedback_settings(settings_, input_);
            data["gulch"] = {{"captures", match_->scores()},
                             {"captures_to_win", match_->captures_to_win()},
                             {"team", match_->player_team()}};
            return data;
        });
        audio_.master = settings_.master;
        audio_.effects = settings_.effects;
        audio_.ambience = settings_.ambience;
        audio_.music = settings_.music;
        audio_.muted = settings_.mute;
        hud_.menu_navigation.sounds.play(audio_);
        match_->objective_signals().since(signal_cursor_, [&](const ObjectiveSignal &signal) {
            audio_.emit_bound(signal.binding, {}, signal.alternate);
        });
        audio_.pump(world, view, scene_.sources(audio_, world, motion_, view, alpha(), paused()));
        return request;
    }

    void ensure_activate_binding() {
        if (input_.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN) {
            for (const auto key : {SDL_SCANCODE_B, SDL_SCANCODE_J, SDL_SCANCODE_L}) {
                bool occupied = false;
                for (int i = 0; i < static_cast<int>(Action::Count); ++i)
                    occupied |= input_.binding(static_cast<Action>(i)) == key;
                if (!occupied) {
                    input_.set_binding(Action::Activate, key);
                    break;
                }
            }
        }
    }

    void save_settings() {
        runtime_.remember_window_settings(settings_);
        auto saved = settings_;
        if (saved_teams_) restore_field_teams(saved, *saved_teams_);
        saved.save(user_ / "settings.json", saved_input_);
    }

    void apply(const HudRequest &request) {
        if (request.spawn_roster_changed) {
            if (match_->phase() == Phase::Deployment)
                reset();
            else
                match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
        }
        if (request.combat_ai_changed)
            configure_combat_ai();
        if ((request.save || request.combat_ai_changed) && !user_.empty())
            save_settings();
        if (request.join >= 0 && match_->join(request.join, hud_.role))
            resume();
        if (request.watch) {
            overlays_.spectated = {};
            match_->watch();
            resume();
        }
        if (request.resume) {
            if (hud_.map || hud_.scores)
                hud_.map = hud_.scores = false;
            else
                resume();
        }
        if (request.restart)
            reset();
        title_ |= request.title;
    }

    void write_report(const fs::path &output, const Json &files = Json::array(), const Json &console = {}) const {
        fs::create_directories(output);
        const auto &space = field_.terrain.space();
        const auto &stats = match_->stats();
        auto tree_records = Json::array();
        std::size_t placed_trees = 0;
        for (const auto &decision : field_.reference_trees) {
            Json record{{"source_placement_id", decision.source_id}, {"decision", decision.reason}};
            if (decision.prop_index < field_.props.size()) {
                const auto &prop = field_.props[decision.prop_index];
                record["visual"] = prop.visual;
                record["fermi_m"] = space.fermi(prop.position);
                record["scale"] = prop.scale;
                ++placed_trees;
            }
            tree_records.push_back(std::move(record));
        }
        std::ofstream tree_receipt(output / "trees.json");
        tree_receipt << Json{{"placed", placed_trees}, {"records", tree_records}}.dump(2) << '\n';
        if (!tree_receipt)
            throw std::runtime_error("Could not save Gulch tree placement diagnostics");
        std::ofstream receipt(output / "match.json");
        const auto &r = match_->world().route_field_stats();
        receipt << Json{{"map", field_.terrain.recipe().id},
                        {"curvature_radius_m", space.radius()},
                        {"flag_span_m", space.dist(field_.flags[0], field_.flags[1])},
                        {"reference_flag_span_m", reference_flag_span},
                        {"ticks", match_->now()},
                        {"simulation_budget_yields", simulation_budget_yields_},
                        {"scores", match_->scores()},
                        {"captures_to_win", match_->captures_to_win()},
                        {"winner", match_->winner()},
                        {"roster_slots_per_team", roster_size},
                        {"takes", stats.takes},
                        {"returns", stats.returns},
                        {"automatic_returns", stats.automatic_returns},
                        {"drops", stats.drops},
                        {"respawns", stats.respawns},
                        {"player_respawns", stats.possession_transfers},
                        {"pickups", stats.pickups},
                        {"route_failures", match_->world().stats().path_failures},
                        {"route_fields", {{"device", r.device}, {"fallback", r.fallback.empty() ? routes_.error : r.fallback},
                                          {"graphs", r.graphs}, {"gpu_graphs", r.gpu_graphs}, {"goals", r.goals},
                                          {"nodes", r.nodes}, {"lookups", r.lookups}, {"guided", r.guided},
                                          {"joins", r.joins}, {"reused_edges", r.reused_edges},
                                          {"estimates", r.estimates}, {"solve_seconds", r.solve_seconds},
                                          {"startup_seconds", routes_.startup_seconds}, {"wait_seconds", route_wait_}}},
                        {"adaptive_combat_ai", combat_.report(match_->world())},
                        {"props", field_.props.size()},
                        {"reference_tree_placements", placed_trees},
                        {"captures", files},
                        {"console_diagnostic", console},
                        {"gpu", renderer_.stats().gpu}}
                       .dump(2)
                << '\n';
        if (!receipt)
            throw std::runtime_error("Could not save Gulch diagnostics");
    }

    AppRuntime &runtime_;
    const Catalog &catalog_;
    const Battlefield &field_;
    fs::path assets_, user_;
    bool no_vsync_;
    CombatAiOptions adaptive_;
    std::future<RouteDevice> loading_routes_;
    RouteDevice routes_;
    double route_wait_{};
    Renderer renderer_;
    Audio audio_;
    CombatSession combat_;
    AudioScene scene_;
    MotionHistory motion_;
    std::unique_ptr<Match> match_;
    Settings settings_;
    std::optional<Settings> saved_teams_;
    Input input_, saved_input_;
    CameraRig camera_;
    HudState hud_;
    UiState overlays_;
    std::array<ConsoleVariable, team_count + 1> variables_;
    ConsolePolicy policy_;
    TeamChatOverlay chat_;
    Handle previous_body_{};
    std::uint64_t signal_cursor_ = 0;
    double accumulator_ = 0;
    std::uint64_t simulation_budget_yields_ = 0;
    int width_ = 1, height_ = 1;
    bool focused_ = true, quit_ = false, title_ = false, controller_aim_ = false;
    bool primary_tap_ = false, secondary_tap_ = false, ability_tap_ = false, pad_connected_ = false;
    unsigned class_taps_ = 0;
};
} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &user,
                     const fs::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &combat_ai, bool entry_diagnostic, const std::string &rules_id,
                     bool field_exhibition) {
    auto catalog = load_catalog(assets, user, assets / "gulch", scenario);
    select_match_rules(catalog, rules_id, "gulch:timberline");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Client client(runtime, catalog, field, assets, user, no_vsync, combat_ai, field_exhibition);
    return entry_diagnostic ? client.capture_entry(output) : client.run(output);
}

void capture_diagnostic(const fs::path &assets, const fs::path &output, int width, int height, bool hud_only) {
    const auto catalog = load_catalog(assets, {}, assets / "gulch", "gulch:timberline");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    AppRuntime runtime;
    runtime.initialize({.width = width, .height = height, .hidden = true, .silent_audio = true}, assets);
    Client client(runtime, catalog, field, assets, {}, true);
    client.capture(output, hud_only);
}

void profile_match(const fs::path &assets, const fs::path &user, const fs::path &output, double duration,
                   int width, int height, const CombatAiOptions &combat_ai, bool field_exhibition) {
    const auto catalog = load_catalog(assets, user, assets / "gulch", "gulch:timberline");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    AppRuntime runtime;
    runtime.initialize({.width = width, .height = height, .hidden = true, .silent_audio = true}, assets);
    Client client(runtime, catalog, field, assets, user, true, combat_ai, field_exhibition);
    client.run(output, duration);
}

} // namespace curved::gulch
