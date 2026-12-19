#include "fixture_host.hpp"
#include "policy.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace workshop;
unsigned checks = 0;
void check(bool condition, const char *message) { ++checks; if (!condition) throw std::runtime_error(message); }
template<class Function> void rejects(Function &&function, const char *message) {
    bool rejected = false; try { function(); } catch (const std::exception &) { rejected = true; } check(rejected, message);
}
void write(const std::filesystem::path &path, std::string_view value) { std::ofstream stream(path, std::ios::binary); stream << value; }
Json request(std::string type) { return {{"type", std::move(type)}, {"epoch", 7}, {"revision", 1}}; }
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 3) throw std::runtime_error("Test needs source and task-owned fixture roots");
        const std::filesystem::path source = argv[1];
        const auto run = std::filesystem::absolute(argv[2]) / std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        std::filesystem::create_directories(run);
        const auto field = Package::load(source / "packages/field"), replacement = Package::load(source / "packages/replacement");
        const auto snapshot = Json::parse(bounded_read(source / "fixtures", "battle.json", 131072));
        check(field.documents.size() == 22, "Field screen inventory is incomplete");
        check(replacement.documents.size() == 2, "Replacement package inventory is incomplete");
        check(!replacement.documents.contains("title"), "Replacement should not require a native title identity");
        Policy presenter(field.script);
        for (const auto &[id, markup] : field.documents) {
            (void)markup;
            auto plan = presenter.present(snapshot, {{"type", "preview"}, {"document", id}}, field.manifest);
            field.validate_plan(plan); check(plan.at("document") == id, "External screen selection failed");
        }
        Policy other(replacement.script);
        auto alternate = other.present(snapshot, {{"type", "mount"}}, replacement.manifest);
        replacement.validate_plan(alternate); check(alternate.at("document") == "desk", "Replacement entry failed");
        alternate = other.present(snapshot, {{"action", "telemetry"}}, replacement.manifest);
        check(alternate.at("document") == "telemetry", "Replacement navigation failed");
        check(escape_rml("<button x=\"'&\">") == "&lt;button x=&quot;&#39;&amp;&quot;&gt;", "RML escaping failed");
        const auto injected = field.expand("line", Json::array({Json{{"sender", "<script>"}, {"text", "<button id=\"owned\">Injected</button>"}}}));
        check(injected.find("<script>") == std::string::npos && injected.find("<button") == std::string::npos, "Repeated data became executable markup");
        rejects([&] { bounded_read(source, "../README.md", 100); }, "Traversal was accepted");
        rejects([&] { bounded_read(source, "C:/Windows/win.ini", 100); }, "Absolute file read was accepted");
        rejects([&] { bounded_read(source, "fixtures/battle.json", 8); }, "Oversized resource was accepted");
        rejects([&] { bounded_read(source, "fixtures\\battle.json", 131072); }, "Backslash traversal surface was accepted");
        rejects([&] { Policy bad("return {broken=true}"); }, "Noncallable presenter was accepted");
        rejects([&] { Policy bad("return function("); }, "Invalid Lua source was accepted");
        rejects([&] { Policy bad(std::string(65537, ' ')); }, "Oversized Lua source was accepted");
        Policy limited("return function(v,e,m) if e.spin then while true do end end return {document='desk',patches={},requests={}} end");
        rejects([&] { limited.present(snapshot, {{"spin", true}}, replacement.manifest); }, "Lua loop escaped its budget");
        replacement.validate_plan(limited.present(snapshot, Json::object(), replacement.manifest)); ++checks;
        Policy memory("return function() return string.rep('x',3000000) end");
        rejects([&] { memory.present(snapshot, Json::object(), replacement.manifest); }, "Lua allocation escaped its budget");
        Policy isolated("return function(v,e,m) assert(os==nil and io==nil and package==nil and debug==nil and load==nil and pcall==nil and coroutine==nil); v.epoch=999; return {document='desk',patches={},requests={}} end");
        isolated.present(snapshot, Json::object(), replacement.manifest);
        check(snapshot.at("epoch") == 7, "Lua modified authoritative observations");
        auto malformed = alternate; malformed["document"] = "compiled-magic-page";
        rejects([&] { replacement.validate_plan(malformed); }, "Unknown document was accepted");
        auto duplicate = alternate; duplicate["patches"].push_back(duplicate.at("patches")[0]);
        rejects([&] { replacement.validate_plan(duplicate); }, "Duplicate patch writers were accepted");
        auto wrong_type = alternate; wrong_type["patches"].push_back({{"op", "visible"}, {"id", "response"}, {"value", "yes"}});
        rejects([&] { replacement.validate_plan(wrong_type); }, "Malformed boolean patch was accepted");
        auto image = alternate;
        image["patches"].push_back({{"op","image"},{"id","art"},{"value","interface-vector:123"}});
        replacement.validate_plan(image);++checks;
        image["patches"].back()["value"]="https://example.invalid/art.png";
        rejects([&] { replacement.validate_plan(image); }, "External image URL was accepted");
        image["patches"].back()["value"]="C:/private/file.svg";
        rejects([&] { replacement.validate_plan(image); }, "Arbitrary filesystem image was accepted");
        auto deep = Json::array(); Json *cursor = &deep;
        for (unsigned i = 0; i < 14; ++i) { cursor->push_back(Json::array()); cursor = &(*cursor)[0]; }
        rejects([&] { validate_json(deep); }, "Deep message escaped its budget");
        auto nonfinite = Json(std::numeric_limits<double>::infinity());
        rejects([&] { validate_json(nonfinite); }, "Nonfinite value was accepted");

        FixtureHost host(snapshot);
        auto valid = request("settings.apply"); valid["values"] = {{"master", .8}};
        check(host.dispatch(Json::array({valid})).at("accepted"), "Valid setting was rejected");
        check(host.snapshot().at("settings").at("master") == .8, "Setting did not commit");
        check(!host.dispatch(Json::array({valid})).at("accepted"), "Stale revision was accepted");
        FixtureHost atomic(snapshot);
        auto bad = request("actor.possess"); bad["actor"] = "expired-identity";
        check(!atomic.dispatch(Json::array({valid, bad})).at("accepted"), "Invalid batch was accepted");
        check(atomic.snapshot() == snapshot, "Rejected batch partially committed");
        auto wrong_epoch = valid; wrong_epoch["epoch"] = 8;
        check(!atomic.dispatch(Json::array({wrong_epoch})).at("accepted"), "Stale epoch was accepted");
        auto out_of_range = valid; out_of_range["values"] = {{"master", 8}};
        check(!atomic.dispatch(Json::array({out_of_range})).at("accepted"), "Out-of-range setting was accepted");
        auto unavailable = snapshot; unavailable["capabilities"] = Json::array(); FixtureHost restricted(unavailable);
        check(!restricted.dispatch(Json::array({valid})).at("accepted"), "Unavailable capability was accepted");
        auto binding = request("controls.bind"); binding["action"] = "forward"; binding["key"] = "S";
        FixtureHost binding_host(snapshot); check(binding_host.dispatch(Json::array({binding})).at("accepted"), "Binding was rejected");
        check(binding_host.snapshot().at("bindings")[0].at("key") == "S" && binding_host.snapshot().at("bindings")[1].at("key") == "W", "Binding conflict did not swap");
        auto reserved = request("controls.bind"); reserved["action"] = "forward"; reserved["key"] = "F10";
        check(!atomic.dispatch(Json::array({reserved})).at("accepted"), "Reserved key was accepted");
        auto arbitrary = snapshot;
        arbitrary["sessions"][0]["id"] = "user:totally-different"; arbitrary["sessions"][0]["label"] = "A new external battlefield";
        Policy dynamic(field.script);
        const auto dynamic_plan = dynamic.present(arbitrary, {{"type", "preview"}, {"document", "battlefields"}}, field.manifest);
        check(dynamic_plan.dump().find("A new external battlefield") != std::string::npos, "New session identity required compiled UI");
        auto settings_plan = dynamic.present(arbitrary, {{"type", "preview"}, {"document", "audio"}}, field.manifest); field.validate_plan(settings_plan);
        dynamic.present(arbitrary, {{"action", "setting-number"}, {"field", "master"}, {"value", "0.85"}}, field.manifest);
        settings_plan = dynamic.present(arbitrary, {{"action", "settings-apply"}}, field.manifest);
        check(settings_plan.at("requests")[0].at("values").at("master") == .85, "External settings draft did not request a patch");
        check(arbitrary.at("settings").at("master") == .45, "Draft changed observed settings before admission");
        Policy covered(field.script);
        covered.present(snapshot, {{"type", "preview"}, {"document", "audio"}}, field.manifest);
        covered.present(snapshot, {{"action", "setting-number"}, {"field", "master"}, {"value", "0.77"}}, field.manifest);
        covered.present(snapshot, {{"type", "shortcut"}, {"key", "F10"}}, field.manifest);
        covered.present(snapshot, {{"type", "result"}, {"accepted", true}, {"request_type", "feedback.save"}, {"message", "Recorded"}}, field.manifest);
        const auto uncovered = covered.present(snapshot, {{"type", "back"}}, field.manifest);
        check(uncovered.at("document") == "audio", "Covered settings did not restore their page");
        const auto retained = covered.present(snapshot, {{"action", "settings-apply"}}, field.manifest);
        check(retained.at("requests")[0].at("values").at("master") == .77, "Feedback result discarded a covered settings draft");
        Policy confirm(field.script);
        confirm.present(snapshot, {{"type", "preview"}, {"document", "pause"}}, field.manifest);
        const auto confirmation = confirm.present(snapshot, {{"action", "leave"}}, field.manifest);
        check(confirmation.at("document") == "confirmation" && confirmation.at("focus") == "cancel-leave", "Destructive confirmation did not default to Cancel");
        check(confirmation.at("requests").empty(), "Opening confirmation issued an outcome");

        // A real directory replacement at the same path; the field files are
        // moved aside as a retained disposable fixture, never deleted.
        const auto slot = run / "active-package";
        std::filesystem::copy(source / "packages/field", slot, std::filesystem::copy_options::recursive);
        check(Package::load(slot).documents.contains("title"), "Initial package copy failed");
        std::filesystem::rename(slot, run / "superseded-field-package");
        std::filesystem::copy(source / "packages/replacement", slot, std::filesystem::copy_options::recursive);
        auto swapped = Package::load(slot); Policy replaced(swapped.script);
        auto plan = replaced.present(snapshot, {{"type", "mount"}}, swapped.manifest); swapped.validate_plan(plan);
        check(plan.at("document") == "desk" && !swapped.documents.contains("title"), "Directory replacement retained old file assumptions");
        write(run / "result.json", Json({{"success", true}, {"checks", checks}, {"directory_replacement", true}, {"fixture", run.string()}}).dump(2));
        std::cout << "PASS: " << checks << " interface contract checks; package replacement, Lua budgets, immutable observations, atomic requests\n";
        return 0;
    } catch (const std::exception &error) { std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n'; return 1; }
}
