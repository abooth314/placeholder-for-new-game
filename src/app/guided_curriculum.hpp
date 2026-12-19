#pragma once
#include "app/training_regimen.hpp"
namespace curved {
TrainingRegimenPlan guided_curriculum_plan(std::uint64_t cursor, const nlohmann::json &evidence, bool demonstrations, bool saltwake = false);
void record_guided_curriculum(nlohmann::json &evidence, const TrainingRegimenPlan &, const nlohmann::json &metrics);
}
