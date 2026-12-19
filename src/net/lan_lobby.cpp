#include "net/lan_lobby.hpp"
#include <algorithm>
#include <chrono>
#include <deque>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace curved::net {
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto handshake_timeout = std::chrono::seconds(7);
constexpr std::size_t pending_limit = 8;

#ifdef _WIN32
using NativeSocket = SOCKET;
using SocketLength = int;
constexpr NativeSocket invalid_socket = INVALID_SOCKET;
int socket_error() { return WSAGetLastError(); }
bool would_block(int code) { return code == WSAEWOULDBLOCK || code == WSAEINPROGRESS || code == WSAEALREADY; }
void close_socket(NativeSocket socket) { closesocket(socket); }
bool nonblocking(NativeSocket socket) {
    unsigned long mode = 1;
    return ioctlsocket(socket, FIONBIO, &mode) == 0;
}
constexpr int send_flags = 0;
#else
using NativeSocket = int;
using SocketLength = socklen_t;
constexpr NativeSocket invalid_socket = -1;
int socket_error() { return errno; }
bool would_block(int code) { return code == EAGAIN || code == EWOULDBLOCK || code == EINPROGRESS || code == EALREADY; }
void close_socket(NativeSocket socket) { close(socket); }
bool nonblocking(NativeSocket socket) {
    const int flags = fcntl(socket, F_GETFL, 0);
#ifdef SO_NOSIGPIPE
    const int one = 1;
    setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}
#ifdef MSG_NOSIGNAL
constexpr int send_flags = MSG_NOSIGNAL;
#else
constexpr int send_flags = 0;
#endif
#endif

struct SocketRuntime {
    SocketRuntime() {
#ifdef _WIN32
        WSADATA info{};
        ready = WSAStartup(MAKEWORD(2, 2), &info) == 0;
#endif
    }
    ~SocketRuntime() {
#ifdef _WIN32
        if (ready)
            WSACleanup();
#endif
    }
    bool ready = true;
};

class Socket {
  public:
    explicit Socket(NativeSocket fd = invalid_socket) : fd_(fd) {}
    ~Socket() { reset(); }
    Socket(Socket &&other) noexcept : fd_(std::exchange(other.fd_, invalid_socket)) {}
    Socket &operator=(Socket &&other) noexcept {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, invalid_socket);
        }
        return *this;
    }
    explicit operator bool() const { return fd_ != invalid_socket; }
    NativeSocket get() const { return fd_; }
    void reset() {
        if (*this)
            close_socket(std::exchange(fd_, invalid_socket));
    }

  private:
    NativeSocket fd_;
};

std::optional<sockaddr_in> endpoint(std::string_view address, std::uint16_t port) {
    if (address.empty() || address.size() > 15 || address.find('\0') != std::string_view::npos)
        return {};
    sockaddr_in value{};
    value.sin_family = AF_INET;
    value.sin_port = htons(port);
    const std::string ip(address);
    if (inet_pton(AF_INET, ip.c_str(), &value.sin_addr) != 1)
        return {};
    return value;
}

enum class Io { Waiting, Complete, Closed };

struct Connection {
    Socket socket;
    Clock::time_point opened = Clock::now();
    LobbyFrame input{};
    std::size_t received = 0, sent = 0;
    std::deque<LobbyFrame> output;
    bool admitted = false, ready = false, remove = false;

    explicit Connection(Socket handle) : socket(std::move(handle)) {}

    Io read() {
        const auto count = recv(socket.get(), reinterpret_cast<char *>(input.data() + received),
                                static_cast<int>(input.size() - received), 0);
        if (count <= 0)
            return count < 0 && would_block(socket_error()) ? Io::Waiting : Io::Closed;
        received += static_cast<std::size_t>(count);
        if (received != input.size())
            return Io::Waiting;
        received = 0;
        return Io::Complete;
    }

    bool queue(const LobbyPacket &packet) {
        const auto frame = encode_lobby(packet);
        if (!frame || output.size() >= pending_limit)
            return false;
        output.push_back(*frame);
        return true;
    }

    bool flush() {
        if (output.empty())
            return true;
        const auto &frame = output.front();
        const auto count = send(socket.get(), reinterpret_cast<const char *>(frame.data() + sent),
                                static_cast<int>(frame.size() - sent), send_flags);
        if (count <= 0)
            return count < 0 && would_block(socket_error());
        sent += static_cast<std::size_t>(count);
        if (sent == frame.size()) {
            output.pop_front();
            sent = 0;
        }
        return true;
    }
};

Io connect_status(NativeSocket socket) {
#ifndef _WIN32
    if (socket >= FD_SETSIZE)
        return Io::Closed;
#endif
    fd_set writable, failed;
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    FD_SET(socket, &writable);
    FD_SET(socket, &failed);
    timeval immediate{};
#ifdef _WIN32
    const int count = select(0, nullptr, &writable, &failed, &immediate);
#else
    const int count = select(socket + 1, nullptr, &writable, &failed, &immediate);
#endif
    if (count <= 0)
        return count == 0 ? Io::Waiting : Io::Closed;
    int error = 0;
    SocketLength length = sizeof(error);
    return getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &length) == 0 && error == 0
               ? Io::Complete : Io::Closed;
}
} // namespace

struct LanLobby::State {
    SocketRuntime runtime;
    Socket listener;
    std::optional<Connection> host;
    std::vector<Connection> guests;
    RoomInfo room;
    LobbyPhase phase = LobbyPhase::Offline;
    std::uint16_t port = 0;
    bool local_ready = false, dirty = false, dialing = false;
    std::string status;

    void clear(std::string message = {}) {
        guests.clear();
        host.reset();
        listener.reset();
        room = {};
        phase = LobbyPhase::Offline;
        port = 0;
        local_ready = dirty = dialing = false;
        status = std::move(message);
    }

    bool fail(std::string message) {
        clear(std::move(message));
        return false;
    }

    void publish() {
        room.members = 1;
        room.ready = local_ready ? 1 : 0;
        for (const auto &guest : guests)
            if (guest.admitted && !guest.remove) {
                ++room.members;
                room.ready += guest.ready;
            }
        dirty = false;
        for (auto &guest : guests)
            if (guest.admitted && !guest.remove && !guest.queue({LobbyMessage::Room, room, guest.ready}))
                guest.remove = true;
    }

    void serve() {
        for (int i = 0; i < 4; ++i) {
            Socket incoming(accept(listener.get(), nullptr, nullptr));
            if (!incoming)
                break;
            if (guests.size() < static_cast<std::size_t>(lobby_capacity - 1) && nonblocking(incoming.get()))
                guests.emplace_back(std::move(incoming));
        }
        for (auto &guest : guests) {
            if (guest.remove || (!guest.admitted && Clock::now() - guest.opened > handshake_timeout)) {
                guest.remove = true;
                continue;
            }
            const auto io = guest.read();
            if (io == Io::Closed || !guest.flush()) {
                guest.remove = true;
                continue;
            }
            if (io != Io::Complete)
                continue;
            const auto packet = decode_lobby(guest.input);
            if (!packet || packet->type != (guest.admitted ? LobbyMessage::Ready : LobbyMessage::Hello)) {
                guest.remove = true;
                continue;
            }
            guest.admitted = true;
            guest.ready = packet->ready;
            dirty = true;
        }
        dirty |= std::any_of(guests.begin(), guests.end(), [](const auto &guest) { return guest.admitted && guest.remove; });
        std::erase_if(guests, [](const auto &guest) { return guest.remove; });
        if (dirty)
            publish();
    }

    void follow() {
        if (phase == LobbyPhase::Connecting && Clock::now() - host->opened > handshake_timeout) {
            fail("LAN connection timed out.");
            return;
        }
        if (dialing) {
            const auto result = connect_status(host->socket.get());
            if (result == Io::Closed) {
                fail("Could not connect to the host.");
                return;
            }
            if (result == Io::Waiting)
                return;
            dialing = false;
            host->queue({LobbyMessage::Hello});
        }
        const auto io = host->read();
        if (io == Io::Closed || !host->flush()) {
            fail(phase == LobbyPhase::Joined ? "Host disconnected." : "Host closed the connection before admission.");
            return;
        }
        if (io == Io::Complete) {
            const auto packet = decode_lobby(host->input);
            if (!packet || packet->type != LobbyMessage::Room || packet->room.members < 2 ||
                (phase == LobbyPhase::Joined && (packet->room.mode != room.mode || packet->room.seed != room.seed))) {
                fail("The host sent an incompatible lobby message.");
                return;
            }
            room = packet->room;
            local_ready = packet->ready;
            phase = LobbyPhase::Joined;
            status = "Connected to host";
        }
    }
};

LanLobby::LanLobby() : state_(std::make_unique<State>()) {}
LanLobby::~LanLobby() = default;

bool LanLobby::host(std::string_view mode, std::uint32_t seed, std::uint16_t port, std::string_view address) {
    auto &s = *state_;
    s.clear();
    const auto local = endpoint(address, port);
    if (!s.runtime.ready || !local || !valid_mode_id(mode))
        return s.fail("Invalid LAN host settings.");
    Socket listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!listener || !nonblocking(listener.get()))
        return s.fail("Could not open a LAN socket.");
#ifdef _WIN32
    const int exclusive = 1;
    if (setsockopt(listener.get(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) != 0)
        return s.fail("Could not reserve the LAN port.");
#endif
    if (bind(listener.get(), reinterpret_cast<const sockaddr *>(&*local), sizeof(*local)) != 0 ||
        listen(listener.get(), lobby_capacity) != 0)
        return s.fail("Could not listen on the LAN port.");
    sockaddr_in bound{};
    SocketLength size = sizeof(bound);
    if (getsockname(listener.get(), reinterpret_cast<sockaddr *>(&bound), &size) != 0)
        return s.fail("Could not read the LAN port.");
    s.listener = std::move(listener);
    s.port = ntohs(bound.sin_port);
    s.room = {std::string(mode), seed, 1, 0};
    s.phase = LobbyPhase::Hosting;
    s.status = "Hosting on port " + std::to_string(s.port);
    return true;
}

bool LanLobby::join(std::string_view address, std::uint16_t port) {
    auto &s = *state_;
    s.clear();
    const auto remote = endpoint(address, port);
    if (!s.runtime.ready || !remote || !port || remote->sin_addr.s_addr == INADDR_ANY)
        return s.fail("Enter a host IPv4 address and port.");
    Socket socket_handle(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!socket_handle || !nonblocking(socket_handle.get()))
        return s.fail("Could not open a LAN socket.");
    const int result = connect(socket_handle.get(), reinterpret_cast<const sockaddr *>(&*remote), sizeof(*remote));
    if (result != 0 && !would_block(socket_error()))
        return s.fail("Could not connect to the host.");
    s.host.emplace(std::move(socket_handle));
    s.dialing = result != 0;
    s.phase = LobbyPhase::Connecting;
    s.port = port;
    s.status = "Connecting to host";
    if (!s.dialing)
        s.host->queue({LobbyMessage::Hello});
    return true;
}

void LanLobby::leave() { state_->clear(); }

void LanLobby::pump() {
    if (state_->phase == LobbyPhase::Hosting)
        state_->serve();
    else if (state_->host)
        state_->follow();
}

bool LanLobby::set_ready(bool ready) {
    auto &s = *state_;
    if (s.phase == LobbyPhase::Hosting) {
        s.local_ready = ready;
        s.dirty = true;
        return true;
    }
    return s.phase == LobbyPhase::Joined && s.host->queue({LobbyMessage::Ready, {}, ready});
}

LobbyPhase LanLobby::phase() const { return state_->phase; }
const RoomInfo &LanLobby::room() const { return state_->room; }
std::uint16_t LanLobby::port() const { return state_->port; }
bool LanLobby::ready() const { return state_->local_ready; }
const std::string &LanLobby::status() const { return state_->status; }

} // namespace curved::net
