#pragma once
#include "content/visuals_content.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace curved {
// Pose recipes are prepared with the immutable catalog. Skeleton evaluation
// consumes only observed clocks, offsets in physical metres and native axes.
inline GesturePose blend_gesture(const GesturePose &a, const GesturePose &b, double t) {
    const auto hand = [t](const GestureHand &first, const GestureHand &last) {
        GestureHand result;
        for (int i = 0; i < 3; ++i) {
            result.offset[i] = std::lerp(first.offset[i], last.offset[i], t);
            result.rotation[i] = std::lerp(first.rotation[i], last.rotation[i], t);
        }
        return result;
    };
    return {hand(a.right, b.right), hand(a.left, b.left), std::lerp(a.twist, b.twist, t),
            std::lerp(a.pitch, b.pitch, t), std::lerp(a.bank, b.bank, t)};
}

inline GesturePose sample_gesture(const AbilityGesture &gesture, double time, const VisualsContent *content = nullptr) {
    const auto *selected = content ? content->gesture(gesture.presentation_id, gesture.kind) : nullptr;
    if (!selected || gesture.until <= gesture.start ||
        time < gesture.start || time >= gesture.until)
        return {};
    const auto ease = [](double x) {
        x = std::clamp(x, 0., 1.);
        return x * x * (3 - 2 * x);
    };
    const auto &profile = *selected;
    const double t = (time - gesture.start) / (gesture.until - gesture.start);
    if (t < profile.prepare_at)
        return blend_gesture({}, profile.preparation, ease(t / profile.prepare_at));
    if (t < profile.release_at)
        return blend_gesture(profile.preparation, profile.release, ease((t - profile.prepare_at) / (profile.release_at - profile.prepare_at)));
    return blend_gesture(profile.release, {}, ease((t - profile.release_at) / (1 - profile.release_at)));
}
} // namespace curved
