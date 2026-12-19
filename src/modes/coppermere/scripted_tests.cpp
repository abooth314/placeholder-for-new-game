#include "modes/coppermere/match.hpp"
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>

namespace curved::coppermere {
void scripted_relief_test(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    if (!match.join(0, 0)) throw std::runtime_error("Could not join relief fixture");
    const auto player = world.possessed();
    Handle reserve, attacker;
    for (const auto h : world.actors()) {
        const auto &actor = *world.inspect(h);
        if (actor.faction >= 2 || h == player) continue;
        world.set_ai(h, false);
        if (actor.faction == 0 && (h.ref & 0xffffffffU) % 15 == 4) reserve = h;
        if (actor.faction == 1 && !attacker) attacker = h;
    }
    const auto advance = [&](Tick count) { while (count--) match.step(); };
    advance(preparation_time);
    const auto flag = field.objectives[stable].flag;
    if (!reserve || !world.teleport(player, flag) || !match.request_channel(player, stable))
        throw std::runtime_error("Could not stage a friendly Stables claim");
    advance(channel_time + banner_delay);
    if (!world.teleport(reserve, field.surface(-207.2, 127.8)) ||
        match.player_chat("inc st 2") != ChatSendResult::Sent)
        throw std::runtime_error("Could not stage scripted reinforcement");
    const double before = space.dist(world.inspect(reserve)->position, flag);
    world.set_ai(reserve, true);
    bool responded = false;
    for (Tick tick = 0; tick < seconds(8); ++tick) {
        match.step();
        const auto report = world.actor_control_report(reserve);
        responded |= report && report->reason.starts_with("Reinforcing");
    }
    const auto after = space.dist(world.inspect(reserve)->position, flag);
    std::cout << "Scripted reserve after Stables report: " << before << " -> " << after << " m\n";
    if (!responded || after >= before - 5 || world.stats().lua_errors)
        throw std::runtime_error("Scripted reserve failed to reinforce the reported site");

    world.set_ai(reserve, false);
    advance(claim_time + banner_delay);
    if (match.rules().sites()[stable].secured() != 0 ||
        !world.teleport(player, field.objectives[stable].yard) ||
        !world.teleport(attacker, flag) || !match.request_channel(attacker, stable))
        throw std::runtime_error("Could not stage the counter-assault");
    advance(channel_time + banner_delay);
    if (match.rules().sites()[stable].attacker != 1 ||
        !world.teleport(attacker, field.objectives[farm].yard))
        throw std::runtime_error("Counter-assault did not interrupt ownership");
    world.set_ai(reserve, true);
    advance(channel_time + seconds(12));
    if (match.rules().sites()[stable].secured() != 0 ||
        match.notices().back().cue != Cue::Defense || world.stats().lua_errors)
        throw std::runtime_error("Reserve did not physically return and finish a defensive channel");
    std::cout << match.notices().back().message << '\n';
}

void scripted_graveyard_test(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    Handle miner, camp_reserve, forge_reserve, stable_reserve;
    match.watch();
    for (const auto h : world.actors()) {
        const auto &actor = *world.inspect(h);
        if (actor.faction >= 2) continue;
        world.set_ai(h, false);
        if (actor.faction == 0 && (h.ref & 0xffffffffU) % 15 == 8) miner = h;
        if (actor.faction == 1 && (h.ref & 0xffffffffU) % 15 == 0) camp_reserve = h;
        if (actor.faction == 0 && (h.ref & 0xffffffffU) % 15 == 3) forge_reserve = h;
        if (actor.faction == 0 && (h.ref & 0xffffffffU) % 15 == 0) stable_reserve = h;
    }
    for (Tick t = 0; t < preparation_time; ++t) match.step();
    // Two additional positions reproduced prolonged obstruction loops in
    // live-match samples beside the forge and on the stable yard approach.
    if (!world.teleport(miner, field.objectives[mine].yard) || !world.teleport(camp_reserve, field.starts[1].yard))
        throw std::runtime_error("Missing graveyard footing");
    const auto place = [&](Handle body, h3::Vec sampled, const char *label) {
        const auto &actor = *world.inspect(body);
        const auto radius = catalog.units.at(actor.base).radius;
        for (double shift : {0., .4, .8}) for (int bearing = 0; bearing < 8; ++bearing) {
            const auto column = field.terrain.space().offset(sampled, 0, 0, shift, bearing * .785398163397);
            const auto floor = world.walking_surface(column, sampled, radius);
            if (floor && world.teleport(body, *floor)) return;
        }
        throw std::runtime_error(std::string("Missing obstruction fixture footing at ") + label);
    };
    place(forge_reserve, field.terrain.space().from_fermi(17.55, -8.1, 21.348), "Forge");
    place(stable_reserve, field.surface(-169.6, 168.4), "Stables");
    for (auto h : {miner, camp_reserve, forge_reserve, stable_reserve}) world.set_ai(h, true);
    const auto claimed = [&](std::size_t site) {
        const auto &control = match.rules().sites()[site];
        return control.attacker == 0 || control.secured() == 0;
    };
    for (Tick t = 0; t < seconds(85) && !(claimed(mine) && claimed(stable) && claimed(forge)); ++t) match.step();
    const auto distance = field.terrain.space().dist(world.inspect(miner)->position, field.objectives[mine].flag);
    const auto camp = field.starts[1].progress(field.terrain, world.inspect(camp_reserve)->position);
    std::cout << "Mine graveyard to flag: " << distance << " m remaining; camp graveyard: "
              << camp << " m past gate\n";
    std::cout << "Mine/Stables/Forge recovery claims: " << claimed(mine) << '/' << claimed(stable) << '/' << claimed(forge) << '\n';
    for (auto h : {forge_reserve, stable_reserve}) {
        const auto *actor = world.inspect(h);
        if (!actor) continue;
        const auto where = field.terrain.space().fermi(actor->position);
        const auto report = world.actor_control_report(h);
        std::cout << "Recovered pilot " << h.ref << " at " << -where[0] << ',' << where[1]
                  << " action " << (report ? report->reason : "no report") << '\n';
    }
    if (!claimed(mine) || !claimed(stable) || !claimed(forge) || camp < 17 || world.stats().lua_errors)
        throw std::runtime_error("Scripted graveyard or obstruction recovery failed");

    // A retreat in a full match left a pilot resting at this contact, away
    // from the road. Preserve its observed height and let normal physics land it.
    const auto &space = field.terrain.space();
    const auto lip = space.from_fermi(74.0621, -24.2549, 21.4343);
    if (!world.relocate_actor(forge_reserve, lip))
        throw std::runtime_error("Could not reproduce western Forge footing");
    for (Tick t = 0; t < seconds(35); ++t) match.step();
    const auto travel = space.dist(lip, world.inspect(forge_reserve)->position);
    std::cout << "Western Forge lip displacement: " << travel << " m\n";
    if (travel < 20 || world.stats().lua_errors)
        throw std::runtime_error("Scripted pilot did not escape the western Forge lip");
    const auto slope = space.from_fermi(58.8187, -32.4886, 16.7085);
    if (!world.relocate_actor(forge_reserve, slope))
        throw std::runtime_error("Could not reproduce Forge retaining slope");
    for (Tick t = 0; t < seconds(50); ++t) match.step();
    const auto at = space.dist(world.inspect(forge_reserve)->position, field.objectives[forge].flag);
    std::cout << "Forge slope recovery: " << at << " m to flag\n";
    if (at >= 12 || world.stats().lua_errors)
        throw std::runtime_error("Scripted pilot failed to circle the Forge slope");
}

// A spectator match using the normal pack, simulation clock and roster.
// Count bridge passages only for the same body reaching opposite banks
// after a supported deck sample in the middle of the span.
void scripted_match_test(const Catalog &catalog, unsigned duration, bool joined) {
    LandscapeEvaluation scope(catalog.landscape_content);
    Battlefield field(catalog);
    Match match(catalog, field);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    if (joined) {
        if (!match.join(0, 0)) throw std::runtime_error("Could not join scripted match");
    } else match.watch();
    std::array<std::set<RefId>, 2> departed;
    std::array<unsigned, 2> muster{}, opening_exits{}, claims{}, secured{}, defenses{};
    std::array<unsigned, 4> passages{};
    std::map<std::pair<RefId, unsigned>, int> bank;
    std::set<std::pair<RefId, unsigned>> on_deck;
    std::set<std::string> casts;
    unsigned long long last_notice = 0;
    for (Tick tick = 1; tick <= seconds(duration) && match.phase() != Phase::Complete; ++tick) {
        match.step();
        for (const auto &notice : match.notices()) {
            if (notice.sequence <= last_notice) continue;
            last_notice = notice.sequence;
            if (notice.cue == Cue::Objective) ++claims.at(notice.team);
            if (notice.cue == Cue::Capture) ++secured.at(notice.team);
            if (notice.cue == Cue::Defense) ++defenses.at(notice.team);
            std::cout << tick / 30. << "s " << notice.message << std::endl;
        }
        if (tick % 6 && tick != preparation_time - 1) continue;
        for (const auto handle : world.actors()) {
            const auto &actor = *world.inspect(handle);
            if (actor.faction < 0 || actor.faction >= 2 || actor.controller == Controller::Player) continue;
            const auto team = actor.faction;
            const auto progress = field.starts[team].progress(field.terrain, actor.position);
            if (tick == preparation_time - 1 && progress > -9 && progress < 0) ++muster[team];
            if (tick <= seconds(30) && progress > 15) departed[team].insert(handle.ref);
            if (!actor.ability_gesture.presentation_id.empty()) casts.emplace(actor.ability_gesture.presentation_id);
            for (unsigned b = 0; b < crossings.size(); ++b) {
                const auto &bridge = crossings[b];
                const auto center = bridge.center.native(space);
                if (space.dist(actor.position, center) > bridge.half_span() + 14) continue;
                const auto axes = space.frame(center, bridge.yaw);
                const auto delta = space.log(center, actor.position);
                const auto lateral = std::abs(space.dot(delta, axes.east));
                const auto along = space.dot(delta, axes.north);
                const auto key = std::pair{handle.ref, b};
                if (lateral > bridge.half_width() + 2) { on_deck.erase(key); bank.erase(key); continue; }
                if (std::abs(along) > bridge.half_span()) {
                    const int side = along > 0 ? 1 : -1;
                    if (bank[key] == -side && on_deck.contains(key)) ++passages[b];
                    bank[key] = side;
                    on_deck.erase(key);
                } else if (std::abs(along) < 3 && !actor.airborne && !actor.water.swimming() &&
                           space.height(actor.position) > bridge.center.height + bridge.scale)
                    on_deck.insert(key);
            }
            if (tick % seconds(30) == 0 || tick == preparation_time - 1) {
                const auto report = world.actor_control_report(handle);
                const auto [west, north, height] = space.fermi(actor.position);
                std::cout << "body " << handle.ref << " team " << team << " at " << -west << ',' << north
                          << ',' << height << " gate " << progress << " "
                          << (report ? report->reason + " " + report->error : "no scripted report");
                if (const auto *controls = world.actor_controls(handle); controls && controls->destination) {
                    const auto goal = space.fermi(*controls->destination);
                    std::cout << " to " << -goal[0] << ',' << goal[1] << ',' << goal[2]
                              << " speed " << actor.values.velocity << " mounted " << actor.mount.riding();
                }
                std::cout << '\n';
            }
        }
        if (tick == seconds(30)) for (int t = 0; t < 2; ++t) opening_exits[t] = departed[t].size();
        if (tick % seconds(10) == 0) {
            std::cout << "seconds " << tick / 30 << " score " << match.rules().scores()[0].resources << '/'
                      << match.rules().scores()[1].resources << " hits " << world.stats().hits
                      << " errors " << world.stats().lua_errors << std::endl;
        }
    }
    const auto &stats = world.stats();
    std::cout << "muster " << muster[0] << '/' << muster[1] << " exits " << opening_exits[0] << '/'
              << opening_exits[1] << " assaults " << claims[0] << '/' << claims[1] << " captures "
              << secured[0] << '/' << secured[1] << " defenses " << defenses[0] << '/' << defenses[1]
              << " bridge passages N/S/St/F " << passages[0] << '/' << passages[1] << '/' << passages[2]
              << '/' << passages[3] << " scouting calls " << match.incoming_calls() << " hits " << stats.hits
              << " heals " << stats.heals << " melee " << stats.melee << " shots " << stats.shots
              << " plans " << stats.lua_calls << " errors " << stats.lua_errors
              << " score " << match.rules().scores()[0].resources << '/' << match.rules().scores()[1].resources
              << "\nClass abilities:";
    for (const auto &id : casts) std::cout << ' ' << id;
    std::cout << std::endl;
    const std::array<unsigned, 2> pilots{joined ? 14U : 15U, 15U};
    if (muster != pilots || stats.lua_errors ||
        (duration == 3600 && match.phase() != Phase::Complete) ||
        (duration >= 30 && opening_exits != pilots) ||
        (duration == 3600 && (!passages[2] || !passages[3] || !stats.heals || !stats.melee ||
                              !stats.shots || !match.incoming_calls() || !(defenses[0] + defenses[1]))) ||
        (duration >= 180 && (!secured[0] || !secured[1] || !stats.hits || casts.empty() ||
                             !passages[0] || !passages[1])))
        throw std::runtime_error("Scripted match physical behavior regression");
}
}

int main(int argc, char **argv) {
    using namespace curved;
    using namespace curved::coppermere;
    try {
        if (argc < 3) throw std::runtime_error("Expected project root and scripted match test");
        const std::filesystem::path root(argv[1]);
        const std::string_view mode(argv[2]);
        const auto catalog = load_catalog(root / "assets", {}, root / "src/modes/coppermere/content", "coppermere:field");
        if (mode == "--recovery" && argc == 3) {
            LandscapeEvaluation scope(catalog.landscape_content);
            Battlefield field(catalog);
            scripted_relief_test(catalog, field);
            scripted_graveyard_test(catalog, field);
        } else {
            if (argc != 4 || (mode != "--scripted-match" && mode != "--scripted-match-player"))
                throw std::runtime_error("Expected --recovery or --scripted-match[-player] and a duration");
            const auto duration = std::stoul(argv[3]);
            if (duration < 10 || duration > 3600) throw std::runtime_error("Expected 10 to 3600 game seconds");
            scripted_match_test(catalog, static_cast<unsigned>(duration), mode == "--scripted-match-player");
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
