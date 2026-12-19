#pragma once
#include "net/lobby_protocol.hpp"
#include <memory>

namespace curved::net {

enum class LobbyPhase { Offline, Hosting, Connecting, Joined };

class LanLobby {
  public:
    LanLobby();
    ~LanLobby();
    LanLobby(const LanLobby &) = delete;
    LanLobby &operator=(const LanLobby &) = delete;

    bool host(std::string_view mode, std::uint32_t seed, std::uint16_t port, std::string_view address = "0.0.0.0");
    bool join(std::string_view address, std::uint16_t port);
    void leave();
    void pump();
    bool set_ready(bool ready);

    LobbyPhase phase() const;
    const RoomInfo &room() const;
    std::uint16_t port() const;
    bool ready() const;
    const std::string &status() const;

  private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace curved::net
