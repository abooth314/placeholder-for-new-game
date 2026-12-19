#pragma once
#include "lab.hpp"
#include "ai/field_exchange.hpp"

namespace curved::field_lab {
// Observer only. Re-evaluate the release readouts on the exact inputs the
// pilot saw. Keep the true dispatched logit separate for skill overrides.
// Absent posture/exchange projections have zero inputs and may have biases,
// so charge the balance to the actual final decision, not to either bias.
inline J release_audit(const field::Weights &net,const ai::AutonomousOutput &out,
                       const field::Decision &d) {
    constexpr unsigned k=4+ai::AutoRelease;
    const auto base=net.fight(d.fighting)[k-2], pressure=net.response(d.pressure)[k],
        maneuver=net.maneuver(d.maneuver)[k], pursuit=net.pursuit(d.pursuit)[k],
        adaptation=net.adaptation(d.adaptation)[k], dispatch=out.request_logits[ai::AutoRelease];
    return {{"base",base},{"pressure",pressure},{"maneuver",maneuver},{"pursuit",pursuit},
            {"adaptation",adaptation},{"equipment",d.equipment},{"exchange",d.exchange},
            {"posture",d.posture},{"skill",d.skill},{"out",dispatch},
            {"balance",dispatch-(base+pressure+maneuver+pursuit+adaptation)}};
}
} // namespace curved::field_lab
