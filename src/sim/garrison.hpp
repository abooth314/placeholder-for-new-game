#pragma once
#include "math/hyperbolic.hpp"
#include <algorithm>

namespace curved {
enum class PostActivity { Stand, Sit, Eat, Drink, Sleep, Lookout, Read, Smith, TendFire, Pray, Stock };
constexpr bool usable_activity(PostActivity activity) {
    return activity != PostActivity::Stand && activity != PostActivity::Lookout;
}
constexpr bool seated_activity(PostActivity activity) {
    return activity == PostActivity::Sit || activity == PostActivity::Eat;
}
struct RestPose {
    h3::Vec position;
    double yaw;
    PostActivity activity;
};
enum class ActivityPhase { Approach, Enter, Active, Leave };
struct BuildingUse {
    RestPose pose;
    int amenity = -1;
    ActivityPhase phase = ActivityPhase::Active;
    double phase_at = 0, leave_from = 1;
};
constexpr double activity_duration(PostActivity activity, ActivityPhase phase) {
    if (activity == PostActivity::Sleep)
        return phase == ActivityPhase::Leave ? .82 : .92;
    if (seated_activity(activity) || activity == PostActivity::Pray)
        return phase == ActivityPhase::Leave ? .62 : .72;
    return phase == ActivityPhase::Leave ? .37 : .43;
}
inline double activity_stage(const BuildingUse &use, double time) {
    return std::clamp((time - use.phase_at) / activity_duration(use.pose.activity, use.phase), 0., 1.);
}
inline double activity_weight(const BuildingUse &use, double time) {
    const double t = activity_stage(use, time);
    const auto ease = [](double x) { return x * x * (3 - 2 * x); };
    switch (use.phase) {
    case ActivityPhase::Approach: return 0;
    case ActivityPhase::Enter: return ease(t);
    case ActivityPhase::Active: return 1;
    case ActivityPhase::Leave: return use.leave_from * (1 - ease(std::clamp((t - .19) / .81, 0., 1.)));
    }
    return 0;
}
} // namespace curved
