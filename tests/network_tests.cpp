#include "net/lan_lobby.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace curved::net;

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void protocol() {
    const LobbyPacket room{LobbyMessage::Room, {"valley:rimegate", 0x12345678, 3, 2}, true};
    const auto wire = encode_lobby(room);
    require(wire && decode_lobby(*wire) == room, "the room round trips in the shared wire format");
    require((*wire)[8] == 0x12 && (*wire)[11] == 0x78, "seed has canonical network byte order");
    require(!decode_lobby(std::span(*wire).first(12)), "partial frames are not valid messages");
    for (const auto offset : {0, 5, 6, 7, 12, 14, 15, 47}) {
        auto malformed = *wire;
        malformed[offset] = 255;
        require(!decode_lobby(malformed), "invalid fields and noncanonical padding are rejected");
    }
    require(!encode_lobby({LobbyMessage::Room, {"../arbitrary", 1, 1, 0}}), "mode IDs are symbolic keys");
    require(!encode_lobby({LobbyMessage::Hello, room.room}), "a guest cannot supply host room fields in Hello");
}

void loopback() {
    LanLobby host, guest, other;
    require(host.host("valley:rimegate", 41029, 0, "127.0.0.1"), "host can listen on a free local port");
    const auto port = host.port();
    require(!guest.join("bad address", port) && guest.phase() == LobbyPhase::Offline,
            "invalid local input leaves the client disconnected");
    require(guest.join("127.0.0.1", port) && other.join("127.0.0.1", port), "both local peers can connect");
    const auto await = [&](auto complete) {
        using namespace std::chrono;
        const auto deadline = steady_clock::now() + seconds(3);
        while (steady_clock::now() < deadline) {
            host.pump();
            guest.pump();
            other.pump();
            if (complete())
                return true;
            std::this_thread::sleep_for(milliseconds(2));
        }
        return false;
    };
    require(await([&] { return guest.phase() == LobbyPhase::Joined && other.phase() == LobbyPhase::Joined &&
                               guest.room().members == 3 && other.room() == guest.room(); }),
            "both connections receive the host room");
    require(guest.room().mode == "valley:rimegate" && guest.room().seed == 41029, "host chooses the mode and seed");
    require(host.set_ready(true) && guest.set_ready(true) &&
                await([&] { return guest.ready() && host.room().ready == 2 && other.room().ready == 2; }),
            "readiness is applied and published by the host");
    other.leave();
    require(await([&] { return host.room().members == 2 && guest.room().members == 2; }),
            "leaving updates membership for every remaining peer");
    host.leave();
    require(await([&] { return guest.phase() == LobbyPhase::Offline; }) && guest.room().mode.empty(),
            "host disconnect clears the client room");
}
} // namespace

int main() {
    try {
        protocol();
        loopback();
        std::cout << "LAN wire format, connection, host authority, readiness and disconnect passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
