#pragma once
#include "sim/water.hpp"
#include <array>

namespace curved::water {
enum AudioCue : unsigned { EnterWater = 1, ExitWater = 2, Gasp = 4, LowAir = 8, DrownHit = 16, FatigueHit = 32 };
struct LensSample {
    bool in_water = false;
    double depth = 0; // Camera's own containing volume, independent of actor mouth.
};
struct EffectPreferences {
    bool reduced_motion = false;
    double distortion = 1, vignette = 1;
};
struct EffectState {
    double water_blend = 0, wet_lens = 0, damage_flash = 0;
    bool camera_was_wet = false;
};
struct EffectFrame {
    double water_blend = 0, camera_depth = 0, wet_lens = 0;
    double low_air = 0, damage_flash = 0, refraction = 0, vignette = 0, fog_density = 0;
    double lowpass_mix = 0, underwater_ambience = 0, bubble_rate = 0;
    bool show_breath = false, infinite_breath = false;
    double breath_fraction = 1, fatigue_fraction = 1;
    bool show_fatigue = false;
    unsigned audio_cues = 0;
    std::array<float, 3> fog_color{.055f, .24f, .28f};
};
EffectFrame update_effects(EffectState &state, LensSample lens, const Breath &breath,
                           const Exposure &exposure, const Capabilities &caps,
                           const BreathResult &events, double dt,
                           EffectPreferences preferences = {}, const Rules &rules = {});
} // namespace curved::water
