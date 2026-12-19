#include "sim/world.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace curved;
namespace {
void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

struct Battle {
    const Terrain &terrain;
    World world;

    Battle(const Catalog &catalog, const Terrain &ground)
        : terrain(ground), world(catalog, ground, false, 32, std::span<const PropPlacement>{}, false) {
        // Exercise the retained native response utility explicitly. The
        // ordinary Lua report-response path is covered by bot_policy_tests.
        world.set_actor_control_source({});
        world.reinforce_rate = 0;
        world.set_team_chat_map("coppermere", {{"blacksmith", point(0., 0.)}, {"lumber_mill", point(37., 0.)},
                                              {"farm", point(0., 36.)}, {"gold_mine", point(30., 20.)}});
        world.enable_chat_model(true);
    }
    h3::Vec point(double x, double z) const { return terrain.surface(terrain.space().from_fermi(x, z)); }
    Handle soldier(const char *base, double x, double z, int team = 0) {
        const auto at = point(x, z);
        const auto body = world.spawn(base, team, at);
        if (!body || !world.teleport(body, at))
            throw std::runtime_error(std::string("could not stage ") + base + " at " + std::to_string(x) +
                                     ", " + std::to_string(z));
        return body;
    }
    void duty(Handle actor, h3::Vec point, ChatDuty requirements = {}) {
        require(world.set_battleground_order(actor, {point, 0, 12, false, TacticalOrder::Combat::Native, {}, true},
                                              requirements),
                "could not set the native assignment");
    }
    void step(int ticks = 32) {
        for (int tick = 0; tick < ticks; ++tick)
            world.step();
    }
    bool responded(Handle handle) const {
        const auto *agent = world.chat_assignment(handle);
        return agent && !agent->response.empty();
    }
    bool going(Handle handle, h3::Vec destination) const {
        const auto &order = world.inspect(handle)->tactical_order;
        return order && terrain.space().dist(order->destination, destination) < .4;
    }
    std::string_view call(Handle speaker, std::string_view text, const ChatProposal &proposal) {
        const auto team = world.inspect(speaker)->faction;
        require(world.send_team_chat(speaker, text), "could not post team line");
        return world.accept_chat_proposal(team, world.team_chat(team).back(), 0, proposal);
    }
};

void consecutive_player_messages(const Catalog &catalog, const Terrain &ground) {
    Battle battle(catalog, ground);
    auto &world = battle.world;
    const auto body = battle.soldier("core:swordsman", 0, 0);
    require(world.submit_team_chat(body, "Scouting.") == ChatSendResult::Sent &&
                world.submit_team_chat(body, "Scouting again.") == ChatSendResult::Cooldown,
            "bot chat must keep its cooldown");
    require(world.possess(body), "could not possess the bot that just spoke");
    require(world.submit_team_chat(body, "  inc LM 5  ") == ChatSendResult::Sent &&
                world.submit_team_chat(body, "I mean GM") == ChatSendResult::Sent &&
                world.submit_team_chat(body, "nvm") == ChatSendResult::Sent,
            "a player's consecutive chat lines must all go through immediately");
    const auto lines = world.team_chat(0);
    require(lines.size() == 4 && !lines[0].human && lines[1].human && lines[2].human && lines[3].human &&
                lines[1].text == "inc LM 5" && lines[2].text == "I mean GM" && lines[3].text == "nvm" &&
                lines[1].sequence < lines[2].sequence && lines[2].sequence < lines[3].sequence &&
                lines[1].tick == lines[3].tick && world.team_chat(1).empty(),
            "follow-ups must arrive in order on the sender's team");
    require(world.submit_team_chat({}, "hello") == ChatSendResult::NoSpeaker &&
                world.submit_team_chat(body, "   ") == ChatSendResult::Empty &&
                world.submit_team_chat(body, "line\nbreak") == ChatSendResult::InvalidText &&
                world.submit_team_chat(body, std::string(team_chat_text_limit + 1, 'a')) == ChatSendResult::TooLong &&
                world.team_chat(0).size() == 4,
            "invalid messages must return a specific result and leave chat unchanged");
    world.release();
    battle.step(44);
    require(world.submit_team_chat(body, "Scouting again.") == ChatSendResult::Cooldown,
            "possessing a speaker must preserve its bot cooldown");
    battle.step(1);
    require(world.submit_team_chat(body, "Scouting again.") == ChatSendResult::Sent,
            "bot chat should become available again after its existing delay");
}

void protect_the_post(const Catalog &catalog, const Terrain &ground) {
    Battle battle(catalog, ground);
    const auto guard = battle.soldier("core:swordsman", 0, 0);
    const auto other_guard = battle.soldier("core:oathkeeper", -4, 0);
    const auto reserve = battle.soldier("core:infiltrator", 31, 2);
    const auto caller = battle.soldier("core:swordsman", 16, -10);
    const auto enemy = battle.soldier("core:swordsman", -9, 0, 1);
    battle.world.set_ai(enemy, false);
    battle.world.possess(caller);
    auto original = battle.point(23, -3);
    battle.duty(guard, battle.point(0, 0), {"blacksmith", 1, false});
    battle.duty(other_guard, battle.point(-4, 0), {"blacksmith", 1, false});
    battle.duty(reserve, original);
    require(battle.call(caller, "inc 1 lm", {.kind = ChatKind::Incoming, .site = "lumber_mill", .count = ChatCount{1, 1}})
                == "published", "incoming did not publish");
    battle.step();
    require(!battle.responded(guard) && !battle.responded(other_guard) && battle.responded(reserve),
            "the light call must leave nearby defenders and attract a free scout");
    require(battle.going(reserve, battle.point(37, 0)), "response must use the native tactical destination");
    require(battle.world.chat_signals(1).empty(), "an enemy team received the report");
    const auto initial = battle.world.chat_signals(0).front();
    battle.step(16);
    require(battle.call(enemy, "fake cancellation", {.kind = ChatKind::Retract, .report = initial.id, .revision = 1})
                == "stale_or_unowned_report", "an enemy withdrew the report");
    require(battle.call(caller, "I mean GM", {.kind = ChatKind::Patch, .site = "gold_mine",
                                            .report = initial.id, .revision = 1}) == "corrected",
            "speaker could not correct its report");
    const auto corrected = battle.world.chat_signals(0).front();
    require(corrected.site == "gold_mine" && corrected.revision == 2 && corrected.count && corrected.count->max == 1,
            "a site correction must preserve the count");
    battle.step(46);
    original = battle.point(27, -7);
    battle.duty(reserve, original);
    require(battle.call(caller, "nvm", {.kind = ChatKind::Retract, .report = initial.id, .revision = 2}) == "withdrawn",
            "speaker could not withdraw the corrected report");
    battle.step(3);
    require(!battle.responded(reserve) && battle.going(reserve, original),
            "the scout did not return to the latest valid ordinary order");
}

void role_support(const Catalog &catalog, const Terrain &ground) {
    Battle battle(catalog, ground);
    const auto caller = battle.soldier("core:swordsman", 12, 31);
    const auto medic = battle.soldier("core:cleric", 6, 20);
    const auto other_medic = battle.soldier("core:cleric", 16, 20);
    const auto sole_medic = battle.soldier("core:cleric", 0, 0);
    const auto archer = battle.soldier("core:archer", 13, 34);
    const auto carrier = battle.soldier("core:infiltrator", 14, 36);
    battle.world.possess(caller);
    battle.duty(medic, battle.point(13, 10));
    battle.duty(other_medic, battle.point(18, 20));
    battle.duty(sole_medic, battle.point(0, 0), {"blacksmith", 2, true});
    battle.duty(archer, battle.point(15, 34));
    battle.duty(carrier, battle.point(0, 25), {.site = {}, .essential = true});
    require(battle.call(caller, "need a healer", {.kind = ChatKind::Support, .role = ChatRole::Healer})
                == "published", "a location-free support request should publish");
    battle.step();
    require(battle.responded(medic) != battle.responded(other_medic) && !battle.responded(sole_medic) &&
                !battle.responded(archer) && !battle.responded(carrier),
            "exactly one available healer should respond and other roles should keep their orders");
    battle.step(46);
    require(battle.call(caller, "need a rogue at farm", {.kind = ChatKind::Support, .site = "farm", .role = ChatRole::Rogue})
                == "published", "typed role request failed");
    battle.step();
    require(!battle.responded(carrier), "an essential flag task should outrank the request");
    battle.world.enable_chat_model(false);
    require(!battle.responded(medic) && !battle.responded(other_medic) && battle.world.chat_signals(0).empty(),
            "turning the worker off should remove chat orders");
}
} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "expected the project root");
        const auto catalog = load_catalog(std::filesystem::path(argv[1]) / "assets", {});
        auto recipe = MapRecipe{.id = "test:chat", .name = "Chat practice field", .radius = 78., .relief = 0.,
                                .generated_homes = catalog.factions.size()};
        recipe.layout = TerrainLayout{.height = [](double, double) { return 6.; },
                                      .trail = [](double, double) { return 0.; }};
        const Terrain terrain(recipe, 8147, 100.);
        consecutive_player_messages(catalog, terrain);
        protect_the_post(catalog, terrain);
        role_support(catalog, terrain);
        std::cout << "PASS team chat tactics\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL team chat tactics: " << error.what() << '\n';
        return 1;
    }
}
