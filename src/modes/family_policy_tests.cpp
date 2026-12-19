#include "content/catalog.hpp"
#include "content/matches_content.hpp"
#include "modes/cinderlock/match.hpp"
#include "modes/gulch/match.hpp"
#include "modes/kilnwater/match.hpp"
#include "modes/policy_bridge.hpp"
#include "modes/saltwake/match.hpp"
#include "modes/stormglass/match.hpp"
#include "modes/valley/match.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace curved;
namespace {
unsigned checks = 0;
void require(bool condition, std::string_view message) {
    ++checks;
    if (!condition)
        throw std::runtime_error(std::string(message));
}
struct Family {
    const char *name, *adapter, *pack, *preparation;
};
constexpr std::array families{
    Family{"gulch", "gulch:timberline", "assets/gulch", "preparation_ticks"},
    Family{"stormglass", "stormglass:reach", "src/modes/stormglass/content", "preparation"},
    Family{"kilnwater", "kilnwater:narrows", "src/modes/kilnwater/content", "staging"},
    Family{"cinderlock", "cinderlock:works", "src/modes/cinderlock/content", "prepare"},
    Family{"valley", "valley:rimegate", "assets/valley", "preparation_ticks"},
    Family{"saltwake", "saltwake:strait", "src/modes/saltwake/content", "preparation"}};
struct Projection {
    std::array<int, 2> scores;
    bool complete;
    int winner;
};
Projection view(const gulch::Match &m) {
    return {m.scores(), m.phase() == gulch::Phase::Complete, m.winner()};
}
Projection view(const stormglass::Match &m) {
    return {m.scores(), m.phase() == stormglass::Phase::Complete, m.winner()};
}
Projection view(const kilnwater::Match &m) {
    return {{{int(m.score()[0]), int(m.score()[1])}}, m.phase() == kilnwater::Phase::Complete, m.winner()};
}
Projection view(const cinderlock::Match &m) {
    return {m.score().totals, m.score().complete, m.score().winner};
}
Projection view(const valley::Match &m) {
    return {{{m.teams()[0].reinforcements, m.teams()[1].reinforcements}},
            m.result().reason != valley::EndReason::Running,
            m.result().winner};
}
Projection view(const saltwake::Match &m) {
    return {m.scores(), m.phase() == saltwake::Phase::Complete, m.winner()};
}

void stock_policy(const Catalog &catalog, const Family &family) {
    const std::string name = family.name;
    MatchPolicyBridge bridge;
    bridge.bind(catalog, family.adapter);
    require(bridge.enabled(), "shipped family has a prepared policy");
    MatchPolicySnapshot frame{{0, 0}, {1000000, 1000000}};
    MatchProgramEvent award{"capture", 0, -1, 1};
    MatchProgramEvent result{"result"};
    int expected = 1;
    if (name == "gulch") {
        frame.scores = {2, 0};
        bridge.parameter("captures_to_win", 3);
        expected = 3;
    } else if (name == "stormglass") {
        frame.scores = {1498, 0};
        frame.caps = {1500, 1500};
        award = {"award", 0, -1, 2, "resource"};
        expected = 1500;
    } else if (name == "kilnwater") {
        frame.scores = {149, 0};
        award = {"kill", 0, 0, 1, "fighter"};
        result = {"result", 0, -1, 0, "cap"};
        expected = 150;
    } else if (name == "cinderlock") {
        frame.scores = {1499, 1499};
        frame.caps = {1500, 1500};
        frame.observed = {{"award_0", 1}, {"award_1", 1}};
        award = {"score"};
        expected = 1500;
    } else if (name == "valley") {
        frame.scores = {1, 160};
        frame.caps = {160, 160};
        frame.observed = {{"general_alive_0", 1}, {"general_alive_1", 1}};
        award = {"penalty", 0, -1, 1, "death"};
        expected = 0;
    } else {
        frame.scores = {1, 400};
        frame.caps = {400, 400};
        frame.observed = {{"commander_dead_0", 0}, {"commander_dead_1", 0}};
        award = {"penalty", 0, -1, 1};
        expected = 0;
    }
    auto plan = bridge.plan(award, 1, frame);
    require(plan && plan->scores[0] == expected, "stock authored award or penalty executes");
    frame.scores = plan->scores;
    bool complete = plan->state.complete;
    int winner = plan->state.winner;
    bridge.commit(std::move(*plan));
    if (!complete) {
        plan = bridge.plan(result, 1, frame);
        require(plan.has_value(), "stock result plan admitted");
        complete = plan->state.complete;
        winner = plan->state.winner;
        bridge.commit(std::move(*plan));
    }
    const auto expected_winner = name == "cinderlock" ? -1 : name == "valley" || name == "saltwake" ? 1 : 0;
    require(complete && winner == expected_winner && bridge.error().empty(),
            "stock authored policy chooses the original terminal outcome");
    require(!bridge.plan({"tick"}, 2, frame), "policy terminal result publishes once");

    if (name == "valley") {
        MatchPolicyBridge unlimited;
        unlimited.bind(catalog, family.adapter);
        frame.scores = {-1, -1};
        frame.caps = {0, 0};
        plan = unlimited.plan(award, 2, frame);
        require(plan && plan->scores == frame.scores, "unlimited reinforcements survive authored penalties");
    }
}

void rollback(const Catalog &catalog, const Family &family) {
    auto candidate = catalog;
    auto content = std::make_shared<MatchesContent>(*catalog.matches_content);
    content->definitions.at(family.adapter).program = prepare_lua(
        "return function(e,s) native.score(0,9); native.owner(0,1) end", "family-owner-rejection");
    candidate.matches_content = content;
    MatchPolicyBridge bridge;
    bridge.bind(candidate, family.adapter);
    MatchPolicySnapshot frame{{0, 0}, {100, 100}, {-1}};
    require(!bridge.plan({"test"}, 1, frame) && frame.scores[0] == 0 && !bridge.error().empty(),
            "physical owner changes reject the entire staged score plan");
}

template <class Match, class Field>
void pair(Catalog &catalog, const Field &field, const Family &family, nlohmann::json &receipt) {
    std::array<Projection, 2> projections;
    std::array<std::string, 2> identities;
    std::array<std::size_t, 2> props{};
    std::array<std::map<std::string, unsigned>, 2> rosters;
    for (unsigned variant = 0; variant < 2; ++variant) {
        auto selected = catalog;
        const std::string id = variant ? "policy_variants:" + std::string(family.name) : family.adapter;
        select_match_rules(selected, id, family.adapter);
        identities[variant] = selected.fingerprint;
        Match match(selected, field);
        for (const auto body : match.world().actors())
            if (const auto *actor = match.world().inspect(body))
                ++rosters[variant][std::to_string(actor->faction) + ":" + actor->base];
        if constexpr (requires { match.watch(); })
            match.watch();
        else
            match.observe();
        for (unsigned tick = 0; tick < 5 && !view(match).complete; ++tick) {
            match.world().ai = false;
            match.step();
        }
        projections[variant] = view(match);
        props[variant] = match.world().objects().size();
        require(match.policy_error().empty(), "selected policy runs through the native family without error");
        require(match.world().stats().lua_errors == 0, "installed actor policies run through the native family without errors");
        require(&match.world().terrain() == &field.terrain,
                "both policies reuse the identical native terrain");
    }
    require(!projections[0].complete && projections[1].complete && projections[1].winner == 1,
            "second authored policy changes the native family's visible result");
    require(projections[0].scores != projections[1].scores && props[0] == props[1] &&
                rosters[0] == rosters[1],
            "same physical props and spawned teams produce different authored scores");
    require(identities[0] != identities[1], "selected family rules contribute to catalog identity");
    receipt = {{"family", family.name},
               {"adapter", family.adapter},
               {"selected", "policy_variants:" + std::string(family.name)},
               {"stock_scores", projections[0].scores},
               {"variant_scores", projections[1].scores},
               {"stock_complete", projections[0].complete},
               {"variant_winner", projections[1].winner},
               {"fingerprints", identities},
               {"same_field_props", props[0]},
               {"same_spawned_teams", rosters[0]},
               {"preparation_ticks_for_test", 1},
               {"policy_error", ""}};
}
void run(const fs::path &root, const Family &family, const fs::path &output_root) {
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto output = (output_root.empty() ? root / "out/content-migration-20261118/matches/families" : output_root) /
                        (std::string(family.name) + "-" + std::to_string(serial));
    const auto user = output / "user";
    fs::create_directories(user / "mods/policies");
    fs::copy(root / "tests/fixtures/content-matches/family-policies", user / "mods/policies",
             fs::copy_options::recursive);
    std::ofstream(user / "enabled-mods.json") << "{\"schema\":1,\"enabled\":[\"policies\"]}";
    std::vector<fs::path> packs;
    for (const auto &entry : families)
        packs.push_back(root / entry.pack);
    const auto entries = discover_sessions(root / "assets", user, packs);
    const std::string variant = "policy_variants:" + std::string(family.name);
    const auto found = std::ranges::find(entries, variant, &SessionDef::id);
    require(found != entries.end() && found->rules_id == variant && found->bundled_pack == root / family.pack,
            "normal discovery resolves each new rules ID to its installed native adapter");
    auto catalog = load_catalog(root / "assets", user, root / family.pack, family.adapter);
    stock_policy(catalog, family);
    rollback(catalog, family);
    // Bound simulation duration without changing either family's combat, field,
    // scoring policy or teams. Both candidates use the same one-tick gate setup.
    auto content = std::make_shared<MatchesContent>(*catalog.matches_content);
    content->definitions.at(family.adapter).numbers[family.preparation] = 1;
    catalog.matches_content = content;
    nlohmann::json receipt;
    const std::string name = family.name;
    if (name == "gulch") {
        const gulch::Battlefield field(catalog);
        pair<gulch::Match>(catalog, field, family, receipt);
    } else if (name == "stormglass") {
        const stormglass::Battlefield field(catalog);
        pair<stormglass::Match>(catalog, field, family, receipt);
    } else if (name == "kilnwater") {
        const kilnwater::Battlefield field(catalog);
        pair<kilnwater::Match>(catalog, field, family, receipt);
    } else if (name == "cinderlock") {
        const cinderlock::Battlefield field(catalog);
        pair<cinderlock::Match>(catalog, field, family, receipt);
    } else if (name == "valley") {
        const valley::Battlefield field(catalog);
        pair<valley::Match>(catalog, field, family, receipt);
    } else {
        const saltwake::Battlefield field(catalog);
        pair<saltwake::Match>(catalog, field, family, receipt);
    }
    receipt["state"] = "passed";
    receipt["checks"] = checks;
    receipt["scope"] =
        "Native simulation, selected policy and unchanged field; no rendered frame or physical input";
    std::ofstream(output / "result.json") << receipt.dump(2) << '\n';
    std::cout << "Passed " << checks << ' ' << family.name << " policy checks: " << output.string() << '\n';
}
} // namespace
int main(int argc, char **argv) {
    try {
        const fs::path root = argc > 1 ? argv[1] : fs::current_path();
        const std::string selected = argc > 2 ? argv[2] : "all";
        bool found = false;
        for (const auto &family : families)
            if (selected == "all" || selected == family.name) {
                run(root, family, argc > 3 ? fs::path(argv[3]) : fs::path{});
                found = true;
            }
        require(found, "unknown match family");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Family policy failure: " << error.what() << '\n';
        return 1;
    }
}
