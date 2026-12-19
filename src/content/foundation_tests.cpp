#include "ai/combat_profiles.hpp"
#include "content/catalog.hpp"
#include "content/lua_policy.hpp"
#include "content/pack_inputs.hpp"
#include "content/prepared_lua.hpp"
extern "C" {
#include <lua.h>
}
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace curved;
using Json = nlohmann::json;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
template <class Function> void rejects(Function function, std::string_view context, const char *message) {
    try {
        function();
    } catch (const std::exception &error) {
        require(std::string_view(error.what()).find(context) != std::string_view::npos, message);
        return;
    }
    require(false, message);
}
void write(const fs::path &path, std::string_view bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!file)
        throw std::runtime_error("Cannot write foundation test fixture");
}
bool inside(const fs::path &path, const fs::path &root) {
    const auto relative = fs::weakly_canonical(path).lexically_relative(fs::weakly_canonical(root));
    return !relative.empty() && relative != "." && !relative.has_root_path() && *relative.begin() != "..";
}

Json input_tests(const fs::path &fixture) {
    const auto root = fixture / "pack";
    const std::string binary("A\0B\xff", 4);
    write(root / "data/a.bin", binary);
    write(root / "data/b.bin", "second");
    write(fixture / "outside/escape.bin", "outside");
    const PackSource pack{"foundation", root, false};
    PackInputs inputs;
    require(inputs.read_required(pack, "data/a.bin", 4) == binary, "reads are binary-safe at exact bound");
    const auto selected = inputs.fingerprint();
    require(inputs.read_required(pack, "data\\a.bin", 4) == binary && inputs.fingerprint() == selected &&
                inputs.selected_bytes() == 4,
            "equivalent relative paths share one selected input");
    rejects([&] { inputs.read_required(pack, "data/a.bin", 3); }, "bound", "cached reads honor a smaller bound");
    rejects([&] { inputs.read_required(pack, "data/b.bin", 2); }, "budget", "oversized input rejected");
    rejects([&] { inputs.read_required(pack, "data", 32); }, "regular file", "directories rejected");
    for (const auto path : {"../outside/escape.bin", "/escape.bin", "C:escape.bin", "data/a.bin:stream", "NUL", "con.txt", "data/a.bin."})
        rejects([&] { inputs.read_optional(pack, path, 1024); }, "path", "escaping/rooted/stream paths rejected");
    rejects([&] { inputs.read_optional(pack, "data/a.bin", 0); }, "bound", "zero input bound rejected");
    require(!inputs.read_optional(pack, "absent.bin", 8), "optional missing input is absent");
    rejects([&] { inputs.read_required(pack, "absent.bin", 8); }, "missing", "required missing input rejected");
    rejects([&] { inputs.add_source({pack.id, fixture / "outside", false}); }, "identity",
            "same pack identity cannot resolve another root");
    rejects([&] { inputs.add_source({pack.id, root, true}); }, "identity", "replacement permission is fixed");

    PackInputs forward, reverse;
    forward.add_source(pack);
    reverse.add_source(pack);
    forward.read_required(pack, "data/a.bin", 1024);
    forward.read_required(pack, "data/b.bin", 1024);
    reverse.read_required(pack, "data/b.bin", 1024);
    reverse.read_required(pack, "data/a.bin", 1024);
    require(forward.fingerprint() == reverse.fingerprint(), "domain read order does not affect fingerprint");
    write(root / "data/a.bin", "changed");
    require(inputs.read_required(pack, "data/a.bin", 1024) == binary, "selected bytes stay frozen during preparation");
    PackInputs changed;
    changed.read_required(pack, "data/a.bin", 1024);
    require(changed.fingerprint() != selected, "changed bytes change a fresh fingerprint");
    write(fixture / "relocated/data/a.bin", "changed");
    PackInputs relocated;
    relocated.read_required({pack.id, fixture / "relocated", false}, "data/a.bin", 1024);
    require(changed.fingerprint() == relocated.fingerprint(), "absolute installation path is not content identity");
    PackInputs replaced;
    replaced.read_required({pack.id, root, true}, "data/a.bin", 1024);
    require(changed.fingerprint() != replaced.fingerprint(), "replacement permission participates in fingerprint");
    PackInputs renamed;
    write(root / "other.bin", "changed");
    renamed.read_required(pack, "other.bin", 1024);
    require(changed.fingerprint() != renamed.fingerprint(), "input relative identity participates in fingerprint");
    PackInputs absent, empty;
    absent.read_optional(pack, "empty.bin", 8);
    write(root / "empty.bin", "");
    empty.read_optional(pack, "empty.bin", 8);
    require(absent.fingerprint() != empty.fingerprint(), "absent and empty inputs differ");
    PackInputs order_a, order_b;
    const PackSource another{"another", fixture / "outside", false};
    order_a.add_source(pack); order_a.add_source(another);
    order_b.add_source(another); order_b.add_source(pack);
    require(order_a.fingerprint() != order_b.fingerprint(), "pack order participates in fingerprint");

    std::error_code link_error;
    fs::create_directory_symlink(fixture / "outside", root / "escape", link_error);
    if (!link_error)
        rejects([&] { inputs.read_required(pack, "escape/escape.bin", 1024); }, "escapes",
                "filesystem link cannot escape pack containment");
    return {{"symlink_containment", link_error ? "not exercised: host cannot create directory symlink" : "passed"},
            {"symlink_creation_error", link_error.message()}};
}

void lua_tests() {
    const auto chunk = prepare_lua("local n=0; return function() n=n+1; return n end", "foundation:counter");
    require(chunk && chunk.bytecode_size() > 0 && !chunk.source_fingerprint().empty(), "text produces a prepared chunk");
    const auto same = prepare_lua("local n=0; return function() n=n+1; return n end", "another:origin");
    const auto different = prepare_lua("return function() return 7 end", "foundation:counter");
    require(chunk.source_fingerprint() == same.source_fingerprint() &&
                chunk.source_fingerprint() != different.source_fingerprint(),
            "prepared source identity follows script bytes and VM/API version");
    PreparedLuaVm vm;
    auto *state = vm.state();
    vm.push_chunk(chunk);
    require(lua_gettop(state) == 1 && lua_isfunction(state, -1), "push leaves one executable chunk without executing it");
    vm.call(0, 1);
    require(lua_isfunction(state, -1), "chunk executes to its retained callable");
    for (int value = 1; value <= 3; ++value) {
        lua_pushvalue(state, -1);
        vm.call(0, 1);
        require(lua_tointeger(state, -1) == value, "retained callable keeps context-local upvalues");
        lua_pop(state, 1);
    }
    lua_settop(state, 0);
    rejects([&] { vm.push_chunk({}); }, "unprepared", "unprepared chunks rejected");
    rejects([&] { prepare_lua("return function(", "foundation:syntax"); }, "foundation:syntax",
            "syntax failures carry source context");
    rejects([&] { prepare_lua(std::string(65537, ' '), "foundation:large"); }, "budget", "source bound enforced");
    rejects([&] { prepare_lua(std::string("\x1bLua", 4), "foundation:binary"); }, "foundation:binary",
            "pack-supplied bytecode is rejected in text mode");
    vm.push_chunk(prepare_lua("return os==nil and io==nil and package==nil and debug==nil and coroutine==nil "
                             "and load==nil and pcall==nil and xpcall==nil and string.dump==nil "
                             "and string.match==nil and math.random==nil", "foundation:sandbox"));
    vm.call(0, 1);
    require(lua_toboolean(state, -1), "restricted libraries remain restricted");
    lua_settop(state, 0);
    lua_pushinteger(state, 41);
    vm.push_chunk(prepare_lua("while true do end", "foundation:runaway"));
    rejects([&] { vm.call(0, 0); }, "foundation:runaway", "execution budget carries source context");
    require(lua_gettop(state) == 1 && lua_tointeger(state, -1) == 41, "protected failure preserves the caller stack prefix");
    lua_pop(state, 1);
    vm.push_chunk(prepare_lua("return string.rep('x',4000000)", "foundation:allocation"));
    rejects([&] { vm.call(0, 1); }, "foundation:allocation", "allocation failure is protected");
    require(lua_gettop(state) == 0 && vm.memory_bytes() <= 2 * 1024 * 1024, "allocator stays inside its tracked bound");
    vm.push_chunk(different);
    vm.call(0, 1);
    vm.call(0, 1);
    require(lua_tointeger(state, -1) == 7, "VM can recover after a rejected invocation");
}

void catalog_tests(const fs::path &repository, const fs::path &fixture) {
    const auto profiles = combat_ai::load_profiles(repository / "assets/core/combat_ai.lua");
    for (const auto &profile : profiles)
        require(!profile.base.empty() && profile.count && profile.intents[0] == combat_ai::Intent::Route,
                "shared prepared VM preserves combat policy setup and native route ordering");
    write(fixture / "incomplete-setup.lua", "return function() end");
    rejects([&] { combat_ai::load_profiles(fixture / "incomplete-setup.lua"); }, "Expected seven combat profiles",
            "combat setup still requires a complete profile set");
    const auto user = fixture / "user", pack = user / "mods/foundation";
    const auto manifest = R"({"schema":1,"api":1,"id":"foundation","dependencies":["core"],"replace":false,"files":["defs.json"]})";
    const auto defs = R"({"schema":1,"behaviors":[{"id":"foundation:policy","file":"policy.lua"}],"scenarios":[{"id":"foundation:duel","factions":["core:iron","core:ashen"],"relations":[[1,-1],[-1,1]],"deployment_script":"deploy.lua"}]})";
    write(user / "enabled-mods.json", R"({"schema":1,"enabled":["foundation"]})");
    write(pack / "pack.json", manifest);
    write(pack / "defs.json", defs);
    write(pack / "policy.lua", "return function() native.advance() end");
    write(pack / "deploy.lua", "return function(f) return {[f[1]]=2,[f[2]]=3} end");
    const auto original = load_catalog(repository / "assets", user, {}, "foundation:duel");
    const auto first_fingerprint = original.fingerprint;
    require(original.pack_sources.size() == 2 && original.pack_sources[0].id == "core" &&
                original.pack_sources[1].id == "foundation" && !original.pack_sources[1].replace,
            "ordinary schema-v1 pack without modules keeps ordered source identities");
    require(original.scenario.deployment[0] == 2 && original.scenario.deployment[1] == 3,
            "prepared deployment preserves initial populations");
    require(static_cast<bool>(original.behaviors.at("foundation:policy").prepared), "catalog retains prepared policy");
    const PolicyContext context{11, 100, 100, false, {}};
    LuaPolicy first(original.behaviors.at("foundation:policy"));
    require(first.plan(context).intent == PolicyIntent::Advance, "legacy policy uses the prepared VM");
    write(pack / "policy.lua", "return function() native.flank() end");
    const auto edited = load_catalog(repository / "assets", user, {}, "foundation:duel");
    require(edited.fingerprint != first_fingerprint, "changed policy text changes catalog fingerprint");
    LuaPolicy frozen(original.behaviors.at("foundation:policy"));
    LuaPolicy second(edited.behaviors.at("foundation:policy"));
    require(frozen.plan(context).intent == PolicyIntent::Advance && second.plan(context).intent == PolicyIntent::Flank,
            "published catalogs execute immutable prepared bytes without reopening their file");
    write(pack / "deploy.lua", "return function(f) return {[f[1]]=4,[f[2]]=3} end");
    const auto deployment = load_catalog(repository / "assets", user, {}, "foundation:duel");
    require(deployment.fingerprint != edited.fingerprint && deployment.scenario.deployment[0] == 4,
            "changed setup text changes fingerprint and prepared deployment");
    write(pack / "policy.lua", "while true do end");
    rejects([&] { load_catalog(repository / "assets", user); }, "policy.lua", "bad script rejects complete candidate");
    require(original.fingerprint == first_fingerprint && first.plan(context).intent == PolicyIntent::Advance,
            "failed replacement cannot mutate an existing catalog or callable");
    write(pack / "policy.lua", "return function() native.advance() end");
    write(pack / "defs.json", R"({"schema":1,"behaviors":[{"id":"foundation:policy","file":"policy.lua"},{"id":"foundation:policy","file":"policy.lua"}]})");
    rejects([&] { load_catalog(repository / "assets", user); }, "Duplicate definition", "duplicate definitions rejected");
    write(pack / "defs.json", R"({"schema":1,"behaviors":[{"id":"foundation:policy","file":"missing.lua"}]})");
    rejects([&] { load_catalog(repository / "assets", user); }, "missing.lua", "missing declared script rejected");
    write(pack / "defs.json", R"({"schema":1,"behaviors":[{"id":"foundation:policy","file":"policy.lua","unknown":1}]})");
    rejects([&] { load_catalog(repository / "assets", user); }, "Unknown field", "invalid definition rejected");
    write(pack / "defs.json", defs);
    const auto replacement = user / "mods/replacement";
    write(replacement / "pack.json", R"({"schema":1,"api":1,"id":"replacement","dependencies":["core","foundation"],"replace":true,"files":["defs.json"]})");
    write(replacement / "defs.json", R"({"schema":1,"behaviors":[{"id":"foundation:policy","file":"policy.lua"}]})");
    write(replacement / "policy.lua", "return function() native.cancel() end");
    write(user / "enabled-mods.json", R"({"schema":1,"enabled":["foundation","replacement"]})");
    const auto replaced = load_catalog(repository / "assets", user);
    LuaPolicy replacement_policy(replaced.behaviors.at("foundation:policy"));
    require(replaced.pack_sources.back().replace && replacement_policy.plan(context).intent == PolicyIntent::Hold,
            "later permitted packs replace complete prepared definitions");
    write(replacement / "pack.json", R"({"schema":1,"api":1,"id":"replacement","dependencies":["core","foundation"],"replace":false,"files":["defs.json"]})");
    rejects([&] { load_catalog(repository / "assets", user); }, "Duplicate definition", "replacement requires permission");
}
} // namespace

int main(int argc, char **argv) {
    Json receipt{{"state", "failed"}};
    fs::path repository, evidence, fixture;
    try {
        if (argc != 2)
            throw std::runtime_error("Expected repository root");
        repository = fs::weakly_canonical(fs::absolute(argv[1]));
        evidence = repository / "out/content-migration-20261118/foundation";
        const auto token = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        fixture = evidence / "fixtures" / token;
        fs::create_directories(fixture);
        receipt["input_checks"] = input_tests(fixture);
        lua_tests();
        catalog_tests(repository, fixture);
        receipt["state"] = "passed";
        receipt["assertions"] = assertions;
        const auto holding = repository / "out/manual-delete/content-migration-20261118-foundation" / token;
        if (!inside(fixture, repository) || !inside(holding, repository))
            throw std::runtime_error("Fixture holding paths must stay under repository");
        fs::create_directories(holding.parent_path());
        fs::rename(fixture, holding);
        receipt["holding_folder"] = holding.generic_string();
        write(evidence / "native-acceptance.json", receipt.dump(2));
        std::cout << "content_foundation: " << assertions << " assertions passed\n";
        return 0;
    } catch (const std::exception &error) {
        receipt["state"] = "failed";
        receipt["error"] = error.what();
        receipt["assertions"] = assertions;
        receipt["fixture"] = fixture.generic_string();
        if (!evidence.empty())
            write(evidence / "native-acceptance.json", receipt.dump(2));
        std::cerr << error.what() << '\n';
        return 1;
    }
}
