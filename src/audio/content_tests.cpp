#include "audio/audio.hpp"
#include "audio/scene.hpp"
#include "content/audio_content.hpp"
#include "content/pack_inputs.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace curved;
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition) throw std::runtime_error(message);
}
void write(const fs::path &file, const Json &value) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary); out << value.dump(2) << '\n';
    if (!out) throw std::runtime_error("Cannot write audio acceptance fixture");
}
Json read(const fs::path &file) {
    std::ifstream stream(file); return Json::parse(stream);
}
template<class Work>
void rejects(Work work, const char *message) {
    bool rejected = false;
    try { work(); } catch (const std::exception &) { rejected = true; }
    require(rejected, message);
}
template<class Work>
void rejects_with(Work work, std::string_view expected, const char *message) {
    std::string failure;
    try { work(); } catch (const std::exception &error) { failure = error.what(); }
    require(!failure.empty() && failure.find(expected) != failure.npos, message);
}
Json track(std::string id, int pitch) {
    return {{"id", std::move(id)}, {"title", "Independent pack score"}, {"bpm", 120}, {"steps_per_beat", 4},
            {"loop_steps", 16}, {"gain", .3}, {"instruments", {{"bell", {{"wave", "bell"}, {"attack", .01}, {"release", .1}}}}},
            {"notes", {{0, "bell", pitch, 7, .7, -.3}, {8, "bell", pitch + 7, 7, .6, .3}}}};
}
void fixtures(const fs::path &user, std::string_view map) {
    const auto pack = user / "mods/soundtest";
    write(user / "enabled-mods.json", {{"schema", 1}, {"enabled", {"soundtest"}}});
    write(pack / "pack.json", {{"schema", 1}, {"api", 1}, {"id", "soundtest"}, {"dependencies", {"core"}},
                                {"replace", true}, {"files", Json::array()}});
    write(pack / "modules/audio.json", {{"schema", 1}, {"definitions", {"audio/routing.json"}},
        {"banks", {{{"patches", "audio/patches.json"}, {"cues", "audio/cues.json"}}}}, {"scores", {"audio/music.json"}}});
    write(pack / "audio/patches.json", {{"schema", 1}, {"patches", {{"soundtest-tone", {
        {{"kind", "tone"}, {"seconds", .12}, {"hz", {420, 270}}, {"gain", .6}, {"attack", .002}, {"release", .03},
         {"partials", {{1, 1}, {2.5, .25}}}}}}}}});
    Json cues = Json::array();
    unsigned ordinal = 0;
    for (const auto id : {"cast", "impact", "announcement", "prop"})
        cues.push_back({{"n", ++ordinal}, {"id", std::string("soundtest:") + id}, {"seconds", .4}, {"peak", .3},
                        {"placement", "point"}, {"loop", std::string_view(id) == "prop"},
                        {"layers", {{{"patch", "soundtest-tone"}}}}});
    write(pack / "audio/cues.json", {{"schema", 1}, {"groups", {{{"title", "Independent audio"}, {"cues", cues}}}}});
    write(pack / "audio/music.json", {{"schema", 1}, {"tracks", {track("soundtest:score-a", 60), track("soundtest:score-b", 64)}},
        {"playlists", {{"soundtest:playlist", {"soundtest:score-a", "soundtest:score-b"}}}}});
    write(pack / "audio/routing.json", {{"schema", 1},
        {"abilities", {{{"id", "core:renew"}, {"cast", "soundtest:cast"}, {"impact", "soundtest:impact"}}}},
        {"materials", {{"road", "soundtest:impact"}}},
        {"bindings", {{{"id", "soundtest:notice:0"}, {"cue", "soundtest:announcement"}, {"gain", .7},
                        {"audience", "listener"}, {"phase", "battle"}}}},
        {"props", {{{"id", "soundtest:tree-emitter"}, {"visual", "core:tree_pine"}, {"cue", "soundtest:prop"},
                     {"offset", {0, 1, 0}}, {"gain", .4}, {"range", 18}, {"priority", 9}}}},
        {"music_routes", {{{"map", map}, {"phase", "battle"}, {"playlist", "soundtest:playlist"}}}}});
}
void replacement_ownership(const Catalog &base, const fs::path &assets, const fs::path &user) {
    const auto pack = user / "mods/audiooverlay";
    Json manifest{{"schema", 1}, {"api", 1}, {"id", "audiooverlay"}, {"dependencies", {"core"}},
                  {"replace", false}, {"files", Json::array()}};
    write(user / "enabled-mods.json", {{"schema", 1}, {"enabled", {"audiooverlay"}}});
    write(pack / "pack.json", manifest);
    const Json module{{"schema", 1}, {"banks", {{{"patches", "audio/patches.json"}, {"cues", "audio/cues.json"}}}}};
    write(pack / "modules/audio.json", module);
    write(pack / "audio/patches.json", {{"schema", 1}, {"patches", {{"overlay-tone", {
        {{"kind", "tone"}, {"seconds", .12}, {"hz", 330}, {"gain", .6}, {"partials", {{1, 1}}}}}}}}});
    const auto layered = [&](const std::string &id) {
        write(pack / "audio/cues.json", {{"schema", 1}, {"groups", {{{"cues", {
            {{"n", 1}, {"id", id}, {"seconds", .3}, {"placement", "point"}, {"layers", {{{"patch", "overlay-tone"}}}}}
        }}}}}});
    };
    const auto legacy = [&](const std::string &id) {
        write(pack / "definitions.json", {{"schema", 1}, {"sounds", {
            {{"id", id}, {"duration", .12}, {"frequency", 330}, {"end_frequency", 270},
             {"noise", .2}, {"tone", .5}, {"gain", .4}, {"priority", 3}}
        }}});
    };
    std::string legacy_only;
    for (const auto &[id, recipe] : base.sounds) {
        (void)recipe;
        if (!base.audio_content->bank.cues.contains(id)) { legacy_only = id; break; }
    }
    require(!legacy_only.empty(), "replacement fixture selects an existing legacy-only stock cue");
    layered(legacy_only);
    rejects_with([&] { (void)load_catalog(assets, user); },
                 "Layered replacement of legacy cue requires pack replace:true: " + legacy_only,
                 "an unpermitted later pack cannot replace a prior legacy-only cue with layered audio");
    manifest["replace"] = true; write(pack / "pack.json", manifest);
    const auto permitted = load_catalog(assets, user);
    require(permitted.audio_content->bank.cues.at(legacy_only).source_pack == "audiooverlay" &&
            permitted.audio_content->layered_overrides.contains(legacy_only),
            "explicit later-pack permission selects its layered replacement");

    // A later pack's two own formats are legitimate even with replace:false;
    // owning an ID is determined by provenance, never by a core-only bypass.
    const std::string local = "audiooverlay:local";
    manifest["replace"] = false; manifest["files"] = {"definitions.json"}; write(pack / "pack.json", manifest);
    layered(local); legacy(local);
    const auto same_pack = load_catalog(assets, user);
    require(same_pack.sounds.at(local).source_pack == "audiooverlay" &&
            same_pack.audio_content->bank.cues.at(local).source_pack == "audiooverlay" &&
            !same_pack.audio_content->layered_overrides.contains(local),
            "an independent pack can provide its own legacy/layered pair without replacement permission");

    // Check the reverse format ordering too. Catalog's legacy parser sees no
    // earlier legacy ID for this independent layered-only cue, so audio must enforce
    // the cross-format boundary itself.
    const std::string layered_only = "audiofirst:only";
    const auto first_pack = user / "mods/audiofirst";
    write(first_pack / "pack.json", {{"schema", 1}, {"api", 1}, {"id", "audiofirst"}, {"dependencies", {"core"}},
                                     {"replace", false}, {"files", Json::array()}});
    write(first_pack / "modules/audio.json", module);
    write(first_pack / "audio/patches.json", read(pack / "audio/patches.json"));
    layered(layered_only);
    write(first_pack / "audio/cues.json", read(pack / "audio/cues.json"));
    write(user / "enabled-mods.json", {{"schema", 1}, {"enabled", {"audiofirst", "audiooverlay"}}});
    write(pack / "modules/audio.json", {{"schema", 1}}); legacy(layered_only);
    rejects_with([&] { (void)load_catalog(assets, user); },
                 "Legacy replacement of layered cue requires pack replace:true: " + layered_only,
                 "an unpermitted later legacy definition cannot bypass an earlier layered owner");
    manifest["replace"] = true; write(pack / "pack.json", manifest);
    const auto reverse = load_catalog(assets, user);
    require(reverse.audio_content->legacy_overrides.contains(layered_only) &&
            !reverse.audio_content->bank.cues.contains(layered_only) && reverse.sounds.at(layered_only).source_pack == "audiooverlay",
            "explicit later legacy replacement wins over the older layered waveform cache");
}
void score_semantics(const Catalog &catalog) {
    const auto shared = std::shared_ptr<const MusicLibrary>(catalog.audio_content, &catalog.audio_content->score);
    MusicPlayer score(shared), split(shared);
    score.select("soundtest:playlist"); split.select("soundtest:playlist");
    require(score.stats().tracks == 2 && score.stats().period_frames == 2 * audio_rate, "pack keeps ordinary score duration and order");
    std::vector<float> whole(2 * audio_rate), pieces(whole.size());
    score.mix(whole, .5f);
    split.mix(std::span(pieces).first(3180), .5f); split.mix(std::span(pieces).subspan(3180), .5f);
    require(whole == pieces && score.stats().track == "soundtest:score-a" && score.stats().position_frames == audio_rate,
            "pack music uses the unchanged sample clock and does not skip a score early");
    std::ranges::fill(whole, 0); score.mix(whole, .5f);
    require(score.stats().track == "soundtest:score-b" && score.stats().position_frames == 0, "pack playlist advances at the full written period");
    require(std::ranges::any_of(pieces, [](float x) { return std::abs(x) > .001f; }), "pack score produces bounded nonzero samples");
    split.select("soundtest:unscored"); std::ranges::fill(pieces, 0); split.mix(pieces, .5f);
    require(split.stats().track.empty() && std::ranges::all_of(std::span(pieces).last(audio_rate), [](float x) { return x == 0; }),
            "unscored scenes retain the ordinary fade-to-silence behavior");
}
void weapon_envelopes(const AudioBank &bank, const fs::path &output) {
    // Ten-millisecond power windows distinguish a swing that builds toward
    // crossing from the much shorter onset of a committed contact.
    Json levels = Json::object();
    constexpr std::size_t window = audio_rate / 100;
    for (const auto *id : {"sword-forehand", "sword-backhand", "hammer-swing", "infiltrator-swing",
                           "sword-hit-body", "sword-hit-leather", "sword-hit-mail", "sword-glances-plate",
                           "hammer-impact", "shield-block-blade", "shield-block-rim", "bowstring-tail",
                           "arrow-hit-plate", "arrow-hit-shield", "arcane-release", "radiance-launch"}) {
        const auto &clip = bank.at(id);
        require(!clip.loop && clip.samples.size() >= 10 * window, "weapon one-shot covers the transient window");
        double peak = 0., energy = 0., attack = 0., strongest = 0., power = 0.;
        std::size_t loudest_ms = 0;
        for (std::size_t i = 0; i < clip.samples.size(); ++i) {
            const double value = clip.samples[i];
            peak = std::max(peak, std::abs(value));
            energy += value * value;
            if (i < 3 * window)
                attack += value * value;
            power += value * value;
            if ((i + 1) % window == 0) {
                if (power > strongest) {
                    strongest = power;
                    loudest_ms = 10 * (i / window);
                }
                power = 0.;
            }
        }
        require(std::isfinite(energy) && peak > .1 && peak < .95 && energy > .1,
                "synthesized weapon samples have finite energy and headroom");
        levels[id] = {{"peak", peak}, {"rms", std::sqrt(energy / clip.samples.size())},
                      {"first_30ms_energy_share", attack / energy}, {"strongest_10ms_start", loudest_ms}};
    }
    write(output / "weapon-envelopes.json", levels);
    for (const auto *id : {"sword-forehand", "sword-backhand"}) {
        const auto start = levels.at(id).at("strongest_10ms_start").get<int>();
        require(start >= 30 && start <= 100, "sword air pressure builds between windup and crossing");
    }
    for (const auto *id : {"sword-hit-body", "sword-hit-mail", "shield-block-blade", "hammer-impact",
                           "arrow-hit-plate", "bowstring-tail"})
        require(levels.at(id).at("first_30ms_energy_share").get<double>() > .2,
                "contact or string release has an immediate audible transient");
}
void native_session(const Catalog &catalog, const fs::path &assets, const fs::path &output) {
    auto map = catalog.maps.front(); map.relief = 0; map.rolling_hills = false; map.rivers = 0;
    const Terrain terrain(map, 8147, 48, 41);
    const auto &space = terrain.space();
    const auto at = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    const std::array props{PropPlacement{"core:tree_pine", "Audio emitter tree", at(-6, 0)}};
    auto world = std::make_unique<World>(catalog, terrain, false, 160, std::span<const PropPlacement>(props), false);
    world->ai = false; world->reinforce_rate = 0;
    const auto caster = world->spawn("core:cleric", 0, at(3, 0));
    const auto patient = world->spawn("core:swordsman", 0, at(3, 3));
    const auto bot = world->spawn("core:cleric", 0, at(-3, 3));
    require(caster && patient && bot && world->teleport(caster, at(3, 0)) && world->teleport(patient, at(3, 3)) &&
            world->teleport(bot, at(-3, 3)) && world->damage_actor(patient, 65) && world->possess(caster),
            "audio fixture uses supported ordinary actors and player possession");
    const auto eye = space.offset(at(0, 0), 0, 1.55, 0);
    const auto axes = space.frame(eye);
    Camera listener{eye, axes.east, axes.up, axes.north}; listener.space = space;
    MotionHistory motion;
    AudioScene scene; scene.reset(*world);
    const auto shared_bank = std::make_shared<const AudioBank>(load_audio_bank(assets));
    weapon_envelopes(*shared_bank, output);
    const auto additions = synthesize_audio_bank(catalog.audio_content->bank, shared_bank.get());
    require(additions.size() == 4 && !additions.contains("ability-renew-cast"),
            "selected pack reuses unchanged cached core waveforms and synthesizes only new definitions");
    Audio audio(catalog, assets, shared_bank); audio.capture(true);
    require(audio.stats().driver == "dummy" && audio.stats().device, "acceptance opens only the silent dummy device");
    const auto foot = world->inspect(caster)->position;
    const auto cast_eye = space.offset(foot, 0, 1.55, 0);
    const auto ray = space.log(cast_eye, space.offset(world->inspect(patient)->position, 0, 1.18, 0));
    const auto aim_axes = space.frame(cast_eye);
    const double aim_x = space.dot(ray, aim_axes.east), aim_z = space.dot(ray, aim_axes.north);
    PlayerIntent intent;
    intent.target = patient;
    intent.facing = true;
    intent.facing_yaw = space.transport_yaw(cast_eye, foot, std::atan2(aim_x, aim_z));
    intent.facing_pitch = std::atan2(space.dot(ray, aim_axes.up), std::hypot(aim_x, aim_z));
    world->player_intent(intent);
    require(world->queue_player_ability(caster, AbilitySlot::RightBumper), "player ability reaches the normal queued slot command");
    motion.begin_step(*world);
    world->step();
    motion.end_step(*world);
    require(std::ranges::any_of(world->sounds(), [](const auto &event) { return event.cue == "soundtest:cast"; }),
            "committed player cast uses the selected pack cue through the real producer");
    scene.step(audio, *world, motion, listener);
    audio.events(world->events()); audio.sounds(world->sounds()); world->clear_sounds();
    audio.emit_mode("soundtest", 0);
    audio.pump(*world, listener, scene.sources(audio, *world, motion, listener, 1, false), audio_rate / 2);
    require(audio.stats().music.track == "soundtest:score-a" && audio.stats().music.playlist == "soundtest:playlist",
            "normal session music path selects a new pack score on the bound phase event");
    world->release();
    require(world->use_ability(bot, AbilitySlot::RightBumper, patient), "unpossessed actor uses the same validated slot operation");
    require(std::ranges::any_of(world->sounds(), [](const auto &event) { return event.cue == "soundtest:cast"; }),
            "committed bot cast uses the same pack binding");
    audio.events(world->events()); audio.sounds(world->sounds()); world->clear_sounds();
    audio.pump(*world, listener, scene.sources(audio, *world, motion, listener, 1, false), audio_rate / 2);
    fs::create_directories(output); audio.write_capture(output);
    const auto capture = read(output / "audio-emitters.json");
    bool spatial = false, centered = false, prop = false;
    const auto expected_prop = space.offset(props[0].position, 0, 1, 0);
    for (const auto &row : capture.at("records")) {
        const auto cue = row.at("cue").get<std::string>();
        const auto gains = row.at("gain").get<std::array<double, 2>>();
        if (cue == "soundtest:cast" && row.at("distance").get<double>() > 1 && !row.at("centered").get<bool>() &&
            std::abs(gains[0] - gains[1]) > .01) spatial = true;
        if (cue == "soundtest:announcement" && row.at("centered").get<bool>() && row.at("distance") == 0 &&
            std::abs(gains[0] - gains[1]) < 1e-12) centered = true;
        const auto point = row.at("point").get<std::array<double, 4>>();
        if (cue == "soundtest:prop" && row.at("source").get<std::uint64_t>() != 0 && row.at("distance").get<double>() > 1 &&
            gains[0] > gains[1] && std::abs(point[0] - expected_prop.t) < 1e-10 &&
            std::abs(point[1] - expected_prop.x) < 1e-10 && std::abs(point[2] - expected_prop.y) < 1e-10 &&
            std::abs(point[3] - expected_prop.z) < 1e-10) prop = true;
    }
    require(spatial && centered && prop, "silent mixer trace proves native positional cast, centered announcement, and pack prop attachment");
    require(fs::file_size(output / "mixed-audio.wav") == 44 + 4 * audio_rate, "one second of bounded native stereo evidence is retained");
    // Separate proof of repeat variation in actual accepted voices. Keep
    // the original one-second spatial acceptance capture intact.
    const auto variation = output / "variation";
    fs::create_directories(variation);
    for (int repeat = 0; repeat < 2; ++repeat) {
        audio.clear_world();
        for (int take = 0; take < 3; ++take) {
            audio.emit({"sword-forehand", eye});
            audio.pump(*world, listener, {}, audio_rate / 10);
        }
    }
    audio.write_capture(variation);
    const auto replay = read(variation / "audio-emitters.json");
    std::vector<double> rates;
    for (const auto &row : replay.at("records"))
        if (row.at("cue") == "sword-forehand")
            rates.push_back(row.at("rate").get<double>());
    require(rates.size() == 6 && rates[0] == 1. && rates[1] < 1. && rates[2] > 1. &&
                std::ranges::all_of(rates, [](double r) { return std::abs(r - 1.) <= .03; }) &&
                std::equal(rates.begin(), rates.begin() + 3, rates.begin() + 3),
            "physical repeat variants stay within three percent and reset with the world");
}
} // namespace
int main(int argc, char **argv) {
    const fs::path root = argc > 1 ? argv[1] : ".";
    const fs::path output = argc > 2 ? argv[2] : root / "out/content-migration-20261118/audio/native";
    const auto run = output / ("run-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    Json result{{"state", "failed"}, {"listening_performed", false}, {"output", run.string()}};
    try {
        const auto assets = root / "assets";
        const auto base = load_catalog(assets, {});
        require(!base.pack_sources.front().replace && base.pack_sources.front().id == "core",
                "stock core loads with its ordinary replace:false manifest");
        require(base.audio_content && ability_cue(base, "core:renew", AbilityStage::Cast) == "ability-renew-cast",
                "core uses the same prepared ability-cue lookup");
        for (const auto id : {"core:horse-death", "core:bat-death", "core:spider-death"})
            require(base.sounds.at(id).source_pack == "core" && base.audio_content->bank.cues.at(id).source_pack == "core" &&
                    !base.audio_content->legacy_overrides.contains(id) && !base.audio_content->layered_overrides.contains(id),
                    "stock same-pack animal audio overlays retain their original owner and formats");
        require(ability_cue(base, "soundtest:unknown", AbilityStage::Cast).empty(), "unknown abilities never infer a cue by naming convention");
        replacement_ownership(base, assets, run / "ownership-user");
        const auto user = run / "user";
        fixtures(user, base.maps.front().id);
        const auto installed = load_catalog(assets, user);
        require(installed.pack_sources.back().id == "soundtest" && installed.fingerprint != base.fingerprint &&
                ability_cue(installed, "core:renew", AbilityStage::Cast) == "soundtest:cast" &&
                material_cue(installed, AcousticMaterial::Road) == "soundtest:impact", "enabled independent pack changes normal catalog bindings");
        const auto routing_path = user / "mods/soundtest/audio/routing.json";
        const auto routing = read(routing_path);
        auto bad = routing; bad["abilities"][0]["cast"] = "soundtest:missing"; write(routing_path, bad);
        auto retained = installed; PackInputs invalid_inputs(retained.pack_sources);
        rejects([&] { prepare_audio_content(retained, invalid_inputs); }, "invalid cue reference rejects the complete candidate");
        require(retained.audio_content == installed.audio_content, "failed audio preparation retains the previous immutable content");
        write(routing_path, routing);
        auto manifest = read(user / "mods/soundtest/pack.json"); manifest["replace"] = false; write(user / "mods/soundtest/pack.json", manifest);
        rejects([&] { (void)load_catalog(assets, user); }, "duplicate bindings require explicit replacement permission");
        manifest["replace"] = true; write(user / "mods/soundtest/pack.json", manifest);
        const auto music_path = user / "mods/soundtest/audio/music.json";
        auto score = read(music_path); score["tracks"][0]["notes"][0][2] = 62; write(music_path, score);
        const auto changed = load_catalog(assets, user);
        require(changed.fingerprint != installed.fingerprint, "changed selected score bytes change the catalog fingerprint");
        score_semantics(installed);
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        require(SDL_Init(SDL_INIT_AUDIO), "silent audio subsystem initializes");
        native_session(installed, assets, run / "capture");
        SDL_Quit();
        result["state"] = "passed"; result["assertions"] = assertions;
        result["native_capture"] = (run / "capture/audio-emitters.json").string();
        result["player_and_bot_casts"] = true;
        write(output / "result.json", result);
        std::cout << "PASS content_audio (" << assertions << " assertions; silent bounded native capture)\n";
        return 0;
    } catch (const std::exception &error) {
        result["error"] = error.what(); result["assertions"] = assertions;
        write(output / "result.json", result);
        std::cerr << "FAIL content_audio: " << error.what() << '\n'; return 1;
    }
}
