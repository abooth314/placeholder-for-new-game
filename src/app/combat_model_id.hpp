#pragma once
#include "ai/combat_types.hpp"
#include <string>

namespace curved {
struct CombatModelId {
    combat_ai::WeightSet weights = combat_ai::WeightSet::Standard;
    std::string copy;
    // The packaged roster shares the typed command ABI. It is a different
    // model from the trainable typed checkpoint, even with an empty copy ID.
    bool field = false;

    bool operator==(const CombatModelId &) const = default;
};

inline CombatModelId field_model_id() {
    return {combat_ai::WeightSet::AutonomousTypedClocked,{},true};
}

inline bool valid_model_copy_id(std::string_view id) {
    return id.size() == 16 && id.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}
} // namespace curved
