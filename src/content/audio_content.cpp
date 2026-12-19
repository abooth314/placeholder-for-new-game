#include "content/audio_content.hpp"
#include "content/audio_json.hpp"
#include "content/catalog.hpp"
#include "content/pack_inputs.hpp"
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
constexpr std::array<std::string_view, 16> material_names{
    "grass", "road", "mud", "water", "bridge", "rubble", "leaves", "stone",
    "paving", "stairs", "wood", "furniture", "barrel", "rail", "grave", "crypt"};
void keys(const Json &row, std::initializer_list<std::string_view> allowed) {
    if (!row.is_object()) throw std::runtime_error("Expected audio object");
    for (const auto &[key, value] : row.items()) {
        (void)value;
        if (std::ranges::find(allowed, key) == allowed.end())
            throw std::runtime_error("Unknown audio field " + key);
    }
}
std::string name(const Json &row, const char *field, bool optional = false) {
    const auto value = row.value(field, std::string{});
    if ((!optional && value.empty()) || value.size() > 128 || value.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid audio name for " + std::string(field));
    return value;
}
double number(const Json &row, const char *field, double low, double high, double fallback) {
    const double value = row.value(field, fallback);
    if (!std::isfinite(value) || value < low || value > high)
        throw std::runtime_error("Invalid audio value for " + std::string(field));
    return value;
}
unsigned integer(const Json &row, const char *field, unsigned low, unsigned high, unsigned fallback) {
    if (row.contains(field) && !row.at(field).is_number_unsigned() && !row.at(field).is_number_integer())
        throw std::runtime_error("Audio integer expected for " + std::string(field));
    return static_cast<unsigned>(number(row, field, low, high, fallback));
}
const Json &rows(const Json &root, const char *key, std::size_t maximum) {
    static const Json empty = Json::array();
    if (!root.contains(key)) return empty;
    const auto &value = root.at(key);
    if (!value.is_array() || value.size() > maximum)
        throw std::runtime_error("Audio collection exceeds budget: " + std::string(key));
    return value;
}
template<class Map, class Value>
void insert(Map &map, std::string id, Value value, bool replace, std::size_t maximum) {
    if (map.contains(id) && !replace) throw std::runtime_error("Duplicate audio definition " + id);
    map.insert_or_assign(std::move(id), std::move(value));
    if (map.size() > maximum) throw std::runtime_error("Selected audio definition budget exceeded");
}
template<class Value>
void insert(std::vector<Value> &items, Value value, bool replace, std::size_t maximum) {
    const auto old = std::ranges::find(items, value.id, &Value::id);
    if (old != items.end()) {
        if (!replace) throw std::runtime_error("Duplicate audio definition " + value.id);
        *old = std::move(value);
    } else items.push_back(std::move(value));
    if (items.size() > maximum) throw std::runtime_error("Selected audio definition budget exceeded");
}
AudioAudience audience(const Json &row) {
    const auto text = row.value("audience", "automatic");
    if (text == "automatic") return AudioAudience::Automatic;
    if (text == "world") return AudioAudience::World;
    if (text == "listener") return AudioAudience::Listener;
    throw std::runtime_error("Unknown audio audience");
}
AcousticMaterial material(std::string_view id) {
    const auto found = std::ranges::find(material_names, id);
    if (found == material_names.end()) throw std::runtime_error("Unknown acoustic material " + std::string(id));
    return static_cast<AcousticMaterial>(found - material_names.begin());
}
void definitions(AudioContent &out, const Json &root, bool replace) {
    keys(root, {"schema", "abilities", "policies", "bindings", "materials", "armor_gear", "props", "areas",
                "rivers", "foot_reactions", "animals", "material_bindings", "music_routes", "feedback", "wisp_binding"});
    if (root.at("schema") != 1) throw std::runtime_error("Unsupported audio binding schema");
    std::set<std::string> seen;
    const auto unique = [&](std::string category, const std::string &id) {
        if (!seen.insert(category + "/" + id).second) throw std::runtime_error("Repeated audio definition " + id);
    };
    for (const auto &row : rows(root, "abilities", 128)) {
        keys(row, {"id", "cast", "impact"});
        const auto id = name(row, "id"); unique("ability", id);
        insert(out.abilities, id, std::array{name(row, "cast", true), name(row, "impact", true)}, replace, 256);
    }
    for (const auto &row : rows(root, "policies", 128)) {
        keys(row, {"id", "cue", "prefix", "range", "priority", "minimum_distance", "delay", "audience"});
        AudioPolicyRule value;
        value.id = name(row, "id"); unique("policy", value.id);
        value.selector = name(row, "cue"); value.prefix = row.value("prefix", false);
        value.policy = {static_cast<float>(number(row, "range", .1, 500, 52)),
                        static_cast<float>(number(row, "priority", .1, 10, 6)),
                        static_cast<float>(number(row, "minimum_distance", 0, 500, 0)),
                        static_cast<float>(number(row, "delay", 0, 10, 0)), audience(row)};
        if (value.policy.minimum_distance > value.policy.range) throw std::runtime_error("Audio minimum exceeds range");
        insert(out.policies, std::move(value), replace, 256);
    }
    for (const auto &row : rows(root, "bindings", 512)) {
        keys(row, {"id", "cue", "alternate", "phase", "gain", "delay", "offset", "duration", "range", "priority",
                   "rate", "audience", "ambience", "own_team_only", "period_ticks", "cooldown", "position"});
        AudioBinding value;
        value.id = name(row, "id"); unique("binding", value.id);
        value.cue = name(row, "cue", true); value.alternate = name(row, "alternate", true);
        value.phase = name(row, "phase", true);
        value.gain = static_cast<float>(number(row, "gain", 0, 2, 1));
        value.delay = static_cast<float>(number(row, "delay", 0, 10, 0));
        value.offset = static_cast<float>(number(row, "offset", 0, 14, 0));
        value.duration = static_cast<float>(number(row, "duration", 0, 14, 0));
        value.range = static_cast<float>(number(row, "range", 0, 500, 0));
        value.priority = static_cast<float>(number(row, "priority", 0, 10, 0));
        value.rate = static_cast<float>(number(row, "rate", .1, 4, 1));
        value.audience = audience(row); value.ambience = row.value("ambience", false);
        value.own_team_only = row.value("own_team_only", false);
        value.period_ticks = integer(row, "period_ticks", 0, 36000, 0);
        value.cooldown = number(row, "cooldown", 0, 600, 0);
        if (row.contains("position")) value.position = row.at("position").get<std::array<double, 3>>();
        for (const auto x : value.position) if (!std::isfinite(x) || std::abs(x) > 100) throw std::runtime_error("Invalid audio binding position");
        const auto id = value.id; insert(out.bindings, id, std::move(value), replace, 1024);
    }
    for (const auto *category : {"materials", "armor_gear"}) {
        if (!root.contains(category)) continue;
        const auto &table = root.at(category);
        if (!table.is_object() || table.size() > 32) throw std::runtime_error("Invalid acoustic material table");
        for (const auto &[id, value] : table.items()) {
            if (std::string_view(category) == "materials") material(id);
            else if (std::ranges::find(armor_types, id) == armor_types.end()) throw std::runtime_error("Unknown armor type");
            insert(std::string_view(category) == "materials" ? out.materials : out.armor_gear,
                   id, value.get<std::string>(), replace, 32);
        }
    }
    for (const auto &row : rows(root, "props", 256)) {
        keys(row, {"id", "visual", "prefix", "anchor", "cue", "below_cue", "cue_overrides", "role", "below_portal_role",
                   "above_only", "index_stride", "offset", "height_fraction", "minimum_height", "gain", "range",
                   "priority", "interval", "interval_variants", "phase_seconds", "phase_jitter", "window", "window_seconds",
                   "spot_budget", "grove_radius", "propagate"});
        AudioPropRule value;
        value.id = name(row, "id"); unique("prop", value.id);
        value.visual = name(row, "visual", true); value.prefix = row.value("prefix", false);
        const auto anchor = row.value("anchor", "object");
        if (anchor == "object") value.anchor = AudioPropRule::Anchor::Object;
        else if (anchor == "torch") value.anchor = AudioPropRule::Anchor::Torch;
        else if (anchor == "candle") value.anchor = AudioPropRule::Anchor::Candle;
        else if (anchor == "lantern") value.anchor = AudioPropRule::Anchor::Lantern;
        else if (anchor == "fortress") value.anchor = AudioPropRule::Anchor::Fortress;
        else throw std::runtime_error("Unknown audio attachment anchor");
        value.cue = name(row, "cue"); value.below_cue = name(row, "below_cue", true);
        value.role = name(row, "role", true); value.below_portal_role = name(row, "below_portal_role", true);
        if (row.contains("cue_overrides")) value.cue_overrides = row.at("cue_overrides").get<decltype(value.cue_overrides)>();
        if (value.cue_overrides.size() > 32) throw std::runtime_error("Audio cue override budget exceeded");
        value.above_only = row.value("above_only", false);
        value.index_stride = integer(row, "index_stride", 1, 1024, 1);
        value.interval_variants = integer(row, "interval_variants", 0, 1024, 0);
        if (row.contains("offset")) value.offset = row.at("offset").get<std::array<double, 3>>();
        for (const auto x : value.offset) if (!std::isfinite(x) || std::abs(x) > 500) throw std::runtime_error("Invalid audio offset");
        value.height_fraction = number(row, "height_fraction", 0, 2, 0);
        value.minimum_height = number(row, "minimum_height", 0, 500, 0);
        value.gain = static_cast<float>(number(row, "gain", 0, 2, 1));
        value.range = static_cast<float>(number(row, "range", .1, 500, 18));
        value.priority = static_cast<float>(number(row, "priority", .1, 10, 2));
        value.interval = number(row, "interval", 0, 600, 0);
        value.phase_seconds = number(row, "phase_seconds", 0, 600, 0);
        value.phase_jitter = row.value("phase_jitter", true);
        value.window = number(row, "window", .001, 10, .15);
        value.window_seconds = row.value("window_seconds", false);
        value.spot_budget = row.value("spot_budget", true);
        value.grove_radius = number(row, "grove_radius", 0, 100, 0);
        value.propagate = row.value("propagate", false);
        if (value.interval == 0 && value.interval_variants) throw std::runtime_error("Audio interval variants need interval");
        insert(out.props, std::move(value), replace, 512);
    }
    if (root.contains("material_bindings")) {
        const auto &groups = root.at("material_bindings");
        if (!groups.is_object() || groups.size() > 16) throw std::runtime_error("Invalid material binding groups");
        for (const auto &[channel, table] : groups.items()) {
            if (channel.empty() || channel.size() > 80 || !table.is_object() || table.size() > 16)
                throw std::runtime_error("Invalid material binding table");
            auto &target = out.material_bindings[channel];
            for (const auto &[id, entry] : table.items()) {
                material(id); insert(target, id, entry.get<std::string>(), replace, 16);
            }
        }
        if (out.material_bindings.size() > 32) throw std::runtime_error("Material binding group budget exceeded");
    }
    for (const auto &row : rows(root, "areas", 64)) {
        keys(row, {"id", "binding", "source_offset", "underground", "crypt", "grove", "material", "surface"});
        AudioAreaRule value;
        value.id = name(row, "id"); unique("area", value.id); value.binding = name(row, "binding");
        value.source_offset = integer(row, "source_offset", 0, 99, 0);
        if (row.contains("underground")) value.underground = row.at("underground").get<bool>();
        if (row.contains("crypt")) value.crypt = row.at("crypt").get<bool>();
        if (row.contains("grove")) value.grove = row.at("grove").get<bool>();
        if (row.contains("material")) value.material = material(row.at("material").get<std::string>());
        value.surface = row.value("surface", false);
        insert(out.areas, std::move(value), replace, 128);
    }
    if (root.contains("rivers")) {
        if (out.rivers && !replace) throw std::runtime_error("River audio replacement needs permission");
        const auto &row = root.at("rivers");
        keys(row, {"current", "bridge", "bank", "eddy", "reach", "crossing_reach", "height", "bank_height",
                   "bank_offset", "raised_bank_offset", "eddy_offset"});
        AudioRiverRules value;
        value.current = name(row, "current"); value.bridge = name(row, "bridge");
        value.bank = name(row, "bank"); value.eddy = name(row, "eddy");
        value.reach = number(row, "reach", 1, 500, 32);
        value.crossing_reach = number(row, "crossing_reach", 0, 100, 6.5);
        value.height = number(row, "height", -5, 5, .16); value.bank_height = number(row, "bank_height", -5, 5, .18);
        value.bank_offset = number(row, "bank_offset", .1, 100, 2.25);
        value.raised_bank_offset = number(row, "raised_bank_offset", .1, 100, 4);
        value.eddy_offset = number(row, "eddy_offset", .1, 100, 3.8);
        out.rivers = std::move(value);
    }
    for (const auto &row : rows(root, "foot_reactions", 32)) {
        keys(row, {"id", "visual", "binding", "material", "minimum_height", "cooldown"});
        AudioFootReaction value;
        value.id = name(row, "id"); unique("foot", value.id);
        value.visual = name(row, "visual"); value.binding = name(row, "binding");
        value.material = material(name(row, "material"));
        value.minimum_height = number(row, "minimum_height", 0, 100, 0);
        value.cooldown = number(row, "cooldown", 0, 60, 0);
        insert(out.foot_reactions, std::move(value), replace, 64);
    }
    for (const auto &row : rows(root, "music_routes", 128)) {
        keys(row, {"map", "phase", "playlist"});
        const auto id = name(row, "map") + "|" + name(row, "phase", true); unique("route", id);
        insert(out.music_routes, id, name(row, "playlist"), replace, 256);
    }
    for (const auto &row : rows(root, "animals", 64)) {
        keys(row, {"id", "binding", "unit", "motion", "minimum_speed", "maximum_speed"});
        AudioAnimalRule value;
        value.id = name(row, "id"); unique("animal", value.id);
        value.binding = name(row, "binding"); value.unit = name(row, "unit", true);
        const auto motion = name(row, "motion");
        if (motion == "graze") value.motion = static_cast<unsigned>(AnimalMotion::Graze);
        else if (motion == "crawl") value.motion = static_cast<unsigned>(AnimalMotion::Crawl);
        else if (motion == "fly") value.motion = static_cast<unsigned>(AnimalMotion::Fly);
        else throw std::runtime_error("Unknown animal audio motion");
        value.minimum_speed = number(row, "minimum_speed", -1, 100, -1);
        value.maximum_speed = number(row, "maximum_speed", -1, 100, 100);
        if (value.maximum_speed <= value.minimum_speed) throw std::runtime_error("Empty animal audio speed range");
        insert(out.animals, std::move(value), replace, 128);
    }
    constexpr std::array feedback_names{"melee", "arrow", "heal", "siege", "impact", "collapse", "hoof", "magic",
        "block", "scrape", "stone", "ward", "pulse", "rune-burst", "aegis", "radiance", "ward-break", "judgment", "ability"};
    for (const auto &row : rows(root, "feedback", 32)) {
        keys(row, {"kind", "bindings"});
        const auto id = name(row, "kind"); unique("feedback", id);
        const auto found = std::ranges::find(feedback_names, id);
        if (found == feedback_names.end()) throw std::runtime_error("Unknown native audio feedback kind");
        const auto kind = static_cast<int>(found - feedback_names.begin());
        if (out.feedback.contains(kind) && !replace) throw std::runtime_error("Duplicate feedback binding");
        const auto &bindings = rows(row, "bindings", 8);
        out.feedback.insert_or_assign(kind, bindings.get<std::vector<std::string>>());
    }
    if (root.contains("wisp_binding")) {
        if (!out.wisp_binding.empty() && !replace) throw std::runtime_error("Duplicate wisp binding");
        out.wisp_binding = name(root, "wisp_binding");
    }
}
} // namespace

void prepare_audio_content(Catalog &catalog, PackInputs &inputs) {
    auto content = std::make_shared<AudioContent>();
    bool selected = false;
    for (const auto &pack : catalog.pack_sources) {
        std::string context = pack.id + "/modules/audio.json";
        try {
            const auto text = inputs.read_optional(pack, "modules/audio.json", 128 * 1024);
            if (!text) continue;
            selected = true;
            const auto module = parse_audio_json(*text);
            keys(module, {"schema", "definitions", "banks", "scores"});
            if (module.at("schema") != 1) throw std::runtime_error("Unsupported audio module schema");
            for (const auto &bank : rows(module, "banks", 16)) {
                keys(bank, {"patches", "cues", "mount_format"});
                const auto patches = name(bank, "patches"), cues = name(bank, "cues");
                context = pack.id + "/" + cues;
                const auto patch_text = inputs.read_required(pack, patches, 512 * 1024);
                const auto cue_text = inputs.read_required(pack, cues, 512 * 1024);
                merge_audio_bank_recipes(content->bank, patch_text, cue_text, pack.replace,
                                         bank.value("mount_format", false), pack.id);
            }
            for (const auto &file : rows(module, "scores", 16)) {
                const auto relative = file.get<std::string>(); context = pack.id + "/" + relative;
                merge_music_score(content->score, inputs.read_required(pack, relative, 512 * 1024), pack.replace);
            }
            for (const auto &file : rows(module, "definitions", 16)) {
                const auto relative = file.get<std::string>(); context = pack.id + "/" + relative;
                definitions(*content, parse_audio_json(inputs.read_required(pack, relative, 512 * 1024)), pack.replace);
            }
        } catch (const std::exception &error) {
            throw std::runtime_error(context + ": " + error.what());
        }
    }
    const auto cue = [&](std::string_view id) {
        if (!id.empty() && !content->bank.cues.contains(id) && !catalog.sounds.contains(std::string(id)))
            throw std::runtime_error("Audio binding references missing cue " + std::string(id));
    };
    // Legacy and layered recipes are alternative authoring formats. A pack
    // can supply both for one identity (as stock animal sounds already do).
    // Between distinct packs the later selected owner must explicitly allow
    // replacement, whichever format that owner uses. Identity spelling is
    // never treated as proof of ownership.
    std::map<std::string, std::size_t, std::less<>> pack_order;
    for (std::size_t index = 0; index < catalog.pack_sources.size(); ++index)
        pack_order.emplace(catalog.pack_sources[index].id, index);
    for (auto it = content->bank.cues.begin(); it != content->bank.cues.end();) {
        const auto &[id, recipe] = *it;
        const auto legacy = catalog.sounds.find(id);
        if (legacy == catalog.sounds.end()) { ++it; continue; }
        const auto &legacy_pack = legacy->second.source_pack;
        const auto layered_index = pack_order.find(recipe.source_pack), legacy_index = pack_order.find(legacy_pack);
        if (!legacy_pack.empty() && legacy_pack == recipe.source_pack) { ++it; continue; }
        if (layered_index == pack_order.end() || (!legacy_pack.empty() && legacy_index == pack_order.end()))
            throw std::runtime_error("Missing audio definition owner for " + id);
        if (legacy_pack.empty() || layered_index->second > legacy_index->second) {
            if (!recipe.replace_legacy)
                throw std::runtime_error("Layered replacement of legacy cue requires pack replace:true: " + id);
            content->layered_overrides.insert(id);
            ++it;
        } else {
            if (!catalog.pack_sources[legacy_index->second].replace)
                throw std::runtime_error("Legacy replacement of layered cue requires pack replace:true: " + id);
            content->legacy_overrides.insert(id);
            it = content->bank.cues.erase(it);
        }
    }
    const auto binding = [&](const std::string &id) {
        if (!content->bindings.contains(id)) throw std::runtime_error("Missing audio binding " + id);
    };
    for (const auto &[id, stages] : content->abilities) {
        if (!catalog.abilities.contains(id)) throw std::runtime_error("Audio references missing ability " + id);
        for (const auto &stage : stages) cue(stage);
    }
    for (const auto &[id, value] : content->bindings) { (void)id; cue(value.cue); cue(value.alternate); }
    for (const auto &[id, value] : content->materials) { (void)id; cue(value); }
    for (const auto &[id, value] : content->armor_gear) { (void)id; cue(value); }
    for (const auto &value : content->props) {
        cue(value.cue); cue(value.below_cue);
        if (!value.visual.empty() && !value.prefix && !catalog.visuals.contains(value.visual))
            throw std::runtime_error("Audio attachment references missing visual " + value.visual);
        for (const auto &[id, override] : value.cue_overrides) { (void)id; cue(override); }
    }
    for (const auto &value : content->areas) binding(value.binding);
    if (content->rivers) for (const auto *id : {&content->rivers->current, &content->rivers->bridge, &content->rivers->bank, &content->rivers->eddy}) binding(*id);
    for (const auto &value : content->foot_reactions) binding(value.binding);
    for (const auto &[channel, table] : content->material_bindings) {
        (void)channel; for (const auto &[id, value] : table) { (void)id; binding(value); }
    }
    for (const auto &value : content->animals) {
        binding(value.binding);
        if (!content->bindings.at(value.binding).period_ticks) throw std::runtime_error("Animal audio requires a period");
        if (!value.unit.empty() && !catalog.units.contains(value.unit)) throw std::runtime_error("Animal audio references missing unit " + value.unit);
    }
    for (const auto &[kind, ids] : content->feedback) { (void)kind; for (const auto &id : ids) binding(id); }
    if (!content->wisp_binding.empty()) binding(content->wisp_binding);
    validate_music_library(content->score);
    for (const auto &[route, playlist] : content->music_routes)
        if (!content->score.playlists.contains(playlist)) throw std::runtime_error("Audio music route " + route + " references missing playlist " + playlist);
    // Commit only after every source and cross-reference succeeded.
    catalog.audio_content = selected ? std::move(content) : nullptr;
}
std::string_view ability_cue(const Catalog &catalog, std::string_view id, AbilityStage stage) {
    if (!catalog.audio_content) return {};
    const auto found = catalog.audio_content->abilities.find(id);
    const auto index = static_cast<unsigned>(stage);
    return found == catalog.audio_content->abilities.end() || index >= 2 ? std::string_view{} : found->second[index];
}
AudioCuePolicy audio_policy(const AudioContent *content, std::string_view cue) {
    if (content) for (auto it = content->policies.rbegin(); it != content->policies.rend(); ++it)
        if (it->prefix ? cue.starts_with(it->selector) : cue == it->selector) return it->policy;
    return {};
}
const AudioBinding *audio_binding(const AudioContent *content, std::string_view id) {
    if (!content) return nullptr;
    const auto found = content->bindings.find(id);
    return found == content->bindings.end() ? nullptr : &found->second;
}
std::string_view material_cue(const Catalog &catalog, AcousticMaterial type) {
    const auto index = static_cast<unsigned>(type);
    if (!catalog.audio_content || index >= material_names.size()) return {};
    const auto &items = catalog.audio_content->materials;
    const auto found = items.find(material_names[index]);
    return found == items.end() ? std::string_view{} : found->second;
}
std::string_view armor_gear_cue(const Catalog &catalog, ArmorType type) {
    const auto index = static_cast<unsigned>(type);
    if (!catalog.audio_content || index >= armor_types.size()) return {};
    const auto &items = catalog.audio_content->armor_gear;
    const auto found = items.find(armor_types[index]);
    return found == items.end() ? std::string_view{} : found->second;
}
std::string_view material_binding(const Catalog &catalog, std::string_view channel, AcousticMaterial type) {
    const auto index = static_cast<unsigned>(type);
    if (!catalog.audio_content || index >= material_names.size()) return {};
    const auto group = catalog.audio_content->material_bindings.find(channel);
    if (group == catalog.audio_content->material_bindings.end()) return {};
    const auto found = group->second.find(material_names[index]);
    return found == group->second.end() ? std::string_view{} : found->second;
}
std::string_view music_playlist(const AudioContent *content, std::string_view map, std::string_view phase) {
    if (!content) return map;
    for (const auto &key : {std::string(map) + "|" + std::string(phase), std::string("*|") + std::string(phase), std::string(map) + "|"}) {
        const auto found = content->music_routes.find(key);
        if (found != content->music_routes.end()) return found->second;
    }
    return content->score.playlists.contains(map) ? map : std::string_view{};
}
} // namespace curved
