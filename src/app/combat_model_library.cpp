#include "content/bot_profiles.hpp"
#include "app/combat_model_library.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/field_network.hpp"
#include "content/catalog.hpp"
#include "core/path.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <random>
#include <stdexcept>

namespace curved {
namespace {
namespace fs = std::filesystem;
using combat_ai::WeightSet;

fs::path battle_profile(const fs::path &profile) {
    const auto path = profile.lexically_normal();
    const auto owner = path.parent_path();
    if (path.filename() == "profile" && owner.filename() == "valley-playtest" && owner.parent_path().filename() == "out")
        return owner.parent_path() / "playtest" / "profile";
    return path;
}

fs::path weights_directory(const fs::path &profile, WeightSet weights) {
    const auto directory = profile / "combat-ai";
    return weights == WeightSet::Standard ? directory : directory / combat_ai::weight_set_name(weights);
}

fs::path model_directory(const fs::path &root, const CombatModelId &id) {
    if(id.field)throw std::invalid_argument("The bundled Field roster has no editable model directory.");
    const auto family = root / combat_ai::weight_set_name(id.weights);
    if (id.copy.empty())
        return family;
    if (!valid_model_copy_id(id.copy))
        throw std::invalid_argument("Invalid bot model ID.");
    return family / "copies" / id.copy;
}

std::string unique_name() {
    std::random_device random;
    const auto high = static_cast<unsigned>(random());
    const auto low = static_cast<unsigned>(random());
    char id[17]{};
    std::snprintf(id, sizeof(id), "%08x%08x", high, low);
    return id;
}

std::string checked_name(std::string_view name) {
    const auto first = name.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos || name.size() > 96)
        throw std::invalid_argument("Enter a model name of up to 96 bytes.");
    return std::string(name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1));
}

CombatModelEntry read_details(CombatModelEntry entry, const fs::path &path) {
    const auto input = filesystem_io_path(path);
    if (fs::file_size(input) > 16384)
        throw std::runtime_error("Model details file is too large.");
    std::ifstream stream(input);
    const auto data = nlohmann::json::parse(stream);
    entry.name = checked_name(data.value("name", entry.name));
    entry.notes = data.value("notes", "");
    entry.origin = data.value("origin", "");
    entry.visible = data.value("visible", true);
    if (entry.notes.size() > 2048 || entry.origin.size() > 2048)
        throw std::runtime_error("Model details are too long.");
    return entry;
}

void write_details(const CombatModelEntry &entry, const fs::path &directory) {
    const auto destination = filesystem_io_path(directory);
    fs::create_directories(destination);
    const auto temp = destination / ("details-" + unique_name() + ".tmp");
    try {
        const nlohmann::json data{{"name", entry.name}, {"notes", entry.notes},
                                  {"origin", entry.origin}, {"visible", entry.visible}};
        std::ofstream stream(temp);
        stream << data.dump(2) << '\n';
        stream.close();
        if (!stream)
            throw std::runtime_error("Could not save model details.");
        fs::rename(temp, destination / "model.json");
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
}

std::optional<CheckpointFile> describe_file(const fs::path &file) {
    if (file.empty())
        return {};
    const auto input = filesystem_io_path(file);
    if (!fs::is_regular_file(input))
        return {};
    return CheckpointFile{file, fs::last_write_time(input), fs::file_size(input)};
}

combat_ai::CheckpointProgress load_weights(const fs::path &file, const combat_ai::Profiles &profiles, WeightSet weights,
                                           combat_ai::ModelWeights &bank) {
    const auto contents = combat_ai::read_model_checkpoint(file, profiles, weights, bank);
    if (!contents)
        throw std::runtime_error("Checkpoint is damaged or incompatible with " + combat_model_name(weights) + ".");
    return contents->progress;
}

fs::path backup_path(const CombatCheckpoint &checkpoint) {
    return checkpoint.destination.parent_path() / "backups" / (unique_name() + ".bin");
}

void preserve_checkpoint(const fs::path &source, const fs::path &backup) {
    const auto destination = filesystem_io_path(backup);
    fs::create_directories(destination.parent_path());
    auto temp = destination;
    temp.replace_extension(".tmp");
    try {
        fs::copy_file(filesystem_io_path(source), temp);
        fs::last_write_time(temp, fs::file_time_type::clock::now());
        fs::rename(temp, destination);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
}
} // namespace

fs::path combat_checkpoint(const fs::path &profile, const CombatModelId &model) {
    if(model.field)throw std::invalid_argument("The bundled Field roster has no writable battle checkpoint.");
    if (profile.empty())
        return {};
    const auto owner = battle_profile(profile);
    const auto directory = model.copy.empty() ? weights_directory(owner, model.weights)
                                               : model_directory(owner / "combat-ai" / "models", model);
    return directory / combat_ai::combat_model(model.weights).filename;
}

fs::path combat_test_directory(const fs::path &profile, const CombatModelId &model) {
    if(model.field)throw std::invalid_argument("The bundled Field roster has no writable test checkpoint.");
    const auto directory = model.copy.empty() ? weights_directory(profile, model.weights)
                                               : combat_checkpoint(profile, model).parent_path();
    return directory / "test-cell";
}

fs::path field_model_folder(const fs::path &assets) {
    return assets / "core" / "combat-models" / "field";
}

fs::path combat_model_seed(const fs::path &assets, WeightSet weights) {
    const auto &spec = combat_ai::combat_model(weights);
    if (spec.compact() || spec.gpu_required())
        return {};
    const auto family = spec.seeded_from_shared() ? WeightSet::Grokfast858k : weights;
    return assets / "core" / "combat-models" / (std::string(combat_ai::weight_set_name(family)) + ".bin");
}

std::string combat_model_name(WeightSet weights) {
    const auto &spec = combat_ai::combat_model(weights);
    char label[96]{};
    if(spec.typed_clocked())
        std::snprintf(label,sizeof(label),"%s (%.2fM FP32/class)",spec.name,spec.parameters_per_class()/1000000.);
    else if(spec.autonomous())
        std::snprintf(label,sizeof(label),"%s (6.44M complex/class)",spec.name);
    else if (spec.gpu_required() && spec.total_parameters() / 2 >= 10000000)
        std::snprintf(label, sizeof(label), "%s (%.1fM complex)", spec.name, spec.total_parameters() / 2000000.);
    else if (spec.gpu_required())
        std::snprintf(label, sizeof(label), "%s (%.1fk complex)", spec.name,
                      spec.total_parameters() / (1000. * combat_ai::network_layout(spec.size).components()));
    else if (spec.shared)
        std::snprintf(label, sizeof(label), "%s (%.1fk total)", spec.name, spec.total_parameters() / 1000.);
    else
        std::snprintf(label, sizeof(label), "%s (%.1fk/class)", spec.name, spec.parameters_per_class() / 1000.);
    return label;
}

const char *combat_model_description(WeightSet weights) {
    constexpr std::array descriptions{
        "Compact per-class LSTM with standard recurrent replay. Sees pooled allies and enemies, visible focus, and nearest other hostile. Starts from seeded random weights.",
        "Compact per-class LSTM with Grokfast gradient averaging and its own seeded random starting weights. Uses the same contact inputs as compact Standard.",
        "96-cell per-class LSTM using standard replay and pooled contact inputs. Starts from the bundled scaling study checkpoint.",
        "128-cell per-class LSTM using standard replay and pooled contact inputs. Starts from the bundled scaling study checkpoint.",
        "384-cell per-class LSTM using standard replay with the full contact inputs. Starts from the bundled Arena warm start.",
        "384 recurrent cells with a shared recurrent expansion and class-specific weights. Uses Grokfast at the Arena learning rate and starts from the overnight Arena checkpoint.",
        "Shared Grokfast model with a Fourier correction for bow and arcane aim. Replay trains it against future native aim. Starts from the overnight Arena weights.",
        "Shared Grokfast model with 48 complex pairs in its third recurrent branch. The pairs see horizontal position and velocity in the bot's tangent frame.",
        "Shared Grokfast model with 48 complex pairs in its third recurrent branch. The pairs see normalized target bearing and velocity along and across that bearing.",
        "384 complex recurrent cells and a 288-unit decision branch that combines memory with current observations. Sees up to five neutral contacts and learns complex steering with continuous yaw phase. Starts from random weights. Requires a DirectCompute GPU.",
        "384 complex recurrent cells, phase-aware contact attention, and a 2,304-unit decision branch with 2,048 units per class. Combines weapon timing and remembered openings to score combat choices and ranged aim corrections. Starts from random weights. Requires a DirectCompute GPU.",
        "Experimental complex Grokfast, about 1.5 times the size of Full Complex Duel. Learned gates control 2080 decision channels, including 1792 per class. Slow memories start with retention times from 4 to 48 decisions. Starts from random weights. Requires a DirectCompute GPU.",
        "Autonomous complex actor-critic: four learned object reads, 384 fast and 256 slow complex recurrent cells, 1408 gated decision channels (384 per class), and direct independent look/movement/buttons and individual focus/goal pointers. Uses actual sampled commands with behavior probabilities, 16 burn-in and 32 learned decisions. Starts from isolated random weights. Requires DirectCompute.",
        "Autonomous Complex with a complete independent parameter bank for every class: all perception, fast/slow recurrent cells, 1408 gated channels, projection and heads. Same observations, controls, replay, rewards, initialization and 0.0005 GPU update as the baseline. No learned cross-class sharing. Requires DirectCompute.",
        "Autonomous Complex Independent with per-class Grokfast gradient averages (decay 0.98, gain 2). Identical architecture, fresh initialization and training settings; only the gradient averaging update differs. Averages commit only with accepted class updates. Requires DirectCompute.",
        "Independent randomly initialized networks for every class. Typed phase, magnitude, vector, scalar and signed categorical inputs; mixed radial tanh, split SiLU, CReLU, cardioid and linear dense groups. Dense 768 / LSTM 384 / Dense 512 / LSTM 384 / Dense 512 / LSTM 384 / Dense 384. The deeper memories learn their own clocks. Canonical independent requests, direct look/movement and object pointers. Per-class centered core Adam with Grokfast. Requires DirectCompute."};
    static_assert(descriptions.size() == combat_ai::weight_set_names.size());
    return descriptions[static_cast<unsigned>(weights)];
}

void CombatModelLibrary::use_profile(const fs::path &assets, const fs::path &profile) {
    if (assets == assets_ && profile == profile_ && !entries_.empty())
        return;
    assets_ = assets;
    profile_ = profile;
    root_ = profile.empty() ? fs::path{} : filesystem_io_path(battle_profile(profile) / "combat-ai" / "models");
    refresh();
}

void CombatModelLibrary::refresh() {
    entries_.clear();
    error_.clear();
    if(!assets_.empty()) {
        const auto folder=field_model_folder(assets_);
        std::error_code ec;
        if(fs::is_regular_file(filesystem_io_path(folder/"roster.json"),ec)) {
            const bool complete=std::ranges::all_of(combat_ai::field::roles,[&](unsigned role) {
                return fs::is_regular_file(filesystem_io_path(folder/("role-"+std::to_string(role)+".field")),ec);
            });
            if(complete)entries_.push_back({field_model_id(),field_model_name,field_model_description,"Included in this build"});
            else error_="The bundled Field roster is incomplete.";
        }
    }
    for (unsigned i = 0; i < combat_ai::weight_set_names.size(); ++i) {
        const auto weights = static_cast<WeightSet>(i);
        CombatModelEntry entry{.id = {weights, {}}, .name = combat_model_name(weights)};
        const auto family = model_directory(root_, entry.id);
        try {
            if (ready() && fs::exists(family / "model.json"))
                entry = read_details(entry, family / "model.json");
        } catch (const std::exception &e) {
            error_ = "Could not read " + entry.name + " details. " + e.what();
        }
        entries_.push_back(std::move(entry));
        if (!ready())
            continue;
        const auto copies = family / "copies";
        try {
            if (!fs::is_directory(copies))
                continue;
            const auto first = entries_.size();
            for (const auto &copy : fs::directory_iterator(copies)) {
                auto id = utf8_path(copy.path().filename());
                if (!valid_model_copy_id(id) || !fs::is_directory(copy.symlink_status()))
                    continue;
                try {
                    entries_.push_back(read_details({.id = {weights, std::move(id)}, .name = combat_model_name(weights)},
                                                    copy.path() / "model.json"));
                } catch (const std::exception &e) {
                    error_ = "Could not read a " + combat_model_name(weights) + " copy. " + e.what();
                }
            }
            std::stable_sort(entries_.begin() + first, entries_.end(), [](const auto &a, const auto &b) {
                return a.name < b.name;
            });
        } catch (const std::exception &e) {
            error_ = "Could not list bot model copies. " + std::string(e.what());
        }
    }
}

const CombatModelEntry *CombatModelLibrary::find(const CombatModelId &id) const {
    const auto entry = std::ranges::find(entries_, id, &CombatModelEntry::id);
    return entry == entries_.end() ? nullptr : &*entry;
}

std::vector<CombatCheckpoint> CombatModelLibrary::checkpoints(const CombatModelId &id) const {
    if(id.field)return {};
    const auto test = combat_test_directory(profile_, id);
    const auto file = combat_ai::combat_model(id.weights).filename;
    const auto describe = [&](std::string label, fs::path destination) {
        auto saved = describe_file(combat_ai::existing_model_checkpoint(destination, id.weights));
        return CombatCheckpoint{std::move(label), std::move(destination), std::move(saved)};
    };
    std::vector result{describe("Battles", combat_checkpoint(profile_, id)), describe("AI Test Cell", test / file)};
    const auto scan = filesystem_io_path(test);
    if (!fs::is_directory(scan))
        return result;
    for (auto iterator = fs::recursive_directory_iterator(scan); iterator != fs::recursive_directory_iterator{}; ++iterator) {
        if (!fs::is_directory(iterator->symlink_status()))
            continue;
        const auto relative = iterator->path().lexically_relative(scan);
        const auto folder = test / relative;
        if (folder.filename() == "backups" || iterator.depth() >= 2)
            iterator.disable_recursion_pending();
        if (folder.filename() == "backups")
            continue;
        auto entry = describe("Test Cell / " + utf8_path(relative), folder / file);
        if (entry.saved || fs::is_directory(filesystem_io_path(folder / "backups")))
            result.push_back(std::move(entry));
    }
    std::ranges::sort(result.begin() + 2, result.end(), {}, &CombatCheckpoint::label);
    return result;
}

std::vector<ClassTrainingUpdates> CombatModelLibrary::training_updates(const CombatModelId &id,
                                                                      const CombatCheckpoint &checkpoint) const {
    if (id.field || (!checkpoint.saved && !id.copy.empty()))
        return {};
    const auto profiles = bot_learning_profiles(assets_, profile_);
    const auto catalog = load_catalog(assets_, {});
    const auto source = checkpoint.saved ? checkpoint.saved->path : combat_model_seed(assets_, id.weights);
    combat_ai::CheckpointProgress progress;
    if (!source.empty()) {
        const auto &spec = combat_ai::combat_model(id.weights);
        const auto family = !checkpoint.saved && spec.seeded_from_shared() ? WeightSet::Grokfast858k : id.weights;
        auto bank = std::make_unique<combat_ai::ModelWeights>(combat_ai::combat_model(family));
        progress = load_weights(source, profiles, family, *bank);
    }
    std::vector<ClassTrainingUpdates> result;
    for (unsigned i = 0; i < profiles.size(); ++i) {
        const auto &base = profiles[i].base;
        const auto unit = catalog.units.find(base);
        result.push_back({unit == catalog.units.end() ? base : unit->second.name, progress.updates[i]});
    }
    return result;
}

std::vector<CheckpointFile> CombatModelLibrary::backups(const CombatCheckpoint &checkpoint) const {
    const auto directory = checkpoint.destination.parent_path() / "backups";
    std::vector<CheckpointFile> result;
    const auto scan = filesystem_io_path(directory);
    if (fs::is_directory(scan)) {
        for (const auto &entry : fs::directory_iterator(scan))
            if (fs::is_regular_file(entry.symlink_status()) && entry.path().extension() == ".bin" &&
                valid_model_copy_id(utf8_path(entry.path().stem())))
                if (auto backup = describe_file(directory / entry.path().filename()))
                    result.push_back(std::move(*backup));
    }
    std::ranges::sort(result, std::greater{}, &CheckpointFile::modified);
    return result;
}

void CombatModelLibrary::edit(const CombatModelId &id, std::string name, std::string notes, bool visible) {
    if(id.field)throw std::invalid_argument("The bundled Field roster is read-only.");
    const auto *entry = find(id);
    if (!ready() || !entry)
        throw std::runtime_error("The bot model is unavailable.");
    if (notes.size() > 2048)
        throw std::invalid_argument("Model notes can contain up to 2048 bytes.");
    write_details({id, checked_name(name), std::move(notes), entry->origin, visible}, model_directory(root_, id));
    refresh();
}

CombatModelId CombatModelLibrary::create_copy(WeightSet weights, std::string_view name, std::string origin,
                                            const fs::path &source, bool bundled_seed) {
    if (!ready())
        throw std::runtime_error("A player profile is required to create a model.");
    CombatModelEntry entry{{weights, unique_name()}, checked_name(name), {}, std::move(origin), true};
    auto bank = std::make_unique<combat_ai::ModelWeights>(combat_ai::combat_model(weights));
    combat_ai::initialize_model_weights(weights, *bank);
    const auto profiles = bot_learning_profiles(assets_, profile_);
    combat_ai::CheckpointProgress progress;
    if (!source.empty()) {
        const auto family = bundled_seed && combat_ai::combat_model(weights).seeded_from_shared() ? WeightSet::Grokfast858k : weights;
        if (family == weights)
            progress = load_weights(source, profiles, family, *bank);
        else {
            auto seed = std::make_unique<combat_ai::ModelWeights>(combat_ai::combat_model(family));
            progress = load_weights(source, profiles, family, *seed);
            const auto &from = combat_ai::network_layout(combat_ai::combat_model(family).size);
            const auto &to = combat_ai::network_layout(combat_ai::combat_model(weights).size);
            for (unsigned role = 0; role < combat_ai::classes; ++role) {
                std::copy_n((*seed)[role].begin(), from.lstm_offset, (*bank)[role].begin());
                combat_ai::migrate_layers_after_encoder((*seed)[role], (*bank)[role], from, to);
            }
        }
    }
    const auto directory = model_directory(root_, entry.id);
    const auto temporary = directory.parent_path() / ("pending-" + entry.id.copy);
    fs::create_directories(directory.parent_path());
    if (fs::exists(directory) || !fs::create_directory(temporary))
        throw std::runtime_error("Could not reserve a new model ID. Try again.");
    try {
        const auto file = combat_ai::combat_model(weights).filename;
        combat_ai::save_model_checkpoint(temporary / file, profiles, weights, *bank, progress);
        fs::create_directory(temporary / "test-cell");
        fs::copy_file(temporary / file, temporary / "test-cell" / file);
        write_details(entry, temporary);
        fs::rename(temporary, directory);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(temporary, ignored);
        throw;
    }
    refresh();
    return entry.id;
}

CombatModelId CombatModelLibrary::duplicate(const CombatModelId &id, const CombatCheckpoint &checkpoint, std::string_view name) {
    if(id.field)throw std::invalid_argument("The bundled Field roster is read-only.");
    const auto *entry = find(id);
    if (!entry)
        throw std::runtime_error("The source model is unavailable.");
    const auto source = combat_ai::existing_model_checkpoint(checkpoint.destination, id.weights);
    if (source.empty() && !id.copy.empty())
        throw std::runtime_error("This copy's checkpoint is missing.");
    return create_copy(id.weights, name, entry->name + " / " + checkpoint.label,
                       source.empty() ? combat_model_seed(assets_, id.weights) : source, source.empty());
}

CombatModelId CombatModelLibrary::import(WeightSet weights, const fs::path &file, std::string_view name) {
    if (!fs::is_regular_file(filesystem_io_path(file)))
        throw std::runtime_error("Choose a checkpoint file to import.");
    auto origin = utf8_path(file.filename());
    if (!file.parent_path().filename().empty())
        origin = utf8_path(file.parent_path().filename()) + " / " + origin;
    return create_copy(weights, name, "Imported " + origin, file, false);
}

void CombatModelLibrary::back_up(const CombatModelId &id, const CombatCheckpoint &checkpoint) {
    if(id.field)throw std::invalid_argument("The bundled Field roster is read-only.");
    const auto source = combat_ai::existing_model_checkpoint(checkpoint.destination, id.weights);
    if (source.empty())
        throw std::runtime_error("This checkpoint has no saved weights to back up.");
    const auto profiles = bot_learning_profiles(assets_, profile_);
    auto bank = std::make_unique<combat_ai::ModelWeights>(combat_ai::combat_model(id.weights));
    combat_ai::initialize_model_weights(id.weights, *bank);
    const auto progress = load_weights(source, profiles, id.weights, *bank);
    combat_ai::save_model_checkpoint(backup_path(checkpoint), profiles, id.weights, *bank, progress);
}

void CombatModelLibrary::restore(const CombatModelId &id, const CombatCheckpoint &checkpoint, const CheckpointFile &backup) {
    if(id.field)throw std::invalid_argument("The bundled Field roster is read-only.");
    const auto candidates = backups(checkpoint);
    if (std::ranges::find(candidates, backup.path, &CheckpointFile::path) == candidates.end())
        throw std::runtime_error("This backup no longer exists for the selected checkpoint.");
    const auto profiles = bot_learning_profiles(assets_, profile_);
    auto bank = std::make_unique<combat_ai::ModelWeights>(combat_ai::combat_model(id.weights));
    combat_ai::initialize_model_weights(id.weights, *bank);
    const auto progress = load_weights(backup.path, profiles, id.weights, *bank);
    const auto previous = combat_ai::existing_model_checkpoint(checkpoint.destination, id.weights);
    if (!previous.empty())
        preserve_checkpoint(previous, backup_path(checkpoint));
    combat_ai::save_model_checkpoint(checkpoint.destination, profiles, id.weights, *bank, progress);
}
} // namespace curved
