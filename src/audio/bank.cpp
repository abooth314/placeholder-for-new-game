#include "audio/bank.hpp"
#include "audio/synth.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>
#include <random>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
constexpr double loop_blend = .18;
constexpr double tau = 2 * std::numbers::pi;

std::size_t frames(double seconds) {
    return static_cast<std::size_t>(std::lround(seconds * audio_rate));
}
std::uint32_t seed(std::string_view name) {
    std::uint32_t hash = 2166136261u;
    for (const unsigned char ch : name)
        hash = (hash ^ ch) * 16777619u;
    return hash;
}
double uniform(std::mt19937 &rng, double low, double high) {
    return std::lerp(low, high, rng() * (1. / 4294967296.));
}
double checked(double value, double lo, double hi, std::string_view field) {
    if (!std::isfinite(value) || value < lo || value > hi)
        throw std::runtime_error("Invalid audio value for " + std::string(field));
    return value;
}
double number(const Json &row, const char *field, double lo, double hi, double fallback) {
    return checked(row.value(field, fallback), lo, hi, field);
}
void budget(const Json &array, std::size_t max) {
    if (!array.is_array() || array.empty() || array.size() > max)
        throw std::runtime_error("Audio array exceeds its authored budget");
}

void mix(std::vector<float> &output, const std::vector<float> &signal, std::size_t start,
         double gain, double speed = 1) {
    if (start >= output.size() || signal.empty())
        return;
    const std::size_t count = std::min(output.size() - start,
        1 + static_cast<std::size_t>((signal.size() - 1) / speed));
    for (std::size_t i = 0; i < count; ++i) {
        const double position = i * speed;
        const auto a = static_cast<std::size_t>(position);
        const auto b = std::min(a + 1, signal.size() - 1);
        output[start + i] += static_cast<float>(gain * std::lerp(signal[a], signal[b], position - a));
    }
}
void lowpass(std::vector<float> &signal, double hz) {
    const double step = -std::expm1(-tau * hz / audio_rate);
    double state = 0;
    for (auto &x : signal) {
        state += step * (x - state);
        x = static_cast<float>(state);
    }
}
void add_tone(std::vector<float> &out, const Json &component, double decay, std::mt19937 &rng) {
    const auto &hz = component.at("hz");
    const auto range = hz.is_number() ? std::array{hz.get<double>(), hz.get<double>()}
                                      : hz.get<std::array<double, 2>>();
    const double from = checked(range[0], 15, 12000, "hz");
    const double to = checked(range[1], 15, 12000, "hz");
    const auto &partials = component.at("partials");
    budget(partials, 12);
    for (const auto &partial : partials) {
        const auto pair = partial.get<std::array<double, 2>>();
        const double ratio = checked(pair[0], .1, 24, "partial");
        double strength = checked(pair[1], 0, 2, "partial gain");
        if (std::max(from, to) * ratio >= audio_rate * .21)
            continue;
        double phase = ratio == 1 ? 0 : uniform(rng, 0, tau);
        double step = tau * ratio * from / audio_rate;
        const double sweep = tau * ratio * (to - from) / (audio_rate * out.size());
        const double damping = decay ? std::exp(-.32 * std::max(0., ratio - 1) / (decay * audio_rate)) : 1;
        for (auto &x : out) {
            x += static_cast<float>(std::sin(phase) * strength);
            phase += step;
            step += sweep;
            strength *= damping;
        }
    }
}
void add_noise(std::vector<float> &out, const Json &component, std::mt19937 &rng) {
    const auto band = component.at("band").get<std::array<double, 2>>();
    const double low = checked(band[0], 0, 14000, "band low");
    const double high = checked(band[1], low + 1, 19000, "band high");
    const double low_step = -std::expm1(-tau * low / audio_rate);
    const double high_step = -std::expm1(-tau * high / audio_rate);
    double low_state = 0, high_state = 0, smooth = 0, energy = 0;
    for (auto &x : out) {
        high_state += high_step * (uniform(rng, -1, 1) - high_state);
        smooth += high_step * (high_state - smooth);
        low_state += low_step * (smooth - low_state);
        x = static_cast<float>(smooth - low_state);
        energy += x * x;
    }
    const auto gain = static_cast<float>(.32 / std::max(.001, std::sqrt(energy / out.size())));
    for (auto &x : out)
        x *= gain;
}
std::vector<float> synth_component(const Json &row, std::mt19937 &rng) {
    const double seconds = checked(row.at("seconds").get<double>(), .006, 14, "seconds");
    std::vector<float> output(frames(seconds));
    const double decay = row.contains("decay") ? number(row, "decay", .004, 30, 1) : 0;
    if (row.at("kind") == "tone")
        add_tone(output, row, decay, rng);
    else if (row.at("kind") == "noise")
        add_noise(output, row, rng);
    else
        throw std::runtime_error("Unknown audio component kind");
    const double attack = std::max<std::size_t>(1, frames(number(row, "attack", 0, seconds, .003)));
    const double release = std::max<std::size_t>(1, frames(number(row, "release", 0, seconds, .016)));
    const auto modulation = row.value("mod", std::array{0., 0.});
    const double step = tau * checked(modulation[0], 0, 180, "mod rate") / audio_rate;
    const double depth = checked(modulation[1], 0, 1, "mod depth");
    const double damping = decay ? std::exp(-1 / (decay * audio_rate)) : 1;
    double gain = checked(row.at("gain").get<double>(), .001, 2, "component gain");
    for (std::size_t i = 0; i < output.size(); ++i) {
        const double envelope = std::min(1., i / attack) * std::min(1., (output.size() - 1 - i) / release);
        const double flutter = depth ? 1 - .5 * depth * (1 - std::sin(i * step)) : 1;
        output[i] *= static_cast<float>(gain * envelope * flutter);
        gain *= damping;
    }
    return output;
}
class Patches {
  public:
    explicit Patches(const Json &definitions) : definitions_(definitions) {
        if (!definitions.is_object() || definitions.size() > 128)
            throw std::runtime_error("Audio patch budget exceeded");
    }
    const std::vector<float> &get(const std::string &id, unsigned variant) {
        const auto key = std::pair{id, variant};
        if (auto found = cache_.find(key); found != cache_.end())
            return found->second;
        const auto &definition = definitions_.at(id);
        budget(definition, 12);
        std::mt19937 rng(seed(id) ^ (variant * 0x9e3779b9u));
        std::vector<float> output;
        for (const auto &row : definition) {
            const auto start = frames(number(row, "at", 0, 14, 0));
            const auto component = synth_component(row, rng);
            if (start + component.size() > frames(14))
                throw std::runtime_error("Audio patch is longer than 14 seconds");
            output.resize(std::max(output.size(), start + component.size()));
            mix(output, component, start, 1);
        }
        total_ += output.size();
        if (total_ > frames(320))
            throw std::runtime_error("Audio patch synthesis memory budget exceeded");
        return cache_.emplace(key, std::move(output)).first->second;
    }

  private:
    const Json &definitions_;
    std::map<std::pair<std::string, unsigned>, std::vector<float>> cache_;
    std::size_t total_ = 0;
};
void add_layer(std::vector<float> &output, const Json &layer, Patches &patches, std::mt19937 &rng) {
    const auto id = layer.at("patch").get<std::string>();
    const double at = number(layer, "at", 0, 14, 0);
    const double speed = number(layer, "speed", .35, 2.2, 1);
    const double spacing = number(layer, "spacing", 0, 5, 0);
    const double jitter = number(layer, "jitter", 0, spacing, 0);
    const double falloff = number(layer, "falloff", .25, 1, 1);
    const double cutoff = layer.contains("lowpass") ? number(layer, "lowpass", 35, 16000, 16000) : 0;
    const int count = static_cast<int>(number(layer, "count", 1, 96, 1));
    if (count > 1 && spacing <= 0)
        throw std::runtime_error("Repeated audio layer needs positive spacing");
    double gain = number(layer, "gain", .001, 2, 1);
    for (int i = 0; i < count; ++i) {
        const auto start = frames(std::max(0., at + i * spacing + (i ? uniform(rng, -jitter, jitter) : 0)));
        if (start >= output.size())
            throw std::runtime_error("Audio layer starts after cue ends");
        const auto &take = patches.get(id, rng() & 1u);
        const double rate = speed * (count > 1 ? uniform(rng, .94, 1.06) : 1);
        const double strength = gain * (count > 1 ? uniform(rng, .78, 1.16) : 1);
        if (cutoff) {
            auto filtered = take;
            lowpass(filtered, cutoff);
            mix(output, filtered, start, strength, rate);
        } else
            mix(output, take, start, strength, rate);
        gain *= falloff;
    }
}
AudioPlacement placement(const Json &row) {
    const auto value = row.at("placement").get<std::string>();
    if (value == "point") return AudioPlacement::Point;
    if (value == "moving") return AudioPlacement::Moving;
    if (value == "area") return AudioPlacement::Area;
    if (value == "listener") return AudioPlacement::Listener;
    throw std::runtime_error("Invalid audio placement " + value);
}
AudioClip synth_cue(const Json &row, const std::string &id, Patches &patches) {
    const auto length = frames(checked(row.at("seconds").get<double>(), .06, 14, "seconds"));
    const bool loop = row.value("loop", false);
    const std::size_t blend = loop ? frames(loop_blend) : 0;
    if (loop && length <= blend)
        throw std::runtime_error("Audio loop too short for crossfade");
    std::vector<float> output(length + blend);
    std::mt19937 rng(seed(id));
    const auto &layers = row.at("layers");
    budget(layers, 20);
    for (const auto &layer : layers)
        add_layer(output, layer, patches, rng);
    if (loop) {
        for (std::size_t i = 0; i < blend; ++i) {
            const double mix = .5 - .5 * std::cos(std::numbers::pi * i / (blend - 1));
            output[length + i] = std::lerp(output[length + i], output[i], static_cast<float>(mix));
        }
        output.erase(output.begin(), output.begin() + static_cast<std::ptrdiff_t>(blend));
    } else {
        for (std::size_t i = 0; i < frames(.001); ++i)
            output[i] *= static_cast<float>(i) / frames(.001);
        for (std::size_t i = 0; i < frames(.015); ++i)
            output[output.size() - 1 - i] *= static_cast<float>(i) / frames(.015);
    }
    float peak = 0;
    for (const auto x : output)
        peak = std::max(peak, std::abs(x));
    if (!std::isfinite(peak) || peak < 1e-6f)
        throw std::runtime_error("Silent or invalid cue");
    const auto gain = static_cast<float>(number(row, "peak", .05, .95, .3) / peak);
    for (auto &x : output)
        x *= gain;
    return {std::move(output), placement(row), loop, 0,
            static_cast<float>(number(row, "rate_spread", 0, .04, 0))};
}
} // namespace

AudioBank synthesize_audio_bank(const AudioBankRecipes &recipes, const AudioBank *reuse,
                                std::string_view prefix) {
    struct PatchSet {
        Json definitions = Json::object();
        std::unique_ptr<Patches> synth;
    };
    std::map<const void *, PatchSet> sets;
    AudioBank bank;
    std::size_t total = 0;
    for (const auto &[id, recipe] : recipes.cues) {
        if (!id.starts_with(prefix)) continue;
        if (reuse) {
            const auto old = reuse->find(id);
            if (old != reuse->end() && old->second.recipe_fingerprint == recipe.fingerprint)
                continue;
        }
        auto &set = sets[recipe.patches.get()];
        if (!set.synth) {
            for (const auto &[patch, text] : *recipe.patches)
                set.definitions[patch] = Json::parse(text);
            set.synth = std::make_unique<Patches>(set.definitions);
        }
        try {
            auto clip = synth_cue(Json::parse(recipe.definition), id, *set.synth);
            clip.recipe_fingerprint = recipe.fingerprint;
            total += clip.samples.size();
            if (total > frames(640)) throw std::runtime_error("Selected audio cue banks exceed 640 seconds");
            bank.emplace(id, std::move(clip));
        } catch (const std::exception &error) {
            throw std::runtime_error("Audio cue [" + id + "]: " + error.what());
        }
    }
    return bank;
}
AudioBank load_audio_bank(const std::filesystem::path &assets, std::string_view prefix) {
    auto root = assets / "core/audio";
    if (!std::filesystem::exists(root)) root = assets / "audio";
    if (!std::filesystem::exists(root)) return {};
    AudioBankRecipes recipes;
    auto read = [](const std::filesystem::path &file) {
        if (std::filesystem::file_size(file) > 512 * 1024)
            throw std::runtime_error("Audio recipe file exceeds 512 KiB");
        std::ifstream stream(file, std::ios::binary);
        if (!stream) throw std::runtime_error("Cannot read audio recipe");
        return std::string((std::istreambuf_iterator<char>(stream)), {});
    };
    merge_audio_bank_recipes(recipes, read(root / "patches.json"), read(root / "cues.json"), false);
    const auto mounts = assets / "mounts/sounds.json";
    if (prefix.empty() && std::filesystem::exists(mounts)) {
        const auto text = read(mounts);
        merge_audio_bank_recipes(recipes, text, text, false, true);
    }
    return synthesize_audio_bank(recipes, nullptr, prefix);
}
} // namespace curved
