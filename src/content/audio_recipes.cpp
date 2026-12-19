#include "audio/recipes.hpp"
#include "content/audio_json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
double checked(double value, double low, double high, std::string_view field) {
    if (!std::isfinite(value) || value < low || value > high)
        throw std::runtime_error("Invalid audio " + std::string(field));
    return value;
}
double number(const Json &row, const char *field, double low, double high, double fallback) {
    return checked(row.value(field, fallback), low, high, field);
}
void array(const Json &rows, std::size_t maximum) {
    if (!rows.is_array() || rows.empty() || rows.size() > maximum)
        throw std::runtime_error("Audio recipe collection exceeds its budget");
}
void slug(std::string_view id) {
    const auto colon = id.find(':');
    if (id.empty() || id.size() > 80 ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-:_") != std::string_view::npos ||
        (colon != std::string_view::npos &&
         (colon == 0 || colon + 1 == id.size() || id.find(':', colon + 1) != std::string_view::npos)))
        throw std::runtime_error("Invalid audio recipe ID " + std::string(id));
}
void component(const Json &row) {
    const double seconds = checked(row.at("seconds").get<double>(), .006, 14, "component duration");
    number(row, "at", 0, 14 - seconds, 0);
    number(row, "gain", .001, 2, 1);
    if (!row.contains("gain"))
        throw std::runtime_error("Audio component needs gain");
    number(row, "attack", 0, seconds, .003);
    number(row, "release", 0, seconds, .016);
    if (row.contains("decay")) number(row, "decay", .004, 30, 1);
    const auto mod = row.value("mod", std::array{0., 0.});
    checked(mod[0], 0, 180, "modulation rate");
    checked(mod[1], 0, 1, "modulation depth");
    if (row.at("kind") == "tone") {
        const auto &hz = row.at("hz");
        const auto range = hz.is_number() ? std::array{hz.get<double>(), hz.get<double>()}
                                          : hz.get<std::array<double, 2>>();
        checked(range[0], 15, 12000, "frequency");
        checked(range[1], 15, 12000, "frequency");
        array(row.at("partials"), 12);
        for (const auto &part : row.at("partials")) {
            const auto pair = part.get<std::array<double, 2>>();
            checked(pair[0], .1, 24, "partial ratio");
            checked(pair[1], 0, 2, "partial gain");
        }
    } else if (row.at("kind") == "noise") {
        const auto band = row.at("band").get<std::array<double, 2>>();
        checked(band[0], 0, 14000, "band low");
        checked(band[1], band[0] + 1, 19000, "band high");
    } else throw std::runtime_error("Unknown audio component kind");
}
void hash(std::uint64_t &value, std::string_view bytes) {
    for (const unsigned char byte : bytes) value = (value ^ byte) * 1099511628211ull;
    value = (value ^ 0xffu) * 1099511628211ull;
}
} // namespace

void merge_audio_bank_recipes(AudioBankRecipes &bank, std::string_view patch_text, std::string_view cue_text,
                              bool replace, bool mount_format, std::string_view source_pack) {
    const auto patch_doc = parse_audio_json(patch_text), cue_doc = parse_audio_json(cue_text);
    if (patch_doc.at("schema") != 1 || cue_doc.at("schema") != 1)
        throw std::runtime_error("Unsupported audio recipe schema");
    const auto &patch_rows = patch_doc.at("patches");
    if (!patch_rows.is_object() || patch_rows.empty() || patch_rows.size() > 128)
        throw std::runtime_error("Audio patch budget exceeded");
    auto patches = std::make_shared<std::map<std::string, std::string, std::less<>>>();
    for (const auto &[id, rows] : patch_rows.items()) {
        slug(id);
        array(rows, 12);
        for (const auto &row : rows) component(row);
        patches->emplace(id, rows.dump());
    }
    Json cues = Json::array();
    if (mount_format) {
        array(cue_doc.at("cues"), 32);
        cues = cue_doc.at("cues");
    } else {
        array(cue_doc.at("groups"), 20);
        for (const auto &group : cue_doc.at("groups")) {
            array(group.at("cues"), 64);
            for (const auto &cue : group.at("cues")) cues.push_back(cue);
        }
    }
    std::set<std::string> seen;
    double authored_duration = 0;
    for (auto row : cues) {
        const auto id = row.at("id").get<std::string>();
        slug(id);
        if (!seen.insert(id).second || (!replace && bank.cues.contains(id)))
            throw std::runtime_error("Duplicate audio cue without replace permission: " + id);
        if ((!mount_format && seen.size() > 256) || (mount_format && seen.size() > 32))
            throw std::runtime_error("Audio bank cue count exceeds its authored budget");
        if (!mount_format && row.at("n") != seen.size())
            throw std::runtime_error("Invalid audio cue ordinal");
        if (mount_format) row["placement"] = "point";
        const auto placement = row.at("placement").get<std::string>();
        if (placement != "point" && placement != "moving" && placement != "area" && placement != "listener")
            throw std::runtime_error("Invalid audio placement");
        const double seconds = checked(row.at("seconds").get<double>(), .06, 14, "cue duration");
        authored_duration += seconds;
        if (authored_duration > 320) throw std::runtime_error("Audio bank exceeds 320 authored seconds");
        if (row.value("loop", false) && seconds <= .18)
            throw std::runtime_error("Audio loop too short for crossfade");
        number(row, "peak", .05, .95, .3);
        number(row, "rate_spread", 0, .04, 0);
        array(row.at("layers"), 20);
        std::uint64_t fingerprint = 1469598103934665603ull;
        hash(fingerprint, row.dump());
        for (const auto &layer : row.at("layers")) {
            const auto patch = layer.at("patch").get<std::string>();
            const auto found = patches->find(patch);
            if (found == patches->end()) throw std::runtime_error("Missing audio patch " + patch);
            hash(fingerprint, patch);
            hash(fingerprint, found->second);
            const double at = number(layer, "at", 0, 14, 0);
            number(layer, "gain", .001, 2, 1);
            number(layer, "speed", .35, 2.2, 1);
            const auto spacing = number(layer, "spacing", 0, 5, 0);
            number(layer, "jitter", 0, spacing, 0);
            number(layer, "falloff", .25, 1, 1);
            if (layer.contains("lowpass")) number(layer, "lowpass", 35, 16000, 16000);
            const auto count = static_cast<int>(number(layer, "count", 1, 96, 1));
            if (count > 1 && spacing <= 0) throw std::runtime_error("Repeated audio layer needs spacing");
            if (at + (count - 1) * spacing >= seconds + (row.value("loop", false) ? .18 : 0))
                throw std::runtime_error("Audio layer starts after cue ends");
        }
        bank.cues.insert_or_assign(id, AudioCueRecipe{row.dump(), patches, fingerprint, replace, std::string(source_pack)});
    }
    if (bank.cues.size() > 512)
        throw std::runtime_error("Selected audio cue count exceeds 512");
    double duration = 0;
    for (const auto &[id, recipe] : bank.cues) {
        (void)id;
        duration += Json::parse(recipe.definition).at("seconds").get<double>();
    }
    if (duration > 640) throw std::runtime_error("Selected audio cue banks exceed 640 seconds");
}
} // namespace curved
