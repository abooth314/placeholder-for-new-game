#pragma once
#include "ai/combat_learner.hpp"

namespace curved {
std::unique_ptr<combat_ai::Compute> make_combat_gpu(std::string &error, bool sight = true,
                                                  combat_ai::NetworkSize size = combat_ai::NetworkSize::Compact,
                                                  bool training = true);
} // namespace curved
