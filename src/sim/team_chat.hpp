#pragma once

#include "sim/entities.hpp"
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace curved {

inline constexpr std::size_t team_chat_text_limit = 160;
enum class ChatSendResult { Sent, NoSpeaker, Empty, TooLong, InvalidText, Cooldown };

struct TeamMessage {
    std::string sender, text;
    std::uint64_t tick, sequence;
    Handle speaker;
    bool human;
};

struct ChatSite {
    std::string_view id;
    h3::Vec point;
    std::string_view label = {};
};

struct ChatReading {
    std::string sender, text;
    std::chrono::steady_clock::time_point received;
};

enum class ChatKind { Incoming, Threat, Clear, Support, Cover, Rotate, Move, Follow, Patch, Retract };
enum class ChatRole { Any, Healer, Rogue, Archer, Soldier, Tank, Siege, Caster };
enum class ChatCountChange { Keep, Set, Clear, Unknown };

struct ChatCount {
    unsigned min, max;
};

struct ChatProposal {
    ChatKind kind;
    std::string site, instead_of, actor, report;
    ChatRole role = ChatRole::Any;
    std::optional<ChatCount> count;
    ChatCountChange count_change = ChatCountChange::Keep;
    unsigned revision = 0;
};

struct ChatSignal {
    std::string id, source_name, message_id;
    std::uint64_t tick, expires;
    unsigned revision;
    Handle source, actor;
    bool human;
    ChatKind kind;
    ChatRole role;
    std::string_view site, instead_of;
    std::optional<ChatCount> count;
    bool count_unknown = false;
};

struct ChatDuty {
    std::string_view site;
    unsigned reserve = 0;
    bool contested = false;
    bool essential = false;
    std::optional<h3::Vec> post;
};

struct ChatAgent {
    Handle body;
    TacticalOrder native;
    ChatDuty duty;
    std::string response;
    std::string unavailable;
    std::string_view destination;
    std::uint64_t since = 0, reconsider_at = 0;
};

} // namespace curved
