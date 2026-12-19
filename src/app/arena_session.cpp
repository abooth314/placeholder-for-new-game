#include "app/arena_session.hpp"
#include "ai/combat_learner.hpp"
#include "app/arena_mode_library.hpp"
#include "app/combat_session.hpp"
#include "app/settings.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <locale>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace curved {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;

auto unix_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::optional<std::array<int, 2>> comparison_teams(const World &world) {
    const auto *arena = world.arena_match();
    if (!arena || !arena->ready() || world.possessed() || world.player_respawning())
        return {};
    std::array<int, 2> teams{};
    unsigned count = 0;
    for (unsigned team = 0; team < world.faction_count(); ++team)
        if (arena->playing(team)) {
            if (count == teams.size())
                return {};
            teams[count++] = static_cast<int>(team);
        }
    if (count != teams.size() || world.relation(teams[0], teams[1]) != -1)
        return {};
    return teams;
}

void csv_field(std::ostream &out, std::string_view field) {
    out.put('"');
    for (const char c : field) {
        if (c == '"')
            out.put('"');
        out.put(c);
    }
    out << "\",";
}
}

void ArenaSession::open(const fs::path &profile, std::string_view mode, std::string_view name) {
    // This member is private to the on-disk status/request channel. Apply the
    // Windows long-path form once so every operation in the channel uses it.
    profile_ = filesystem_io_path(profile);
    mode_ = mode;
    mode_name_ = name;
#ifdef _WIN32
    pid_ = GetCurrentProcessId();
#else
    pid_ = static_cast<std::uint32_t>(getpid());
#endif
    session_id_ = std::to_string(pid_) + "-" + std::to_string(unix_ms());
    match_started_ = Clock::now();
    std::error_code error;
    fs::create_directories(profile_, error);
}

std::optional<ArenaRestart> ArenaSession::poll(const World &world, const Settings &settings, const CombatSession &combat,
                                               std::string_view state) {
    const auto now = Clock::now();
    if (profile_.empty() || now < next_poll_)
        return {};
    next_poll_ = now + std::chrono::seconds(1);
    publish(world, settings, combat, state);

    const auto path = profile_ / "arena-request.json";
    std::error_code error;
    if (!fs::is_regular_file(fs::symlink_status(path, error)))
        return {};
    Json request;
    {
        std::ifstream input(path, std::ios::binary);
        std::array<char, 2049> buffer;
        input.read(buffer.data(), buffer.size());
        if (input.gcount() < static_cast<std::streamsize>(buffer.size()))
            request = Json::parse(buffer.data(), buffer.data() + input.gcount(), nullptr, false);
    }
    if (!fs::remove(path, error) || !request.is_object() || request.value("session_id", Json{}) != session_id_ ||
        request.value("epoch", Json{}) != world.epoch())
        return {};

    const auto id = request.value("id", Json{});
    if (!id.is_string() || id.get_ref<const std::string &>().size() > 80 || id == last_request_)
        return {};
    const auto teams = request.value("teams", Json{});
    ArenaRestart preset{id.get<std::string>(), {-1, -1}};
    if (request.value("action", Json{}) == "restart_learn_vs_learn" && teams.is_array() && teams.size() == 2) {
        const auto &factions = world.catalog().factions;
        for (unsigned i = 0; i < teams.size(); ++i)
            if (teams[i].is_string()) {
                const auto found = std::ranges::find(factions, teams[i].get_ref<const std::string &>(), &FactionDef::id);
                if (found != factions.end())
                    preset.teams[i] = static_cast<int>(found - factions.begin());
            }
        if (preset.teams[0] >= 0 && preset.teams[1] >= 0 && preset.teams[0] != preset.teams[1])
            return preset;
    }
    acknowledge(std::move(preset.id), false, "Choose two distinct Arena teams.");
    publish(world, settings, combat, state);
    return {};
}

void ArenaSession::acknowledge(std::string id, bool success, std::string message) {
    last_request_ = std::move(id);
    accepted_ = success;
    result_ = std::move(message);
}

std::optional<std::string> ArenaSession::start_alternating(const World &world) {
    if (alternation_) {
        alternation_->stopping = false;
        return {};
    }
    const auto *arena = world.arena_match();
    if (profile_.empty() || !arena || !arena->rules().has_round_end() || arena->complete())
        return "Open an Arena with a round-end condition to alternate matchups.";
    const auto teams = comparison_teams(world);
    if (!teams)
        return "Use Watch mode with two hostile teams deployed to alternate matchups.";

    const auto relative_csv = fs::path("arena-comparisons") /
        (session_id_ + "-" + std::to_string(world.epoch()) + "-" + std::to_string(++comparison_number_) + ".csv");
    const auto path = profile_ / relative_csv;
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error)
        return "Couldn't create the Arena comparison directory.";
    const bool exists = fs::exists(path, error);
    if (exists || error)
        return "Couldn't create a new Arena comparison CSV.";
    std::ofstream csv(path, std::ios::binary);
    csv << "series_id,map,mode,scripted_team,learn_team,model,model_copy,outcome,end_reason,round,terrain_seed,"
           "fighters_per_team,training_sim_seconds,self_play_sim_seconds,match_sim_seconds,round_sim_seconds,"
           "model_updates_start,model_updates_end,scripted_score,learn_score,scripted_kills,learn_kills,"
           "scripted_losses,learn_losses,scripted_survivors,learn_survivors\n";
    csv.close();
    if (!csv)
        return "Couldn't write the Arena comparison CSV.";
    comparison_csv_ = relative_csv;
    alternation_ = Alternation{.teams = *teams};
    return {};
}

void ArenaSession::stop_alternating() {
    if (!alternation_)
        return;
    if (alternation_->round)
        alternation_->stopping = true;
    else
        cancel_alternation("Arena alternation is off.");
}

bool ArenaSession::cancel_alternation(std::string message) {
    if (!alternation_)
        return false;
    const bool restore_modes = alternation_->round != 0;
    alternation_.reset();
    alternation_message_ = std::move(message);
    return restore_modes;
}

std::string_view ArenaSession::alternation_state() const {
    if (!alternation_)
        return "off";
    if (alternation_->stopping)
        return "stopping";
    if (!alternation_->round)
        return "queued";
    return alternation_->scripted ? "scripted_vs_learn" : "learn_vs_learn";
}

std::string ArenaSession::alternation_status() const {
    std::string status(alternation_message());
    if (!comparison_csv_.empty())
        status += " Profile CSV at " + utf8_path(comparison_csv_) + ".";
    return status;
}

std::string_view ArenaSession::alternation_message() const {
    if (!alternation_)
        return alternation_message_.empty() ? std::string_view("Arena alternation is off.") : alternation_message_;
    if (alternation_->stopping)
        return "Alternation will stop at the end of this round.";
    if (!alternation_->round)
        return "Learn vs Learn is queued for the next opening lineup.";
    return alternation_->scripted ? "Scripted vs Learn round in progress." : "Learn vs Learn round in progress.";
}

void ArenaSession::step(World &world, const Settings &settings, CombatSession &combat,
                        const ConfigureCombat &configure) {
    if (!alternation_) {
        world.step();
        return;
    }
    const auto &arena = *world.arena_match();
    const auto stop = [&](std::string message) {
        if (cancel_alternation(std::move(message))) {
            configure({});
            if (!combat.error().empty())
                alternation_message_ += " " + combat.error();
        }
    };
    if (comparison_teams(world) != alternation_->teams)
        stop("Arena alternation stopped after the lineup or player control changed.");
    if (alternation_ && !alternation_->round && world.stats().ticks == arena.last_result().tick) {
        configure(alternation_->teams);
        if (!combat.error().empty()) {
            stop(combat.error());
        } else if (std::ranges::any_of(alternation_->teams, [&](int team) {
                       return world.combat_mode(team) != combat_ai::Mode::Learn;
                   })) {
            stop("Arena alternation couldn't put both teams into Learn mode.");
        } else {
            alternation_->start_tick = alternation_->round_tick = world.stats().ticks;
            alternation_->round = arena.round();
        }
    }

    world.step();
    if (!alternation_ || !alternation_->round || arena.last_result().round != alternation_->round)
        return;
    auto &series = *alternation_;
    if (series.scripted) {
        if (!write_comparison(world, settings)) {
            stop("Arena alternation stopped because the comparison result couldn't be written.");
            return;
        }
    } else {
        series.self_play_ticks += arena.last_result().tick - series.round_tick;
    }

    if (series.stopping || arena.complete() || comparison_teams(world) != series.teams) {
        stop("Arena alternation finished.");
        return;
    }
    const auto &[opponent, learner] = series.teams;
    const auto &factions = world.catalog().factions;
    const bool scripted = !series.scripted;
    const auto *learn_model = world.combat_ai_controller(learner);
    if (!learn_model ||
        !combat.set_arena_opponent(world, opponent, settings.team_combat_model(factions[opponent]), scripted)) {
        stop("Arena alternation stopped because a bot model wasn't available.");
        return;
    }
    series.scripted = scripted;
    series.round = arena.round();
    series.round_tick = world.stats().ticks;
    series.model_updates = learn_model->training_updates();
}

bool ArenaSession::write_comparison(const World &world, const Settings &settings) const {
    const auto &arena = *world.arena_match();
    const auto &result = arena.last_result();
    const auto &series = *alternation_;
    const auto &[scripted, learned] = series.teams;
    const auto *learner = world.combat_ai_controller(learned);
    if (!learner)
        return false;
    const auto &factions = world.catalog().factions;
    const auto model = settings.team_combat_model(factions[learned]);
    const auto path = profile_ / comparison_csv_;
    std::error_code error;
    if (!fs::is_regular_file(path, error))
        return false;
    std::ofstream csv(path, std::ios::binary | std::ios::app);
    csv.imbue(std::locale::classic());
    const std::string_view outcome = result.winner < 0 ? "draw" : result.winner == learned ? "learn" : "scripted";
    const auto series_id = utf8_path(comparison_csv_.stem());
    for (const auto field : std::array<std::string_view, 9>{series_id, world.terrain().recipe().id, mode_,
             factions[scripted].id, factions[learned].id, model.field?"field":combat_ai::weight_set_name(model.weights), model.copy,
             outcome, arena.last_end_name()})
        csv_field(csv, field);
    const auto &a = result.teams[scripted];
    const auto &b = result.teams[learned];
    csv << result.round << ',' << world.terrain().seed() << ',' << arena.rules().fighters_per_team << ','
        << std::fixed << std::setprecision(3) << (series.round_tick - series.start_tick) * limits::step << ','
        << series.self_play_ticks * limits::step << ',' << series.round_tick * limits::step << ','
        << (result.tick - series.round_tick) * limits::step << ',' << series.model_updates << ','
        << learner->training_updates() << ',' << a.score << ',' << b.score << ',' << a.kills << ',' << b.kills << ','
        << a.losses << ',' << b.losses << ',' << a.alive << ',' << b.alive << '\n';
    csv.close();
    return static_cast<bool>(csv);
}

void ArenaSession::publish(const World &world, const Settings &settings, const CombatSession &combat, std::string_view state) {
    if (profile_.empty())
        return;
    const auto *learner = world.combat_ai_controller();
    auto primary_model = settings.combat_ai_model;
    for (unsigned i = 0; learner && i < world.faction_count(); ++i)
        if (world.combat_ai_controller(static_cast<int>(i)) == learner) {
            primary_model = settings.team_combat_model(world.catalog().factions[i]);
            break;
        }
    std::uint64_t cpu = 0, gpu = 0;
    for (const auto *controller : world.combat_ai_controllers()) {
        cpu += controller->stats().cpu_updates;
        gpu += controller->stats().gpu_updates;
    }
    const auto total = cpu + gpu;
    if (epoch_ && epoch_ != world.epoch()) {
        update_baseline_ = total;
        match_started_ = Clock::now();
    }
    epoch_ = world.epoch();
    if (total < update_baseline_)
        update_baseline_ = 0;
    const auto *arena = world.arena_match();
    Json status{{"schema", 1}, {"pid", pid_}, {"session_id", session_id_}, {"epoch", epoch_},
                {"session", mode_ == arena_elimination_preset ? arena_elimination_alias : arena_session_id},
                {"mode", mode_}, {"mode_name", mode_name_}, {"map", world.terrain().recipe().id}, {"state", state},
                {"updated_unix_ms", unix_ms()}, {"simulated_seconds", world.time()},
                {"wall_seconds", std::chrono::duration<double>(Clock::now() - match_started_).count()},
                {"training", {{"updates_this_match", total - update_baseline_}, {"cpu_updates", cpu},
                              {"gpu_updates", gpu}, {"model", primary_model.field?"field":combat_ai::weight_set_name(primary_model.weights)},
                              {"model_copy", primary_model.copy},
                              {"checkpoint", learner ? learner->checkpoint_status() : std::string_view{}},
                              {"error", combat.error()}}}};
    status["neural_mounts"] = CombatSession::mount_report(world);
    status["alternation"] = {{"state", alternation_state()}, {"csv", utf8_path(comparison_csv_)},
                             {"message", alternation_message()}};
    if (arena)
        status["round"] = {{"number", arena->round()}, {"seconds_left", arena->seconds_left(world.stats().ticks)},
                           {"draws", arena->draws()}, {"ready", arena->ready()}, {"complete", arena->complete()},
                           {"last_end", arena->last_end_name()},
                           {"last_winner", arena->last_winner() < 0 ? Json(nullptr) :
                                           Json(world.catalog().factions[arena->last_winner()].id)}};
    for (unsigned i = 0; i < world.faction_count(); ++i) {
        const auto &faction = world.catalog().factions[i];
        const auto &score = world.factions()[i];
        const auto &model = settings.team_combat_model(faction);
        status["teams"].push_back({{"id", faction.id}, {"name", faction.name}, {"alive", score.alive},
            {"spawned", score.spawned}, {"kills", score.kills}, {"paused", world.spawn_pauses()[i]},
            {"bot_mode", combat_ai::mode_name(world.combat_mode(i))},
            {"bot_model", model.field?"field":combat_ai::weight_set_name(model.weights)}, {"bot_model_copy", model.copy},
            {"round_wins", arena ? arena->wins(i) : 0}, {"score", arena ? arena->score(i) : 0}});
    }
    if (!last_request_.empty())
        status["last_request"] = {{"id", last_request_}, {"accepted", accepted_}, {"message", result_}};
    const auto stage = profile_ / "arena-live.tmp";
    {
        std::ofstream output(stage, std::ios::binary | std::ios::trunc);
        output << status.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n';
        output.close();
        if (!output)
            return;
    }
    std::error_code error;
    fs::rename(stage, profile_ / "arena-live.json", error);
}
} // namespace curved
