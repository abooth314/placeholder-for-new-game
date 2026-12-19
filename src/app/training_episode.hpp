#pragma once
#include <cstdint>
#include <array>
#include <filesystem>
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <string_view>

namespace curved {
class World;
namespace combat_ai { class Learner; }

enum class TrainingLesson {
    Foundations, MovingCombat, TeamCombat, SelfPlay, WaypostNear, WaypostOpen,
    GulchFlags, GulchOpen, SaltwakeGlaive, SaltwakeCannon, SaltwakeOpen,
    FrozenCombat, FrozenWaypost, FrozenGulch, FrozenSaltwake,
    SkillCombat, SkillNavigation, SkillRiding, SkillWater
};
enum class TrainingPhase { Demonstration, Practice, Validation, Evaluation };
std::string_view training_phase_name(TrainingPhase);
struct TrainingEpisodeSpec {
    TrainingLesson lesson;
    std::uint32_t seed;
    unsigned side;
    unsigned difficulty;
    unsigned cycle;
    TrainingPhase phase = TrainingPhase::Practice;
    std::array<unsigned, 7> class_levels{};
    bool demonstrations = true;
};
class TrainingEpisode {
  public:
    virtual ~TrainingEpisode() = default;
    virtual World &world() = 0;
    virtual void step() = 0;
    virtual bool finished() const = 0;
    virtual nlohmann::json metrics() const = 0;
    virtual bool reset(const TrainingEpisodeSpec &) { return false; }
};

constexpr bool frozen_training_lesson(TrainingLesson lesson) {
    return lesson >= TrainingLesson::FrozenCombat && lesson <= TrainingLesson::FrozenSaltwake;
}
constexpr bool skill_training_lesson(TrainingLesson lesson) { return lesson >= TrainingLesson::SkillCombat; }
std::string_view training_lesson_name(TrainingLesson lesson);
std::unique_ptr<TrainingEpisode> make_training_episode(const std::filesystem::path &assets,
    const TrainingEpisodeSpec &spec, combat_ai::Learner &learner);
std::unique_ptr<TrainingEpisode> make_gulch_training_episode(const std::filesystem::path &assets,
    const TrainingEpisodeSpec &spec, combat_ai::Learner &learner);
std::unique_ptr<TrainingEpisode> make_skill_training_episode(const std::filesystem::path &assets,
    const TrainingEpisodeSpec &spec, combat_ai::Learner &learner);
#ifdef CURVED_HAS_SALTWAKE
std::unique_ptr<TrainingEpisode> make_saltwake_training_episode(const std::filesystem::path &assets,
    const TrainingEpisodeSpec &spec, combat_ai::Learner &learner);
#endif
} // namespace curved
