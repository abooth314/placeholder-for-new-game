#include "view/water_effects.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::water {
EffectFrame update_effects(EffectState &s, LensSample lens, const Breath &breath, const Exposure &ex,
                           const Capabilities &caps, const BreathResult &events, double dt,
                           EffectPreferences preferences, const Rules &r) {
    validate(r, {}, caps);
    if (!std::isfinite(dt) || dt < 0 || dt > 1 || !std::isfinite(lens.depth) || lens.depth < 0 ||
        !std::isfinite(preferences.distortion) || !std::isfinite(preferences.vignette) ||
        !std::isfinite(breath.remaining) || !std::isfinite(breath.fatigue_remaining))
        throw std::invalid_argument("invalid water presentation input");
    EffectFrame out;
    if (dt == 0) return out;
    if (lens.in_water != s.camera_was_wet) {
        out.audio_cues |= lens.in_water ? EnterWater : ExitWater;
        if (!lens.in_water) s.wet_lens = 1;
    }
    s.water_blend = (lens.in_water ? 1. : 0.) +
        (s.water_blend - (lens.in_water ? 1. : 0.)) * std::exp(-dt / .15);
    s.wet_lens *= std::exp(-dt / .8);
    s.damage_flash = std::max(s.damage_flash * std::exp(-dt / .3), events.drowning_ticks || events.fatigue_ticks ? 1. : 0.);
    s.camera_was_wet = lens.in_water;
    out.water_blend = s.water_blend;
    out.camera_depth = lens.in_water ? lens.depth : 0;
    out.wet_lens = preferences.reduced_motion ? 0 : s.wet_lens;
    out.breath_fraction = std::clamp(breath.remaining / r.breath_seconds, 0., 1.);
    out.infinite_breath = caps.water_breathing;
    out.show_breath = ex.mouth_wet || breath.remaining < r.breath_seconds;
    out.low_air = caps.water_breathing ? 0 : std::clamp(1 - out.breath_fraction / r.low_breath_fraction, 0., 1.);
    out.damage_flash = preferences.reduced_motion ? 0 : s.damage_flash;
    out.refraction = preferences.reduced_motion ? 0 : .0025 * std::clamp(preferences.distortion, 0., 1.);
    out.vignette = std::clamp(preferences.vignette, 0., 1.) * (.12 * s.water_blend + .45 * out.low_air);
    out.fog_density = .045 + std::min(lens.depth, 20.) * .004;
    out.lowpass_mix = out.underwater_ambience = s.water_blend;
    out.bubble_rate = preferences.reduced_motion || !lens.in_water ? 0 : ex.mouth_wet ? 5 : 1;
    out.fatigue_fraction = std::clamp(breath.fatigue_remaining / r.fatigue_seconds, 0., 1.);
    out.show_fatigue = r.fatigue_enabled && (ex.fatigue_region || breath.fatigue_remaining < r.fatigue_seconds);
    if (events.gasp) out.audio_cues |= Gasp;
    if (events.low_warning) out.audio_cues |= LowAir;
    if (events.drowning_ticks) out.audio_cues |= DrownHit;
    if (events.fatigue_ticks) out.audio_cues |= FatigueHit;
    return out;
}
} // namespace curved::water
