#include "audio/audio.hpp"
#include "audio/scene.hpp"
#include "modes/gulch/match.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace {
using namespace curved;
namespace fs = std::filesystem;
using Json = nlohmann::json;

struct Field {
    const char *map, *pack, *first, *second;
};
constexpr Field fields[]{
    {"gulch:timberline", "assets/gulch", "gulch:take", "gulch:capture"},
    {"valley:rimegate", "assets/valley", "valley:assault", "valley:burn"},
    {"coppermere:field", "src/modes/coppermere/content", "coppermere:notice:2", "coppermere:notice:4"},
    {"stormglass:reach", "src/modes/stormglass/content", "stormglass:notice:4", "stormglass:notice:7"},
    {"saltwake:strait", "src/modes/saltwake/content", "saltwake:notice:2", "saltwake:notice:4"},
    {"cinderlock:works", "src/modes/cinderlock/content", "cinderlock:notice:2", "cinderlock:notice:3"},
    {"kilnwater:narrows", "src/modes/kilnwater/content", "kilnwater:notice:1", "kilnwater:notice:4"},
    {"tideglass:reach", "src/modes/tideglass/content", "tideglass:notice:2", "tideglass:notice:3"},
};
void check(bool ok, std::string_view why) {
    if (!ok) throw std::runtime_error(std::string(why));
}

void flag_signals(Catalog catalog) {
    // Shorten staging only. Flag admission, home stands and scoring use the match owners.
    auto rules = std::make_shared<MatchesContent>(*catalog.matches_content);
    rules->definitions.at("gulch:timberline").numbers["preparation_ticks"] = 1;
    catalog.matches_content = rules;
    const gulch::Battlefield field(catalog);
    auto match = std::make_unique<gulch::Match>(catalog, field);
    auto &world = match->world();
    world.ai = false;
    check(match->join(0, 0), "cannot join flag fixture");
    match->step();
    check(match->phase() == gulch::Phase::Battle, "flag fixture failed to release gates");
    world.combat = false;
    const auto runner = world.possessed();
    const auto stand = [&](int side) {
        const auto point = field.hall_point(side, 0., .17, -9.75);
        check(world.teleport(runner, world.walking_surface(point, point, .58).value_or(point)),
              "flag fixture could not reach the native stand");
    };
    check(!match->interact(runner), "out-of-range runner unexpectedly interacted");
    stand(1);
    check(match->interact(runner), "flag pickup failed");
    stand(0);
    match->step();
    check(match->scores()[0] == 1, "flag delivery failed");
    std::vector<std::string> observed;
    std::uint64_t cursor = 0;
    const auto record = [&](const ObjectiveSignal &signal) {
        const auto *binding = audio_binding(catalog.audio_content.get(), signal.binding);
        check(binding != nullptr, "committed flag signal lacks binding");
        observed.push_back(signal.alternate ? binding->alternate : binding->cue);
    };
    match->objective_signals().since(cursor, record);
    match->objective_signals().since(cursor, record);
    check(observed == std::vector<std::string>{"gulch:signal-gate", "gulch:signal-lift-low",
                                               "gulch:signal-capture"},
          "flag notice was lost, repeated or assigned to the wrong side");
}

Json render(const Field &field, const fs::path &root, const fs::path &out,
            const std::shared_ptr<const AudioBank> &shared) {
    const auto catalog = load_catalog(root / "assets", {}, root / field.pack, field.map);
    const auto &content = *catalog.audio_content;
    const auto key = music_playlist(&content, field.map, "battle");
    const auto &list = content.score.playlists.at(std::string(key));
    const auto &track = content.score.tracks.at(list.front());
    const auto mode = std::string(field.map).substr(0, std::string(field.map).find(':'));
    if (mode == "gulch") flag_signals(catalog);
    check(track.id.starts_with(mode + ":") && track.notes.size() >= 100, "missing written field score");
    check(music_playlist(&content, field.map, "preparation") == key &&
          music_playlist(&content, field.map, "complete") == key, "notice would restart the score");

    MusicPlayer player(std::shared_ptr<const MusicLibrary>(catalog.audio_content, &content.score));
    player.select(key);
    std::array<float, 8192> samples{};
    std::uint32_t remaining = track.frames;
    double energy = 0, stereo = 0, peak = 0;
    while (remaining) {
        const auto frames = std::min<std::size_t>(remaining, samples.size() / 2);
        auto block = std::span(samples).first(frames * 2);
        std::ranges::fill(block, 0.f);
        player.mix(block, 1);
        for (std::size_t i = 0; i < block.size(); i += 2) {
            const double left = block[i], right = block[i+1];
            check(std::isfinite(left) && std::isfinite(right), "invalid native music sample");
            energy += left * left + right * right;
            stereo += (left - right) * (left - right);
            peak = std::max({peak, std::abs(left), std::abs(right)});
        }
        remaining -= static_cast<std::uint32_t>(frames);
    }
    check(peak < .9 && energy / track.frames > .0001 && stereo / track.frames > .000001,
          "silent, mono or overloaded score");
    const auto &next_track = list.size() > 1 ? list[1] : list.front();
    check(player.stats().track == next_track && player.stats().position_frames == 0,
          "full score period did not advance to the next programmed track");

    // A small acoustic fixture exercises the native map-ID route without launching a window.
    auto recipe = catalog.maps.front();
    recipe.id = field.map;
    recipe.relief = 0; recipe.rivers = 0; recipe.crypt = false;
    const Terrain terrain(recipe, 6419, 48, 41);
    const auto world = std::make_unique<World>(catalog, terrain, false, 100, std::span<const PropPlacement>{}, false);
    auto &space = terrain.space();
    const auto eye = space.offset(terrain.surface(h3::origin()), 0, 1.55, 0);
    const auto axes = space.frame(eye);
    Camera camera{eye, axes.east, axes.up, axes.north};
    camera.space = space;
    Audio mixer(catalog, root / "assets", shared);
    check(mixer.stats().device && mixer.stats().driver == "dummy", "requires SDL dummy audio");
    mixer.capture(true);
    AudioScene scene;
    MotionHistory motion;
    const auto scene_sources = scene.sources(mixer, *world, motion, camera, 1, false);
    std::vector<AudioEmitter> sources(scene_sources.begin(), scene_sources.end());
    // These two clients place their field sources explicitly. Stage their normal bindings at the fixture listener.
    if (mode == "cinderlock" || mode == "kilnwater") {
        const bool mine = mode == "cinderlock";
        const auto bed = mixer.bound_emitter(mine ? "cinderlock:cavern" : "kilnwater:forest",
                                             mine ? space.offset(eye, 3, 0, 0) : eye, 32008414, mine ? 1.f : .28f);
        check(bed && bed->ambience, "mode-specific bed failed");
        sources.push_back(*bed);
    } else {
        const auto *bed = audio_binding(&content, mode + ":outdoors");
        check(bed && std::ranges::any_of(sources, [&](const auto &source) {
            return source.ambience && source.centered && source.cue == bed->cue;
        }), "map bed did not reach the scene");
    }
    const auto play = [&](unsigned seconds) { mixer.pump(*world, camera, sources, audio_rate * seconds); };
    play(5);
    const auto initial_voices = mixer.stats().played;
    const auto *first = audio_binding(&content, field.first);
    const auto *second = audio_binding(&content, field.second);
    check(first && second && first->cue != second->cue, "two objective states lack distinct bindings");
    mixer.emit_bound(field.first, space.offset(eye, -2, 0, 0));
    play(3);
    mixer.emit_bound(field.second, space.offset(eye, 2, 0, 0), true);
    play(5);
    check(mixer.stats().music.track == track.id && mixer.stats().music.position_frames == 13 * audio_rate &&
          mixer.stats().error.empty() && mixer.stats().music.error.empty(), "normal mixer lost the field score");
    check(mixer.stats().played >= initial_voices + 2 && mixer.stats().dropped == 0, "objective request dropped");
    if (!out.empty()) {
        const auto dir = out / mode;
        fs::create_directories(dir);
        mixer.write_capture(dir);
        std::ifstream stream(dir / "audio-emitters.json");
        const auto trace = Json::parse(stream);
        const auto observed = [&](std::string_view id, unsigned second) {
            return std::ranges::any_of(trace.at("records"), [&](const auto &row) {
                return row.at("cue") == id && row.at("frame") == audio_rate * second;
            });
        };
        check(observed(first->cue, 5) && observed(second->alternate.empty() ? second->cue : second->alternate, 8),
              "objective timing or alternate missing from rendered trace");
    }
    return {{"map", field.map}, {"track", track.title}, {"notes", track.notes.size()},
            {"period_seconds", double(track.frames)/audio_rate}, {"score_peak", peak},
            {"score_rms", std::sqrt(energy / (2 * track.frames))}, {"playlist_size", list.size()},
            {"first", first->cue}, {"second", second->alternate.empty() ? second->cue : second->alternate}};
}
} // namespace

int main(int argc, char **argv) {
    try {
        const fs::path root = argc > 1 ? argv[1] : ".";
        const fs::path out = argc > 2 ? argv[2] : fs::path{};
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        check(SDL_Init(SDL_INIT_AUDIO), "SDL audio initialization failed");
        const auto shared = std::make_shared<const AudioBank>(load_audio_bank(root / "assets"));
        Json results = Json::array();
        for (const auto &field : fields) {
            std::cout << field.map << std::endl;
            results.push_back(render(field, root, out, shared));
        }
        if (!out.empty()) {
            std::ofstream report(out / "results.json");
            report << Json{{"fields", results}, {"driver", "dummy"}, {"listening_performed", false}}.dump(2) << '\n';
            check(bool(report), "cannot write field audio results");
        }
        SDL_Quit();
        std::cout << "PASS battleground_audio\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL battleground_audio: " << e.what() << '\n';
        return 1;
    }
}
