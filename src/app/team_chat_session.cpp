#include "app/team_chat_session.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include <SDL3/SDL.h>
#include <array>
#include <chrono>
#include <deque>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
constexpr int protocol = 1;
constexpr std::size_t history_limit = 6, report_limit = 6, queue_limit = 64, pipe_limit = 32768;

std::string message_id(const TeamMessage &message) {
    return "m" + std::to_string(message.sequence);
}

std::uint64_t age_ms(std::uint64_t now, std::uint64_t tick) {
    return (now - tick) * 1000 / 30;
}

Json message_fields(const World &world, const TeamMessage &message) {
    return {{"id", message_id(message)}, {"speaker", world.chat_speaker(message)}, {"text", message.text},
            {"source", message.human ? "player" : "bot"}};
}

const ChatSite *closest_site(const World &world, h3::Vec position, double limit) {
    const ChatSite *best = nullptr;
    for (const auto &site : world.chat_sites()) {
        const double distance = world.terrain().space().dist(position, site.point);
        if (distance < limit) {
            best = &site;
            limit = distance;
        }
    }
    return best;
}

Json snapshot(const World &world, int team, const TeamMessage &message, const std::string &match_id) {
    auto history = Json::array();
    auto cues = Json::array();
    auto participants = Json::array();
    const auto messages = world.team_chat(team);
    const auto start = messages.size() > history_limit + 1 ? messages.size() - history_limit - 1 : 0;
    for (const auto &earlier : messages.subspan(start)) {
        if (earlier.sequence >= message.sequence)
            break;
        auto record = message_fields(world, earlier);
        record["age_ms"] = age_ms(message.tick, earlier.tick);
        history.push_back(std::move(record));
    }
    if (const auto *speaker = world.inspect(message.speaker); speaker && !world.chat_sites().empty()) {
        const auto &space = world.terrain().space();
        for (auto body : world.actors()) {
            const auto *ally = world.inspect(body);
            if (!ally || ally->faction != team || body == message.speaker ||
                space.dist(speaker->position, ally->position) > 32. || !world.sees_actor(*speaker, *ally))
                continue;
            const auto name = world.chat_speaker(*ally);
            if (participants.size() < 16)
                participants.push_back(name);
            if (cues.size() >= 4 || !ally->moving || !ally->tactical_order || space.norm(ally->velocity_tangent) < .9)
                continue;
            const auto *site = closest_site(world, ally->tactical_order->destination, 18.);
            if (!site)
                continue;
            const auto ray = space.log(ally->position, site->point);
            if (space.dot(ray, ally->velocity_tangent) <= .65 * space.norm(ray) * space.norm(ally->velocity_tangent))
                continue;
            Json cue{{"actor", name}, {"kind", "heading"}, {"site", site->id}};
            if (const auto *from = closest_site(world, ally->position, 32.); from && from != site)
                cue["from_site"] = from->id;
            cues.push_back(std::move(cue));
        }
    }
    const auto map = world.team_chat_map();
    return {{"schema_version", protocol}, {"id", match_id + "." + message_id(message)}, {"group", match_id},
            {"map", map.empty() ? world.terrain().recipe().id : std::string(map)},
            {"message", message_fields(world, message)}, {"history", std::move(history)}, {"cues", std::move(cues)},
            {"reports", Json::array()}, {"participants", std::move(participants)}};
}

void add_reports(Json &row, std::span<const ChatSignal> signals, const TeamMessage &message) {
    std::vector<const ChatSignal *> reports;
    for (const auto &signal : signals)
        if (signal.tick <= message.tick && signal.expires > message.tick &&
            (signal.kind == ChatKind::Incoming || signal.kind == ChatKind::Threat))
            reports.push_back(&signal);
    const auto own = [&](const ChatSignal *signal) {
        return signal->human == message.human && (signal->human || signal->source == message.speaker);
    };
    std::stable_sort(reports.begin(), reports.end(), [&](const auto *a, const auto *b) {
        return own(a) != own(b) ? own(a) : a->tick > b->tick;
    });
    for (const auto *report : std::span(reports).first(std::min(report_limit, reports.size()))) {
        Json entry{{"id", report->id}, {"owner", report->source_name}, {"message_id", report->message_id},
                   {"revision", report->revision}, {"site", report->site}, {"age_ms", age_ms(message.tick, report->tick)}};
        if (report->count)
            entry["count"] = {{"min", report->count->min}, {"max", report->count->max}};
        else if (report->count_unknown)
            entry["count"] = "unknown";
        row["reports"].push_back(std::move(entry));
    }
}

template <typename Enum, std::size_t N>
Enum named_value(const std::array<std::pair<std::string_view, Enum>, N> &options, std::string_view value) {
    for (const auto &[name, candidate] : options)
        if (name == value)
            return candidate;
    throw std::runtime_error("Unknown team chat field");
}

ChatProposal decode(const Json &value) {
    static constexpr std::array<std::pair<std::string_view, ChatKind>, 10> kinds{{
        {"report.incoming", ChatKind::Incoming}, {"report.threat", ChatKind::Threat}, {"report.clear", ChatKind::Clear},
        {"request.support", ChatKind::Support}, {"request.cover", ChatKind::Cover}, {"plan.rotate", ChatKind::Rotate},
        {"commitment.move", ChatKind::Move}, {"request.follow", ChatKind::Follow}, {"report.patch", ChatKind::Patch},
        {"report.retract", ChatKind::Retract}}};
    static constexpr std::array<std::pair<std::string_view, ChatRole>, 8> roles{{
        {"", ChatRole::Any}, {"cleric", ChatRole::Healer}, {"infiltrator", ChatRole::Rogue}, {"archer", ChatRole::Archer},
        {"soldier", ChatRole::Soldier}, {"tank", ChatRole::Tank}, {"catapult", ChatRole::Siege}, {"arcanist", ChatRole::Caster}}};
    const auto count = [](const Json &item) {
        const auto low = item.at("min").get<unsigned>(), high = item.at("max").get<unsigned>();
        if (!low || low > high || high > 999 || !item.at("min").is_number_integer() || !item.at("max").is_number_integer())
            throw std::runtime_error("Invalid enemy count");
        return ChatCount{low, high};
    };
    ChatProposal proposal{};
    proposal.kind = named_value(kinds, value.at("kind").get<std::string>());
    proposal.site = value.value("site", std::string{});
    proposal.instead_of = value.value("instead_of", std::string{});
    proposal.actor = value.value("actor", std::string{});
    proposal.role = named_value(roles, value.value("role", std::string{}));
    if (value.contains("count"))
        proposal.count = count(value.at("count"));
    if (proposal.kind == ChatKind::Patch || proposal.kind == ChatKind::Retract) {
        proposal.report = value.at("report").at("report_id").get<std::string>();
        proposal.revision = value.at("report").at("expected_revision").get<unsigned>();
    }
    if (proposal.kind == ChatKind::Patch) {
        const auto &changes = value.at("changes");
        if (!changes.is_array() || changes.empty() || changes.size() > 2)
            throw std::runtime_error("Invalid report patch");
        for (const auto &change : changes) {
            const auto field = change.at("field").get<std::string>();
            const auto op = change.at("op").get<std::string>();
            if (field == "site" && op == "set" && proposal.site.empty()) {
                proposal.site = change.at("value").get<std::string>();
            } else if (field == "count" && proposal.count_change == ChatCountChange::Keep) {
                if (op == "set") {
                    proposal.count_change = ChatCountChange::Set;
                    proposal.count = count(change.at("value"));
                } else if (op == "clear")
                    proposal.count_change = ChatCountChange::Clear;
                else if (op == "set_unknown")
                    proposal.count_change = ChatCountChange::Unknown;
                else
                    throw std::runtime_error("Invalid count patch");
            } else
                throw std::runtime_error("Invalid report patch field");
        }
    }
    return proposal;
}

fs::path open_match_log(const fs::path &profile, std::uint32_t epoch) {
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch()).count();
    const auto root = profile / "team-chat-logs";
    fs::create_directories(filesystem_io_path(root));
    for (unsigned suffix = 0; suffix < 100; ++suffix) {
        auto path = root / ("match-" + std::to_string(stamp) + "-" + std::to_string(epoch) + "-" + std::to_string(suffix));
        if (fs::create_directory(filesystem_io_path(path)))
            return path;
    }
    throw std::runtime_error("Could not reserve a match chat log");
}

void append(std::ofstream &stream, const Json &record) {
    if (stream)
        stream << record.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n' << std::flush;
}
} // namespace

struct TeamChatSession::State {
    struct Job {
        int team;
        TeamMessage message;
        Json record, snapshot;
    };

    fs::path manifest, python, worker, logdir;
    std::string model_id, catalog, digest, startup_error, pending_write, received;
    std::string device;
    std::ofstream chat, human;
    std::uint32_t epoch = 0;
    std::deque<Job> queue;
    std::optional<Job> active;
    SDL_Process *process = nullptr;
    Clock::time_point deadline{};
    bool ready = false, failed = false;

    void start() {
        const std::array args{utf8_path(filesystem_io_path(python)), std::string("-B"), std::string("-u"),
                              utf8_path(filesystem_io_path(worker)), std::string("serve"),
                              utf8_path(filesystem_io_path(manifest))};
        std::array<const char *, args.size() + 1> argv{};
        for (std::size_t i = 0; i < args.size(); ++i)
            argv[i] = args[i].c_str();
        const auto properties = SDL_CreateProperties();
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
        process = SDL_CreateProcessWithProperties(properties);
        SDL_DestroyProperties(properties);
        deadline = Clock::now() + 45s;
        if (!process)
            throw std::runtime_error(SDL_GetError());
    }

    void stop() {
        if (!process)
            return;
        if (!SDL_WaitProcess(process, false, nullptr))
            SDL_KillProcess(process, true);
        SDL_DestroyProcess(process);
        process = nullptr;
        ready = false;
        pending_write.clear();
        received.clear();
    }

    void label(const Job &job, std::string_view status, const Json &interpretation = nullptr,
               const Json &applied = nullptr, std::string_view error = {}) {
        if (!job.message.human)
            return;
        auto row = job.record;
        row["status"] = status;
        row["snapshot"] = job.snapshot;
        row["interpretation"] = interpretation;
        row["application"] = applied;
        if (!model_id.empty()) {
            row["model_id"] = model_id;
            row["weights_sha256"] = digest;
        }
        if (!device.empty())
            row["device"] = device;
        if (!error.empty())
            row["error"] = error;
        append(human, row);
    }

    void discard(std::string_view status, std::string_view error = {}) {
        if (active)
            label(*active, status, nullptr, nullptr, error);
        for (const auto &job : queue)
            label(job, status, nullptr, nullptr, error);
        queue.clear();
        active.reset();
    }

    void fail(World &world, std::string_view error) {
        discard("worker_error", error);
        stop();
        failed = true;
        startup_error = error;
        world.enable_chat_model(false);
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Team chat classifier: %s", startup_error.c_str());
    }

    void observe(const World &world, int team, const TeamMessage &message) {
        const auto match = logdir.empty() ? "match-" + std::to_string(world.epoch()) : utf8_path(logdir.filename());
        Json record = message_fields(world, message);
        record["match_id"] = match;
        record["team"] = team;
        record["map"] = world.team_chat_map().empty() ? world.terrain().recipe().id : std::string(world.team_chat_map());
        record["sender"] = message.sender;
        record["actor_ref"] = std::to_string(message.speaker.ref);
        record["tick"] = message.tick;
        record["sequence"] = message.sequence;
        append(chat, record);
        if (!message.human && !world.chat_model_enabled())
            return;
        Job job{team, message, std::move(record), snapshot(world, team, message, match)};
        if (world.team_chat_map().empty())
            label(job, "unsupported_map");
        else if (failed)
            label(job, "worker_error", nullptr, nullptr, startup_error);
        else if (!world.chat_model_enabled())
            label(job, "model_unavailable");
        else if (queue.size() >= queue_limit)
            label(job, "queue_full");
        else
            queue.push_back(std::move(job));
    }

    void response(World &world, const Json &reply) {
        if (reply.value("event", std::string{}) == "failed")
            throw std::runtime_error(reply.at("error").get<std::string>());
        if (!ready) {
            if (reply.value("event", std::string{}) != "ready" || reply.at("protocol") != protocol ||
                reply.at("model_id") != model_id || reply.at("catalog_version") != catalog ||
                reply.at("weights_sha256") != digest)
                throw std::runtime_error("Unexpected team chat worker identity");
            ready = true;
            device = reply.at("device").get<std::string>();
            return;
        }
        if (!active || reply.at("context_snapshot_id") != active->snapshot.at("id"))
            throw std::runtime_error("Unexpected team chat response ID");
        const auto &job = *active;
        if (reply.contains("error")) {
            world.record_chat_reading(job.team, job.message, "Inconclusive");
            label(job, "inference_error", reply);
            active.reset();
            return;
        }
        if (reply.at("schema_version") != protocol || reply.at("message_id") != message_id(job.message) ||
            reply.at("model_id") != model_id || reply.at("catalog_version") != catalog ||
            !reply.at("clauses").is_array() || reply.at("clauses").empty() || reply.at("clauses").size() > 4)
            throw std::runtime_error("Unexpected interpretation envelope");
        auto applied = Json::array();
        std::string reading;
        if (job.message.tick + 12 * 30 < world.stats().ticks) {
            label(job, "stale", reply);
            active.reset();
            return;
        }
        for (std::size_t i = 0; i < reply.at("clauses").size(); ++i) {
            const auto &clause = reply.at("clauses")[i];
            auto result = clause.at("status").get<std::string>();
            std::string line;
            try {
                if (clause.contains("grounded_proposal") || (result == "resolved" && !clause.contains("withhold"))) {
                    const auto proposal = decode(clause.at(clause.contains("grounded_proposal") ? "grounded_proposal"
                                                                                               : "proposal"));
                    line = world.chat_description(job.team, proposal);
                    result = world.accept_chat_proposal(job.team, job.message, i, proposal);
                    if (result != "published" && result != "corrected" && result != "withdrawn")
                        line.clear();
                } else if (clause.contains("withhold"))
                    result = clause.at("withhold").get<std::string>();
                else if (result != "no_action" && result != "inconclusive")
                    result = "unknown_status";
            } catch (const std::exception &) {
                result = "invalid_proposal";
                line.clear();
            }
            if (line.empty())
                line = result == "no_action" ? "No action" : "Inconclusive";
            if (!reading.empty())
                reading += " · ";
            reading += line;
            applied.push_back({{"clause", i}, {"result", result}});
        }
        world.record_chat_reading(job.team, job.message, std::move(reading));
        label(job, "interpreted", reply, applied);
        active.reset();
    }

    void advance(World &world) {
        if (!process && !world.chat_model_enabled())
            return;
        try {
            if (!process)
                start();
            std::array<char, 8192> buffer{};
            const auto size = SDL_ReadIO(SDL_GetProcessOutput(process), buffer.data(), buffer.size());
            received.append(buffer.data(), size);
            if (received.size() > pipe_limit)
                throw std::runtime_error("Team chat response exceeds the pipe limit");
            for (auto end = received.find('\n'); end != std::string::npos; end = received.find('\n')) {
                response(world, Json::parse(received.begin(), received.begin() + end));
                received.erase(0, end + 1);
            }
            if (SDL_WaitProcess(process, false, nullptr))
                throw std::runtime_error("Team chat worker exited");
            if ((!ready || active) && Clock::now() > deadline)
                throw std::runtime_error("Team chat worker timed out");
            while (!queue.empty() && queue.front().message.tick + 12 * 30 < world.stats().ticks) {
                label(queue.front(), "stale");
                queue.pop_front();
            }
            if (ready && !active && !queue.empty()) {
                active = std::move(queue.front());
                queue.pop_front();
                add_reports(active->snapshot, world.chat_signals(active->team), active->message);
                pending_write = active->snapshot.dump(-1, ' ', false, Json::error_handler_t::replace) + '\n';
                deadline = Clock::now() + 12s;
            }
            if (!pending_write.empty()) {
                const auto size_written = SDL_WriteIO(SDL_GetProcessInput(process), pending_write.data(), pending_write.size());
                pending_write.erase(0, size_written);
            }
        } catch (const std::exception &error) {
            fail(world, error.what());
        }
    }
};

TeamChatSession::TeamChatSession() : state_(std::make_unique<State>()) {}

TeamChatSession::~TeamChatSession() {
    finish();
}

void TeamChatSession::configure(const fs::path &manifest) {
    if (manifest.empty())
        return;
    try {
        state_->manifest = fs::absolute(manifest);
        std::ifstream stream(filesystem_io_path(state_->manifest));
        const auto config = Json::parse(stream);
        if (config.at("protocol") != protocol)
            throw std::runtime_error("Unsupported team chat manifest version");
        const fs::path bundle = config.at("bundle").get<std::string>();
        if (bundle.has_parent_path() || !bundle.string().starts_with("bundle-"))
            throw std::runtime_error("Invalid frozen chat bundle path");
        const auto python_path = config.at("python").get<std::string>();
        state_->python = fs::path(std::u8string(python_path.begin(), python_path.end()));
        state_->worker = state_->manifest.parent_path() / bundle / "game_model.py";
        if (!state_->python.is_absolute() || !fs::is_regular_file(filesystem_io_path(state_->python)) ||
            !fs::is_regular_file(filesystem_io_path(state_->worker)))
            throw std::runtime_error("Frozen chat worker or Python runtime is missing");
        state_->model_id = config.at("model_id").get<std::string>();
        state_->catalog = config.at("catalog_version").get<std::string>();
        state_->digest = config.at("files").at("weights.pt").get<std::string>();
    } catch (const std::exception &error) {
        state_->startup_error = error.what();
        state_->worker.clear();
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Team chat configuration: %s", error.what());
    }
}

void TeamChatSession::attach(World &world, const fs::path &profile) {
    auto &s = *state_;
    s.discard("match_ended");
    // A sent query can outlive a world transition. Close its worker before
    // feeding the new world's message IDs into that stream.
    s.stop();
    s.chat.close();
    s.human.close();
    s.logdir.clear();
    s.device.clear();
    s.epoch = world.epoch();
    s.failed = !s.startup_error.empty() && s.worker.empty();
    if (!profile.empty()) {
        try {
            s.logdir = open_match_log(profile, world.epoch());
            s.chat.open(filesystem_io_path(s.logdir / "chat.jsonl"), std::ios::binary);
            s.human.open(filesystem_io_path(s.logdir / "human-chat.jsonl"), std::ios::binary);
            if (!s.chat || !s.human)
                throw std::runtime_error("Could not open match chat logs");
        } catch (const std::exception &error) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Team chat logs: %s", error.what());
        }
    }
    world.enable_chat_model(!s.worker.empty());
    if (!profile.empty() || world.chat_model_enabled())
        world.observe_team_chat([this, &world](int team, const TeamMessage &message) {
            state_->observe(world, team, message);
        });
}

void TeamChatSession::advance(World &world) {
    if (state_->epoch == world.epoch())
        state_->advance(world);
}

void TeamChatSession::finish() {
    state_->discard("match_ended");
    state_->stop();
    state_->chat.close();
    state_->human.close();
}

fs::path TeamChatSession::log_directory() const {
    return state_->logdir;
}
} // namespace curved
