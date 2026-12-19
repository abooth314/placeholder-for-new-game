#include "sim/world.hpp"
#include <algorithm>

namespace curved {
namespace {
constexpr std::size_t history_limit = 64;
constexpr unsigned bot_cooldown_ticks = 45;
constexpr std::size_t signal_limit = 24;

constexpr std::uint64_t life(ChatKind kind) {
    switch (kind) {
    case ChatKind::Support: case ChatKind::Cover: return 35 * 30;
    case ChatKind::Rotate: return 24 * 30;
    case ChatKind::Follow: case ChatKind::Move: return 18 * 30;
    default: return 24 * 30;
    }
}

bool is_report(ChatKind kind) {
    return kind == ChatKind::Incoming || kind == ChatKind::Threat;
}

bool valid_count(ChatCount count) {
    return count.min > 0 && count.min <= count.max && count.max <= 999;
}

bool valid_chat(std::string_view text) {
    // Accept printable UTF-8, without terminal controls, overlong encodings,
    // surrogate code points or directional overrides in a team message.
    for (std::size_t i = 0; i < text.size();) {
        const auto head = static_cast<unsigned char>(text[i++]);
        if (head < 0x80) {
            if (head < 0x20 || head == 0x7f)
                return false;
            continue;
        }
        const unsigned length = head < 0xc2 ? 0 : head < 0xe0 ? 2 : head < 0xf0 ? 3 : head < 0xf5 ? 4 : 0;
        if (!length || length - 1 > text.size() - i)
            return false;
        unsigned code = head & (0x7fU >> length);
        for (unsigned byte = 1; byte < length; ++byte) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xc0U) != 0x80U)
                return false;
            code = (code << 6) | (next & 0x3fU);
        }
        constexpr unsigned minimum[]{0, 0, 0x80, 0x800, 0x10000};
        if (code < minimum[length] || code > 0x10ffff || (code >= 0x80 && code <= 0x9f) ||
            (code >= 0xd800 && code <= 0xdfff) || (code >= 0x2028 && code <= 0x202e) ||
            (code >= 0x2066 && code <= 0x2069))
            return false;
    }
    return true;
}
} // namespace

bool World::send_team_chat(Handle speaker, std::string_view text) {
    return submit_team_chat(speaker, text) == ChatSendResult::Sent;
}

ChatSendResult World::submit_team_chat(Handle speaker, std::string_view text) {
    auto *actor = entities_.get(speaker);
    if (!actor || !valid_faction(actor->faction))
        return ChatSendResult::NoSpeaker;
    if (text.size() > team_chat_text_limit)
        return ChatSendResult::TooLong;
    const auto start = text.find_first_not_of(' ');
    if (start == std::string_view::npos)
        return ChatSendResult::Empty;
    if (!valid_chat(text))
        return ChatSendResult::InvalidText;
    const bool human = actor->controller == Controller::Player;
    if (!human && stats_.ticks < actor->chat_ready_at)
        return ChatSendResult::Cooldown;
    text = text.substr(start, text.find_last_not_of(' ') - start + 1);
    auto &chat = team_chat_[actor->faction];
    if (chat.size() == history_limit)
        chat.erase(chat.begin());
    auto name = human
                    ? std::string{"You"}
                    : catalog_.units.at(actor->base).name + " " + std::to_string(actor->handle.ref & 0xffffffffU);
    chat.push_back({std::move(name), std::string(text), stats_.ticks, ++chat_sequence_, speaker, human});
    if (!human)
        actor->chat_ready_at = stats_.ticks + bot_cooldown_ticks;
    if (chat_observer_)
        chat_observer_(actor->faction, chat.back());
    return ChatSendResult::Sent;
}

std::span<const TeamMessage> World::team_chat(int faction) const {
    return valid_faction(faction) ? std::span<const TeamMessage>{team_chat_[faction]} : std::span<const TeamMessage>{};
}

void World::observe_team_chat(std::function<void(int, const TeamMessage &)> observer) {
    chat_observer_ = std::move(observer);
}

void World::set_team_chat_map(std::string_view map, std::vector<ChatSite> sites) {
    chat_map_ = map;
    chat_sites_ = std::move(sites);
    chat_signals_.resize(faction_count());
}

const ChatSite *World::chat_site(std::string_view id) const {
    const auto site = std::find_if(chat_sites_.begin(), chat_sites_.end(),
                                   [id](const ChatSite &entry) { return entry.id == id; });
    return site == chat_sites_.end() ? nullptr : &*site;
}

std::string World::chat_speaker(const Actor &actor) const {
    if (actor.controller == Controller::Player)
        return "You";
    const auto suffix = std::to_string(actor.handle.ref & 0xffffffffU);
    const auto name = catalog_.units.at(actor.base).name + " " + suffix;
    return name.size() <= 48 ? name : "unit " + suffix;
}

std::string World::chat_speaker(const TeamMessage &message) const {
    return message.sender.size() <= 48 ? message.sender : "unit " + std::to_string(message.speaker.ref & 0xffffffffU);
}

void World::enable_chat_model(bool enabled) {
    chat_model_enabled_ = enabled && !chat_sites_.empty();
    if (chat_model_enabled_)
        return;
    for (const auto &[ref, agent] : chat_agents_)
        if (!agent.response.empty())
            apply_tactical_order(agent.body, agent.native);
    chat_agents_.clear();
    for (auto &signals : chat_signals_)
        signals.clear();
}

std::span<const ChatSignal> World::chat_signals(int team) const {
    if (!chat_model_enabled_ || !valid_faction(team))
        return {};
    return chat_signals_[team];
}

const ChatReading *World::chat_reading(int team) const {
    return valid_faction(team) && chat_readings_[team] ? &*chat_readings_[team] : nullptr;
}

void World::record_chat_reading(int team, const TeamMessage &message, std::string text) {
    if (valid_faction(team))
        chat_readings_[team] = ChatReading{message.sender, std::move(text), std::chrono::steady_clock::now()};
}

std::string World::chat_description(int team, const ChatProposal &proposal) const {
    constexpr std::array roles{"", "healer", "rogue", "archer", "soldier", "tank", "siege", "caster"};
    const auto location = [&](std::string_view id) {
        const auto *site = chat_site(id);
        if (site && !site->label.empty())
            return std::string(site->label);
        std::string name(id);
        std::replace(name.begin(), name.end(), '_', ' ');
        if (!name.empty() && name.front() >= 'a' && name.front() <= 'z')
            name.front() -= 'a' - 'A';
        return name;
    };
    const auto site = location(proposal.site);
    const auto role = roles[static_cast<std::size_t>(proposal.role)];
    const auto count = [&] {
        if (!proposal.count)
            return std::string{};
        const auto &range = *proposal.count;
        return std::to_string(range.min) + (range.min == range.max ? "" : "–" + std::to_string(range.max));
    }();
    switch (proposal.kind) {
    case ChatKind::Incoming: return count.empty() ? "Enemies incoming at " + site : count + " incoming at " + site;
    case ChatKind::Threat: return (*role ? std::string(role) + " spotted at " : "Threat reported at ") + site;
    case ChatKind::Clear: return site + " reported clear";
    case ChatKind::Support:
        return (*role ? std::string("Needs a ") + role : "Needs support") +
               (site.empty() ? " here" : " at " + site);
    case ChatKind::Cover: return proposal.actor.empty() ? "Cover " + site : proposal.actor + " asked to cover " + site;
    case ChatKind::Rotate:
        return "Rotate to " + site + (proposal.instead_of.empty() ? "" : " instead of " + location(proposal.instead_of));
    case ChatKind::Move: return "Heading to " + site;
    case ChatKind::Follow: return "Follow " + proposal.actor + (site.empty() ? "" : " to " + site);
    case ChatKind::Patch:
    case ChatKind::Retract: {
        const auto signals = chat_signals(team);
        const auto report = std::find_if(signals.begin(), signals.end(),
                                         [&](const auto &entry) { return entry.id == proposal.report; });
        const auto from = report == signals.end() ? std::string{} : location(report->site);
        if (proposal.kind == ChatKind::Retract)
            return from.empty() ? "Report withdrawn" : "Withdrew report at " + from;
        if (!site.empty() && !from.empty() && site != from)
            return "Corrected " + from + " to " + site + (count.empty() ? "" : " · " + count + " incoming");
        if (!count.empty())
            return "Corrected report to " + count + (from.empty() ? " incoming" : " incoming at " + from);
        return site.empty() ? "Corrected the report" : "Corrected report to " + site;
    }
    }
    return {};
}

const ChatAgent *World::chat_assignment(Handle body) const {
    const auto agent = chat_agents_.find(body.ref);
    return agent == chat_agents_.end() || agent->second.body != body ? nullptr : &agent->second;
}

std::string_view World::accept_chat_proposal(int team, const TeamMessage &message, std::size_t clause,
                                             const ChatProposal &proposal) {
    if (!chat_model_enabled_ || !valid_faction(team))
        return "unavailable";
    const auto history = team_chat(team);
    const bool current = std::any_of(history.rbegin(), history.rend(), [&](const TeamMessage &record) {
        return record.sequence == message.sequence && record.tick == message.tick &&
               record.speaker == message.speaker && record.human == message.human;
    });
    if (!current || message.speaker.epoch != epoch() || clause >= 4 || message.tick > stats_.ticks ||
        stats_.ticks - message.tick >= life(proposal.kind))
        return "stale_message";
    auto &signals = chat_signals_[team];
    std::erase_if(signals, [&](const ChatSignal &signal) { return signal.expires <= stats_.ticks; });
    const auto kind = proposal.kind;
    const auto message_id = "m" + std::to_string(message.sequence);
    const auto *site = chat_site(proposal.site);
    if ((!proposal.site.empty() && !site) || (proposal.count && !valid_count(*proposal.count)))
        return "invalid_fields";
    auto report = signals.end();
    if (kind == ChatKind::Patch || kind == ChatKind::Retract) {
        report = std::find_if(signals.begin(), signals.end(), [&](const ChatSignal &signal) {
            const bool owner = signal.human == message.human && (signal.human || signal.source == message.speaker);
            return is_report(signal.kind) && signal.id == proposal.report && owner &&
                   signal.revision == proposal.revision && signal.tick <= message.tick;
        });
        if (report == signals.end())
            return "stale_or_unowned_report";
        if (kind == ChatKind::Retract) {
            signals.erase(report);
            return "withdrawn";
        }
        if ((!site && proposal.count_change == ChatCountChange::Keep) ||
            (proposal.count_change == ChatCountChange::Set && !proposal.count))
            return "invalid_fields";
        if (site)
            report->site = site->id;
        if (proposal.count_change != ChatCountChange::Keep) {
            report->count = proposal.count_change == ChatCountChange::Set ? proposal.count : std::nullopt;
            report->count_unknown = proposal.count_change == ChatCountChange::Unknown;
        }
        report->tick = message.tick;
        report->expires = message.tick + life(report->kind);
        report->message_id = message_id;
        ++report->revision;
        return "corrected";
    }
    if (!site && kind != ChatKind::Follow && kind != ChatKind::Support)
        return "invalid_site";
    const auto *instead = chat_site(proposal.instead_of);
    if (!proposal.instead_of.empty() && (!instead || site == instead))
        return "invalid_site";
    const auto *source = inspect(message.speaker);
    if ((source && source->faction != team) ||
        (!source && (kind == ChatKind::Support || kind == ChatKind::Follow || kind == ChatKind::Move)))
        return "speaker_unavailable";
    Handle recipient;
    if (!proposal.actor.empty()) {
        for (auto body : entities_.live()) {
            const auto *actor = inspect(body);
            if (!actor || actor->faction != team)
                continue;
            const auto name = catalog_.units.at(actor->base).name + " " + std::to_string(body.ref & 0xffffffffU);
            if (proposal.actor == name || proposal.actor == chat_speaker(*actor) ||
                (body == message.speaker && proposal.actor == chat_speaker(message))) {
                recipient = body;
                break;
            }
        }
        if (!recipient)
            return "teammate_unavailable";
    }
    if (kind == ChatKind::Follow && !recipient)
        return "teammate_unavailable";
    const auto area = site ? site->id : std::string_view{};
    const auto alternative = instead ? instead->id : std::string_view{};
    const auto id = message_id + "." + std::to_string(clause);
    const auto same = std::find_if(signals.begin(), signals.end(), [&](const ChatSignal &signal) {
        return signal.source == message.speaker && signal.kind == kind && signal.site == area &&
               signal.role == proposal.role && signal.actor == recipient;
    });
    if (same != signals.end() && same->tick > message.tick)
        return "stale_message";
    ChatSignal signal{same == signals.end() ? id : same->id, chat_speaker(message), message_id, message.tick,
                      message.tick + life(kind), same == signals.end() ? 1U : same->revision + 1U,
                      message.speaker, recipient, message.human, kind, proposal.role, area, alternative, proposal.count};
    if (same != signals.end())
        *same = std::move(signal);
    else {
        if (signals.size() == signal_limit)
            signals.erase(std::min_element(signals.begin(), signals.end(),
                                           [](const auto &a, const auto &b) { return a.expires < b.expires; }));
        signals.push_back(std::move(signal));
    }
    return "published";
}
} // namespace curved
