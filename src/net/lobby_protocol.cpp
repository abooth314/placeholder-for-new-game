#include "net/lobby_protocol.hpp"
#include <algorithm>

namespace curved::net {
namespace {
constexpr std::array<std::uint8_t, 4> magic{'C', 'W', 'L', 'B'};
constexpr std::size_t mode_offset = 16, mode_limit = LobbyFrame{}.size() - mode_offset;
}

bool valid_mode_id(std::string_view id) {
    return !id.empty() && id.size() <= mode_limit && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ':' || c == '-' || c == '_';
    });
}

std::optional<LobbyFrame> encode_lobby(const LobbyPacket &packet) {
    switch (packet.type) {
    case LobbyMessage::Hello:
        if (packet.ready || packet.room != RoomInfo{})
            return {};
        break;
    case LobbyMessage::Ready:
        if (packet.room != RoomInfo{})
            return {};
        break;
    case LobbyMessage::Room:
        if (!valid_mode_id(packet.room.mode) || !packet.room.members || packet.room.members > lobby_capacity ||
            packet.room.ready > packet.room.members || (packet.ready && !packet.room.ready))
            return {};
        break;
    default: return {};
    }
    LobbyFrame frame{};
    std::copy(magic.begin(), magic.end(), frame.begin());
    frame[4] = lobby_version >> 8;
    frame[5] = lobby_version & 255;
    frame[6] = static_cast<std::uint8_t>(packet.type);
    frame[7] = packet.ready ? 1 : 0;
    for (int i = 0; i < 4; ++i)
        frame[8 + i] = static_cast<std::uint8_t>(packet.room.seed >> ((3 - i) * 8));
    frame[12] = packet.room.members;
    frame[13] = packet.room.ready;
    frame[14] = static_cast<std::uint8_t>(packet.room.mode.size());
    std::copy(packet.room.mode.begin(), packet.room.mode.end(), frame.begin() + mode_offset);
    return frame;
}

std::optional<LobbyPacket> decode_lobby(std::span<const std::uint8_t> frame) {
    if (frame.size() != LobbyFrame{}.size() || !std::equal(magic.begin(), magic.end(), frame.begin()) ||
        (static_cast<std::uint16_t>(frame[4]) << 8 | frame[5]) != lobby_version ||
        frame[7] > 1 || frame[14] > mode_limit || frame[15])
        return {};
    LobbyPacket packet{static_cast<LobbyMessage>(frame[6]), {}, frame[7] == 1};
    for (int i = 0; i < 4; ++i)
        packet.room.seed = packet.room.seed << 8 | frame[8 + i];
    packet.room.members = frame[12];
    packet.room.ready = frame[13];
    packet.room.mode.assign(reinterpret_cast<const char *>(frame.data() + mode_offset), frame[14]);
    const auto canonical = encode_lobby(packet);
    if (!canonical || !std::equal(canonical->begin(), canonical->end(), frame.begin()))
        return {};
    return packet;
}

} // namespace curved::net
