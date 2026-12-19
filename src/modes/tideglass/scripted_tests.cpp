#include "modes/tideglass/match.hpp"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>

using namespace curved;
using namespace curved::tideglass;

namespace {

void require(bool valid, const char *message) {
    if (!valid) throw std::runtime_error(message);
}

struct Life {
    h3::Vec start{};
    int faction = 0;
    bool opening = false, departed = false;
    unsigned posts = 0;
};

void play(const Catalog &catalog, const Battlefield &field, unsigned duration, unsigned composition_seed, bool trace) {
    SpawnRosters rosters;
    if (composition_seed) {
        std::mt19937 generator(composition_seed);
        for (std::size_t team = 0; team < team_count; ++team) {
            // Reproducibly remove a different class per crew through the normal lobby roster.
            std::vector<std::string> classes(roles.begin(), roles.end());
            classes.erase(classes.begin() + generator() % classes.size());
            rosters[team] = classes;
        }
    }
    Match match(catalog, field, rosters);
    auto &world = match.world();
    const auto &space = field.terrain.space();
    std::map<RefId, Life> lives;
    std::array<int, team_count> launch{}, last_departure{}, returned{}, rotations{};
    std::array<unsigned, team_count> secured{};
    std::array<unsigned, site_count> revisions{};
    std::map<RefId, Tick> failed_requests;
    std::uint64_t previous_failures = 0;
    for (const auto body : world.actors()) {
        const auto &actor = *world.inspect(body);
        lives.emplace(body.ref, Life{actor.position, actor.faction, true});
    }
    match.watch();
    std::cout << "Roster seed " << composition_seed << ", fixed surveyed terrain seed " << field.terrain.seed() << std::endl;
    while (match.now() < seconds(duration) && match.phase() != Phase::Complete) {
        match.step();
        if (trace && world.stats().path_failures != previous_failures) {
            for (auto body : world.actors()) {
                const auto &actor = *world.inspect(body);
                if (!actor.path_failed || !actor.path_request || failed_requests[body.ref] == actor.path_at) continue;
                failed_requests[body.ref] = actor.path_at;
                const auto p = space.fermi(actor.position), g = space.fermi(*actor.path_request);
                const auto report = world.actor_control_report(body);
                std::cout << "Rejected t=" << match.now() * limits::step << " pilot=" << (body.ref & 0xffffffff)
                          << " xyz=" << p[0] << "," << p[1] << "," << p[2]
                          << " goal=" << g[0] << "," << g[1] << "," << g[2] << " reason="
                          << (report ? report->reason : "-") << '\n';
            }
            previous_failures = world.stats().path_failures;
        }
        for (std::size_t i = 0; i < site_count; ++i) {
            const auto &site = match.rules().sites()[i];
            if (site.revision != revisions[i]) {
                revisions[i] = site.revision;
                std::cout << "Site t=" << match.now() * limits::step << " " << districts[i].name
                          << " owner=" << site.owner << " challenger=" << site.challenger << std::endl;
            }
            if (site.held_by() >= 0) secured[site.held_by()] |= 1u << i;
        }
        if (match.now() % 15) continue;
        for (const auto body : world.actors()) {
            const auto &actor = *world.inspect(body);
            auto &life = lives.try_emplace(body.ref, Life{actor.position, actor.faction}).first->second;
            if (!life.departed && actor.values.alive()) {
                if (life.opening && field.bases[actor.faction].start.progress(field.terrain, actor.position) > 5) {
                    life.departed = true;
                    ++launch[actor.faction];
                    last_departure[actor.faction] = int(match.now());
                } else if (!life.opening && space.dist(life.start, actor.position) > 12) {
                    life.departed = true;
                    ++returned[actor.faction];
                }
            }
            for (std::size_t i = 0; i < site_count; ++i) {
                if ((life.posts & (1u << i)) || space.dist(actor.position, field.posts[i].point) > 12) continue;
                if (life.posts) ++rotations[actor.faction];
                life.posts |= 1u << i;
            }
            if (const auto report = world.actor_control_report(body); report && report->failures)
                throw std::runtime_error("Pilot " + std::to_string(body.ref) + ": " + report->reason + " " + report->error);
        }
        if (match.now() % seconds(30) == 0) {
            std::cout << "Tick t=" << match.now() * limits::step << " exits=" << launch[0] << "/" << launch[1]
                      << " channels=" << match.stats().bot_channels << " hits=" << world.stats().hits << std::endl;
            for (const auto body : world.actors()) {
                const auto &a = *world.inspect(body);
                const auto p = space.fermi(a.position);
                const auto report = world.actor_control_report(body);
                std::cout << "  " << a.faction << "/" << (body.ref & 0xffffffff) << " xy=" << p[0] << "," << p[1]
                          << " " << (report ? report->reason : "-") << '\n';
            }
        }
    }
    const auto &stats = match.stats();
    std::cout << "Final t=" << match.now() * limits::step << " score=" << match.rules().scores()[0] << "/" << match.rules().scores()[1]
              << " exits=" << launch[0] << "/" << launch[1] << " final_exit_s=" << last_departure[0]*limits::step << "/" << last_departure[1]*limits::step
              << " secured_masks=" << secured[0] << "/" << secured[1] << " rotations=" << rotations[0] << "/" << rotations[1]
              << " yard_departures=" << returned[0] << "/" << returned[1] << " respawns=" << stats.respawns
              << " channels=" << stats.bot_channels << " claims=" << stats.claims << " assaults=" << stats.assaults << " defenses=" << stats.defenses
              << " interrupted=" << stats.interrupted << " captures=" << stats.secured << " hits=" << world.stats().hits
              << " failed_paths=" << world.stats().path_failures << " lua_errors=" << world.stats().lua_errors << std::endl;
    require(world.stats().lua_errors == 0, "A scripted decision failed");
    if (duration >= 120) {
        require(launch[0] == int(roster_size) && launch[1] == int(roster_size), "An initial soldier failed to depart");
        require(std::max(last_departure[0], last_departure[1]) <= int(seconds(60)), "Opening exceeded one minute");
        require(secured[0] && secured[1], "Both crews must physically capture a post");
        require(stats.bot_channels >= 3 && world.stats().hits, "Missing real channels or combat");
    }
    if (duration >= 250 && stats.respawns >= 8) {
        require(returned[0] > 0 && returned[1] > 0, "A crew failed to resume play from its graveyards");
        require(rotations[0] + rotations[1] >= 2, "Field forces did not physically rotate between posts");
    }
}

void recovery(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    const auto roster = world.actors();
    const auto guard = roster[0], partner = roster[1], attacker = roster[8];
    for (const auto body : roster) world.set_ai(body, false);
    match.watch();
    while (match.phase() == Phase::Preparation) match.step();
    world.set_team_spawn_paused(0, true);
    world.set_team_spawn_paused(1, true);
    const auto &space = field.terrain.space();
    const auto post = field.posts[0].point;
    const auto put = [&](Handle body, double x) {
        require(world.teleport(body, field.terrain.surface(space.offset(post, x, 0, 0))), "Cannot stage post approach");
    };
    const auto advance_until = [&](auto predicate, unsigned duration, const char *message) {
        const auto deadline = match.now() + seconds(duration);
        while (!predicate() && match.now() < deadline) match.step();
        require(predicate(), message);
    };
    put(guard, 2.7);
    put(partner, -8.);
    world.set_ai(guard, true);
    world.set_ai(partner, true);
    advance_until([&] { return match.stats().bot_channels == 1; }, 5, "First scripted claim did not start");
    bool ally_sees_channel = false, enemy_sees_channel = false;
    for (const auto &o : world.controller_objects(partner))
        if (o.object.kind == AutonomousKind::Site && o.object.variant == 1)
            ally_sees_channel = o.object.occupied && o.object.parent == guard.ref;
    for (const auto &o : world.controller_objects(attacker))
        if (o.object.kind == AutonomousKind::Site && o.object.variant == 1) enemy_sees_channel = o.object.occupied;
    require(ally_sees_channel && !enemy_sees_channel, "Friendly channel identity must remain team-local");
    require(world.kill(guard), "Interrupt claimant through native death");
    advance_until([&] { return match.rules().sites()[0].challenger == 0; }, 18, "Covering partner did not finish interrupted claim");
    advance_until([&] { return match.rules().sites()[0].held_by() == 0; }, 35, "Claim did not settle");
    world.set_ai(partner, false);
    put(partner, -12.);
    put(attacker, 2.7);
    require(match.request_channel(attacker, 0), "Opposing assault must pass physical admission");
    advance_until([&] { return match.rules().sites()[0].challenger == 1; }, 5, "Opposing assault failed");
    bool sees_assault = false;
    for (const auto &o : world.controller_objects(partner))
        if (o.object.kind == AutonomousKind::Site && o.object.variant == 1)
            sees_assault = o.object.team == 0 && o.object.contested && o.object.interactable && o.object.seconds > 25;
    require(sees_assault, "Contested ownership and remaining time must reach the defender");
    require(world.kill(attacker), "Remove staged assailant after assault");
    world.set_ai(partner, true);
    advance_until([&] { return match.stats().defenses > 0; }, 25, "Defender failed to physically retune the post");
    world.set_team_spawn_paused(0, false);
    Handle reborn{};
    advance_until([&] {
        for (const auto body : world.actors())
            if (std::ranges::find(roster, body) == roster.end() && world.inspect(body)->faction == 0) reborn = body;
        return bool(reborn);
    }, 26, "Wave failed to restore interrupted soldier");
    const auto yard = world.inspect(reborn)->position;
    require(space.dist(yard, field.posts[0].yard) < 6, "Reborn soldier did not use owned post graveyard");
    advance_until([&] { return space.dist(yard, world.inspect(reborn)->position) > 15; }, 20, "Reborn soldier did not leave the yard");
    require(world.stats().lua_errors == 0, "A recovery decision failed");
    std::cout << "Covered interrupted claim, defended prior ownership and left a controlled yard by "
              << space.dist(yard, world.inspect(reborn)->position) << " m; channels=" << match.stats().bot_channels
              << " interrupted=" << match.stats().interrupted << " defenses=" << match.stats().defenses
              << " respawns=" << match.stats().respawns << std::endl;

    // The original full match repeatedly lost its route start at this
    // surveyed column on the Waterworks graveyard approach.
    const auto runner = roster[2];
    const auto blocked = field.terrain.surface(space.from_fermi(-116.025, -130.383, 0));
    require(world.teleport(runner, blocked), "Cannot stage the observed Waterworks route start");
    world.set_ai(runner, true);
    const auto started = match.now();
    const auto failures = world.stats().path_failures;
    bool escaped = false;
    advance_until([&] {
        const auto position = world.inspect(runner)->position;
        escaped |= space.dist(blocked, position) > 10;
        return escaped && space.dist(position, field.posts[1].point) < post_reach;
    }, 45, "Soldier failed to reach Waterworks from the previously blocked approach");
    std::cout << "Reached Waterworks from the original failed-route column in "
              << (match.now() - started) * limits::step << " seconds, with "
              << world.stats().path_failures - failures << " failed path requests." << std::endl;

    // A different failure occurred after combat: this exact point produced
    // 101 rejected starts from one life even though the flag was supported.
    // An unrestricted fixture placement reproduces the starting feet only.
    // All subsequent motion is the stock controller and physical simulation.
    const auto raider = roster[14];
    const auto stranded = space.from_fermi(89.8997, -26.916, .811928);
    world.set_ai(partner, false);
    world.set_ai(reborn, false);
    require(world.teleport(partner, field.bases[0].yard), "Clear opposing soldier for isolated approach");
    require(world.teleport(reborn, field.posts[0].yard), "Clear opposing guard for isolated approach");
    require(world.relocate_actor(raider, stranded), "Stage rejected Lighthouse start");
    const auto water = world.water_column(stranded);
    std::cout << "Lighthouse start z=" << space.height(stranded) << " ground=" << field.terrain.height(stranded)
              << " supported=" << world.supported(stranded, .58) << " water=" << water.present
              << " surface=" << water.surface << " bed=" << water.bed << std::endl;
    world.set_ai(raider, true);
    const auto released = match.now(), before = world.stats().path_failures;
    advance_until([&] { return space.dist(world.inspect(raider)->position, post) <= post_reach; },
                  45, "Stranded raider failed to reach Lighthouse");
    std::cout << "Reached Lighthouse from the repeated failed start in " << (match.now() - released) * limits::step
              << " seconds, with " << world.stats().path_failures - before << " failed path requests." << std::endl;
}

void locked_challenge(const Catalog &stock, const Battlefield &field) {
    auto catalog = stock;
    auto definitions = std::make_shared<MatchesContent>(*catalog.matches_content);
    definitions->definitions.at(scenario_id).control.banner = seconds(6);
    catalog.matches_content = definitions;
    Match match(catalog, field);
    auto &world = match.world();
    const auto team = world.actors();
    for (const auto body : team) world.set_ai(body, false);
    match.watch();
    while (match.phase() == Phase::Preparation) match.step();
    const auto near = [&](std::size_t post) {
        return field.terrain.surface(field.terrain.space().offset(field.posts[post].point, 2.7, 0, 0));
    };
    require(world.teleport(team[0], near(0)) && match.request_channel(team[0], 0), "Stage Blue Lighthouse claim");
    while (match.now() < battleground_preparation_ticks + channel_time + contention_time + 2) match.step();
    require(match.rules().sites()[0].held_by() == 0, "Blue must hold Lighthouse");
    require(world.teleport(team[8], near(1)) && match.request_channel(team[8], 1), "Stage Red Waterworks claim");
    for (Tick i = 0; i <= channel_time; ++i) match.step();
    require(match.rules().sites()[1].challenger == 1 && !match.rules().can_channel(1, 0, match.now()),
            "Opponent's neutral claim must be locked to both crews");
    world.set_ai(team[1], true);
    bool attacked_neutral = false;
    for (Tick i = 0; i < seconds(2); ++i) {
        match.step();
        const auto plan = world.actor_control_report(team[1]);
        if (plan && plan->reason.find("Rotating to post 3") != std::string::npos) attacked_neutral = true;
    }
    require(attacked_neutral && !world.stats().lua_errors, "Relief rider counted enemy claim as friendly projected income");
    std::cout << "Six-second banner lock: Blue's relief rider rotated to neutral Mines while Red challenged Waterworks." << std::endl;
}

} // namespace

int main(int argc, char **argv) try {
    require(argc >= 2, "Pass repository directory and optionally duration and roster seed");
    const std::filesystem::path root(argv[1]);
    const auto catalog = load_catalog(root / "assets", {}, root / "src/modes/tideglass/content", scenario_id);
    const Battlefield field(catalog);
    if (argc > 2 && std::string_view(argv[2]) == "--recovery") {
        recovery(catalog, field);
        locked_challenge(catalog, field);
        return 0;
    }
    play(catalog, field, argc > 2 ? std::clamp(std::stoi(argv[2]), 1, 910) : 180,
         argc > 3 ? std::stoul(argv[3]) : 0, argc > 4 && std::string_view(argv[4]) == "--trace");
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
