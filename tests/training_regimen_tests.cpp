#include "app/training_regimen.hpp"
#include "app/combat_gpu.hpp"
#include "app/combat_model_library.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using namespace curved;
namespace fs = std::filesystem;
namespace {
unsigned checks = 0, backend_creations = 0;
void require(bool condition, const char *message) { ++checks; if (!condition) throw std::runtime_error(message); }

// This fixture tests only orchestration and profile persistence. Production
// network/GPU/native episode evidence has its own dedicated executables.
class OrchestrationCompute final : public combat_ai::Compute {
  public:
    bool submit_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput>) override { return false; }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput>) override { return combat_ai::Poll::Failed; }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &, std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "Regimen orchestration fixture"; }
};
MapRecipe small_map() {
    MapRecipe result{.id = "test:training_regimen", .radius = 18, .relief = 0};
    result.geometry = h3::Geometry::Flat; result.curvature_radius = 96; result.generate_scenery = false;
    result.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    return result;
}
class OrchestrationEpisode final : public TrainingEpisode {
  public:
    OrchestrationEpisode(const fs::path &assets, TrainingEpisodeSpec spec, combat_ai::Learner &learner)
        : spec_(spec), catalog_(load_catalog(assets, {})), terrain_(small_map(), spec.seed),
          world_(catalog_, terrain_, false, 4, std::span<const PropPlacement>{}, false) {
        learner.mode(frozen_training_lesson(spec.lesson) ? combat_ai::Mode::Frozen : combat_ai::Mode::Learn);
    }
    World &world() override { return world_; }
    void step() override { world_.step(); }
    bool finished() const override { return false; }
    nlohmann::json metrics() const override {
        return {{"lesson", training_lesson_name(spec_.lesson)}, {"simulation_seconds", world_.time()},
            {"finished", false}, {"match_complete", false}, {"winner", -1},
            {"team_scores", {0, 0}}, {"team_kills", {0, 0}}, {"captures", {0, 0}},
            {"hits", 0}, {"attempts", 0}, {"per_class", nlohmann::json::object()}};
    }
  private:
    TrainingEpisodeSpec spec_;
    Catalog catalog_;
    Terrain terrain_;
    World world_;
};
void schedule() {
    require(!training_regimen_checkpoint_due(14, 89.999) && training_regimen_checkpoint_due(15, 0.) &&
            training_regimen_checkpoint_due(1, 90.) && !training_regimen_checkpoint_due(0, 0.),
            "Autosave becomes due at 15 completed exercises or 90 wall seconds, checked at an exercise boundary");
    for (bool saltwake : {false, true}) {
        std::set<TrainingLesson> seen;
        for (std::uint64_t i = 0; i < 600; i += 2) {
            const auto a = training_regimen_plan(i, saltwake), b = training_regimen_plan(i + 1, saltwake);
            seen.insert(a.episode.lesson);
            require(a.episode.lesson == b.episode.lesson && a.cycle == b.cycle, "Matched entries must keep a lesson and cycle");
            const bool drill = a.episode.lesson == TrainingLesson::Foundations || a.episode.lesson == TrainingLesson::MovingCombat;
            require(drill ? a.episode.side == 0 && b.episode.side == 0 && a.episode.seed != b.episode.seed
                          : a.episode.side == 0 && b.episode.side == 1 && a.episode.seed == b.episode.seed,
                    "Native drill repeats use side zero variants; competitive pairs swap sides on the same seed");
            require(a.duration_seconds >= 90 && a.duration_seconds <= 300, "Production episode horizons are bounded and meaningful");
            require(((a.episode.seed >> 31) != 0) == a.held_out, "Training and held-out seed domains must be disjoint");
            require(a.held_out == frozen_training_lesson(a.episode.lesson), "Only Frozen lessons may enter the held-out domain");
            require(training_regimen_plan(i, saltwake).episode.seed == a.episode.seed, "Schedule reconstruction is deterministic");
        }
        require(seen.size() == (saltwake ? 15U : 11U), "Every available skill and regular-spawn Frozen benchmark recurs");
    }
    constexpr std::uint64_t cycle_size = 22, first_benchmark = 16;
    const auto fixed = training_regimen_plan(first_benchmark, false);
    const auto repeated = training_regimen_plan(8 * cycle_size + first_benchmark, false);
    const auto fresh = training_regimen_plan(cycle_size + first_benchmark, false);
    const auto next_fresh = training_regimen_plan(3 * cycle_size + first_benchmark, false);
    require(fixed.fixed_benchmark && repeated.episode.seed == fixed.episode.seed,
            "Fixed comparison bank repeats independently of learned weights");
    require(!fresh.fixed_benchmark && fresh.episode.seed != next_fresh.episode.seed,
            "Alternating held-out pairs include rotating fresh scenarios");
}
void pacing() {
    auto staged = training_regimen_plan(3 * 22 + 8, false);
    require(staged.episode.lesson == TrainingLesson::WaypostNear && staged.episode.difficulty == 3,
            "Pacing fixture uses a later planned Waypost radius");
    nlohmann::json evidence = nlohmann::json::object();
    require(training_regimen_pace(staged, evidence).difficulty == 0, "A later plan cannot promote a learner without native outcomes");
    staged.episode.difficulty = 0;
    for (bool success : {true, false, true, false, true, false})
        record_training_regimen_evidence(evidence, staged, {{"captures", {success ? 1 : 0, 0}}});
    staged.episode.difficulty = 3;
    require(training_regimen_pace(staged, evidence).difficulty == 1, "Three of six genuine captures cautiously unlock the next radius");
    staged.episode.difficulty = 1;
    for (unsigned i = 0; i < 3; ++i) record_training_regimen_evidence(evidence, staged, {{"captures", {0, 0}}});
    staged.episode.difficulty = 3;
    require(training_regimen_pace(staged, evidence).difficulty == 0 && evidence["waypost"]["cooldown"] == 4,
            "Repeated native misses back off and reserve easier rehearsal episodes");
    const auto before = evidence.dump();
    record_training_regimen_evidence(evidence, staged, {{"captures", {9, 0}}, {"warm_start_fallback", true}});
    record_training_regimen_evidence(evidence, staged, {{"captures", {9, 0}}, {"cold_start", true}});
    record_training_regimen_evidence(evidence, staged, {{"captures", {0, 0}}, {"exercise", "cold"}});
    require(before == evidence.dump(), "Unavailable warm placements cannot promote or demote the learner");
    record_training_regimen_evidence(evidence, staged, {{"captures", {9, 0}}}, true);
    auto frozen = training_regimen_plan(18, false);
    record_training_regimen_evidence(evidence, frozen, {{"captures", {9, 0}}});
    require(before == evidence.dump() && training_regimen_pace(frozen, evidence).difficulty == frozen.episode.difficulty,
            "Short verification and independent Frozen benchmarks cannot promote the curriculum");
    auto cannon = staged; cannon.episode.lesson = TrainingLesson::SaltwakeCannon; cannon.episode.difficulty = 0;
    record_training_regimen_evidence(evidence, cannon, {{"cannon_combat_damage", {0., 0.}}, {"shots", 50}, {"boarding", 1}});
    require(!evidence["saltwake_cannon"]["last_success"].get<bool>(), "Shots or boarding without real cannon damage never count as success");
    auto flags = staged; flags.episode.lesson = TrainingLesson::GulchFlags; flags.episode.difficulty = 0;
    record_training_regimen_evidence(evidence, flags, {{"lesson_success", false}, {"pickups", {1, 0}}});
    require(!evidence["gulch_flags"]["last_success"].get<bool>(), "An unrelated pickup cannot complete the current native flag exercise");
    auto probe_evidence = nlohmann::json{{"waypost", {{"attempts", 10}, {"level", 0}, {"cooldown", 0}}}};
    require(training_regimen_pace(staged, probe_evidence).difficulty == 1, "A bounded periodic next-level probe remains available");
}
std::uint64_t file_hash(const fs::path &path) {
    std::ifstream stream(filesystem_io_path(path), std::ios::binary); std::array<char, 65536> bytes{};
    std::uint64_t hash = 14695981039346656037ULL;
    while (stream) { stream.read(bytes.data(), bytes.size());
        for (std::streamsize i = 0; i < stream.gcount(); ++i) hash = (hash ^ static_cast<unsigned char>(bytes[static_cast<std::size_t>(i)])) * 1099511628211ULL;
    }
    return hash;
}
#ifdef _WIN32
class ProgressReadLock {
  public:
    explicit ProgressReadLock(const fs::path &path) {
        handle_ = CreateFileW(filesystem_io_path(path).c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(handle_ != INVALID_HANDLE_VALUE, "Could not stage a Windows progress replacement lock");
    }
    ~ProgressReadLock() { close(); }
    void close() {
        if (handle_ != INVALID_HANDLE_VALUE) { CloseHandle(handle_); handle_ = INVALID_HANDLE_VALUE; }
    }
  private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};
void replacement_locks(TrainingRegimen &runner, const fs::path &state, const fs::path &checkpoint) {
    auto temporary = state; temporary += ".tmp";
    const auto checkpoint_hash = file_hash(checkpoint);
    const auto before_retries = runner.status()["persistence"].value("atomic_replace_retries", std::uint64_t{0});
    require(!fs::exists(filesystem_io_path(temporary)), "A successful save left a pending progress file");
    {
        ProgressReadLock locked(state);
        std::jthread release([&locked, temporary] {
            // Keep the lock through the actual write, independent of how long
            // model settlement or JSON serialization takes on this machine.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            std::error_code ignored;
            while (!fs::exists(filesystem_io_path(temporary), ignored) && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            locked.close();
        });
        runner.save(); release.join();
    }
    require(runner.status()["persistence"].value("atomic_replace_retries", std::uint64_t{0}) > before_retries &&
            !fs::exists(filesystem_io_path(temporary)),
            "A brief Windows reader lock must retry and commit the progress file");
    const auto previous_hash = file_hash(state);
    {
        ProgressReadLock locked(state);
        const auto started = std::chrono::steady_clock::now();
        bool rejected = false;
        try { runner.save(); }
        catch (const fs::filesystem_error &failure) {
            rejected = failure.path1() == filesystem_io_path(temporary) && failure.path2() == filesystem_io_path(state);
        }
        require(rejected && std::chrono::steady_clock::now() - started < std::chrono::seconds(5),
                "A persistent replacement lock must fail visibly within a bounded wait");
        require(file_hash(state) == previous_hash && fs::is_regular_file(filesystem_io_path(temporary)),
                "A failed progress replacement must preserve both the previous file and complete pending file");
        nlohmann::json pending; { std::ifstream file(filesystem_io_path(temporary)); file >> pending; }
        require(pending["completed_episodes"] == runner.status()["progress"]["completed_episodes"],
                "The pending progress file must retain the current complete snapshot");
    }
    runner.save();
    require(!fs::exists(filesystem_io_path(temporary)) && file_hash(checkpoint) == checkpoint_hash,
            "Retrying after a released lock must recover without replacing learned weights");
    std::cout << "PASS Windows progress locks: transient retry, bounded failure, old/pending preservation and recovery\n";
}
#endif
} // namespace

namespace curved {
std::unique_ptr<combat_ai::Compute> make_combat_gpu(std::string &, bool, combat_ai::NetworkSize, bool) {
    ++backend_creations; return std::make_unique<OrchestrationCompute>();
}
std::string_view training_lesson_name(TrainingLesson lesson) {
    constexpr std::array names{"Foundations", "Moving combat", "Team combat", "Self-play", "Waypost near", "Waypost open",
        "Gulch flags", "Gulch open", "Saltwake Glaive", "Saltwake cannon", "Saltwake open",
        "Frozen combat", "Frozen Waypost", "Frozen Gulch", "Frozen Saltwake"};
    return names.at(static_cast<unsigned>(lesson));
}
std::unique_ptr<TrainingEpisode> make_training_episode(const fs::path &assets, const TrainingEpisodeSpec &spec, combat_ai::Learner &learner) {
    return std::make_unique<OrchestrationEpisode>(assets, spec, learner);
}
} // namespace curved

int main(int argc, char **argv) {
    try {
        require(argc == 3 || argc == 4, "Repository, task-owned fixture parent and optional autonomous family are required");
        schedule();
        pacing();
        const auto root = fs::weakly_canonical(fs::absolute(argv[1]));
        const auto parent = fs::weakly_canonical(fs::absolute(argv[2]));
        const auto relative = parent.lexically_relative(root / "out");
        require(!relative.empty() && !relative.is_absolute() && std::ranges::none_of(relative, [](const auto &part) { return part == ".."; }),
                "Regimen fixtures must stay inside repository out");
        const auto profile = parent / ("regimen-" + std::to_string(std::random_device{}()));
        auto family=combat_ai::WeightSet::AutonomousComplex;
        if(argc==4) {
            const auto selected=combat_ai::weight_set_from_name(argv[3]);
            require(selected && combat_ai::autonomous_family(*selected),"Expected an autonomous model family");family=*selected;
        }
        const CombatModelId model{family, {}};
        fs::path state, checkpoint;
        std::uint32_t interrupted_seed = 0;
        {
            TrainingRegimen runner(root / "assets", profile, model, 2);
            unsigned callbacks = 0;
            runner.before_episode_change = [&] { require(runner.world().stats().ticks == 2, "Callback runs while the old native world is still alive"); ++callbacks; };
            state = runner.status()["persistence"]["state_path"].get<std::string>();
            checkpoint = runner.status()["persistence"]["checkpoint_path"].get<std::string>();
            require(checkpoint != combat_checkpoint(profile, model) && !fs::exists(filesystem_io_path(combat_checkpoint(profile, model))),
                    "Short verification never creates or modifies official battle weights");
            const auto before = backend_creations;
            bool locked = false;
            try { TrainingRegimen competing(root / "assets", profile, model, 2); }
            catch (const std::exception &) { locked = true; }
            require(locked && backend_creations == before, "A concurrent model writer is rejected before a device or learner starts");
            runner.step();
            const auto boundary_started = std::chrono::steady_clock::now();
            runner.step();
            std::cout << "episode_boundary_ms=" << std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - boundary_started).count() << '\n';
            require(callbacks == 1 && runner.status()["progress"]["completed_episodes"] == 1,
                    "A boundary records progress and switches exactly one world");
            nlohmann::json saved_cursor; { std::ifstream file(filesystem_io_path(state)); file >> saved_cursor; }
            require(saved_cursor["completed_episodes"] == 0,
                    "An early exercise boundary does not rewrite the checkpoint or its matching cursor");
            require(runner.status()["recent"].size() == 1 && runner.status()["recent"][0]["metrics"].contains("team_scores"),
                    "Bounded history retains native metrics under the public UI schema");
            interrupted_seed = runner.status()["current"]["seed"].get<std::uint32_t>();
            runner.step();
            const auto save_started = std::chrono::steady_clock::now();
            runner.save();
            std::cout << "unchanged_save_ms=" << std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - save_started).count() << '\n';
            const auto logged=runner.status().at("training_log");
            require(logged.at("state")=="running" && std::abs(logged.at("time_played").at("total_simulated_seconds").get<double>()-3*limits::step)<1e-9,
                    "Native time played spans the completed lesson and the current partial lesson");
            std::ifstream events(filesystem_io_path(fs::path(logged.at("directory").get<std::string>())/"events-0000.jsonl"));
            require(bool(events),"Training log fixture could not open its event stream");
            std::string line;unsigned beginnings=0,endings=0;
            while(std::getline(events,line)) {
                const auto event=nlohmann::json::parse(line).at("event").get<std::string>();
                beginnings+=event=="episode_begin";endings+=event=="episode_completed";
            }
            require(beginnings==2 && endings==1,"Training logs retain both native episode transitions and their completed outcome");
#ifdef _WIN32
            replacement_locks(runner, state, checkpoint);
#endif
        }
        const auto digest = file_hash(checkpoint);
        {
            TrainingRegimen resumed(root / "assets", profile, model, 2);
            const auto status = resumed.status();
            require(status["progress"]["completed_episodes"] == 1 && status["current"]["ticks"] == 0 &&
                    status["current"]["seed"] == interrupted_seed && status["persistence"]["partial_episode_restarted"] == 1,
                    "Resume keeps the boundary cursor and restarts only the interrupted native episode from its seed");
            require(file_hash(checkpoint) == digest, "Cursor restart preserves the exact accepted model checkpoint");
            require(std::abs(status.at("training_log").at("time_played").at("total_simulated_seconds").get<double>()-3*limits::step)<1e-9,
                    "Resuming the partial lesson preserves total time without double-counting its saved cursor");
            require(!fs::exists(filesystem_io_path(combat_checkpoint(profile, model))), "Resumed verification remains isolated from official battle weights");
        }
        nlohmann::json data; { std::ifstream input(filesystem_io_path(state)); input >> data; }
        require(data["recent"].size() <= 32 && fs::file_size(filesystem_io_path(state)) < 4 * 1024 * 1024, "Persistent cursor and history remain bounded");
        {
            TrainingRegimen cadence(root / "assets", profile / "cadence", model, 2);
            const auto cadence_state = fs::path(cadence.status()["persistence"]["state_path"].get<std::string>());
            for (unsigned exercise = 0; exercise < 14; ++exercise) { cadence.step(); cadence.step(); }
            nlohmann::json saved; { std::ifstream file(filesystem_io_path(cadence_state)); file >> saved; }
            require(saved["completed_episodes"] == 0 && cadence.status()["progress"]["completed_episodes"] == 14,
                    "Fourteen completed exercises retain live progress without repeated disk checkpointing");
            cadence.step(); cadence.step();
            { std::ifstream file(filesystem_io_path(cadence_state)); file >> saved; }
            require(saved["completed_episodes"] == 15 && saved["cursor"] == 15 && saved["partial_ticks"] == 0 &&
                    cadence.status()["persistence"]["saved_completed_episodes"] == 15,
                    "The fifteenth exercise persists weights and the matching next-exercise cursor together");
        }
        const std::string sentinel = "rejected-checkpoint-must-remain";
        { std::ofstream invalid(filesystem_io_path(checkpoint), std::ios::binary | std::ios::trunc); invalid << sentinel; }
        const auto bad_digest = file_hash(checkpoint);
        bool rejected = false;
        try { TrainingRegimen invalid(root / "assets", profile, model, 2); }
        catch (const std::exception &) { rejected = true; }
        require(rejected && file_hash(checkpoint) == bad_digest && fs::file_size(filesystem_io_path(checkpoint)) == sentinel.size(),
                "A rejected verification checkpoint remains byte-identical before the runner's first save");
        const auto bad_profile = profile / "corrupt-official";
        const auto official = combat_checkpoint(bad_profile, model);
        fs::create_directories(filesystem_io_path(official.parent_path()));
        { std::ofstream invalid(filesystem_io_path(official), std::ios::binary | std::ios::trunc); invalid << sentinel; }
        rejected = false;
        try { TrainingRegimen invalid(root / "assets", bad_profile, model); }
        catch (const std::exception &) { rejected = true; }
        require(rejected && fs::file_size(filesystem_io_path(official)) == sentinel.size(), "A rejected official checkpoint is never replaced by fresh weights");
        std::cout << "PASS training regimen: " << checks << " schedule, isolation, writer-lock, callback and persistence assertions\n"
                  << "fixture=" << profile.string() << '\n';
        return 0;
    } catch (const std::exception &failure) { std::cerr << "FAIL training regimen: " << failure.what() << '\n'; return 1; }
}
