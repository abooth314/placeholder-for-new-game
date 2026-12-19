#include "audio/synth.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <numbers>
#include <stdexcept>
namespace curved {
std::vector<float> synthesize(const SoundRecipe &r, std::uint32_t seed) {
    std::vector<float> samples(static_cast<std::size_t>(std::ceil(r.duration * audio_rate)));
    double phase = 0, low = 0, previous = 0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double t = static_cast<double>(i) / audio_rate;
        // A short inharmonic resonant strike and filtered broadband energy avoid
        // sustained pitched notes while retaining the recipe's material cues.
        const double progress = std::min(1.0, t / std::max(.02, r.duration * .18));
        const double f = r.frequency + (r.end_frequency - r.frequency) * progress;
        phase += 2 * std::numbers::pi * f / audio_rate;
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        const double noise = seed / 2147483648.0 - 1;
        low = .86 * low + .14 * noise;
        const double attack = std::min(1.0, t / .002);
        const double tail = std::min(1.0, (r.duration - t) / .012);
        const double transient = std::exp(-7 * t / r.duration);
        const double resonance = std::exp(-r.damping * t / r.duration);
        const double strike = std::sin(phase) + .35 * std::sin(phase * 1.63);
        const double grit = .6 * (noise - previous * .45) + .8 * low;
        const double texture = r.brightness < 0 ? std::lerp(grit, low * 2.2, -r.brightness)
                                               : std::lerp(grit, (noise - previous) * .72, r.brightness);
        previous = noise;
        samples[i] = static_cast<float>(std::clamp(
            (r.tone * strike * resonance + r.noise * texture * transient) * attack * tail * r.gain,
            -.95, .95));
    }
    return samples;
}
void write_audio_demo(const Catalog &catalog, const std::filesystem::path &path) {
    std::vector<std::int16_t> data;
    for (auto &[id, r] : catalog.sounds) {
        auto samples = synthesize(r, static_cast<std::uint32_t>(data.size() + 9137));
        for (float x : samples)
            data.push_back(static_cast<std::int16_t>(x * 26000));
        data.insert(data.end(), audio_rate / 3, 0);
        (void)id;
    }
    write_pcm16_wave(path, data, 1);
}
void write_pcm16_wave(const std::filesystem::path &path, std::span<const std::int16_t> data, unsigned channels) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    auto word = [&](std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i)
            f.put(static_cast<char>((v >> (i * 8)) & 255));
    };
    const auto bytes = static_cast<std::uint32_t>(data.size() * 2);
    f.write("RIFF", 4);
    word(36 + bytes, 4);
    f.write("WAVEfmt ", 8);
    word(16, 4);
    word(1, 2);
    word(channels, 2);
    word(audio_rate, 4);
    word(audio_rate * 2 * channels, 4);
    word(2 * channels, 2);
    word(16, 2);
    f.write("data", 4);
    word(bytes, 4);
    for (auto sample : data)
        word(static_cast<std::uint16_t>(sample), 2);
    if (!f)
        throw std::runtime_error("Audio demo write failed");
}
} // namespace curved
