#pragma once
#include <nlohmann/json_fwd.hpp>
namespace curved {
class World;
namespace combat_ai { class Learner; struct AutonomousBatchDiagnostics; }
nlohmann::json ai_test_cell_report(const World &);
nlohmann::json training_world_metrics(const World &);
nlohmann::json training_learner_metrics(const combat_ai::Learner &);
nlohmann::json training_batch_metrics(const combat_ai::AutonomousBatchDiagnostics &);
nlohmann::json training_completed_round(const World &);
}
