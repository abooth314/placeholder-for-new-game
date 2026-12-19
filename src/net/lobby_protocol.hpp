#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace curved::net {

inline constexpr std::uint16_t lobby_version = 1;
inline constexpr std::uint8_t lobby_capacity = 8;
inline constexpr std::uint16_t default_lan_port = 27838;
using LobbyFrame = std::array<std::uint8_t, 48>;

enum class LobbyMessage : std::uint8_t { Hello = 1, Room = 2, Ready = 3 };

struct RoomInfo {
    std::string mode;
    std::uint32_t seed = 0;
    std::uint8_t members = 0, ready = 0;
    bool operator==(const RoomInfo &) const = default;
};

struct LobbyPacket {
    LobbyMessage type;
    RoomInfo room{};
    bool ready = false;
    bool operator==(const LobbyPacket &) const = default;
};

bool valid_mode_id(std::string_view id);
std::optional<LobbyFrame> encode_lobby(const LobbyPacket &packet);
std::optional<LobbyPacket> decode_lobby(std::span<const std::uint8_t> frame);

} // namespace curved::net
