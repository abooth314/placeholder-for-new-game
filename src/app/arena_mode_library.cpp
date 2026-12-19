#include "app/arena_mode_library.hpp"
#include "core/path.hpp"
#include "content/catalog.hpp"
#include "content/matches_content.hpp"
#include <algorithm>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr auto max_file_size = 64 * 1024;

auto by_id(const std::vector<ArenaMode> &entries, std::string_view id) {
    return std::ranges::find(entries, id, &ArenaMode::id);
}

std::string_view trim(std::string_view text) {
    const auto start = text.find_first_not_of(' ');
    return start == std::string_view::npos ? std::string_view{} :
        text.substr(start, text.find_last_not_of(' ') - start + 1);
}

bool same_name(std::string_view lhs, std::string_view rhs) {
    const auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c; };
    return std::ranges::equal(lhs, rhs, {}, lower, lower);
}

bool valid_text(std::string_view text, std::size_t maximum, bool multiline) {
    return text.size() <= maximum && std::ranges::none_of(text, [multiline](unsigned char c) {
        return (c < 32 || c == 127) && !(multiline && (c == '\n' || c == '\t'));
    });
}

bool valid_mode(const ArenaMode &mode) {
    return !trim(mode.name).empty() && trim(mode.name) == mode.name &&
           valid_text(mode.name, ArenaModeLibrary::max_name, false) &&
           valid_text(mode.description, ArenaModeLibrary::max_description, true) && mode.rules.in_range();
}

constexpr std::pair<const char *, int ArenaRules::*> numeric_rules[] = {
    {"fighters_per_team", &ArenaRules::fighters_per_team}, {"round_seconds", &ArenaRules::round_seconds},
    {"lives_per_fighter", &ArenaRules::lives_per_fighter}, {"round_limit", &ArenaRules::round_limit},
    {"respawn_seconds", &ArenaRules::respawn_seconds}, {"score_limit", &ArenaRules::score_limit},
    {"kill_points", &ArenaRules::kill_points}, {"death_points", &ArenaRules::death_points},
};

ArenaMode decode(const Json &record, const std::string &id) {
    ArenaMode mode{id, record.at("name").get<std::string>(), record.at("description").get<std::string>(), {}};
    const auto &rules = record.at("rules");
    for (const auto &[key, member] : numeric_rules) {
        const auto &value = rules.at(key);
        if (!value.is_number_integer() || value.get<double>() < std::numeric_limits<int>::min() ||
            value.get<double>() > std::numeric_limits<int>::max())
            throw std::runtime_error("Invalid Arena rule value.");
        mode.rules.*member = value.get<int>();
    }
    mode.rules.survival_wins = rules.at("survival_wins").get<bool>();
    mode.rules.randomize_team_spawns = rules.value("randomize_team_spawns", false);
    if (rules.contains("control_points")) {
        const auto &value = rules.at("control_points");
        if (!value.is_number_integer() || value.get<double>() < 0 || value.get<double>() > ArenaRules::max_event_points)
            throw std::runtime_error("Invalid Arena control points.");
        mode.rules.control_points = value.get<int>();
    }
    if (!valid_mode(mode))
        throw std::runtime_error("Invalid Arena mode.");
    return mode;
}

Json encode(const ArenaMode &mode) {
    Json rules{{"survival_wins", mode.rules.survival_wins},
               {"randomize_team_spawns", mode.rules.randomize_team_spawns}, {"control_points", mode.rules.control_points}};
    for (const auto &[key, member] : numeric_rules)
        rules[key] = mode.rules.*member;
    return {{"name", mode.name}, {"description", mode.description}, {"rules", std::move(rules)}};
}
} // namespace

ArenaModeLibrary::ArenaModeLibrary(const fs::path &profile, ArenaRules legacy_elimination, const fs::path &assets)
    : path_(filesystem_io_path(profile / "arena-modes.json")),
      defaults_{{std::string(arena_skirmish_preset), "Skirmish",
                 "Fight across the Arena with unlimited lives. Fallen fighters return after a short delay.", {}},
                {std::string(arena_elimination_preset), "Elimination",
                 "Each fighter gets one life per round. The last team standing wins, or the highest score when time expires.",
                 legacy_elimination},
                {std::string(arena_domination_preset), "Domination",
                 "Dismount and secure three posts, then hold them to score. First to 150 wins each round; unlimited lives and repeating rounds.",
                 ArenaRules::domination()}},
      entries_(defaults_), draft_(entries_.front()), remembered_(draft_) {
    try {
        if (!assets.empty()) {
            const auto catalog = load_catalog(assets, profile, assets / "arena");
            const auto decode_stock = [&](const MatchDefinition &definition, ArenaMode mode) {
                mode.name = definition.name;
                mode.description = match_label(catalog, definition.id, "description", mode.description);
                for (const auto &[key, member] : numeric_rules)
                    mode.rules.*member = static_cast<int>(definition.number(key, mode.rules.*member));
                mode.rules.control_points = static_cast<int>(definition.number("control_points", mode.rules.control_points));
                mode.rules.survival_wins = definition.number("survival_wins", mode.rules.survival_wins) != 0;
                mode.rules.randomize_team_spawns = definition.number("randomize_team_spawns", mode.rules.randomize_team_spawns) != 0;
                if (!valid_mode(mode) || !mode.rules.launch_issue().empty())
                    throw std::runtime_error("Invalid pack Arena preset: " + definition.id);
                return mode;
            };
            for (auto &mode : defaults_)
                if (const auto *definition = match_definition(catalog, "arena:" + mode.id)) {
                    // A pre-library player's migrated Elimination setup still
                    // takes precedence over the pack's stock rule values.
                    if (mode.id == arena_elimination_preset && legacy_elimination != ArenaRules::elimination()) continue;
                    mode = decode_stock(*definition, std::move(mode));
                }
            if (catalog.matches_content)
                for (const auto &[id, definition] : catalog.matches_content->definitions)
                    if (definition.has("arena") && id != "arena:skirmish" && id != "arena:elimination" && id != "arena:domination") {
                        if (defaults_.size() >= max_custom_modes + 3) throw std::runtime_error("Arena pack preset budget exceeded");
                        defaults_.push_back(decode_stock(definition, ArenaMode{id, definition.name, "", {}}));
                    }
            entries_ = defaults_;
            draft_ = remembered_ = entries_.front();
        }
        if (!fs::exists(path_))
            return;
        if (fs::file_size(path_) > max_file_size)
            throw std::runtime_error("Arena mode file is too large.");
        std::ifstream input(path_, std::ios::binary);
        const auto document = Json::parse(input);
        if (document.at("schema") != 1 || !document.at("modes").is_object() ||
            document.at("modes").size() > max_custom_modes + defaults_.size())
            throw std::runtime_error("Unsupported Arena mode file.");
        auto entries = defaults_;
        for (const auto &[id, record] : document.at("modes").items()) {
            auto decoded = decode(record, id);
            if (!decoded.rules.launch_issue().empty())
                throw std::runtime_error("A saved Arena mode has invalid rules.");
            const auto existing = std::ranges::find(entries, id, &ArenaMode::id);
            if (existing != entries.end()) {
                if (decoded.name != existing->name)
                    throw std::runtime_error("Invalid built-in Arena mode name.");
                *existing = std::move(decoded);
            } else {
                if (!id.starts_with("custom-") || id.size() > 9 || id.size() == 7 ||
                    id.find_first_not_of("0123456789", 7) != std::string::npos ||
                    entries.size() >= max_custom_modes + defaults_.size() ||
                    std::ranges::any_of(entries, [&](const auto &mode) { return same_name(mode.name, decoded.name); }))
                    throw std::runtime_error("Invalid custom Arena mode identity.");
                entries.push_back(std::move(decoded));
            }
        }
        const auto selected = by_id(entries, document.at("selected").get<std::string>());
        if (selected == entries.end())
            throw std::runtime_error("Unknown selected Arena mode.");
        auto draft = document.contains("draft") ? decode(document.at("draft"), selected->id) : *selected;
        if (draft.name != selected->name)
            throw std::runtime_error("Invalid Arena draft name.");
        const auto map = document.value("map", std::string(arena_session_id));
        entries_ = std::move(entries);
        draft_ = remembered_ = std::move(draft);
        selected_map_ = remembered_map_ = map;
    } catch (const std::exception &) {
        load_error_ = error_ = "Could not read arena-modes.json in this profile.";
    }
}

const ArenaMode *ArenaModeLibrary::find(std::string_view id) const {
    const auto match = by_id(entries_, id);
    return match == entries_.end() ? nullptr : &*match;
}

bool ArenaModeLibrary::dirty() const { return draft_ != *find(draft_.id); }

void ArenaModeLibrary::select(std::string_view id) {
    if (const auto *mode = find(id)) {
        draft_ = *mode;
        error_ = load_error_;
    }
}

bool ArenaModeLibrary::save() {
    auto entries = entries_;
    *std::ranges::find(entries, draft_.id, &ArenaMode::id) = draft_;
    if (!write(entries, draft_))
        return false;
    entries_ = std::move(entries);
    return true;
}

bool ArenaModeLibrary::save_as(std::string_view name) {
    name = trim(name);
    if (name.empty() || !valid_text(name, max_name, false)) {
        error_ = "Enter a mode name up to 48 bytes long.";
        return false;
    }
    if (std::ranges::any_of(entries_, [&](const auto &mode) { return same_name(mode.name, name); })) {
        error_ = "An Arena mode already uses that name.";
        return false;
    }
    auto copy = draft_;
    bool found = false;
    for (std::size_t index = 1; index <= max_custom_modes; ++index) {
        copy.id = "custom-" + std::to_string(index);
        if (!find(copy.id)) {
            found = true;
            break;
        }
    }
    if (!found || entries_.size() >= defaults_.size() + max_custom_modes) {
        error_ = "The profile has reached its custom mode limit.";
        return false;
    }
    copy.name = name;
    auto entries = entries_;
    entries.push_back(copy);
    if (!write(entries, copy))
        return false;
    entries_ = std::move(entries);
    draft_ = std::move(copy);
    return true;
}

bool ArenaModeLibrary::remember() {
    return (draft_ == remembered_ && selected_map_ == remembered_map_) || write(entries_, draft_);
}

bool ArenaModeLibrary::write(const std::vector<ArenaMode> &entries, const ArenaMode &draft) {
    if (!load_error_.empty()) {
        error_ = load_error_;
        return false;
    }
    auto stage = path_;
    stage += ".tmp";
    try {
        if (!valid_mode(draft))
            throw std::runtime_error("Check the Arena rules and description before saving.");
        Json document{{"schema", 1}, {"selected", draft.id}, {"map", selected_map_}, {"modes", Json::object()}};
        for (const auto &mode : entries) {
            if (const auto issue = mode.rules.launch_issue(); !issue.empty())
                throw std::runtime_error(std::string(issue));
            const auto stock = by_id(defaults_, mode.id);
            if (stock == defaults_.end() || *stock != mode)
                document["modes"][mode.id] = encode(mode);
        }
        const auto saved = by_id(entries, draft.id);
        if (*saved != draft)
            document["draft"] = encode(draft);
        const auto contents = document.dump(2) + '\n';
        if (contents.size() > max_file_size)
            throw std::runtime_error("Arena mode file is too large.");
        fs::create_directories(path_.parent_path());
        std::ofstream output(stage, std::ios::binary | std::ios::trunc);
        output << contents;
        output.close();
        if (!output)
            throw std::runtime_error("Could not write Arena modes.");
        fs::rename(stage, path_);
        remembered_ = draft;
        remembered_map_ = selected_map_;
        error_.clear();
        return true;
    } catch (const std::exception &error) {
        std::error_code ignored;
        fs::remove(stage, ignored);
        error_ = error.what();
        return false;
    }
}
} // namespace curved
