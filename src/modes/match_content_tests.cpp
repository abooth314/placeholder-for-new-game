#include "content/catalog.hpp"
#include "content/match_sessions.hpp"
#include "content/matches_content.hpp"
#include "modes/match_pickups.hpp"
#include "modes/match_program.hpp"
#include "modes/match_rules.hpp"
#include "modes/pack_match.hpp"
#include "sim/world.hpp"
#ifdef CURVED_TEST_RESOURCE_ADAPTERS
#include "modes/coppermere/match.hpp"
#include "modes/coppermere/rules.hpp"
#include "modes/tideglass/rules.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace curved;
namespace {
unsigned checks = 0;
void require(bool value, const char *message) {
    ++checks;
    if (!value)
        throw std::runtime_error(message);
}
template <class F> void rejects(F action, const char *message) {
    bool rejected = false;
    try {
        action();
    } catch (const std::exception &) {
        rejected = true;
    }
    require(rejected, message);
}
void ordering() {
    ControlRules rule;
    rule.sites = 2;
    rule.cap = 100;
    rule.claim = 1;
    rule.channel = 1;
    rule.clock = IncomeClock::HeldTicks;
    rule.intervals = {0, 1, 1};
    rule.income = {0, 1, 5};
    for (const auto order : {AwardOrder::IncomeThenCapture, AwardOrder::CaptureThenIncome}) {
        rule.order = order;
        ControlMatch match(rule);
        require(match.set_owner(0, 0), "initial owner admitted");
        require(match.finish_channel(1, 0, 0) == ControlChange::Claimed, "final site claim admitted");
        const auto result = match.advance(1);
        require(result.changes[1] == ControlChange::Captured, "capture resolves on income tick");
        require(match.scores()[0].resources == (order == AwardOrder::IncomeThenCapture ? 1U : 5U),
                "opposite authored same-tick award orders preserved");
    }
    rule.order = AwardOrder::IncomeThenCapture;
    rule.cap = 1;
    ControlMatch winning(rule);
    winning.set_owner(0, 0);
    winning.finish_channel(1, 0, 0);
    winning.advance(1);
    require(winning.end() == MatchEnd::Score && winning.sites()[1].owner == -1,
            "winning Coppermere income freezes a coincident pending capture");
    const auto marks = winning.scores()[0].marks;
    winning.advance(2);
    require(winning.scores()[0].marks == marks && !winning.award(1, 100), "result settles once");
    require(!winning.finish(1, MatchEnd::Script), "second result rejected");
}
void programs() {
    MatchProgramState state;
    state.tick = 10;
    state.scores = {0, 0};
    state.owners = {-1};
    MatchProgram valid(prepare_lua("return function(e,s) native.score(0,7); native.owner(0,1); "
                                   "native.timer('go',2); native.set('seen',1) end",
                                   "valid-match"));
    require(valid.dispatch({"test"}, state), "valid match plan accepted");
    require(state.scores[0] == 7 && state.owners[0] == 1 && state.timers.at("go") == 12 &&
                state.values.at("seen") == 1,
            "typed operations publish together");
    MatchProgram invalid(
        prepare_lua("return function(e,s) native.score(0,9); native.owner(99,0) end", "bad-target-match"));
    require(!invalid.dispatch({"test"}, state) && state.scores[0] == 7 && state.owners[0] == 1,
            "invalid operation rolls back prior staged score");
    require(!invalid.error().empty(), "script error retains context");
    MatchProgram failure(
        prepare_lua("return function(e,s) native.score(0,9); error('reject') end", "failing-match"));
    require(!failure.dispatch({"test"}, state) && state.scores[0] == 7,
            "runtime failure rolls back entire plan");
    MatchProgram budget(
        prepare_lua("return function(e,s) native.score(0,9); while true do end end", "budget-match"));
    require(!budget.dispatch({"test"}, state) && state.scores[0] == 7,
            "instruction budget rolls back entire plan");
    MatchProgram duplicate(prepare_lua("return function(e,s) native.finish(0,'win'); native.score(0,1) end",
                                       "finish-order-match"));
    require(!duplicate.dispatch({"test"}, state) && !state.complete && state.scores[0] == 7,
            "commands after finish reject the transaction");
    rejects([] { MatchProgram invalid(prepare_lua("return 4", "bad-factory-match")); },
            "noncallable program rejected");
    MatchProgramState counters;
    counters.scores = {5, 0};
    counters.observed["loss"] = 9;
    counters.parameters["award"] = 3;
    MatchProgram penalty(prepare_lua(
        "return function(e,s) native.penalty(0,s.observed.loss); native.score(1,s.parameters.award) end",
        "copied-penalty-match"));
    require(penalty.dispatch({"test"}, counters) && counters.scores == std::vector<unsigned>{0, 3},
            "copied native observations and parameters admit a bounded zero-floor penalty");
}
fs::path user_fixture(const fs::path &root) {
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto user =
        root / "out/content-migration-20261118/matches/native" / std::to_string(serial) / "user";
    fs::create_directories(user / "mods/beacon");
    fs::copy(root / "tests/fixtures/content-matches/beacon", user / "mods/beacon",
             fs::copy_options::recursive);
    std::ofstream(user / "enabled-mods.json") << "{\"schema\":1,\"enabled\":[\"beacon\"]}";
    return user;
}
void independent(const fs::path &root) {
    const auto user = user_fixture(root);
    const auto sessions = discover_sessions(root / "assets", user, {});
    const auto found = std::ranges::find(sessions, "relay:beacon", &SessionDef::id);
    require(found != sessions.end() && found->rules_id == "relay:beacon" && found->native_rules.empty(),
            "normal public title discovery admits independent rules");
    auto catalog = load_catalog(root / "assets", user, {}, found->scenario, found->map);
    const auto *definition = match_definition(catalog, found->rules_id);
    require(definition && definition->program && catalog.factions.size() == 2,
            "selected user rules prepared with the selected roster");
    const Terrain terrain(catalog.maps.front(), 61, 96, 31);
    for (int launch = 0; launch < 2; ++launch) {
        const auto props =
            pack_match_props(catalog, terrain, definition->id).value_or(std::vector<PropPlacement>{});
        World world(catalog, terrain, false, 16, std::span<const PropPlacement>{props}, false);
        world.ai = false;
        PackMatchSession match(world, *definition);
        const auto point = match.view().objectives.front().point;
        const auto body = world.spawn("core:swordsman", 0, point);
        require(bool(body), "independent field deploys a native soldier");
        world.set_ai(body, false);
        world.step();
        match.advance();
        require(!match.request_channel({}, 0) && !match.request_channel(body, 99),
                "invalid actor/objective rejected");
        require(match.request_channel(body, 0), "normal channel admitted");
        require(!match.request_channel(body, 0), "duplicate channel rejected");
        const auto away = terrain.surface(terrain.space().offset(point, 10, 0, 0));
        require(world.teleport(body, away), "native interruption move admitted");
        world.step();
        match.advance();
        require(match.view().objectives.front().attacker == -1,
                "movement interrupts without an objective mutation");
        require(world.teleport(body, point) && match.request_channel(body, 0), "channel can be restarted");
        for (unsigned tick = 0; tick < 300 && !match.complete(); ++tick) {
            world.step();
            match.advance();
        }
        const auto view = match.view();
        require(view.complete && view.winner == 0 && view.scores[0] > 0,
                "independent rule program publishes scored result");
        require(view.objectives.front().owner == 0 && match.script_error().empty(),
                "capture and script complete without errors");
        require(!match.interact(body), "completed match rejects objective commands");
        MatchPickups pickups;
        pickups.bind(world, definition->id);
        require(!pickups.apply("haste_status", {}) && pickups.apply("haste_status", body),
                "pickup content status uses validated live actor admission");
        world.set_value(body, Value::HealthRegen, 0);
        const auto maximum = world.inspect(body)->values.effective(Value::MaxHealth);
        world.set_actor_value(body, Value::HealthCurrent, maximum * .5);
        require(pickups.apply("renewal", body), "authored periodic pickup admitted");
        for (unsigned i = 0; i < 29; ++i) {
            world.step();
            pickups.step();
        }
        require(std::abs(world.inspect(body)->values.health() - maximum * .5) < 1e-6,
                "pickup does not pulse early");
        world.step();
        pickups.step();
        require(std::abs(world.inspect(body)->values.health() - maximum * .6) < 1e-6,
                "pickup first pulse uses effective maximum");
        for (unsigned i = 0; i < 30; ++i) {
            world.step();
            pickups.step();
        }
        require(std::abs(world.inspect(body)->values.health() - maximum * .7) < 1e-6 &&
                    pickups.remaining("renewal", body) == 0,
                "pickup final pulse is inclusive and expires on the original boundary");
        for (unsigned i = 0; i < 32 && world.inspect(body)->values.modifiers().size() < 15; ++i)
            if (!world.add_modifier(body, {"relay:fill_" + std::to_string(i), Value::MoveSpeed, 0, 1, 0}))
                break;
        const auto before = world.inspect(body)->values.modifiers().size();
        require(!pickups.apply("capacity_check", body) &&
                    world.inspect(body)->values.modifiers().size() == before,
                "modifier capacity failure publishes zero pickup changes");
    }
    const auto fingerprint = catalog.fingerprint;
    std::ofstream(user / "mods/beacon/beacon.lua", std::ios::app) << "\n-- changed rule bytes\n";
    const auto changed = load_catalog(root / "assets", user, {}, found->scenario, found->map);
    require(changed.fingerprint != fingerprint,
            "match script bytes participate in selected catalog identity");
    std::ofstream(user / "mods/beacon/beacon.lua", std::ios::trunc) << "return function(";
    rejects([&] { load_catalog(root / "assets", user, {}, found->scenario, found->map); },
            "bad script rejects candidate catalog");
    require(catalog.fingerprint == fingerprint && definition->program,
            "failed replacement preserves the live prepared catalog");
}
void shipped(const fs::path &root) {
#ifdef CURVED_TEST_RESOURCE_ADAPTERS
    const auto copper =
        load_catalog(root / "assets", {}, root / "src/modes/coppermere/content", "coppermere:field");
    const auto tide =
        load_catalog(root / "assets", {}, root / "src/modes/tideglass/content", "tideglass:reach");
    coppermere::Rules a(copper);
    tideglass::Rules b(tide);
    require(a.content().cap == 2000 && b.content().cap == 1500, "shipped resource targets preserved");
    require(a.content().order == AwardOrder::IncomeThenCapture &&
                b.content().order == AwardOrder::CaptureThenIncome,
            "shipped adapters consume opposite authored transition orders");
    require(a.content().channel == 240 && b.content().channel == 120 && a.content().claim == 1800 &&
                b.content().claim == 900,
            "shipped channel/capture cadences preserved");
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto user = root / "out/content-migration-20261118/matches/native" /
                      ("same-field-" + std::to_string(serial)) / "user";
    fs::create_directories(user / "mods/rules");
    fs::copy(root / "tests/fixtures/content-matches/same-field", user / "mods/rules",
             fs::copy_options::recursive);
    std::ofstream(user / "enabled-mods.json") << "{\"schema\":1,\"enabled\":[\"rules\"]}";
    const auto pack = root / "src/modes/coppermere/content";
    const std::array packs{pack};
    const auto entries = discover_sessions(root / "assets", user, packs);
    auto unbound = load_catalog(root / "assets", user, pack, "coppermere:field");
    auto rejected = unbound;
    rejects([&] { select_match_rules(rejected, "relay_rules:missing", "coppermere:field"); },
            "missing selected binding rejects rather than running stock rules");
    require(rejected.fingerprint == unbound.fingerprint && rejected.matches_content->selected_id.empty(),
            "rejected selected binding preserves the candidate identity");
    const coppermere::Battlefield field(unbound);
    std::string prior_identity;
    for (int index = 0; index < 2; ++index) {
        const auto id = index == 0 ? "relay_rules:first" : "relay_rules:second";
        const auto selected = std::ranges::find(entries, id, &SessionDef::id);
        require(selected != entries.end() && selected->bundled_pack == pack,
                "independent title entry binds an installed physical adapter");
        auto catalog = unbound;
        select_match_rules(catalog, selected->rules_id, "coppermere:field");
        require(bound_match_id(catalog, "coppermere:field") == selected->rules_id,
                "selected manifest ID reaches dedicated consumers");
        coppermere::Match match(catalog, field);
        match.watch();
        for (unsigned tick = 0; tick < 60 && !match.rules().complete(); ++tick)
            match.step();
        const auto cap = index == 0 ? 3U : 7U;
        require(match.rules().complete() && match.rules().winner() == index &&
                    match.rules().scores()[index].resources == cap,
                "same unchanged physical field uses independently named policy, score cap and winner");
        require(match.rules().script_error().empty(),
                "selected native control program executes successfully");
        if (index)
            require(catalog.fingerprint != prior_identity,
                    "selected rule identity contributes to world fingerprint");
        prior_identity = catalog.fingerprint;
    }
    require(unbound.matches_content->selected_id.empty(),
            "selecting a session preserves the unbound candidate and other sessions");
#else
    (void)root;
#endif
}
} // namespace
int main(int argc, char **argv) {
    try {
        const fs::path root = argc > 1 ? argv[1] : fs::current_path();
        ordering();
        programs();
        independent(root);
        shipped(root);
        std::cout << "Passed " << checks << " content match checks\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Content match failure: " << error.what() << '\n';
        return 1;
    }
}
