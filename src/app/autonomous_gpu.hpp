#pragma once
#include "ai/combat_learner.hpp"
namespace curved {
std::unique_ptr<combat_ai::Compute> make_autonomous_gpu(std::string &error, bool training);
}
