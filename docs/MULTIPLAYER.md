# Multiplayer foundation

The title screen's **LAN Lobby** can host or join an IPv4 room. Choose the
battlefield and port on the host. On each guest enter the host machine's local
IPv4 address and the same port, then choose **Join**. The default port is
27838. The host publishes the selected battlefield, seed, member count, and
readiness. Up to eight members can join, including the host. Leaving returns
the title client to its offline lobby screen.

The current feature is a pre-game lobby. Shared battlefield simulation,
automatic discovery, reconnect and Steam integration are future work.

## Ownership

The menu presents state from `LanLobby`. The room host owns membership,
mode selection and the count of ready members. Guests can announce readiness.
Sockets open only on Host or Join, poll without blocking the render loop and
close when the lobby is left. Neither lobby side creates a battlefield or
changes actor state. Future simulation traffic should use host-owned ticks,
session-scoped network identities, validated player commands and host
snapshots. Keep native `Handle` epochs and process-local RefIds inside each
world. Negotiate a content and rules fingerprint before launching a shared
match.

The `lobby_protocol` codec defines fixed 48-byte, versioned messages with
bounded mode IDs and canonical padding. `lan_lobby` frames them on TCP and
owns Winsock or POSIX socket lifetime. A Steam transport can carry the
same complete protocol messages through reliable Steam Networking Sockets.
Steam Matchmaking can provide discovery, invites and room metadata. The
simulation will still consume the same validated game commands. [Steam Networking Sockets](https://partner.steamgames.com/doc/api/ISteamNetworkingSockets) · [Steam Matchmaking and Lobbies](https://partner.steamgames.com/doc/features/multiplayer/matchmaking)

`ctest -R '^network_lobby$'` covers wire validation, two simultaneous guest
connections, host-selected mode, readiness and disconnect on local loopback.
Testing on two separate LAN machines is a separate qualification step.
