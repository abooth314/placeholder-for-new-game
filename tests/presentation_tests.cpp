#include "app/gamepad.hpp"
#include "guardian_fixture.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include "app/arena_mode_library.hpp"
#include "app/arena_session.hpp"
#include "app/combat_session.hpp"
#include "app/feedback_report.hpp"
#include "app/frame_step_budget.hpp"
#include "app/settings.hpp"
#include "app/team_chat_session.hpp"
#include "assets/mesh.hpp"
#include "audio/audio.hpp"
#include "audio/bank.hpp"
#include "audio/scene.hpp"
#include "audio/spatial.hpp"
#include "audio/synth.hpp"
#include "content/catalog.hpp"
#include "modes/stormglass/landform.hpp"
#include "core/path.hpp"
#include "ui/console.hpp"
#include "ui/atlas_coordinates.hpp"
#include "ui/feedback_dictionary.hpp"
#include "view/actor_spectator.hpp"
#include "view/camera.hpp"
#include "view/picking.hpp"
#include "view/terrain_visibility.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>
using namespace curved;
namespace fs = std::filesystem;
static unsigned assertions = 0;
static void require(bool value, const char *text) {
    ++assertions;
    if (!value)
        throw std::runtime_error(text);
}

static void music_playback(const fs::path &assets) {
    MusicPlayer player(assets);
    std::array<float, 512> block{};
    player.select("core:green_march");
    player.mix(block, .55f);
    require(player.stats().track.empty() && std::ranges::all_of(block, [](float sample) { return sample == 0; }),
            "maps without a score are silent on the music bus");
    const auto exercise_playlist = [&](MusicPlayer &score, std::string_view playlist, unsigned minimum_tracks) {
        score.select(playlist);
        const auto first = score.stats().track;
        const auto tracks = score.stats().tracks;
        require(score.stats().error.empty() && tracks >= minimum_tracks && !first.empty(), "score playlist loads");
        std::set<std::string> encountered;
        for (unsigned i = 0; i < tracks; ++i) {
            const auto period = score.stats().period_frames;
            require(period >= 40 * audio_rate && encountered.insert(score.stats().track).second,
                    "each playlist entry has its own period of at least 40 seconds");
            double energy = 0;
            float peak = 0;
            for (std::uint32_t frame = 0; frame < period;) {
                const auto frames = std::min(period - frame, static_cast<std::uint32_t>(block.size() / 2));
                auto samples = std::span(block).first(frames * 2);
                std::ranges::fill(samples, 0);
                score.mix(samples, .55f);
                for (const auto sample : samples) {
                    energy += sample * sample;
                    peak = std::max(peak, std::abs(sample));
                }
                frame += frames;
            }
            require(std::isfinite(energy) && energy > 1 && peak < 1 && score.stats().position_frames == 0,
                    "score renders audible samples and advances at its exact period");
        }
        require(score.stats().track == first && score.stats().changes == tracks + 1, "playlist wraps in order");
    };
    exercise_playlist(player, "core:hollow_moor", 2);
    MusicPlayer title_score(assets);
    exercise_playlist(title_score, title_music_playlist, 3);

    MusicPlayer whole(assets), split(assets);
    whole.select("core:hollow_moor");
    split.select("core:hollow_moor");
    std::vector<float> full(audio_rate * 2), pieces(full.size());
    whole.mix(full, .8f);
    split.mix(std::span(pieces).first(3180), .8f);
    split.mix(std::span(pieces).subspan(3180), .8f);
    require(full == pieces, "music follows the sample clock across mixer block sizes");
    std::ranges::fill(full, .25f);
    whole.mix(full, 0);
    require(std::ranges::all_of(std::span(full).last(audio_rate), [](float sample) { return sample == .25f; }) &&
                whole.stats().position_frames == 2 * audio_rate,
            "music volume zero leaves the existing mix intact and the score keeps time");
    split.select("core:green_march");
    std::ranges::fill(full, 0);
    split.mix(full, .8f);
    require(split.stats().track.empty() &&
                std::ranges::all_of(std::span(full).last(audio_rate), [](float sample) { return sample == 0; }),
            "travel to an unscored map fades out the previous playlist");
}

static void combat_weight_switch(World &world, const fs::path &root) {
    using namespace combat_ai;
    const auto profile = root / "out/tests" / ("bot-weights-" + std::to_string(std::random_device{}()));
    CombatSession session;
    Settings settings;
    const CombatAiOptions options{.cpu = true};
    const auto use_model = [&](CombatModelId model, Mode mode) -> Learner & {
        const auto weights = model.weights;
        settings.combat_ai_model = std::move(model);
        settings.combat_ai_mode = mode;
        session.configure(world, root / "assets", profile, settings, options);
        auto *learner = world.combat_ai_controller();
        require(session.error().empty() && learner && learner->weight_set() == weights && learner->mode() == mode,
                ("could not attach " + std::string(weight_set_name(weights)) + " combat learner. " +
                 std::string(session.error())).c_str());
        return *learner;
    };
    const auto use = [&](WeightSet weights, Mode mode) -> Learner & { return use_model({weights, {}}, mode); };
    Sample sample;
    sample.actor = 42;
    sample.faction = 0;
    sample.engaged = true;
    sample.mask = 1;
    const auto step = [&](Learner &learner, unsigned tick) {
        learner.tick(tick, std::span(&sample, 1));
        const auto *choice = learner.choice(sample.actor, tick);
        require(choice && bool(choice->credit), "foreground inference did not publish learning credit");
        return choice->credit;
    };
    const auto train_policy = [&](Learner &learner, unsigned first) {
        for (auto tick = first; tick < first + 240 && !learner.stats().cpu_updates; ++tick) {
            learner.reward(step(learner, tick), .5f);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        require(learner.stats().cpu_updates && !learner.stats().rejected_updates,
                "background replay did not apply a finite CPU update");
    };
    const auto standard_path = combat_checkpoint(profile);
    const auto grokfast_path = combat_checkpoint(profile, {WeightSet::Grokfast, {}});
    auto &standard = use(WeightSet::Standard, Mode::Learn);
    const auto initial = standard.digest();
    const auto old_credit = step(standard, 1);
    train_policy(standard, 2);
    const auto standard_digest = use(WeightSet::Standard, Mode::Frozen).digest();
    const auto standard_time = fs::last_write_time(filesystem_io_path(standard_path));
    require(initial != standard_digest && !fs::exists(filesystem_io_path(grokfast_path)), "Standard wrote to the other checkpoint");

    require(execute_console(world, "tmisspenalty off").success, "could not pause miss penalties before switching");
    auto &grokfast = use(WeightSet::Grokfast, Mode::Learn);
    const auto random_digest = grokfast.digest();
    require(random_digest != initial && random_digest != standard_digest && fs::is_regular_file(filesystem_io_path(grokfast_path)) &&
                execute_console(world, "getvar combat_ai.miss_penalty").text == "combat_ai.miss_penalty = off",
            "Grokfast did not create a separate random checkpoint and keep the current miss setting");
    const auto new_credit = step(grokfast, 1);
    grokfast.interrupt(sample.actor);
    grokfast.reward(old_credit, -1.f);
    require(old_credit && new_credit && old_credit.serial == new_credit.serial && !grokfast.stats().delayed_rewards &&
                !grokfast.retain_objective_credit(old_credit),
            "a delayed reward crossed between weight sets");
    train_policy(grokfast, 2);
    const auto grokfast_digest = use(WeightSet::Grokfast, Mode::Frozen).digest();
    require(random_digest != grokfast_digest && use(WeightSet::Standard, Mode::Frozen).digest() == standard_digest &&
                fs::last_write_time(filesystem_io_path(standard_path)) == standard_time &&
                use(WeightSet::Grokfast, Mode::Frozen).digest() == grokfast_digest &&
                !world.combat_miss_penalty && execute_console(world, "tmisspenalty on").success && world.combat_miss_penalty,
            "weight sets did not independently resume or the console setting could not be restored");

    sample.input.observation[Health] = .8f;
    sample.input.observation[TargetYawError] = .12f;
    sample.input.observation[TargetVelocityRight] = .35f;
    sample.aim_mask = (1U << aim_choices) - 1;
    sample.aim_reference = geometric_aim_scores(.12f, 0.f);
    sample.aim_targets = {.55f, -.30f};
    NetworkOutput overnight;
    for (const auto weights : {WeightSet::Standard57k, WeightSet::Standard93k, WeightSet::Wide673k,
                               WeightSet::Grokfast858k, WeightSet::GrokfastFourierAim}) {
        const auto &model = combat_model(weights);
        auto &learner = use(weights, Mode::Frozen);
        require(learner.device() == "CPU" && learner.checkpoint_status() == "Bundled checkpoint loaded" &&
                    !fs::exists(filesystem_io_path(combat_checkpoint(profile, {weights, {}}))),
                "Frozen did not load the selected model from its bundled checkpoint");
        sample.aim_objective = learner.aim_objective(true);
        learner.inspect_actor(sample.actor);
        learner.tick(1, std::span(&sample, 1));
        learner.tick(4, std::span(&sample, 1));
        const auto *trace = learner.inspection();
        const auto &layout = network_layout(model.size);
        require(learner.choice(sample.actor, 4) && trace && trace->layers.decision.size() == layout.width &&
                    trace->layers.previous_hidden.size() == layout.memory_width &&
                    std::ranges::any_of(trace->layers.previous_hidden, [](float value) { return value != 0.f; }),
                "CPU inference did not keep and inspect the selected model's recurrent state");
        if (weights == WeightSet::Grokfast858k)
            overnight = trace->output;
        if (weights == WeightSet::GrokfastFourierAim)
            require(sample.aim_objective == AimObjective::Fourier && learner.stats().fourier_aim_decisions == 2 &&
                        trace->output.scores == overnight.scores && trace->output.sense_scores == overnight.sense_scores &&
                        trace->output.focus_scores == overnight.focus_scores,
                    "Fourier Aim did not start with the overnight model's scores");
    }

    auto &shared = use(WeightSet::Grokfast858k, Mode::Learn);
    sample.aim_objective = shared.aim_objective(true);
    const auto shared_seed = shared.digest();
    train_policy(shared, 5);
    const auto shared_path = combat_checkpoint(profile, {WeightSet::Grokfast858k, {}});
    const auto checkpoint_header_bytes = (4 + classes) * sizeof(std::uint64_t);
    const auto shared_bytes = checkpoint_header_bytes + combat_model(WeightSet::Grokfast858k).total_parameters() * sizeof(float);
    const auto shared_digest = use(WeightSet::Grokfast858k, Mode::Frozen).digest();
    require(shared_digest != shared_seed && fs::file_size(filesystem_io_path(shared_path)) == shared_bytes &&
                use(WeightSet::Grokfast, Mode::Frozen).digest() == grokfast_digest &&
                use(WeightSet::Grokfast858k, Mode::Frozen).digest() == shared_digest,
            "shared Grokfast did not save and reload separately from compact Grokfast");

    const auto fourier_path = combat_checkpoint(profile, {WeightSet::GrokfastFourierAim, {}});
    auto &fourier = use(WeightSet::GrokfastFourierAim, Mode::Learn);
    require(fourier.checkpoint_status() == "Checkpoint loaded", "the initialized Fourier checkpoint did not persist");
    const auto fourier_seed = fourier.digest();
    sample.aim_objective = fourier.aim_objective(true);
    train_policy(fourier, 5);
    const auto fourier_digest = use(WeightSet::GrokfastFourierAim, Mode::Frozen).digest();
    const auto fourier_bytes = checkpoint_header_bytes + combat_model(WeightSet::GrokfastFourierAim).total_parameters() * sizeof(float);
    require(fourier_digest != fourier_seed && fs::file_size(filesystem_io_path(fourier_path)) == fourier_bytes &&
                use(WeightSet::Grokfast858k, Mode::Frozen).digest() == shared_digest &&
                use(WeightSet::GrokfastFourierAim, Mode::Frozen).digest() == fourier_digest,
            "Fourier Aim did not save and reload separately from the overnight checkpoint");

    CombatModelLibrary library;
    library.use_profile(root / "assets", profile);
    const CombatModelId fourier_id{WeightSet::GrokfastFourierAim, {}};
    require(library.entries().size() == weight_set_names.size()+1 && library.find(field_model_id()) && library.find(fourier_id),
            "library must list every model family including Fourier Aim");
    const auto fourier_checkpoint = library.checkpoints(fourier_id).front();
    require(fourier_checkpoint.saved && fourier_checkpoint.saved->path == fourier_path &&
                fourier_checkpoint.saved->modified == fs::last_write_time(filesystem_io_path(fourier_path)),
            "library did not report the saved battle checkpoint timestamp");
    const auto trained_classes = library.training_updates(fourier_id, fourier_checkpoint);
    require(trained_classes.size() == classes && trained_classes[sample.input.model].updates > 0,
            "library missed the trained class updates");
    const auto matches_updates = [&](const CombatModelId &id, const CombatCheckpoint &checkpoint) {
        return std::ranges::equal(library.training_updates(id, checkpoint), trained_classes, {},
                                  &ClassTrainingUpdates::updates, &ClassTrainingUpdates::updates);
    };
    const auto fork = library.duplicate(fourier_id, fourier_checkpoint, "Fourier practice fork");
    auto fork_checkpoints = library.checkpoints(fork);
    const auto fork_path = combat_checkpoint(profile, fork);
    require(fork_path != fourier_path && fork_checkpoints.size() == 2 && fork_checkpoints[0].saved &&
                fork_checkpoints[1].saved && fs::file_size(filesystem_io_path(fork_checkpoints[1].saved->path)) == fourier_bytes &&
                matches_updates(fork, fork_checkpoints[0]) && matches_updates(fork, fork_checkpoints[1]),
            "a copied model needs independent battle and practice checkpoints");
    library.back_up(fork, fork_checkpoints[0]);
    const auto backup = library.backups(fork_checkpoints[0]).at(0);
    library.edit(fork, "Fourier archive", "Control for the practice experiment", false);
    library.edit(fork, "Fourier archive", "Snapshot before additional practice", false);
    CombatModelLibrary reloaded;
    reloaded.use_profile(root / "assets", profile);
    const auto *record = reloaded.find(fork);
    require(record && record->name == "Fourier archive" && !record->visible &&
                record->notes == "Snapshot before additional practice" &&
                use_model(fork, Mode::Frozen).aim_objective(true) == AimObjective::Fourier,
            "model details or stable identity failed to survive reload");
    require(world.combat_ai_controller()->digest() == fourier_digest, "copy did not load the source weights");
    auto &fork_learner = use_model(fork, Mode::Learn);
    train_policy(fork_learner, 5);
    const auto diverged = fork_learner.digest();
    require(diverged != fourier_digest && use(WeightSet::GrokfastFourierAim, Mode::Frozen).digest() == fourier_digest,
            "switching between same-family entries reused the wrong learner or overwrote its source");
    library.restore(fork, library.checkpoints(fork)[0], backup);
    require(library.backups(fork_checkpoints[0]).size() == 2 && use_model(fork, Mode::Frozen).digest() == fourier_digest &&
                matches_updates(fork, library.checkpoints(fork)[0]),
            "restore must recover the original weights and preserve the replaced checkpoint");

    auto trial_path = fork_checkpoints[1].destination.parent_path() / "fresh" / "grokfast" / "fixed" /
                      fork_checkpoints[1].destination.filename();
    fs::create_directories(filesystem_io_path(trial_path.parent_path()));
    fs::copy_file(filesystem_io_path(fourier_path), filesystem_io_path(trial_path));
    fork_checkpoints = library.checkpoints(fork);
    require(fork_checkpoints.size() == 3 && fork_checkpoints.back().saved &&
                fork_checkpoints.back().saved->path == trial_path,
            "nested Test Cell checkpoints should be discoverable");
    const auto imported = library.import(WeightSet::GrokfastFourierAim, trial_path, "Imported trial");
    require(use_model(imported, Mode::Frozen).digest() == fourier_digest && fs::is_regular_file(filesystem_io_path(trial_path)) &&
                matches_updates(imported, library.checkpoints(imported)[0]),
            "import must create a selectable model and preserve its source");
    const auto inventory = library.entries().size();
    bool rejected = false;
    try {
        library.import(WeightSet::Grokfast858k, trial_path, "Incompatible import");
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    require(rejected && library.entries().size() == inventory, "incompatible import left a visible model");

    auto &fallback = use(WeightSet::Grokfast, Mode::Frozen);
    std::ofstream(filesystem_io_path(shared_path), std::ios::app | std::ios::binary).put('\0');
    settings.combat_ai_model = {WeightSet::Grokfast858k, {}};
    session.configure(world, root / "assets", profile, settings, options);
    require(!session.error().empty() && settings.combat_ai_model == CombatModelId{WeightSet::Grokfast, {}} &&
                world.combat_ai_controller() == &fallback && fs::file_size(filesystem_io_path(shared_path)) == shared_bytes + 1,
            "a damaged shared checkpoint replaced the working model or was overwritten");
    session.finish();
    world.attach_combat_ai(nullptr);
    fs::remove_all(filesystem_io_path(profile));
}

static void combat_model_long_profile(World &world, const fs::path &root) {
    using namespace combat_ai;
    const auto fixture = root / "out/tests" / ("long-model-" + std::to_string(std::random_device{}()));
    require(!fs::exists(fixture), "the long-path model fixture has a unique owner");
    const auto profile = fixture / fs::path(u8"profile-\u03a9") / std::string(70, 'a') / std::string(70, 'b');
    Settings profile_settings;
    profile_settings.speed = 2;
    Input profile_input;
    profile_settings.save(profile / "settings.json", profile_input);
    Settings restored_settings;
    Input restored_input;
    require(restored_settings.load(profile / "settings.json", restored_input) == SettingsLoad::Loaded &&
                restored_settings.speed == 2,
            "settings survive a long Unicode profile path");
    const auto frame = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>(
        SDL_CreateSurface(4, 4, SDL_PIXELFORMAT_RGBA32), &SDL_DestroySurface);
    require(bool(frame) && SDL_FillSurfaceRect(frame.get(), nullptr, 0xff498235),
            "the long-path feedback fixture creates a native screenshot");
    const FeedbackDraft draft{.title = "Long profile", .details = "Save the report and its attachments."};
    const nlohmann::json snapshot{{"simulation_tick", 42}};
    const auto report = save_feedback_report(profile / "feedback-inbox", draft, "Test", "2026-01-01T00:00:00Z",
                                             frame.get(), {}, snapshot);
    nlohmann::json manifest;
    std::ifstream report_file(filesystem_io_path(report / "report.json"));
    report_file >> manifest;
    report_file.close();
    const auto image_path = utf8_path(filesystem_io_path(report / "screenshot.png"));
    const auto image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>(SDL_LoadPNG(image_path.c_str()),
                                                                                   &SDL_DestroySurface);
    require(image && image->w == 4 && image->h == 4 && manifest.at("screenshot").at("file") == "screenshot.png" &&
                fs::is_regular_file(filesystem_io_path(report / "diagnostics.json")) &&
                fs::is_regular_file(filesystem_io_path(report / "report.md")),
            "feedback text, diagnostics, and screenshot survive a long Unicode profile path");
    const auto dictionary = root / "assets/ui/feedback-dictionary";
    const auto personal = profile / "feedback-dictionary.txt";
    spelling::Model spelling(dictionary, personal);
    std::string dictionary_error;
    require(!spelling.Update("details", "moonvalezz").empty() && spelling.AddWord("moonvalezz", &dictionary_error),
            "a custom feedback word can be saved in the long Unicode profile");
    spelling::Model spelling_reloaded(dictionary, personal);
    require(spelling_reloaded.Update("details", "moonvalezz").empty(),
            "the custom feedback word is recognized after reopening the long profile");
    const CombatModelId original{WeightSet::Standard, {}};
    CombatModelLibrary library;
    library.use_profile(root / "assets", profile);
    const auto source = library.checkpoints(original).front();
    const auto copy = library.duplicate(original, source, "Long path model");
    auto checkpoints = library.checkpoints(copy);
    require(checkpoints.size() == 2 && checkpoints[0].saved && checkpoints[1].saved &&
                checkpoints[1].destination.native().size() > 260 &&
                fs::is_regular_file(filesystem_io_path(checkpoints[1].destination)),
            "model copying writes battle and practice checkpoints below a long Unicode profile path");
    library.edit(copy, "Renamed model", "Long-path checkpoint", true);
    library.back_up(copy, checkpoints[0]);
    auto backups = library.backups(checkpoints[0]);
    require(backups.size() == 1, "a long-path model checkpoint can be backed up and discovered");
    library.restore(copy, checkpoints[0], backups[0]);
    require(library.backups(checkpoints[0]).size() == 2,
            "restoring a long-path checkpoint preserves the replaced checkpoint");
    const auto imported = library.import(WeightSet::Standard, checkpoints[1].destination, "Imported practice");
    CombatModelLibrary reloaded;
    reloaded.use_profile(root / "assets", profile);
    const auto *entry = reloaded.find(copy);
    require(entry && entry->name == "Renamed model" && entry->notes == "Long-path checkpoint" &&
                reloaded.find(imported) && reloaded.checkpoints(imported)[0].saved,
            "long-path model metadata, copy, and import survive library reload");
    CombatSession session;
    Settings settings;
    settings.combat_ai_mode = Mode::Frozen;
    settings.combat_ai_model = copy;
    session.configure(world, root / "assets", profile, settings, CombatAiOptions{.cpu = true});
    require(session.error().empty() && world.combat_ai_controller() &&
                world.combat_ai_controller()->checkpoint_status() == "Checkpoint loaded",
            "a battle can load the copied model from the long profile path");
    session.finish();
    const auto legacy_copy = checkpoints[0].destination.parent_path() / "classes-v16.bin";
    require(!fs::exists(filesystem_io_path(legacy_copy)), "the legacy-copy fixture has no prior file");
    fs::rename(filesystem_io_path(checkpoints[0].destination), filesystem_io_path(legacy_copy));
    session.configure(world, root / "assets", profile, settings, CombatAiOptions{.cpu = true});
    require(session.error().empty() && world.combat_ai_controller() &&
                world.combat_ai_controller()->checkpoint_status() == "Checkpoint loaded" &&
                existing_model_checkpoint(checkpoints[0].destination, WeightSet::Standard) == legacy_copy,
            "a battle loads a selected model copy from its earlier checkpoint filename");
    const auto arena_status = profile / "arena-live.json";
    require(arena_status.native().size() > 260, "the Arena status fixture exceeds the Windows path limit");
    ArenaSession arena;
    arena.open(profile);
    arena.publish(world, settings, session, "running");
    nlohmann::json first_status;
    std::ifstream status_file(filesystem_io_path(arena_status));
    if (status_file)
        status_file >> first_status;
    status_file.close();
    require(first_status.is_object() && first_status.value("state", "") == "running",
            "Arena publishes status in a long Unicode profile");
    arena.publish(world, settings, session, "fast_forward");
    nlohmann::json next_status;
    std::ifstream next_status_file(filesystem_io_path(arena_status));
    if (next_status_file)
        next_status_file >> next_status;
    next_status_file.close();
    require(next_status.value("state", "") == "fast_forward" &&
                next_status.value("session_id", "") == first_status.value("session_id", ""),
            "Arena replaces its prior long-path status without changing the session");
    const auto request_path = filesystem_io_path(profile / "arena-request.json");
    const auto &factions = world.catalog().factions;
    require(factions.size() >= 2, "the Arena restart fixture needs two factions");
    {
        std::ofstream request(request_path, std::ios::binary);
        request << nlohmann::json{{"id", "long-profile-request"},
                                  {"session_id", first_status.at("session_id")},
                                  {"epoch", world.epoch()}, {"action", "restart_learn_vs_learn"},
                                  {"teams", {factions[0].id, factions[1].id}}}.dump();
    }
    const auto restart = arena.poll(world, settings, session, "fast_forward");
    require(restart && restart->id == "long-profile-request" && restart->teams == std::array<int, 2>{0, 1} &&
                !fs::exists(request_path),
            "Arena accepts and consumes a valid restart request in the long profile");
    {
        auto legacy = ArenaRules::elimination();
        legacy.fighters_per_team = 12;
        legacy.round_seconds = 180;
        ArenaModeLibrary modes(profile, legacy);
        require(modes.find(arena_domination_preset) &&
                    modes.find(arena_domination_preset)->rules == ArenaRules::domination(),
                "Domination supplies an objective-only scoring preset without changing old modes");
        modes.select(arena_elimination_preset);
        require(!modes.dirty() && modes.draft().rules == legacy, "Elimination inherits the old profile values");
        modes.edit_rules().death_points = 3;
        modes.edit_rules().kill_points = -1;
        modes.edit_rules().survival_wins = false;
        modes.edit_rules().control_points = 2;
        modes.set_description("The team that falls wins.\nFirst to 15 points.");
        modes.edit_rules().score_limit = 15;
        const auto edited = modes.draft();
        require(modes.dirty() && modes.remember(), "Arena writes its draft on navigation");
        ArenaModeLibrary reopened(profile, legacy);
        require(reopened.dirty() && reopened.draft() == edited && reopened.find(arena_elimination_preset)->rules == legacy,
                "remembered draft survives reopening separately from the saved preset");
        require(!reopened.save_as(" skirmish ") && reopened.draft() == edited && reopened.dirty(),
                "a duplicate name leaves the Arena draft intact");
        require(reopened.save_as("Reverse Score") && !reopened.dirty() && reopened.draft().rules == edited.rules,
                "Save As keeps the copied scoring and selects the saved copy");
        const auto copy_id = reopened.draft().id;
        reopened.select(arena_elimination_preset);
        require(reopened.draft().rules == legacy, "Save As retains the original preset");
        reopened.select(copy_id);
        reopened.edit_rules().score_limit = 12;
        require(reopened.save(), "Save replaces the selected mode in the long profile");
        reopened.edit_rules().score_limit = 9;
        reopened.select(copy_id);
        require(!reopened.dirty() && reopened.draft().rules.score_limit == 12, "reselecting a preset discards the draft");
        const ArenaModeLibrary restored_modes(profile, legacy);
        require(!restored_modes.dirty() && restored_modes.draft().name == "Reverse Score" &&
                    restored_modes.draft().description == edited.description && restored_modes.draft().rules.score_limit == 12,
                "saved names, descriptions and complete rules round-trip through the Arena profile");
    }
    {
        TeamChatSession chat;
        chat.attach(world, profile);
        const auto logs = chat.log_directory();
        require(!logs.empty() && fs::is_directory(filesystem_io_path(logs)),
                "team chat opens its match log in the long profile");
        require(world.possessed() && world.send_team_chat(world.possessed(), "A long profile message"),
                "a possessed actor can send a team message in the long-profile fixture");
        chat.finish();
        world.observe_team_chat({});
        nlohmann::json chat_record, human_record;
        std::ifstream chat_file(filesystem_io_path(logs / "chat.jsonl"));
        std::ifstream human_file(filesystem_io_path(logs / "human-chat.jsonl"));
        if (chat_file)
            chat_file >> chat_record;
        if (human_file)
            human_file >> human_record;
        require(chat_record.value("text", "") == "A long profile message" &&
                    human_record.value("text", "") == "A long profile message",
                "team chat preserves the accepted line in both long-path logs");
    }
    {
        // Configuration only: the fixture files are never executed. A frozen
        // worker owns its runtime separately from this native profile test.
        const auto bundle = profile / "bundle-fixture";
        const auto interpreter = profile / "fixture-python.exe";
        const auto manifest_path = profile / "chat-model.json";
        fs::create_directories(filesystem_io_path(bundle));
        std::ofstream(filesystem_io_path(bundle / "game_model.py")) << "# fixture\n";
        std::ofstream(filesystem_io_path(interpreter)) << "fixture";
        std::ofstream(filesystem_io_path(manifest_path))
            << nlohmann::json{{"protocol", 1}, {"bundle", "bundle-fixture"}, {"python", utf8_path(interpreter)},
                              {"model_id", "fixture"}, {"catalog_version", "fixture"},
                              {"files", {{"weights.pt", "fixture"}}}}.dump();
        world.set_team_chat_map("fixture", {{"center", world.terrain().surface(h3::origin())}});
        TeamChatSession configured;
        configured.configure(manifest_path);
        configured.attach(world, profile);
        require(world.chat_model_enabled(), "a long Unicode manifest and frozen worker are discovered");
        configured.finish();
        world.observe_team_chat({});
        world.enable_chat_model(false);
        if (const char *python = SDL_getenv("CURVED_TEST_CHAT_PYTHON"); python && *python) {
            // Optional native process exercise; the normal suite does not need
            // a separately installed Python environment or trained model.
            const fs::path real_python(reinterpret_cast<const char8_t *>(python));
            std::ofstream worker(filesystem_io_path(bundle / "game_model.py"));
            worker << R"PY(import json, sys
m = json.load(open(sys.argv[2], encoding='utf-8'))
print(json.dumps({'event':'ready','protocol':1,'model_id':m['model_id'],'device':'fixture',
                  'catalog_version':m['catalog_version'],'weights_sha256':m['files']['weights.pt']}), flush=True)
for line in sys.stdin:
    r = json.loads(line)
    print(json.dumps({'schema_version':1,'context_snapshot_id':r['id'],'message_id':r['message']['id'],
                      'model_id':m['model_id'],'catalog_version':m['catalog_version'],
                      'clauses':[{'status':'no_action'}]}), flush=True)
)PY";
            worker.close();
            std::ofstream manifest(filesystem_io_path(manifest_path));
            manifest << nlohmann::json{{"protocol", 1}, {"bundle", "bundle-fixture"},
                {"python", utf8_path(real_python)}, {"model_id", "fixture"}, {"catalog_version", "fixture"},
                {"files", {{"weights.pt", "fixture"}}}}.dump();
            manifest.close();
            TeamChatSession live;
            live.configure(manifest_path);
            live.attach(world, profile);
            const auto live_log = live.log_directory();
            require(world.chat_model_enabled() && world.send_team_chat(world.possessed(), "Worker path test"),
                    "the long-path worker fixture accepts a message");
            bool interpreted = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
            while (std::chrono::steady_clock::now() < deadline && world.chat_model_enabled() && !interpreted) {
                live.advance(world);
                std::ifstream output(filesystem_io_path(live_log / "human-chat.jsonl"));
                std::string line;
                while (std::getline(output, line)) {
                    const auto row = nlohmann::json::parse(line, nullptr, false);
                    if (row.is_object() && row.value("status", "") == "interpreted" &&
                        row.value("text", "") == "Worker path test")
                        interpreted = true;
                }
                if (!interpreted)
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            live.finish();
            world.observe_team_chat({});
            world.enable_chat_model(false);
            require(interpreted, "the native chat session launches and exchanges a message with a long-path worker");
        }
        world.set_team_chat_map({}, {});
    }
    session.finish();
    world.attach_combat_ai(nullptr);
    std::error_code cleanup_error;
    fs::remove_all(filesystem_io_path(fixture), cleanup_error);
    require(!cleanup_error, "the isolated long-path fixture was removed");
}

static void arena_alternation(const fs::path &root) {
    using namespace combat_ai;
    const auto assets = root / "assets";
    const auto catalog = load_catalog(assets, root / "user", assets / "arena", {}, std::string(arena_session_id));
    const Terrain terrain(catalog.maps.front(), 8147);
    const auto profile = root / "out/arena-alternation-tests" /
        ("profile-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    SpawnRosters rosters;
    rosters.fill(std::vector<std::string>{});
    rosters[0] = rosters[1] = std::vector<std::string>{"core:swordsman"};
    const ArenaRules rules{.fighters_per_team = 1, .round_seconds = 1, .lives_per_fighter = 1};
    auto world = std::make_unique<World>(catalog, terrain, true, 2, std::nullopt, false, rosters, 1, rules);
    world->ai = world->combat = false;
    const auto &match = *world->arena_match();
    Settings settings;
    settings.teams[catalog.factions[0].id].model = CombatModelId{WeightSet::Grokfast, {}};
    settings.teams[catalog.factions[1].id].mode = Mode::Learn;
    const auto profiles = load_profiles(assets / "core/combat_ai.lua");
    const auto bank = std::make_unique<ModelWeights>(combat_model(WeightSet::Standard));
    save_model_checkpoint(combat_checkpoint(profile, settings.combat_ai_model), profiles, WeightSet::Standard,
                          *bank, CheckpointProgress{.trained = 3, .updates = {17, 25}});
    CombatSession combat;
    ArenaSession arena;
    arena.open(profile, "elimination", "Elimination");
    unsigned configurations = 0;
    const ArenaSession::ConfigureCombat configure = [&](std::optional<std::array<int, 2>> teams) {
        ++configurations;
        combat.configure(*world, assets, profile, settings, CombatAiOptions{.cpu = true}, max_factions, teams);
        require(combat.error().empty(), "Arena fixture configured both model families");
    };
    configure({});
    const auto epoch = world->epoch();
    const auto *learning = world->combat_ai_controller(1);
    require(match.ready() && learning && !arena.alternating() && !fs::exists(profile / "arena-comparisons"),
            "ordinary Arena deployment has no comparison series");

    ArenaAlternateAction action = ArenaAlternateAction::Status;
    const ConsolePolicy policy{.fixed_roster = true, .arena_alternate = [&](ArenaAlternateAction command) {
        action = command;
        return ConsoleResult{true, "Arena command accepted", {}};
    }};
    require(!execute_console(*world, "arena alternate on").success &&
                !execute_console(*world, "arena alternate reset", {}, policy).success &&
                execute_console(*world, "arena alternate on", {}, policy).success &&
                action == ArenaAlternateAction::On && execute_console(*world, "help arena", {}, policy).success &&
                console_suggestions(*world, "arena alternate of", {}, policy) ==
                    std::vector<std::string>{"arena alternate off"},
            "Arena console controls are contextual, validated and completable");

    world->step();
    require(!arena.start_alternating(*world) && world->combat_mode(0) == Mode::Off,
            "starting mid-round queues a change without disturbing the current fight");
    const auto advance = [&](int ticks) {
        for (int tick = 0; tick < ticks; ++tick)
            arena.step(*world, settings, combat, configure);
    };
    advance(30);
    const auto *opponent = world->combat_ai_controller(0);
    require(match.round() == 2 && opponent && opponent != learning && world->combat_mode(0) == Mode::Learn &&
                world->combat_ai_controller(1) == learning && configurations == 2,
            "self-play starts at the following round and keeps the existing learner");
    advance(29);
    require(match.round() == 3 && world->combat_mode(0) == Mode::Off &&
                world->combat_ai_controller(1) == learning && configurations == 2,
            "the next round detaches the scripted side without reconfiguring or reloading models");
    for (const auto body : world->actors())
        if (const auto *actor = world->inspect(body); actor && actor->faction == 0)
            require(world->damage_actor(body, actor->values.health(), 1), "resolve a known native elimination");
    advance(1);
    require(match.round() == 4 && world->combat_ai_controller(0) == opponent && world->epoch() == epoch &&
                match.last_result().teams[1].score == 1 && match.last_result().teams[0].alive == 0,
            "a learned win keeps its native outcome through reset and the previous opponent model returns");

    world->set_fast_forward(true);
    advance(30);
    require(match.round() == 5 && execute_console(*world, "arena alternate off", {}, policy).success &&
                action == ArenaAlternateAction::Off && world->combat_mode(0) == Mode::Off,
            "alternation advances during fast-forward and recognizes the stop command");
    arena.stop_alternating();
    advance(30);
    require(!arena.alternating() && match.round() == 6 && world->combat_mode(0) == Mode::Off &&
                world->combat_ai_controller(1) == learning && configurations == 3,
            "stop finishes the comparison round and restores the configured modes");

    arena.publish(*world, settings, combat, "fast_forward");
    std::ifstream status_file(filesystem_io_path(profile / "arena-live.json"));
    nlohmann::json status;
    status_file >> status;
    const auto csv_path = profile / status.at("alternation").at("csv").get<std::string>();
    std::ifstream csv(filesystem_io_path(csv_path));
    std::string header, win, draw, extra;
    require(status.at("alternation").at("state") == "off" && std::getline(csv, header) && std::getline(csv, win) &&
                std::getline(csv, draw) && !std::getline(csv, extra) &&
                header.find("training_sim_seconds,self_play_sim_seconds") != std::string::npos &&
                win.find("\"learn\",\"elimination\",3,") != std::string::npos &&
                win.ends_with(",1.000,1.000,2.000,0.033,42,42,0,1,0,1,1,0,0,1") &&
                draw.find("\"draw\",\"time_limit\",5,") != std::string::npos &&
                draw.ends_with(",2.033,2.000,3.033,1.000,42,42,0,0,0,0,0,0,1,1"),
            "the CSV keeps exactly the two completed comparison outcomes with pre-reset stats and training times");
    std::cout << "Arena comparison fixture " << utf8_path(csv_path) << '\n';
}

static void combat_team_models(World &world, const fs::path &root) {
    using namespace combat_ai;
    const auto profile = root / "out/team-ai-models" / ("session-" + std::to_string(std::random_device{}()));
    const auto &factions = world.catalog().factions;
    require(factions.size() >= 3, "team model fixture requires three factions");
    Settings settings;
    settings.teams[factions[0].id].mode = Mode::Learn;
    settings.teams[factions[1].id].mode = Mode::Learn;
    settings.teams[factions[1].id].model = CombatModelId{WeightSet::Grokfast, {}};
    settings.teams[factions[2].id].mode = Mode::Frozen;
    CombatSession session;
    const CombatAiOptions options{.cpu = true};
    session.configure(world, root / "assets", profile, settings, options);
    auto *first = world.combat_ai_controller(0);
    auto *second = world.combat_ai_controller(1);
    require(session.error().empty() && first && second && first != second &&
                first == world.combat_ai_controller(2) && first->weight_set() == WeightSet::Standard &&
                second->weight_set() == WeightSet::Grokfast && world.combat_mode(2) == Mode::Frozen,
            "teams did not attach independent models and share the same selected identity");
    Sample frozen;
    frozen.actor = 902;
    frozen.faction = 2;
    frozen.engaged = true;
    frozen.mask = 1;
    first->tick(1, std::span(&frozen, 1));
    require(first->last_choice(frozen.actor) && !first->last_choice(frozen.actor)->credit,
            "a frozen team sharing a learning model created training credit");
    const auto train = [&](Learner &learner, int faction, std::uint64_t actor) {
        Sample sample;
        sample.actor = actor;
        sample.faction = faction;
        sample.engaged = true;
        sample.mask = 1;
        const auto initial = learner.digest();
        for (unsigned tick = 2; tick < 300 && !learner.stats().cpu_updates; ++tick) {
            learner.tick(tick, std::span(&sample, 1));
            const auto *choice = learner.choice(actor, tick);
            require(choice && choice->credit && learner.reward(choice->credit, .5f),
                    "a team model could not train its own decision");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        require(learner.stats().cpu_updates && learner.digest() != initial,
                "a team model did not update its independent weights");
    };
    train(*first, 0, 900);
    const auto standard_digest = first->digest();
    train(*second, 1, 901);
    require(first->digest() == standard_digest && session.save_now() &&
                fs::is_regular_file(filesystem_io_path(combat_checkpoint(profile))) &&
                fs::is_regular_file(filesystem_io_path(combat_checkpoint(profile, {WeightSet::Grokfast, {}}))),
            "team models did not save independently");
    const auto report = session.report(world);
    require(report["team_models"][factions[0].id]["weight_set"] == "standard" &&
                report["team_models"][factions[1].id]["weight_set"] == "grokfast" &&
                report["team_models"][factions[2].id]["mode"] == "frozen",
            "the match report did not identify each team's actual model");
    CombatModelLibrary library;
    library.use_profile(root / "assets", profile);
    const auto copy = library.duplicate({}, library.checkpoints({}).front(), "Independent team copy");
    settings.teams[factions[1].id].model = copy;
    settings.teams[factions[1].id].mode = Mode::Frozen;
    session.configure(world, root / "assets", profile, settings, options);
    second = world.combat_ai_controller(1);
    require(session.error().empty() && world.combat_ai_controller(0) == first && second && second != first &&
                second->weight_set() == first->weight_set() && second->digest() == standard_digest,
            "a same-family model copy did not load independently without disturbing another team");
    settings.teams[factions[1].id].model = CombatModelId{WeightSet::Standard, "deadbeefdeadbeef"};
    session.configure(world, root / "assets", profile, settings, options);
    require(!session.error().empty() && settings.teams[factions[1].id].model == copy &&
                world.combat_ai_controller(0) == first && world.combat_ai_controller(1) == second,
            "a missing team model replaced the working assignments");
    session.finish();
    world.attach_combat_ai(nullptr);
    fs::remove_all(filesystem_io_path(profile));
}

int main(int argc, char **argv) {
    try {
        if (argc != 3)
            throw std::runtime_error("Expected test name and project root");
        const std::string test = argv[1];
        const fs::path root = argv[2];
        if (test == "camera") {
            // At yaw zero the lens faces south: west is screen right. Check
            // the physical compass rather than only the camera's own axes.
            for (const auto metric : {h3::Geometry::Flat, h3::Geometry::Hyperbolic, h3::Geometry::Spherical}) {
                const h3::Space space(48, metric);
                for (const bool eye : {false, true}) {
                    CameraRig compass;
                    compass.target = space.from_fermi(0, 0, 2);
                    compass.yaw = 0;
                    compass.pitch = eye ? 0. : .5;
                    compass.distance = 8;
                    compass.first_person = eye;
                    const auto view = compass.view(space, 1.6);
                    const auto frame = space.frame(view.position);
                    const auto east = space.exp(view.position, space.unit(view.forward + frame.east * .1) * 10);
                    const auto west = space.exp(view.position, space.unit(view.forward - frame.east * .1) * 10);
                    const auto ep = CameraRig::project(east, view, 1600, 1000);
                    const auto wp = CameraRig::project(west, view, 1600, 1000);
                    require(ep.visible && wp.visible && wp.x > 800 && ep.x < 800,
                            "south-facing camera places west on screen right");
                    const auto ray = CameraRig::screen_ray(view, wp.x, wp.y, 1600, 1000);
                    require(space.dot(ray, space.unit(space.log(view.position, west))) > 1 - 1e-9,
                            "off-axis picking ray follows projected landmark");
                    require(CameraRig::movement_east(0, 1, 0) < 0 &&
                            CameraRig::movement_north(0, 0, 1) < 0,
                            "right strafe and forward use the camera compass");
                    const auto before = compass.target;
                    compass.move(space, 1, 0, 0);
                    require(space.dot(space.log(before, compass.target), space.frame(before).east) < 0,
                            "right camera pan follows screen right");
                    compass.orbit(10, 0);
                    require(compass.yaw > 0, "right look turns the lens toward screen right");
                    compass.toggle_free(space, 1.6);
                    const auto free_before = compass.view(space, 1.6);
                    compass.orbit(10, 0);
                    const auto free_after = compass.view(space, 1.6);
                    require(space.dot(free_after.forward, free_before.right) > 0,
                            "right free look turns toward screen right");
                }
            }
            // Both chart orientations must preserve the relationship among
            // the view, mouse look, strafe, picking and free flight. The
            // reflected case is used by source charts with east = -native X.
            for (const auto metric : {h3::Geometry::Flat, h3::Geometry::Hyperbolic, h3::Geometry::Spherical}) {
                const h3::Space space(48, metric);
                for (const bool reflected : {false, true}) {
                    CameraRig rig;
                    rig.reflected_chart = reflected;
                    rig.target = space.from_fermi(0, 0, 2);
                    rig.yaw = std::numbers::pi;
                    rig.pitch = 0;
                    rig.first_person = true;
                    const auto before = rig.view(space, 1.6);
                    const auto frame = space.frame(rig.target);
                    const auto strafe = frame.east * CameraRig::movement_east(rig.yaw, 1, 0, reflected) +
                                        frame.north * CameraRig::movement_north(rig.yaw, 1, 0, reflected);
                    require(space.dot(strafe, before.right) > .999999,
                            "right strafe follows the selected chart's screen right");
                    const auto landmark = space.exp(before.position, space.unit(before.forward + before.right * .2) * 10);
                    const auto projected = CameraRig::project(landmark, before, 1600, 1000);
                    const auto ray = CameraRig::screen_ray(before, projected.x, projected.y, 1600, 1000);
                    require(projected.visible && projected.x > 800 &&
                                space.dot(ray, space.unit(space.log(before.position, landmark))) > 1 - 1e-9,
                            "right-hand projection and picking agree in both chart orientations");
                    rig.orbit(10, 0);
                    const auto turned = rig.view(space, 1.6);
                    require(space.dot(turned.forward, before.right) > 0,
                            "positive look turns toward screen right in both chart orientations");
                    rig.toggle_free(space, 1.6);
                    const auto free_before = rig.view(space, 1.6);
                    rig.orbit(10, 0);
                    const auto free_after = rig.view(space, 1.6);
                    require(free_after.reflected_chart == reflected &&
                                space.dot(free_after.forward, free_before.right) > 0,
                            "free flight retains chart orientation and turns toward screen right");

                    if (!reflected) {
                        const auto marker = [&](double yaw) {
                            const auto point = space.offset(rig.target, 0, 0, 2., yaw);
                            const auto p = space.fermi(point), c = space.fermi(rig.target);
                            return north_up_atlas_coordinates({p[0] - c[0], p[1] - c[1]});
                        };
                        CameraRig heading;
                        heading.target = space.from_fermi(0, 0, 2);
                        heading.yaw = std::numbers::pi;
                        const auto north = marker(heading.yaw + std::numbers::pi);
                        heading.orbit(10, 0);
                        const auto clockwise = marker(heading.yaw + std::numbers::pi);
                        require(north[1] < 0 && north[0] * clockwise[1] - north[1] * clockwise[0] > 0,
                                "generic north-up atlas rotates clockwise with a right camera turn");
                        const auto chart = std::array{.23, -.47};
                        require(north_up_atlas_coordinates(north_up_atlas_coordinates(chart)) == chart,
                                "north-up atlas drawing and click coordinates are inverse");
                    }

                    CameraRig orbit;
                    orbit.reflected_chart = reflected;
                    orbit.focus(space.from_fermi(0, 0, 2), 8);
                    orbit.yaw = .4;
                    orbit.pitch = .5;
                    const auto orbit_view = orbit.view(space, 1.6);
                    const auto target = orbit.target;
                    const auto local_right = space.transport(orbit_view.position, target, orbit_view.right);
                    orbit.move(space, 1, 0, 0);
                    require(space.dot(space.log(target, orbit.target), local_right) > .99,
                            "orbit camera pans toward screen right for either chart");
                    const auto old_view = orbit.view(space, 1.6);
                    orbit.orbit(10, 0);
                    const auto new_view = orbit.view(space, 1.6);
                    require(space.dot(space.transport(new_view.position, old_view.position, new_view.forward),
                                      old_view.right) > 0,
                            "orbit camera turns toward screen right for either chart");
                }
            }
            // An invisible terrain range is skipped only if one actual clip
            // plane excludes every vertex; ranges retain the original order.
            for (const bool reflected : {false, true}) {
                h3::Space space(48);
                CameraRig rig;
                rig.reflected_chart = reflected;
                rig.first_person = true;
                rig.target = space.from_fermi(3., -2., 2.);
                rig.yaw = .71;
                rig.pitch = .12;
                auto camera = rig.view(space, 1.6);
                camera.projection_offset = {.13, -.09};
                const auto point = [&](double x, double y, double distance, double forward) {
                    return space.exp(camera.position,
                                     space.unit(camera.forward * forward + camera.right * x + camera.up * y) * distance);
                };
                std::vector<h3::Vec> points;
                std::vector<std::uint32_t> indices;
                std::mt19937 rng(8147);
                std::uniform_real_distribution<double> side(-6., 6.), vertical(-3., 3.), depth(1., 120.);
                for (int triangle = 0; triangle < 160; ++triangle) {
                    const double x = triangle == 0 ? 0. : triangle == 1 ? 6. : side(rng);
                    const double y = triangle < 2 ? 0. : vertical(rng);
                    const double d = triangle < 3 ? 10. : triangle == 3 ? .05 : depth(rng);
                    const double forward = triangle == 2 || (triangle > 3 && triangle % 4 == 0) ? -1. : 1.;
                    for (const auto offset : {std::array{-.025, -.025}, std::array{.025, -.025},
                                              std::array{0., .025}}) {
                        indices.push_back(static_cast<std::uint32_t>(points.size()));
                        points.push_back(point(x + offset[0], y + offset[1], d, forward));
                    }
                }
                const auto chunks = terrain_chunks(points, indices, 1);
                const TerrainClip clip(camera);
                require(chunks.size() == 160 && clip.visible(chunks[0]) && !clip.visible(chunks[1]),
                        "terrain clip keeps the center and rejects a remote side in either chart");
                const auto [near, far] = camera.inverse_depth_bounds();
                const double f = 1. / std::tan(camera.fov * .5);
                const double px = static_cast<float>(f / camera.aspect), py = static_cast<float>(f);
                const double ox = static_cast<float>(camera.projection_offset[0]);
                const double oy = static_cast<float>(camera.projection_offset[1]);
                const double a = static_cast<float>((near + far) / (near - far));
                const double b = static_cast<float>(2. / (near - far));
                for (const auto &chunk : chunks) {
                    if (clip.visible(chunk)) continue;
                    std::array<bool, 6> outside{true, true, true, true, true, true};
                    for (std::size_t i = chunk.first; i < chunk.first + chunk.count; ++i) {
                        const auto q = camera.coordinates(points[indices[i]]);
                        const double x = px * q[1] + ox * q[3], y = py * q[2] + oy * q[3];
                        const double z = a * q[3] - b * q[0], w = q[3];
                        const std::array distances{x + w, w - x, y + w, w - y, z + w, w - z};
                        for (std::size_t plane = 0; plane < outside.size(); ++plane)
                            outside[plane] &= distances[plane] < 0.;
                    }
                    require(std::any_of(outside.begin(), outside.end(), [](bool value) { return value; }),
                            "a culled terrain triangle lies wholly outside an actual clip plane");
                }
                h3::Space flat(48, h3::Geometry::Flat);
                auto flat_camera = camera;
                flat_camera.space = flat;
                require(TerrainClip(flat_camera).visible(chunks[1]),
                        "unqualified non-hyperbolic terrain falls back to a complete draw");
            }
            {
                // Stormglass uses the opposite source-to-native chart: its
                // northwest Archive must remain left of its northeast tower.
                const h3::Space space(256.);
                const auto west = stormglass::source(2284.8444, 1732.07878, 1190.37988);
                const auto east = stormglass::source(2302.73698, 1387.33757, 1194.98206);
                CameraRig rig;
                rig.focus(space.from_fermi(0., -12.), 485.);
                rig.yaw = std::numbers::pi + .12;
                rig.pitch = .71;
                rig.far_distance = 1100.;
                const auto view = rig.view(space, 1.6);
                const auto first = CameraRig::project(space.from_fermi(west.east, west.north, west.height), view, 1440, 900);
                const auto second = CameraRig::project(space.from_fermi(east.east, east.north, east.height), view, 1440, 900);
                require(first.visible && second.visible && first.x < second.x,
                        "ordinary Stormglass camera retains source-backed west-to-east landmark order");
            }
            h3::Space h(30);
            CameraRig rig;
            rig.target = h.point(23, .8, 4);
            for (int i = 0; i < 1000; ++i) {
                if (i == 0)
                    rig.toggle_free(h, 1.6);
                rig.move(h, .02, .006, .012);
                rig.look(.0007, -.0002);
                auto camera = rig.view(h, 1.6);
                require(h3::valid(camera.position), "free camera remains valid H3 point");
                for (auto v : {camera.right, camera.up, camera.forward}) {
                    require(std::abs(h3::dot(camera.position, v)) < 1e-8, "camera frame remains tangent");
                    require(std::abs(h3::norm(v) - 1) < 1e-8, "camera axes retain norm");
                }
                require(std::abs(h3::dot(camera.right, camera.forward)) < 1e-8, "camera remains orthogonal");
            }
            rig.toggle_free(h, 1.6);
            auto camera = rig.view(h, 1.6);
            auto p = CameraRig::project(rig.target, camera, 1600, 1000);
            require(p.visible && std::abs(p.x - 800) < 1e-7 && std::abs(p.y - 500) < 1e-7,
                    "orbit projection centers the intrinsic target");
            const double lens = std::tan(camera.fov * .5) * camera.aspect;
            const auto beyond_edge = [&](double side, double distance) {
                const auto ray = h.unit(camera.forward + camera.right * (side * 1.25 * lens));
                return h.exp(camera.position, ray * distance);
            };
            const OpenFrustum hyperbolic(camera);
            for (const double side : {-1., 1.}) {
                const auto overhang = beyond_edge(side, 2.);
                require(!CameraRig::project(overhang, camera, 1600, 1000).visible &&
                            hyperbolic.intersects(camera.coordinates(overhang), 1. / h.radius()),
                        "a nearby unit stays submitted while its body crosses either screen edge");
                require(!hyperbolic.intersects(camera.coordinates(beyond_edge(side, 18.)), 1. / h.radius()),
                        "an entirely off-screen model can still be culled");
            }
            rig.collision_distance = 1.05;
            const auto close_view = rig.obstructed_character_view(h, 1.6, false);
            require(close_view && !rig.first_person &&
                        h.dist(close_view->position, h.offset(rig.target, 0, .50, 0)) < 1e-5,
                    "an obstructed character orbit draws from the native eye and retains the requested mode");
            const auto up = h.up(close_view->position);
            require(std::abs(h.dot(close_view->forward, up) - std::sin(rig.aim_elevation(false))) < 1e-8,
                    "the obstructed view follows the same pitch as the player's aim");
            rig.collision_distance = 8.;
            require(!rig.obstructed_character_view(h, 1.6, false),
                    "clearance restores the ordinary orbit");
            for (const auto metric : {h3::Geometry::Hyperbolic, h3::Geometry::Flat, h3::Geometry::Spherical}) {
                const h3::Space space(48, metric);
                CameraRig aiming;
                aiming.focus(space.from_fermi(12, -9, 1.15), 7.3);
                aiming.pitch = .17;
                const auto low_boom = aiming.view(space, 1.6);
                aiming.orbit(0, -1000);
                const auto upward = aiming.view(space, 1.6);
                require(std::abs(aiming.aim_elevation(false) - CameraRig::maximum_aim_elevation) < 1e-10 &&
                            space.dist(low_boom.position, upward.position) < 1e-7,
                        "third person aims steeply upward without lowering its boom into the ground");
                require(space.dot(space.transport(low_boom.position, aiming.target, upward.forward),
                                  space.frame(aiming.target).up) > .8,
                        "the native third-person lens follows upward look input in every metric");
                for (const auto axis : {upward.right, upward.up, upward.forward})
                    require(std::abs(space.norm(axis) - 1) < 1e-8 &&
                                std::abs(space.flat() ? axis.t : space.dot(upward.position, axis)) < 1e-8,
                            "upward third-person view retains a native orthonormal tangent frame");
                aiming.toggle_first_person();
                aiming.orbit(0, -1000);
                require(std::abs(aiming.aim_elevation(false) - CameraRig::maximum_aim_elevation) < 1e-10,
                        "first and third person share their upward aim limit");
            }
            for (const bool first_person : {false, true}) {
                CameraRig riding;
                riding.focus(h.point(12, .4, 1.15), 7.3);
                if (first_person)
                    riding.toggle_first_person();
                riding.pitch = first_person ? .6 : .33;
                const double elevation = riding.aim_elevation(false);
                riding.set_mounted(true);
                require(!riding.first_person && riding.distance == 7.3 &&
                            std::abs(riding.aim_elevation(false) - elevation) < 1e-10,
                        "mounting selects third person and preserves look elevation and zoom");
                require(!riding.toggle_first_person() && !riding.first_person,
                        "the view toggle cannot enter first person while mounting or riding");
                riding.orbit(8, -30);
                const double ridden_elevation = riding.aim_elevation(false);
                riding.set_mounted(true);
                require(std::abs(riding.aim_elevation(false) - ridden_elevation) < 1e-10,
                        "repeated mounted synchronization preserves the rider's camera controls");
                riding.collision_distance = .4;
                require(!riding.obstructed_character_view(h, 1.6, false),
                        "a mounted camera never falls back to an eye view under obstruction");
                riding.set_mounted(false);
                require(riding.first_person == first_person &&
                            std::abs(riding.aim_elevation(false) - ridden_elevation) < 1e-10,
                        "dismounting restores the prior view mode with continuous look elevation");
                riding.set_mounted(true);
                riding.focus(h3::origin(), 20);
                riding.set_mounted(false);
                require(!riding.first_person, "changing the observed body clears the previous rider's view override");
            }
            for (const bool first_person : {false, true}) {
                CameraRig character;
                const auto start = h.point(40, .22);
                character.focus(h.lift(start, 3), 9);
                if (first_person)
                    character.toggle_first_person();
                const auto forward = h.frame(start, .84).north;
                character.yaw = .84 + std::numbers::pi;
                for (int i = 1; i <= 80; ++i) {
                    const auto base = h.exp(start, forward * (i * .25));
                    const auto eye = h.lift(base, 3 + .25 * std::sin(i * .15));
                    const auto actual = h.frame(eye, character.yaw_at(h, eye)).north * -1;
                    require(h.dot(actual, h.transport(start, base, forward)) > 1 - 1e-11,
                            "held hyperbolic camera heading is parallel transported on the ground path");
                    character.track(h, eye, true);
                }
            }
            const h3::Space sphere(96, h3::Geometry::Spherical);
            const h3::Space flat(0, h3::Geometry::Flat);
            for (const auto &space : {flat, h, sphere}) {
                CameraRig flight;
                flight.toggle_free(space, 1.6);
                const auto start = flight.view(space, 1.6);
                const auto travel = [&](CameraRig copy, int speed_direction, double right, double forward) {
                    copy.fly(space, right, 0, forward, 3., speed_direction);
                    return space.dist(start.position, copy.view(space, 1.6).position);
                };
                require(std::abs(travel(flight, 0, 1, 1) - 3.) < 1e-8 &&
                            std::abs(travel(flight, 1, 1, 0) - 9.) < 1e-8 &&
                            std::abs(travel(flight, -1, 1, 0) - 1.) < 1e-8,
                        "free flight normalizes diagonals and applies threefold speed changes in native metres");
                const auto marker = space.exp(start.position, start.forward * 20 + start.right * 2);
                const auto before = CameraRig::project(marker, start, 1600, 1000);
                flight.zoom(std::numbers::ln2, 5.);
                const auto zoomed = flight.view(space, 1.6);
                const auto after = CameraRig::project(marker, zoomed, 1600, 1000);
                require(before.visible && after.visible && std::abs(after.x - 800 - (before.x - 800) * 2) < 1e-8 &&
                            space.dist(start.position, zoomed.position) < 1e-6 &&
                            std::abs(travel(flight, 0, 1, 0) - 1.5) < 1e-8,
                        "flight zoom magnifies the view at a fixed position and scales movement with the lens");
                flight.zoom(-std::numbers::ln2, 5.);
                require(std::abs(flight.view(space, 1.6).fov - start.fov) < 1e-10,
                        "equal and opposite zoom restores the original field of view");
                flight.toggle_free(space, 1.6);
                require(std::abs(flight.view(space, 1.6).fov - start.fov) < 1e-10,
                        "returning to the orbit camera restores its normal lens");
            }
            CameraRig flat_rig;
            flat_rig.focus(flat.from_fermi(90, -90, 6), 52);
            const auto flat_camera = flat_rig.view(flat, 1.6);
            const auto flat_target = CameraRig::project(flat_rig.target, flat_camera, 1600, 1000);
            require(flat_target.visible && std::abs(flat_target.x - 800) < 1e-7 &&
                        std::abs(flat_target.y - 500) < 1e-7,
                    "flat orbit and overlays use relative Cartesian projection away from the origin");
            CameraRig spherical;
            spherical.map_radius = 60;
            spherical.overview(sphere.lift(h3::origin(), 4), sphere);
            spherical.overview_insets = {.33, .25};
            spherical.orbit(0, 0);
            const auto overview = spherical.view(sphere, 1.6);
            for (const auto [width, height] : {std::array{720, 1000}, std::array{960, 640}, std::array{1600, 1000}}) {
                const auto view = spherical.view(sphere, static_cast<double>(width) / height);
                for (int i = 0; i < 24; ++i) {
                    const auto edge = CameraRig::project(sphere.point(60, i * std::numbers::pi / 12, 4),
                                                         view, width, height);
                    require(edge.visible && edge.x > .33 * width && edge.x < width &&
                                edge.y > .25 * height && edge.y < height,
                            "spherical overview fits the map rim beside the HUD after neutral orbit input");
                }
            }
            spherical.orbit(.1, -.1);
            require(std::abs(spherical.view(sphere, 1.6).fov - overview.fov) < .001,
                    "small orbit changes keep the overview lens continuous");
            const double overview_distance = spherical.distance;
            spherical.distance = .8501 * sphere.radius();
            const double wide = spherical.view(sphere, 1.6).fov;
            spherical.distance = .8499 * sphere.radius();
            const double narrower = spherical.view(sphere, 1.6).fov;
            require(wide >= narrower && wide - narrower < .002,
                    "spherical zoom blends the overview lens across the old cutoff");
            spherical.distance = overview_distance;
            spherical.toggle_free(sphere, 1.6);
            spherical.move(sphere, .2, .1, 1);
            const auto eye = spherical.view(sphere, 1.6);
            for (auto axis : {eye.right, eye.up, eye.forward})
                require(std::abs(sphere.dot(eye.position, axis)) < 1e-10 &&
                            std::abs(sphere.norm(axis) - 1) < 1e-10,
                        "spherical free flight transports an orthonormal frame");
            const auto ahead = sphere.exp(eye.position, eye.forward * 10);
            const auto center = CameraRig::project(ahead, eye, 1600, 1000);
            require(center.visible && std::abs(center.x - 800) < 1e-8 && std::abs(center.y - 500) < 1e-8,
                    "spherical camera ray projects to the center");
            require(!CameraRig::project(sphere.exp(eye.position, eye.forward * 151), eye, 1600, 1000).visible,
                    "spherical projection clips the far hemisphere");
            const auto lifted = sphere.lift(h3::origin(), 4);
            const auto vertical = sphere.frame(lifted);
            const Camera full{lifted, vertical.east, vertical.north, vertical.up, .87, 1.6, sphere, {}, true};
            const h3::Vec opposite{-1, 0, 0, 0};
            const auto far_ground = CameraRig::project(opposite, full, 1600, 1000);
            require(full.coordinates(opposite)[0] < 0 && far_ground.visible &&
                        std::abs(far_ground.x - 800) < 1e-8 && std::abs(far_ground.y - 500) < 1e-8,
                    "closed spherical projection sees opposite ground along a native upward ray");
            const SphericalFrustum frustum(full);
            const auto side_ray = sphere.unit(full.forward + full.right * (1.16 * full.aspect * std::tan(full.fov * .5)));
            const auto edge = sphere.exp(full.position, side_ray * (std::numbers::pi * sphere.radius() - 5));
            require(!CameraRig::project(edge, full, 1600, 1000).visible &&
                        frustum.intersects(full.coordinates(edge), 1.2),
                    "far spherical model touching the viewport survives an off-screen center");
            const auto size_at = [&](double distance) {
                return frustum.projected_diameter(full.coordinates(sphere.exp(full.position, full.forward * distance)),
                                                  1, 1000);
            };
            const double midway = std::numbers::pi * sphere.radius() * .5;
            require(size_at(7) > 4 * size_at(midway) && size_at(2 * midway - 7) > 4 * size_at(midway),
                    "spherical detail returns for large near and antipodal projections");
            for (const bool first_person : {false, true}) {
                CameraRig globe;
                globe.map_radius = std::numbers::pi * sphere.radius();
                globe.focus(sphere.point(globe.map_radius - 2, .55, 2), 9);
                if (first_person)
                    globe.toggle_first_person();
                const auto start = sphere.ground(globe.target);
                const auto forward = sphere.unit(sphere.log(start, opposite));
                const auto basis = sphere.frame(start);
                globe.yaw = std::atan2(-sphere.dot(forward, basis.east), -sphere.dot(forward, basis.north));
                for (int i = 1; i <= 18; ++i) {
                    const auto before = globe.view(sphere, 1.6);
                    const auto base = sphere.exp(start, forward * (i * .25));
                    const auto at = sphere.lift(base, 2 + i * .005);
                    const auto direction = sphere.frame(at, globe.yaw_at(sphere, at)).north * -1;
                    require(sphere.dot(direction, sphere.transport(start, base, forward)) > .999999,
                            "input at the next native foot preserves camera forward");
                    globe.track(sphere, at);
                    const auto after = globe.view(sphere, 1.6);
                    require(sphere.dot(sphere.transport(before.position, after.position, before.forward),
                                       after.forward) > .9999,
                            "first- and third-person views carry their heading through the pole");
                }
            }
            const auto catalog = load_catalog(root / "assets", root / "user");
            const auto recipe = std::find_if(catalog.maps.begin(), catalog.maps.end(), [](const MapRecipe &map) {
                return map.geometry == h3::Geometry::Spherical;
            });
            require(recipe != catalog.maps.end(), "catalog exposes a spherical battlefield");
            const Terrain terrain(*recipe, 8147);
            for (const auto xy : {std::array{0., 0.}, std::array{-.27, .33}, std::array{.92, -.14}}) {
                const auto target = terrain.overview_point(xy[0], xy[1]);
                const auto shown = terrain.overview_coordinates(target);
                require(std::hypot(shown[0] - xy[0], shown[1] - xy[1]) < 1e-8,
                        "watch atlas drag and marker agree on both hemispheres");
            }
            const auto edge_target = terrain.overview_coordinates(terrain.overview_point(1.4, -.5));
            require(std::abs(std::hypot(edge_target[0], edge_target[1]) - .999999) < 1e-8,
                    "dragging off the atlas stays at the mapped rim");
            World world(catalog, terrain, false);
            const auto actor = world.spawn("core:swordsman", 0, terrain.surface(h3::origin()));
            require(static_cast<bool>(actor), "native spherical actor is available for picking");
            const auto point = terrain.space().offset(world.inspect(actor)->position, 0, 8, 0);
            const auto axes = terrain.space().frame(point);
            const Camera overhead{point, axes.east, axes.north, axes.up * -1, .87, 1.6, terrain.space(), {.3, -.2}};
            const auto actor_screen = CameraRig::project(world.inspect(actor)->position, overhead, 1600, 1000);
            require(actor_screen.visible && std::abs(actor_screen.x - 1040) < 1e-8 &&
                        std::abs(actor_screen.y - 600) < 1e-8,
                    "off-axis spherical projection places the forward ray in the open viewport");
            require(pick_object(world, overhead, actor_screen.x, actor_screen.y, 1600, 1000) == actor,
                    "spherical picking follows the shifted renderer projection");
            std::vector<WeatherVertex> precipitation;
            const auto before_weather = world.digest();
            sample_weather(world, overhead, 3, Weather::Snow, 1600, 1000, true, precipitation);
            require(!precipitation.empty() && precipitation.size() <= 21 * 21 * 6,
                    "snow projects into the spherical camera with a bounded batch");
            const auto initial_flake = precipitation.front().clip;
            sample_weather(world, overhead, 4, Weather::Snow, 1600, 1000, true, precipitation);
            require(!precipitation.empty() && precipitation.front().clip != initial_flake, "snow falls with time");
            sample_weather(world, overhead, 4, Weather::Rain, 1600, 1000, true, precipitation);
            require(!precipitation.empty() && precipitation.size() <= 25 * 25 * 6, "rain projects streaks");
            sample_weather(world, overhead, 4, Weather::Clear, 1600, 1000, true, precipitation);
            require(precipitation.empty() && world.digest() == before_weather,
                    "weather clears without mutating the simulation");

            const std::array shelter{
                PropPlacement{"core:road_shrine", "Weather shelter", terrain.surface(h3::origin())}};
            World sheltered(catalog, terrain, false, 1, std::span(shelter), false);
            const auto &shrine = sheltered.objects().front();
            const auto &space = terrain.space();
            const auto shelter_eye = space.offset(shrine.position, 0, 1.62, -.8);
            const auto inside = space.frame(shelter_eye);
            const Camera doorway{shelter_eye, inside.east * -1, inside.up, inside.north, 1.13, 1.6, space};
            for (const auto weather : {Weather::Snow, Weather::Rain}) {
                std::size_t covered = 0, open = 0;
                for (double time : {1., 2., 3., 4., 5.}) {
                    sheltered.set_prop_enabled(shrine.handle, true);
                    sample_weather(sheltered, doorway, time, weather, 1600, 1000, true, precipitation);
                    covered += precipitation.size();
                    sheltered.set_prop_enabled(shrine.handle, false);
                    sample_weather(sheltered, doorway, time, weather, 1600, 1000, true, precipitation);
                    open += precipitation.size();
                }
                require(covered > 0 && covered < open,
                        "a roof excludes indoor precipitation while weather remains visible through the doorway");
            }
        } else if (test == "recipes") {
            auto c = load_catalog(root / "assets", root / "user");
            std::set<std::uint64_t> sounds;
            for (auto &[id, r] : c.visuals) {
                auto vertices = evaluate_mesh(r);
                require(vertices.size() > 20 && vertices.size() <= 120000,
                        "recipe generated bounded solid mesh");
                for (auto &v : vertices)
                    require(std::isfinite(v.x + v.y + v.z + v.nx + v.ny + v.nz),
                            "procedural vertices finite");
                (void)id;
            }
            for (auto &[id, r] : c.sounds) {
                auto data = synthesize(r, 9137);
                require(data.size() == static_cast<std::size_t>(std::ceil(r.duration * audio_rate)),
                        "recipe duration exact");
                double energy = 0, peak = 0;
                std::uint64_t hash = 0;
                for (float x : data) {
                    energy += x * x;
                    peak = std::max(peak, std::abs(static_cast<double>(x)));
                    hash = hash * 1099511628211ULL + static_cast<std::uint64_t>((x + 1) * 65536);
                }
                require(energy / data.size() > .00001 && peak <= .951,
                        "procedural sound is non-silent and bounded");
                sounds.insert(hash);
                (void)id;
            }
            require(sounds.size() == c.sounds.size(), "sound recipes produce distinct signals");
            const auto bank = load_audio_bank(root / "assets");
            require(bank.size() == 270 && bank.at("siege-flight").loop && bank.at("siege-stone-roll").loop &&
                        bank.at("arcane-charge-held").loop &&
                        bank.at("torch-flicker").loop &&
                        bank.at("sneak-detected").placement == AudioPlacement::Moving &&
                        bank.at("arrow-hit-plate").samples.size() == 17760 &&
                        bank.at("menu-confirm").placement == AudioPlacement::Listener &&
                        bank.at("menu-adjust").placement == AudioPlacement::Listener &&
                        bank.at("coppermere-capture").placement == AudioPlacement::Listener &&
                        bank.at("coppermere-assault").placement == AudioPlacement::Listener &&
                        bank.at("coppermere-defense").placement == AudioPlacement::Listener &&
                        bank.at("step-road").samples.size() <= audio_rate / 5,
                    "native bank loads flight, fire, plate impact and listener cues");
            for (const auto kind : std::span(ability_kind_names).subspan(1)) {
                const auto prefix = "ability-" + std::string(kind);
                require(bank.contains(prefix + "-cast") && bank.contains(prefix + "-impact"),
                        "each class ability has cast and impact audio");
            }
            require(bank.at("ability-camouflage-cast").placement == AudioPlacement::Listener &&
                        bank.at("sneak-enter").placement == AudioPlacement::Listener &&
                        bank.at("sneak-vanish").placement == AudioPlacement::Listener,
                    "concealment feedback stays local to the player");
            sounds.clear();
            for (const auto &[id, clip] : bank) {
                double peak = 0, energy = 0;
                std::uint64_t hash = 0;
                for (const auto x : clip.samples) {
                    require(std::isfinite(x), "layered sound sample is finite");
                    peak = std::max(peak, std::abs(static_cast<double>(x)));
                    energy += x * x;
                    hash = hash * 1099511628211ULL + static_cast<std::uint64_t>((x + 1) * 65536);
                }
                require(peak <= .951 && energy / clip.samples.size() > .00001, id.c_str());
                sounds.insert(hash);
            }
            require(sounds.size() == bank.size(), "layered bank produces distinct audio for every cue");
            const h3::Space space(30);
            const auto p = space.point(52, .7, 3);
            const auto axes = space.frame(p, 1.3);
            const Camera listener{p, axes.east, axes.up, axes.north};
            const auto right = spatial_cue(space, listener, space.exp(p, axes.east * 10));
            const auto left = spatial_cue(space, listener, space.exp(p, axes.east * -10));
            require(right.gain[1] > right.gain[0] * 3 && left.gain[0] > left.gain[1] * 3 &&
                        right.delay[0] > right.delay[1] && left.delay[1] > left.delay[0],
                    "transported listener uses opposite stereo gains and far-ear delays on either side");
            const auto front = spatial_cue(space, listener, space.exp(p, axes.north * 10));
            const auto behind = spatial_cue(space, listener, space.exp(p, axes.north * -10));
            const auto far = spatial_cue(space, listener, space.exp(p, axes.north * 100));
            require(front.filter[0] > behind.filter[0] && far.gain[0] < .15 * front.gain[0],
                    "native audio makes rear events duller and distant events substantially quieter");
            const auto near_torch = spatial_cue(space, listener, space.exp(p, axes.east * 3), 11);
            const auto outside_torch = spatial_cue(space, listener, space.exp(p, axes.east * 13), 11);
            const auto behind_cover = spatial_cue(space, listener, space.exp(p, axes.east * 3), 11, 1);
            require(near_torch.gain[1] > near_torch.gain[0] && outside_torch.gain[1] == 0 &&
                        behind_cover.gain[1] < .5 * near_torch.gain[1] &&
                        behind_cover.filter[1] < near_torch.filter[1],
                    "close flame range and solid cover shape positional audio");
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
            SDL_Init(SDL_INIT_AUDIO);
            {
                Audio title(root / "assets");
                title.capture(true);
                title.emit({"arrow-hit-plate"});
                title.emit({"menu-focus"});
                title.emit({"menu-confirm"});
                title.emit({"menu-back"});
                title.emit({"menu-adjust"});
                title.pump_title(256);
                require(title.stats().played == 4 && title.stats().voices == 4 && title.stats().active_sources == 0 &&
                            title.stats().music.position_frames == 256 && title.stats().music.tracks == 3,
                        "title plays its score and listener cues without a battlefield");
                title.muted = true;
                title.emit({"menu-confirm"});
                title.pump_title(256);
                require(title.stats().played == 4 && title.stats().voices == 0 &&
                            title.stats().music.position_frames == 512,
                        "title mute clears cues while preserving score timing");
            }
            {
                auto recipe = c.maps.front();
                recipe.radius = 60;
                recipe.area_scale = 1;
                recipe.keep_scale = 1;
                recipe.keep_ring_fraction = 0;
                recipe.relief = 0;
                recipe.rolling_hills = false;
                Terrain terrain(recipe, 8147, 48, 19);
                World world(c, terrain, false);
                const auto &h = terrain.space();
                const auto at = terrain.surface(h3::origin());
                const auto eye = h.offset(at, 0, 1.65, 0);
                const auto frame = h.frame(eye);
                const Camera mix_listener{eye, frame.east, frame.up, frame.north, .87, 1, h};
                Audio audio(c, root / "assets");
                audio.capture(true);
                const std::array emitters{AudioEmitter{"siege-stone-roll", at, 42, .8f, 27, 6, 1, false}};
                audio.pump(world, mix_listener, emitters, 1600);
                require(audio.stats().active_sources == 1 && audio.stats().voices == 1,
                        "native mixer admits the rolling stone loop");
                audio.pump(world, mix_listener, {}, 6400);
                require(audio.stats().active_sources == 0 && audio.stats().voices == 0,
                        "removing a rolling emitter fades and retires the loop");
                audio.pump(world, mix_listener, emitters, 1600);
                audio.muted = true;
                audio.pump(world, mix_listener, emitters, 1600);
                require(audio.stats().active_sources == 0 && audio.stats().voices == 0,
                        "mute clears active moving loops and queued output");
                audio.muted = false;
                const auto played = audio.stats().played;
                audio.emit({"arrow-hit-plate", at});
                audio.pump(world, mix_listener, {}, 1600);
                require(audio.stats().played == played + 1 && audio.stats().voices == 1,
                        "one arrow contact admits one positional impact voice");
                audio.pump(world, mix_listener, {}, audio_rate);
                require(audio.stats().played == played + 1 && audio.stats().voices == 0,
                        "the arrow impact finishes without replaying");

                world.reinforce_rate = 0;
                std::array<Handle, 3> company_actors;
                for (int i = 0; i < 3; ++i) {
                    company_actors[i] = world.spawn("core:swordsman", 0, terrain.surface(h.offset(at, 2 * (i - 1), 0, 0)));
                    require(static_cast<bool>(company_actors[i]),
                            "audio fixture deploys an actual melee company");
                }
                const auto opponent = world.spawn("core:swordsman", 1, terrain.surface(h.offset(at, 0, 0, 12)));
                require(opponent && world.set_relation(0, 1, -1, true),
                        "audio fixture admits a visible enemy before any melee contact");
                const auto far_eye = h.offset(at, -34, 2, 0);
                const auto far_axes = h.frame(far_eye);
                const Camera far_listener{far_eye, far_axes.east, far_axes.up, far_axes.north, .87, 1, h};
                AudioScene scene;
                MotionHistory motion;
                scene.reset(world);
                auto hear_melee = [&]() {
                    const auto sources = scene.sources(audio, world, motion, far_listener, 1, false);
                    return std::any_of(sources.begin(), sources.end(),
                                       [](const auto &source) { return source.cue == "battle-distant-melee"; });
                };
                auto tick = [&]() {
                    motion.begin_step(world);
                    world.step();
                    motion.end_step(world);
                    scene.step(audio, world, motion, far_listener);
                };
                tick();
                const auto company = world.squads().front();
                require(company.members.size() == 3 && company.engagement && !hear_melee(),
                        "spotting a hostile company leaves the distant melee loop silent");
                world.ai = false;
                const auto leader = company_actors[1];
                for (int i = 0; i < 16; ++i)
                    tick();
                const auto front = terrain.surface(h.offset(world.inspect(leader)->position, 0, 0, 1.75));
                require(world.teleport(opponent, front), "enemy closes to the melee company's native reach");
                require(world.use_primary(leader, opponent), "a native attack is admitted after spawn recovery");
                bool crowd = false;
                for (int i = 0; i < 45 && !crowd; ++i) {
                    tick();
                    crowd = hear_melee();
                }
                require(crowd && world.stats().blade_contacts + world.stats().shield_blocks > 0,
                        "distant crowd loop begins after a native blade or shield contact");
                world.combat = false;
                require(!hear_melee(), "ceasing combat removes the distant crowd emitter");

                AudioScene replaced_scene;
                {
                    const std::array props{PropPlacement{"core:spooky_bat", "Departing bat", h.offset(at, 0, 2, 0)}};
                    const World departing(c, terrain, false, 12, std::span(props), false);
                    replaced_scene.reset(departing);
                }
                const World replacement(c, terrain, false, 12, std::span<const PropPlacement>{}, false);
                const auto fresh_sources = replaced_scene.sources(audio, replacement, motion, mix_listener, 1, false);
                require(std::any_of(fresh_sources.begin(), fresh_sources.end(),
                                    [](const auto &source) { return source.cue == "wind-ridge"; }),
                        "the audio observer binds to replacement terrain without reading retired prop indices");

                World casting(c, terrain, false, 12, std::span<const PropPlacement>{}, false);
                casting.ai = false;
                const auto mage = casting.spawn("core:arcanist", 0, at);
                require(mage && casting.possess(mage), "charge audio fixture possesses an Arcanist");
                AudioScene cast_scene;
                MotionHistory cast_motion;
                const auto cast_tick = [&] {
                    cast_motion.begin_step(casting);
                    casting.step();
                    cast_motion.end_step(casting);
                    cast_scene.step(audio, casting, cast_motion, mix_listener);
                };
                const auto charge_source = [&](bool paused = false) -> std::optional<AudioEmitter> {
                    const auto sources = cast_scene.sources(audio, casting, cast_motion, mix_listener, 1, paused);
                    const auto match = [](const AudioEmitter &source) { return source.cue == "arcane-charge-held"; };
                    require(std::ranges::count_if(sources, match) <= 1, "one held loop per charging actor");
                    const auto it = std::ranges::find_if(sources, match);
                    return it == sources.end() ? std::nullopt : std::optional{*it};
                };
                for (int i = 0; i < 20; ++i)
                    cast_tick();
                require(!charge_source(), "an idle Arcanist emits no charge loop");
                casting.player_intent({.primary = true, .facing = true});
                cast_tick();
                const auto low = charge_source();
                require(low && low->source == mage.ref && low->centered, "the possession charge is centered and keyed to the caster");
                for (int i = 0; i < 30; ++i)
                    cast_tick();
                const auto high = charge_source();
                require(high && high->source == low->source && high->gain > low->gain && high->rate > low->rate &&
                            !charge_source(true), "charge ramps the same loop and pause removes it from the mix");
                casting.player_intent({.facing = true});
                cast_tick();
                require(!charge_source() && casting.stats().shots == 1, "releasing the bolt retires the held loop");
            }
            SDL_Quit();
        } else if (test == "music") {
            music_playback(root / "assets");
        } else if (test == "input_settings") {
            // A slow native step may exceed the draw budget, but it must finish.
            // Pending steps then make progress on later frames without being lost.
            using namespace std::chrono_literals;
            const auto origin = FrameStepBudget::Clock::time_point{};
            unsigned pending = 5, completed = 0, frames = 0;
            while (pending && frames < 5) {
                auto now = origin + frames * 100ms;
                const FrameStepBudget budget(now);
                unsigned this_frame = 0;
                while (pending && !budget.should_yield(this_frame, now)) {
                    --pending;
                    ++completed;
                    ++this_frame;
                    now += 12ms;
                }
                require(this_frame == 1, "an overloaded frame yields after its completed native step");
                ++frames;
            }
            const FrameStepBudget budget(origin);
            require(completed == 5 && pending == 0 && !budget.should_yield(0, origin + 100ms) &&
                        !budget.should_yield(1, origin + 7ms) && budget.should_yield(1, origin + 8ms),
                    "the frame budget preserves pending steps and permits progress even after a slow frame");
            Input input;
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = SDL_SCANCODE_W;
            input.event(event, false);
            require(input.down(Action::Forward), "semantic movement key");
            input.event(event, true);
            require(!input.down(Action::Forward), "captured keyboard clears movement");
            for (const auto [key, action] : {std::pair{SDL_SCANCODE_UP, Action::Forward},
                                            std::pair{SDL_SCANCODE_RSHIFT, Action::Sprint},
                                            std::pair{SDL_SCANCODE_RCTRL, Action::Secondary}}) {
                event.key.scancode = key;
                input.event(event, false);
                require(input.flight_down(action) && !input.down(action), "free flight admits its alternate keys");
                input.event(event, true);
                require(!input.flight_down(action), "captured keyboard clears the free-flight keys");
            }
            event.key.scancode = SDL_SCANCODE_W;
            input.rebind(Action::Possess);
            require(input.event(event, true), "binding editor captures key");
            require(input.binding(Action::Possess) == SDL_SCANCODE_W &&
                        input.binding(Action::Forward) == SDL_SCANCODE_P,
                    "conflicting binding swaps rather than doubles actions");
            require(!input.down(Action::Forward) && !input.pressed(Action::Possess),
                    "rebinding emits no gameplay action");
            require(!input.uses_key(SDL_SCANCODE_F11) && input.set_binding(Action::Inspect, SDL_SCANCODE_F11) &&
                        input.uses_key(SDL_SCANCODE_F11),
                    "F11 remains available for custom bindings");
            event.key.scancode = SDL_SCANCODE_F8;
            require(input.fast_forward_requested(event), "F8 toggles fast-forward for a new profile");
            event.key.repeat = true;
            require(!input.fast_forward_requested(event), "holding the switch does not immediately toggle it back");
            event.key.repeat = false;
            input.rebind(Action::FastForward);
            require(!input.fast_forward_requested(event) && input.event(event, true),
                    "the binding editor receives the fast-forward shortcut while editing");
            require(input.set_binding(Action::FastForward, SDL_SCANCODE_F9), "fast-forward can be rebound");
            Settings original;
            original.speed = 2;
            original.ai_test_speed = 20;
            original.master = .31f;
            original.music = .63f;
            original.width = 1280;
            original.fullscreen = true;
            original.curvature = {CurvatureMode::Spherical, 92};
            original.character_first_person = true;
            original.weather = Weather::Rain;
            original.combat_ai_mode = combat_ai::Mode::Learn;
            original.combat_ai_model = {combat_ai::WeightSet::Grokfast, "1234567890abcdef"};
            original.teams["test:first"].model = CombatModelId{combat_ai::WeightSet::Standard, "abcdef0123456789"};
            original.teams["test:second"].mode = combat_ai::Mode::Frozen;
            apply_preset(original.graphics, GraphicsPreset::High);
            original.graphics.scene.resolution_percent = 82;
            original.graphics.frame_limit = 90;
            original.show_fps = false;
            require(matching_preset(original.graphics) == GraphicsPreset::Custom, "a manual graphics edit displays Custom");
            auto path = root / "out/tests/settings with spaces.json";
            original.save(path, input);
            Settings restored;
            Input bindings;
            require(restored.load(path, bindings) == SettingsLoad::Loaded, "saved profile is present");
            require(restored.error.empty() && restored.speed == 2 && restored.ai_test_speed == 20 &&
                        restored.curvature == original.curvature &&
                        restored.fullscreen && restored.width == 1280 &&
                        restored.character_first_person && restored.weather == Weather::Rain &&
                        restored.combat_ai_mode == combat_ai::Mode::Learn &&
                        restored.combat_ai_model == original.combat_ai_model &&
                        restored.teams["test:first"].model == original.teams["test:first"].model &&
                        !restored.teams["test:second"].model &&
                        restored.graphics == original.graphics && !restored.show_fps &&
                        std::abs(restored.master - .31) < .0001 && restored.music == original.music &&
                        bindings.binding(Action::Possess) == SDL_SCANCODE_W &&
                        bindings.binding(Action::Inspect) == SDL_SCANCODE_F11 &&
                        bindings.binding(Action::FastForward) == SDL_SCANCODE_F9,
                    "settings and bindings persist");
            // Settings accumulate roster choices across maps and packs. Exercise
            // the catalog's full 64 faction/64 unit budget with maximum-length
            // BaseIds, rather than only the active scenario's twelve factions.
            const auto long_id = [](const char *prefix, unsigned number) {
                auto id = std::string(prefix) + std::to_string(number);
                id.append(96 - id.size(), 'x');
                return id;
            };
            Settings many_rosters;
            std::vector<std::string> all_classes;
            for (unsigned unit = 0; unit < 64; ++unit)
                all_classes.push_back(long_id("test:unit_", unit));
            for (unsigned faction = 0; faction < 64; ++faction) {
                auto &team = many_rosters.teams[long_id("test:faction_", faction)];
                team.classes = all_classes;
                team.mode = combat_ai::Mode::Frozen;
                team.model = CombatModelId{combat_ai::WeightSet::Standard, "abcdef0123456789"};
            }
            const auto large_path = root / "out/tests/settings-large-rosters.json";
            many_rosters.save(large_path, input);
            require(fs::file_size(large_path) > 16384, "the large profile exceeds the old read limit");
            Settings large_restored;
            Input large_bindings;
            require(large_restored.load(large_path, large_bindings) == SettingsLoad::Loaded &&
                        large_restored.teams.size() == many_rosters.teams.size(),
                    "all supported roster choices survive a profile reload");
            for (const auto &[id, team] : many_rosters.teams) {
                const auto found = large_restored.teams.find(id);
                require(found != large_restored.teams.end() && found->second.classes == team.classes &&
                            found->second.mode == team.mode && found->second.model == team.model,
                        "large profile preserves each faction's roster and AI choices");
            }
            auto oversized = many_rosters;
            oversized.teams["test:oversized"].classes = std::vector<std::string>{std::string(2 * 1024 * 1024, 'x')};
            bool rejected = false;
            try {
                oversized.save(large_path, input);
            } catch (const std::exception &) {
                rejected = true;
            }
            Settings preserved;
            require(rejected && preserved.load(large_path, large_bindings) == SettingsLoad::Loaded &&
                        preserved.teams.size() == many_rosters.teams.size(),
                    "an oversized save is rejected before replacing the readable profile");
            const auto oversized_path = root / "out/tests/settings-oversized.json";
            {
                std::ofstream file(oversized_path, std::ios::binary);
                file << std::string(2 * 1024 * 1024, 'x');
            }
            const auto preserved_teams = preserved.teams.size();
            require(preserved.load(oversized_path, large_bindings) == SettingsLoad::Rejected &&
                        preserved.teams.size() == preserved_teams,
                    "oversized external settings are rejected without replacing the current choices");
            auto legacy_path = root / "out/tests/legacy-bindings.json";
            {
                std::ofstream legacy(legacy_path);
                legacy << "{\"schema\":1,\"detailed\":false,\"vsync\":true,\"speed\":4,\"bindings\":[";
                for (unsigned i = 0; i < 19; ++i)
                    legacy << (i ? "," : "") << (i == static_cast<unsigned>(Action::Inspect)
                        ? SDL_SCANCODE_F8 : input.binding(static_cast<Action>(i)));
                legacy << "]}";
            }
            Settings legacy;
            Input legacy_input;
            legacy.load(legacy_path, legacy_input);
            require(legacy.error.empty() && legacy.curvature == WorldCurvature{} && !legacy.character_first_person &&
                        !legacy.fullscreen && legacy.speed == 4 && legacy.ai_test_speed == 4 && legacy.music == Settings{}.music &&
                        legacy.combat_ai_mode == combat_ai::Mode::Off &&
                        legacy.combat_ai_model == CombatModelId{} &&
                        legacy.weather == Weather::Clear &&
                        legacy.graphics.scene == SceneQuality{100, Detail::Low, Detail::Low, Detail::Low} &&
                        legacy.graphics.frame_limit == match_display &&
                        legacy_input.binding(Action::Possess) == SDL_SCANCODE_W &&
                        legacy_input.binding(Action::Console) == SDL_SCANCODE_GRAVE &&
                        legacy_input.binding(Action::Inspect) == SDL_SCANCODE_F8 &&
                        legacy_input.binding(Action::FastForward) == SDL_SCANCODE_F7,
                    "old settings keep custom keys and receive appended defaults");
            WorldCurvature choice;
            constexpr int last = WorldCurvature::slider_steps;
            for (int position = -last; position <= last; ++position) {
                choice.set_slider_position(position);
                require(choice.slider_position() == position, "all signed slider positions round-trip");
                if (position == 0)
                    require(choice.mode == CurvatureMode::Flat, "the center selects exactly flat geometry");
            }
            const std::array expected_radii{30., 128., 0., 128., 20.};
            const std::array positions{-last, -1, 0, 1, last};
            for (std::size_t i = 0; i < positions.size(); ++i) {
                choice.set_slider_position(positions[i]);
                const auto geometry = choice.for_map(MapRecipe{});
                require(std::abs(geometry.radius - expected_radii[i]) < 1e-10 &&
                            geometry.closed_ground == (positions[i] > 0), "slider endpoints apply the chosen radius and topology");
            }
            auto authored = MapRecipe{};
            authored.geometry = h3::Geometry::Spherical;
            authored.curvature_radius = 96;
            authored.closed_ground = true;
            const auto default_map = WorldCurvature{}.for_map(authored);
            require(default_map.closed_ground && default_map.radius == 96, "the authored globe remains the map default");
            original.curvature.set_slider_position(last);
            original.save(path, input);
            require(restored.load(path, bindings) == SettingsLoad::Loaded && restored.curvature == original.curvature,
                    "a spherical radius below the hyperbolic minimum survives a profile reload");
            original.curvature.set_slider_position(0);
            original.save(path, input);
            require(restored.load(path, bindings) == SettingsLoad::Loaded && restored.curvature == original.curvature &&
                        !restored.curvature.for_map(authored).closed_ground,
                    "the saved flat override remains distinct from the authored globe default");
            const auto pixels = graphics_pixel_load(1440, 900, 1920, 1080);
            const GraphicsHardware discrete{true, classify_graphics_adapter("NVIDIA GeForce RTX 4090 Laptop GPU"), 16, 16384};
            const GraphicsHardware integrated{true, classify_graphics_adapter("Intel(R) Iris(R) Xe Graphics"), 16, 16384};
            const GraphicsHardware software{true, classify_graphics_adapter("llvmpipe (LLVM 21)"), 16, 16384};
            require(recommend_graphics(discrete, pixels) == GraphicsPreset::High, "capable active discrete adapter at 1080p");
            require(recommend_graphics(integrated, pixels) == GraphicsPreset::Medium, "integrated graphics select Medium");
            require(recommend_graphics(software, pixels) == GraphicsPreset::Low, "software graphics select Low");
            require(recommend_graphics(discrete, graphics_pixel_load(1440, 900, 5120, 2880)) == GraphicsPreset::Low,
                    "desktop pixel load counts even with a small window");
            require(recommend_graphics(discrete, 0) == GraphicsPreset::Medium &&
                        recommend_graphics({true, GraphicsAdapter::Unknown, 16, 0}, pixels) == GraphicsPreset::Medium &&
                        recommend_graphics({true, GraphicsAdapter::Discrete, 2, 2048}, pixels) == GraphicsPreset::Low,
                    "missing or limited capacity cannot select High");
            for (const auto preset : {GraphicsPreset::Low, GraphicsPreset::Medium, GraphicsPreset::High, GraphicsPreset::Ultra}) {
                apply_preset(restored.graphics, preset);
                require(matching_preset(restored.graphics) == preset && restored.fullscreen &&
                            !restored.show_fps && restored.speed == 2,
                        "named presets match their bundle and preserve unrelated preferences");
            }
            SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
            require(SDL_Init(SDL_INIT_GAMEPAD), "initialize SDL gamepad subsystem");
            {
                SDL_VirtualJoystickDesc desc{};
                SDL_INIT_INTERFACE(&desc);
                desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
                desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
                desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
                desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
                desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
                desc.name = "Prototype virtual controller decoy";
                const auto decoy_id = SDL_AttachVirtualJoystick(&desc);
                require(decoy_id != 0, "attach an unrelated virtual controller before the test target");
                desc.name = "Prototype virtual controller validation";
                const auto id = SDL_AttachVirtualJoystick(&desc);
                require(id != 0, "attach SDL virtual gamepad");
                Gamepad pad(id);
                auto *joystick = SDL_OpenJoystick(id);
                require(joystick != nullptr, "open virtual device");
                auto pump = [&]() {
                    SDL_UpdateJoysticks();
                    SDL_Event e;
                    while (SDL_PollEvent(&e))
                        pad.event(e);
                };
                pump();
                require(pad.sample(false).connected && !pad.sample(false).aiming(),
                        "discover the controller without enabling assist while its controls are idle");
                require(pad.id() == id,
                        "preferred virtual ID isolates the fixture from hardware and the virtual decoy");
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 3000);
                pump();
                require(pad.sample(false).x == 0, "stick drift stays inside dead zone");
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, -32768);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
                pump();
                auto sample = pad.sample(false);
                require(sample.x > .6 && sample.forward > .6 && std::hypot(sample.x, sample.forward) <= 1.001,
                        "radial stick preserves direction and bounds diagonal speed");
                require(sample.hit(Action::Possess) && sample.hit(Action::Ability) && sample.aiming(),
                        "gamepad trigger reaches the semantic action and identifies controller aim");
                const auto held = pad.sample(false);
                require(!held.hit(Action::Possess) && !held.aiming(),
                        "held controls emit one edge and a held trigger does not reclaim aim from the mouse");
                sample = pad.sample(true);
                require(sample.x == 0 && !sample.down[static_cast<unsigned>(Action::Ability)] && !sample.aiming(),
                        "captured menu suppresses movement and held attack");
                require(!pad.sample(false).hit(Action::Ability),
                        "closing menu does not invent trigger press");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_START, true);
                pump();
                require(pad.sample(true).hit(Action::Menu), "Start can close captured menu");
                require(!pad.sample(true).hit(Action::Menu), "Start does not repeat while held");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_START, false);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_BACK, true);
                pump();
                require(pad.sample(true, true).hit(Action::Atlas) && !pad.sample(true, true).hit(Action::Atlas),
                        "Back toggles the tactical map once even while the map captures input");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_BACK, false);
                pump();
                sample = pad.sample(false, true);
                require(!sample.hit(Action::Jump) && !sample.hit(Action::Possess),
                        "holding A through possession cannot invent a jump or release");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
                pump();
                pad.sample(false, true);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
                pump();
                sample = pad.sample(false, true);
                require(sample.hit(Action::Jump) && !sample.hit(Action::Menu) && !sample.hit(Action::Possess),
                        "A delivers jump while possessed without releasing the character");
                require(!pad.sample(false, true).hit(Action::Jump), "held jump button does not repeat");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_WEST, true);
                pump();
                require(pad.sample(false, true).hit(Action::Activate) && !pad.sample(false, true).hit(Action::Activate),
                        "the west face button requests one Activate while possessed");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_WEST, false);
                pump();
                pad.sample(true, true);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_WEST, true);
                pump();
                require(!pad.sample(true, true).hit(Action::Activate) && !pad.sample(false, true).hit(Action::Activate),
                        "a captured west face button does not leak Activate after closing the menu");
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
                pump();
                require(pad.sample(false, true).down[static_cast<unsigned>(Action::Secondary)] &&
                            !pad.sample(true, true).down[static_cast<unsigned>(Action::Secondary)],
                        "LT holds the possessed secondary action and menu capture suppresses it");
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
                pump();
                require(!pad.sample(false, true).down[static_cast<unsigned>(Action::Secondary)],
                        "LT release clears the secondary request");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
                pump();
                require(!pad.sample(false, true).hit(Action::ClassAbility1), "a held bumper can start a chord");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
                pump();
                require(pad.sample(false, true).hit(Action::ClassAbility1), "a right bumper tap selects the first kit slot");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                pump();
                pad.sample(false, true);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
                pump();
                require(pad.sample(false, true).hit(Action::ClassAbility3), "a bumper chord selects the third kit slot");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
                pump();
                sample = pad.sample(false, true);
                require(!sample.hit(Action::ClassAbility1) && !sample.hit(Action::ClassAbility2),
                        "releasing the chord does not fire either single slot");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_STICK, true);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
                pump();
                sample = pad.sample(false, true);
                require(sample.hit(Action::FirstPerson) && !sample.hit(Action::Freecam) &&
                            !sample.hit(Action::Overview) && sample.down[static_cast<unsigned>(Action::Sprint)],
                        "possessed left stick requests sprint while right stick switches view");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, false);
                pump();
                pad.sample(true, true);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, true);
                pump();
                sample = pad.sample(true, true);
                require(sample.hit(Action::Menu) && !sample.hit(Action::Jump) &&
                            !sample.down[static_cast<unsigned>(Action::Sprint)],
                        "B dismisses captured menus while jump and sprint remain captured");
                sample = pad.sample(false, false, true);
                require(sample.zoom == 0 && sample.flight_faster && !sample.flight_slower &&
                            !sample.down[static_cast<unsigned>(Action::Ability)],
                        "RT boosts free flight without sending an ability and face buttons do not zoom");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, false);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, true);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
                pump();
                sample = pad.sample(false, false, true);
                require(std::abs(sample.zoom - 2.5 * std::numbers::ln2) < 1e-6 &&
                            sample.rise == 1 && !sample.hit(Action::ClassAbility1),
                        "RB zooms in while the D-pad steers altitude");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
                SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
                pump();
                sample = pad.sample(false, false, true);
                require(sample.zoom == 0 && sample.flight_faster && sample.flight_slower,
                        "opposing zoom holds cancel and both speed triggers are sampled");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, true);
                pump();
                sample = pad.sample(false, false, true);
                require(sample.zoom < 0 && sample.hit(Action::Menu), "LB zooms out while B opens the menu");
                sample = pad.sample(true, false, true);
                require(sample.zoom == 0 && sample.forward == 0 && sample.rise == 0 &&
                            !sample.flight_faster && !sample.flight_slower,
                        "captured menus suppress flight controls");
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, false);
                SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
                pump();
                sample = pad.sample(false, false, true);
                require(sample.hit(Action::Possess) && !sample.hit(Action::Menu),
                        "A still requests possession when the detached camera is active");
                SDL_CloseJoystick(joystick);
                require(SDL_DetachVirtualJoystick(id), "detach controller");
                pump();
                sample = pad.sample(false);
                require(!sample.connected && sample.x == 0 && !sample.hit(Action::Possess) && !sample.aiming(),
                        "unplugging clears controls without stale actions");
                require(SDL_IsGamepad(decoy_id),
                        "unplugged preferred controller does not fall back to an available unrelated device");
                require(SDL_DetachVirtualJoystick(decoy_id), "detach unrelated virtual controller");
            }
            SDL_Quit();
        } else if (test == "console") {
            ConsoleBuffer hub;
            require(hub.submit(nullptr, "help").success && !hub.submit(nullptr, "stats").success &&
                        console_suggestions(nullptr, "sta").empty() && hub.submit(nullptr, "close").close &&
                        hub.submit(nullptr, "quit").quit,
                    "the hub console exposes application commands without a world");
            const std::array<std::string, 4> locations{"testingroom", "rimegate", "coppermere", "play"};
            const ConsolePolicy travel{.destinations = locations};
            const auto room = execute_console(nullptr, "CoC TESTINGROOM", {}, travel);
            require(room.success && room.close && room.destination == "testingroom" &&
                        execute_console(nullptr, "coc rimegate", {}, travel).destination == "rimegate" &&
                        !execute_console(nullptr, "coc missing", {}, travel).success &&
                        console_suggestions(nullptr, "coc te", {}, travel) == std::vector<std::string>{"coc testingroom"},
                    "title console lists, completes and validates shared travel requests");
            auto c = load_catalog(root / "assets", root / "user");
            curved::test::add_guardian(c);
            Terrain t(c.maps[0], 8147);
            auto w = std::make_unique<World>(c, t, false);
            auto result = execute_console(*w, "spawn fixture:guardian 0");
            require(result.success && result.selection, "console resolves BaseId through normal pipeline");
            const auto ref = std::to_string(result.selection.ref);
            const auto before_spectating = w->digest();
            const auto spectate = execute_console(*w, "spectate", result.selection);
            require(spectate.success && spectate.close && spectate.spectate == result.selection &&
                        execute_console(*w, ref + ".spectate").spectate == result.selection &&
                        execute_console(*w, "spectate off").spectate == Handle{} && w->digest() == before_spectating,
                    "spectating and stopping are standalone view requests");
            const auto first_view = spectator_view(*w, result.selection, CameraRig{}, true, 1.6);
            require(first_view && first_view->camera.spectator == result.selection &&
                        first_view->hidden == result.selection && first_view->first_person,
                    "spectator first person uses the watched body and equipment");
            const auto crosshair = CameraRig::project(first_view->aim_point, first_view->camera, 1600, 1000);
            require(crosshair.visible && std::hypot(crosshair.x - 800., crosshair.y - 500.) < 1e-5,
                    "spectator's native look projects to the middle of the first-person view");
            const auto mortal = w->spawn("core:swordsman", 0);
            require(mortal && !execute_console(*w, "punish 4", mortal).success && w->inspect(mortal) &&
                        execute_console(*w, "punish -0.9", mortal).text.find("no active learning decision") != std::string::npos &&
                        !w->inspect(mortal) && !spectator_view(*w, mortal, CameraRig{}, true, 1.6),
                    "punish rejects invalid magnitudes and kills scripted targets without reward");
            require(execute_console(*w, "possess " + ref).success, "console possession uses native owner");
            require(!execute_console(*w, "spectate " + ref).success &&
                        !spectator_view(*w, result.selection, CameraRig{}, true, 1.6),
                    "an active player remains the sole controller of their view");
            require(!execute_console(*w, "set " + ref + " health.current 999").success,
                    "unsupported current-health write rejected");
            require(execute_console(*w, "mod " + ref + " spell:test movement.max_speed 1 1.2 5").success,
                    "console source modifier");
            require(execute_console(*w, "unmod " + ref + " spell:test").success, "console source removal");
            require(!execute_console(*w, "select 999999").success, "console stale reference rejected");
            require(execute_console(*w, "help").success && execute_console(*w, "stats").success &&
                        execute_console(*w, "units").text.find("fixture:guardian") != std::string::npos,
                    "console discovers native commands and modded catalog");
            const auto player = result.selection;
            auto other = w->spawn("core:swordsman", 1);
            require(other && other != player, "second native actor for target isolation");
            const auto other_ref = std::to_string(other.ref);
            require(execute_console(*w, "vars").text.find("simulation.ai") != std::string::npos &&
                        execute_console(*w, "setvar simulation.ai off").success && !w->ai &&
                        execute_console(*w, "getvar simulation.ai").text == "simulation.ai = off" &&
                        !execute_console(*w, "var simulation.ai invalid").success && !w->ai &&
                        execute_console(*w, "var simulation.ai on").success && w->ai,
                    "runtime registry lists, reads and validates native variables");
            require(execute_console(*w, "setstealth 0.25 " + other_ref, player).success &&
                        execute_console(*w, "getav stealth", other).text.find("0.25") != std::string::npos &&
                        execute_console(*w, "player.setstealth 2", other).success &&
                        w->inspect(player)->values.effective(Value::StealthDetectability) == 2 &&
                        !execute_console(*w, "setstealth 41", other).success &&
                        w->inspect(other)->values.effective(Value::StealthDetectability) == .25,
                    "stealth commands edit the targeted native value and reject an invalid factor");
            auto hex_ref = [](RefId value) {
                std::string digits;
                do {
                    digits.insert(digits.begin(), "0123456789ABCDEF"[value % 16]);
                    value /= 16;
                } while (value);
                return "0x" + digits;
            };
            auto selected = execute_console(*w, "PrId " + hex_ref(other.ref));
            require(selected.success && selected.selection == other && selected.selection_changed,
                    "case-insensitive selection resolves full hexadecimal identity");
            const auto completion = console_suggestions(*w, "ref 0x");
            const auto decimal_completion = console_suggestions(*w, "ref " + other_ref);
            const auto other_hex = hex_ref(other.ref);
            require(execute_console(*w, "inspect", other).text.starts_with(hex_ref(other.ref) + " | ") &&
                        std::ranges::find(completion, "ref " + other_hex) != completion.end() &&
                        std::ranges::find(decimal_completion, "ref " + other_hex) != decimal_completion.end() &&
                        execute_console(*w, "search " + other_ref).text.find(other_hex + " | ") != std::string::npos,
                    "inspection, search and completion display hexadecimal identity for either input format");
            require(execute_console(*w, "setav health 40", other).success &&
                        w->inspect(other)->values.health() == 40,
                    "selection drives lifecycle pool edits");
            require(execute_console(*w, "PLAYER.SetAV HEALTH 55", other).success &&
                        w->inspect(player)->values.health() == 55 && w->inspect(other)->values.health() == 40,
                    "player prefix follows actual possession and overrides selected actor");
            require(execute_console(*w, "\"" + hex_ref(other.ref) + "\".setav health 35", player).success &&
                        w->inspect(other)->values.health() == 35,
                    "quoted hexadecimal prefix targets a native live instance");
            require(execute_console(*w, "setav maxhealth 200 " + ref).success &&
                        w->inspect(player)->values.health() == 55,
                    "raising maximum through console preserves missing health");
            require(execute_console(*w, "restoreav health 500 " + ref).success &&
                        w->inspect(player)->values.health() == 200,
                    "restoreav caps native current health at effective maximum");
            require(execute_console(*w, "damageav " + ref + " health 20").success &&
                        w->inspect(player)->values.health() == 180,
                    "target-first compatibility applies native damage");
            require(execute_console(*w, "forceav health 30 " + ref).success &&
                        w->inspect(player)->values.health() == 30,
                    "forceav shares validated native pool setter");
            require(!execute_console(*w, "getbaseav health", player).success &&
                        !execute_console(*w, "setav morale 11", player).success &&
                        !execute_console(*w, "restoreav maxhealth 10", player).success,
                    "read-only observations and bases cannot masquerade as restorable pools");
            require(execute_console(*w, "setav speedmult 4", other).success &&
                        execute_console(*w, "modav speedmult +0.5", other).success &&
                        w->inspect(other)->values.base(Value::MoveSpeed) == 4.5 &&
                        execute_console(*w, "getav speedmult", other).text.find("m/s") != std::string::npos,
                    "speedmult aliases actual native metres per second and explains its units");
            require(execute_console(*w, "mod " + other_ref + " spell:source movement.max_speed 1 1.2 0")
                            .success &&
                        execute_console(*w, "getavinfo speedmult", other).text.find("spell:source") !=
                            std::string::npos &&
                        execute_console(*w, "getbaseav speedmult", other).text.find("4.5") !=
                            std::string::npos,
                    "value inspection distinguishes preserved source modifier from base");
            require(execute_console(*w, "unmod " + other_ref + " spell:source").success,
                    "source-owned edit can be removed after richer value inspection");
            require(execute_console(*w, "setav maxhealth 1000000", other).success &&
                        execute_console(*w, "setav health 750000", other).success &&
                        execute_console(*w, "damageav health 700000", other).success &&
                        execute_console(*w, "restoreav health 900000", other).success &&
                        w->inspect(other)->values.health() == 950000 &&
                        execute_console(*w, "setav speedmult 60", other).success &&
                        !execute_console(*w, "setav speedmult 61", other).success &&
                        execute_console(*w, "setav movement.jump_speed 36", other).success &&
                        execute_console(*w, "mod " + other_ref + " test:wide combat.damage_multiplier 1000 40 0").success &&
                        w->inspect(other)->values.effective(Value::DamageMultiplier) == 100,
                    "expanded console values reach the simulation and modifiers remain bounded");
            require(execute_console(*w, "setav health 35", other).success &&
                        execute_console(*w, "setav maxhealth 100", other).success &&
                        execute_console(*w, "setav speedmult 4.5", other).success &&
                        execute_console(*w, "setav movement.jump_speed 6.3", other).success &&
                        execute_console(*w, "unmod " + other_ref + " test:wide").success,
                    "restore ordinary values for subsequent lifecycle checks");
            for (const char *bad : {"nan", "inf", "1e999", "20oops", "--2", "+-2"})
                require(!execute_console(*w, std::string("setav health ") + bad, other).success &&
                            w->inspect(other)->values.health() == 35,
                        "nonfinite and partial numeric tokens reject without mutating actor");
            require(!execute_console(*w, "setav health 20 extra trailing", other).success &&
                        !execute_console(*w, "player.setav health 20 " + other_ref, other).success &&
                        !execute_console(*w, "select 0").success &&
                        !execute_console(*w, "select -1").success &&
                        !execute_console(*w, "select 18446744073709551616").success &&
                        !execute_console(*w, "select " + other_ref + "oops").success &&
                        !execute_console(*w, "spawn \"unterminated").success,
                    "malformed targets, overflows, quotes and conflicting prefixes reject");
            auto invalid_generation = other;
            ++invalid_generation.generation;
            require(!execute_console(*w, "setav health 20", invalid_generation).success &&
                        w->inspect(other)->values.health() == 35,
                    "selected handles retain native generation validation");
            require(execute_console(*w, "TGM on", other).success && w->god(player) && !w->god(other),
                    "god mode defaults to possessed actor rather than unrelated selection");
            require(execute_console(*w, "player.damageav health 100000", other).success &&
                        w->inspect(player)->values.health() == 30,
                    "god console toggle reaches real native incoming damage consumer");
            require(execute_console(*w, "tgm off").success && execute_console(*w, "tim on").success &&
                        execute_console(*w, "player.damageav health 100000").success &&
                        w->inspect(player)->values.health() == 1,
                    "immortal toggle preserves one health through native damage lifecycle");
            require(execute_console(*w, "tim off").success &&
                        execute_console(*w, "player.restoreav health 100").success,
                    "native protection toggles release cleanly");
            {
                World debug(c, t, false);
                debug.ai = debug.combat = false;
                debug.reinforce_rate = 0;
                const auto &space = t.space();
                const auto origin = t.surface(h3::origin());
                const auto pilot = debug.spawn("core:swordsman", 0, origin);
                require(pilot && !execute_console(debug, "tcl").success && debug.possess(pilot),
                        "noclip requires an active possession");
                require(execute_console(debug, "TCL on").success && debug.player_noclip() &&
                            !execute_console(debug, "tcl on selected", pilot).success,
                        "noclip applies only to the player");
                PlayerIntent motion;
                motion.north = 1;
                motion.facing = true;
                motion.facing_pitch = -.75;
                debug.player_intent(motion);
                for (int i = 0; i < 45; ++i)
                    debug.step();
                const auto below = debug.inspect(pilot)->position;
                require(space.height(below) < t.height(below) - 2 && !debug.inspect(pilot)->airborne,
                        "looking down and walking traverses the terrain volume");
                motion.north = -1;
                motion.facing_yaw = std::numbers::pi;
                motion.facing_pitch = 1.03;
                debug.player_intent(motion);
                for (int i = 0; i < 110; ++i)
                    debug.step();
                const auto above = debug.inspect(pilot)->position;
                require(space.height(above) > t.height(above) + 2, "the same input can walk upward out of the ground");
                debug.player_intent({});
                debug.step();
                require(space.dist(above, debug.inspect(pilot)->position) < 1e-8 &&
                            execute_console(debug, "tcl off").success && !debug.player_noclip(),
                        "noclip holds position at rest and can restore normal physics");
                debug.step();
                require(debug.inspect(pilot)->airborne, "normal gravity resumes when noclip ends in open air");

                const auto hazard = space.point(t.playable_radius() - .3, .123);
                require(!t.legal(hazard) && execute_console(debug, "tgm on").success &&
                            debug.relocate_actor(pilot, space.lift(hazard, t.height(hazard) + 2)),
                        "god mode fixture starts over forbidden terrain");
                const double health = debug.inspect(pilot)->values.health();
                for (int i = 0; i < 90; ++i)
                    debug.step();
                require(debug.inspect(pilot) && debug.inspect(pilot)->values.health() == health &&
                            !debug.inspect(pilot)->airborne,
                        "god mode survives the actual terrain barrier and settles on it");
                require(execute_console(debug, "tgm off").success, "god mode can be disabled on the hazard");
                for (int i = 0; i < 8; ++i)
                    debug.step();
                require(!debug.inspect(pilot), "normal lethal terrain behavior resumes when god mode ends");
            }
            require(execute_console(*w, "tai off", other).success && !w->ai_enabled(other) &&
                        execute_console(*w, "tai on", other).success && w->ai_enabled(other) &&
                        execute_console(*w, "tai off all").success && !w->ai &&
                        execute_console(*w, "tai on all").success && w->ai,
                    "actor and global AI controls use independent native owner state");
            require(execute_console(*w, "tcai off").success && !w->combat &&
                        execute_console(*w, "tcai on").success && w->combat,
                    "combat toggle changes the global native combat gate");
            require(execute_console(*w, "getvar combat_ai.miss_penalty").text == "combat_ai.miss_penalty = on" &&
                        execute_console(*w, "tmisspenalty off").success && !w->combat_miss_penalty && w->combat &&
                        !execute_console(*w, "tmisspenalty invalid").success && !w->combat_miss_penalty &&
                        execute_console(*w, "tmisspenalty").success && w->combat_miss_penalty &&
                        execute_console(*w, "tmisspenalty on").success && w->combat_miss_penalty,
                    "miss penalty command changes the learning setting independently of native combat");
            combat_weight_switch(*w, root);
            combat_model_long_profile(*w, root);
            combat_team_models(*w, root);
            arena_alternation(root);
            require(!execute_console(*w, "restoreav mana 5", other).success &&
                        !execute_console(*w, "setav maxmana 50", other).success &&
                        !w->inspect(other)->values.has_mana(),
                    "console cannot invent mana pool on an actor without that resource");
            require(execute_console(*w, "setav stamina 20", other).success &&
                        execute_console(*w, "modav stamina -5", other).success &&
                        execute_console(*w, "restoreav stamina 8", other).success &&
                        execute_console(*w, "damageav stamina 3", other).success &&
                        w->inspect(other)->values.stamina() == 20,
                    "console stamina edits share native pool operations");
            require(execute_console(*w, "setav morale .4", other).success &&
                        execute_console(*w, "setarmor medium", other).success &&
                        execute_console(*w, "getarmor", other).text.find("medium") != std::string::npos &&
                        !execute_console(*w, "setarmor invalid", other).success,
                    "console accepts live morale and typed armor changes");
            auto caster_result = execute_console(*w, "placeatme \"Cleric\" 0");
            require(caster_result.success && caster_result.selection &&
                        w->inspect(caster_result.selection)->base == "core:cleric",
                    "quoted loaded display name spawns through normal native pipeline");
            const auto caster = caster_result.selection;
            require(execute_console(*w, "setav magicka 5", caster).success &&
                        execute_console(*w, "restoreav mana 7", caster).success &&
                        w->inspect(caster)->values.mana() == 12 &&
                        execute_console(*w, "damageav mana 2", caster).success &&
                        w->inspect(caster)->values.mana() == 10,
                    "mana aliases restore and drain real optional native pool");
            require(execute_console(*w, "setav manarate 6", caster).success &&
                        w->inspect(caster)->values.effective(Value::ManaRegen) == 6,
                    "mana regeneration edits reach native regeneration value");
            require(!w->objects().empty(), "native scenery objects are available for console selection");
            const auto prop = w->objects().front().handle;
            const auto fortress = w->fortresses()[0].handle;
            require(execute_console(*w, "ref " + std::to_string(prop.ref)).selection == prop &&
                        execute_console(*w, "inspect", prop).text.find("prop") != std::string::npos &&
                        execute_console(*w, "getpos", prop).success &&
                        !execute_console(*w, "kill", prop).success &&
                        !execute_console(*w, "setav health 50", prop).success &&
                        !execute_console(*w, "possess", prop).success,
                    "scenery has real selectable identity and rejects unsupported actor capabilities");
            require(execute_console(*w, "getav health", fortress).success &&
                        execute_console(*w, "getdistance " + std::to_string(fortress.ref))
                                .text.find("Ambient H3") != std::string::npos,
                    "fortress read and distance preserve object type and geometry semantics");
            const auto keep_ref = std::to_string(fortress.ref);
            require(execute_console(*w, keep_ref + ".damageav hp 800").success &&
                        w->object(fortress)->health == 1800 &&
                        execute_console(*w, "restoreav health 10000", fortress).success &&
                        w->object(fortress)->health == 2600 &&
                        execute_console(*w, "forceav maxhealth 2000", fortress).success &&
                        w->object(fortress)->health == 2000 &&
                        execute_console(*w, "modav maxhealth 100", fortress).success &&
                        execute_console(*w, "getbaseav maxhealth", fortress).text == "health.max = 2100" &&
                        execute_console(*w, "modav health -30", fortress).success && w->object(fortress)->health == 1970,
                    "keep AV commands use the native health pool and effective maximum");
            require(execute_console(*w, "set " + keep_ref + " maxhealth 2000").success &&
                        execute_console(*w, "mod " + keep_ref + " debug:upgrade maxhealth 400 1 0").success &&
                        w->object(fortress)->max_health == 2400 &&
                        execute_console(*w, "getavinfo maxhealth", fortress).text.find("debug:upgrade") != std::string::npos &&
                        execute_console(*w, "unmod " + keep_ref + " debug:upgrade").success &&
                        w->object(fortress)->max_health == 2000 &&
                        execute_console(*w, "damage " + keep_ref + " 20").success && w->object(fortress)->health == 1950,
                    "legacy commands use the same keep values and source modifiers");
            require(execute_console(*w, "getarmor", fortress).text == "Armor: fortified" &&
                        execute_console(*w, "setarmor heavy", fortress).text == "Armor: heavy" &&
                        execute_console(*w, "selected.tgm on", fortress).success &&
                        w->damage_fortress(fortress, 10000, -1) && w->object(fortress)->health == 1950 &&
                        execute_console(*w, "selected.tgm off", fortress).success &&
                        execute_console(*w, "selected.tim on", fortress).success &&
                        execute_console(*w, "damageav health 10000", fortress).success &&
                        w->object(fortress)->health == 1 && !w->fortresses()[0].ruined,
                    "fortress armor edits and protection toggles reach native combat values");
            const auto other_keep = w->fortresses()[1].handle;
            require(execute_console(*w, "damageav health 10000", other_keep).success &&
                        w->fortresses()[1].ruined && w->object(other_keep)->health == 0 &&
                        w->resolve_object(other_keep.ref) == other_keep &&
                        !execute_console(*w, "restoreav health 10000", other_keep).success,
                    "lethal damageav triggers native ruin while keeping its reference for inspection");
            require(execute_console(*w, "refs props 4").text.find("prop") != std::string::npos &&
                        execute_console(*w, "search \"" + w->objects().front().name + "\"").success &&
                        execute_console(*w, "lookup guardian").text.find("fixture:guardian") !=
                            std::string::npos &&
                        execute_console(*w, "av mana").success &&
                        execute_console(*w, "help restoreav").success,
                    "bounded help/catalog/live-object discovery includes native and modded content");
            const auto suggestions = console_suggestions(*w, "player.setav h", other);
            require(!suggestions.empty() && suggestions.size() <= 24 &&
                        suggestions.front() == "player.setav health" &&
                        !console_suggestions(*w, "spaw").empty() &&
                        !console_suggestions(*w, "spawn core:cl").empty(),
                    "read-only completion covers prefixes, value aliases, commands and loaded definitions");
            const auto qqq = execute_console(*w, "qqq");
            const auto speed = execute_console(*w, "sgtm 1.5");
            require(qqq.success && qqq.quit && !qqq.close && execute_console(*w, "close").close &&
                        speed.success && speed.speed == 1.5 && !execute_console(*w, "sgtm 0").success &&
                        !execute_console(*w, "sgtm 20").success &&
                        !execute_console(*w, "qqq extra").success,
                    "application requests are structured and validate all arguments");
            const auto restart = execute_console(*w, "ReStArT", {}, {.fixed_roster = true});
            require(restart.success && restart.restart && restart.close && !restart.quit && restart.destination.empty() &&
                        !execute_console(nullptr, "restart").success && !execute_console(*w, "restart extra").success &&
                        !execute_console(*w, "player.restart").success && execute_console(*w, "help restart").success &&
                        console_suggestions(*w, "resta") == std::vector<std::string>{"restart"},
                    "restart is a world-only application request with help and completion");
            auto cleared = execute_console(*w, "ref none", other);
            require(cleared.success && cleared.selection_changed && !cleared.selection,
                    "clearing selection is distinct from leaving it unchanged");
            auto replacement = w->spawn("core:archer", 0);
            require(replacement &&
                        execute_console(*w, "possess " + std::to_string(replacement.ref)).success &&
                        execute_console(*w, "player.setav health 19", other).success &&
                        w->inspect(replacement)->values.health() == 19 &&
                        w->inspect(other)->values.health() == 35,
                    "player prefix resolves again after possession changes");
            require(execute_console(*w, "kill", other).success && !w->inspect(other) &&
                        !execute_console(*w, "ref " + other_ref).success &&
                        !execute_console(*w, "restoreav health 100 " + other_ref).success,
                    "kill immediately invalidates RefId and restore cannot revive stale actor");
            require(execute_console(*w, "kill", fortress).success && w->fortresses()[0].ruined &&
                        w->resolve_object(fortress.ref) == fortress,
                    "fortress kill uses ruin lifecycle while keeping positioned identity");
            auto enemy = w->spawn("core:archer", 1);
            auto ally = w->spawn("core:archer", 0);
            require(enemy && ally && w->set_relation(0, 1, -1) && execute_console(*w, "killall").success &&
                        !w->inspect(enemy) && w->inspect(ally) && w->inspect(replacement),
                    "killall clears faction-hostile units while preserving player and allies");
            ConsoleBuffer buffer;
            require(buffer.submit(*w, "getav health", replacement).success,
                    "console buffer passes current selection into native dispatcher");
            buffer.submit(*w, "stats");
            buffer.submit(*w, "help");
            require(buffer.recall(-1) == "help" && buffer.recall(-1) == "stats" &&
                        buffer.recall(1) == "help" && buffer.recall(1).empty(),
                    "console history navigates both ways");
            for (int i = 0; i < 150; ++i)
                buffer.submit(*w, "unknown " + std::to_string(i));
            require(buffer.lines.size() <= 128 && buffer.history.size() == 64,
                    "console output and history are bounded");
            buffer.submit(*w, "clear");
            require(buffer.lines.empty() && !buffer.history.empty(), "clear retains command history");
            require(!buffer.submit(*w, std::string(4096, 'x')).success &&
                        buffer.history.back().size() == 1024 && buffer.lines.front().size() <= 1026,
                    "oversized input rejects and retains only bounded transcript/history text");
            buffer.submit(*w, " CLS ");
            require(buffer.lines.empty(), "clear alias and whitespace share ordinary parser");
        } else
            throw std::runtime_error("Unknown presentation test");
        std::cout << "PASS " << test << " (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
