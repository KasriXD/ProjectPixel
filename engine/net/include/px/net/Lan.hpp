#pragma once

#include "px/core/Result.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/net/Protocol.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// Games on the local network (docs/multiplayer.md#games-on-your-network,
// ADR 0050). A server that is not a platform server answers short questions
// on its own UDP game port (the transport hands them over before ENet sees
// them): which game, how many players, whether it gives the game to players
// who do not have it. The launcher asks every address it can reach cheaply:
//
//   - the local network's broadcast addresses, on ports 7777 to 7792;
//   - this computer (127.0.0.1), on the same ports;
//   - each address of the local network (up to 254 of them), on ports 7777
//     to 7780: phones whose system refuses broadcasts without a special
//     permission (iPhones) and emulated phones (whose "network" reaches the
//     computer at 10.0.2.2 but carries no broadcasts) find games that way.
//
// Questions are padded to kLanQueryBytes and answers are never longer, so a
// server cannot be used to send someone more than was sent to it; servers
// answer only addresses of local networks, and at most 50 questions a
// second.
namespace px::net {

inline constexpr std::uint16_t kLanBroadcastPorts = 16; // 7777..7792
inline constexpr std::uint16_t kLanSweepPorts = 4;      // 7777..7780
inline constexpr std::size_t kLanQueryBytes = 320;
inline constexpr std::size_t kMaxLanAnswerBytes = kLanQueryBytes;
inline constexpr int kLanAnswersPerSecond = 50;
inline constexpr std::size_t kMaxLanNameLength = 48;
inline constexpr std::size_t kMaxLanTitleLength = 64;

// What a server says about itself.
struct LanGameInfo {
    std::uint64_t serverId = 0; // random per server: the same server reached at two addresses is one game
    std::string serverName;
    std::string gameTitle;
    std::string engineVersion;
    std::uint16_t protocol = kProtocolVersion;
    std::uint16_t port = 0;         // the game port (set by listenUdp)
    std::uint16_t players = 0;
    std::uint16_t maxPlayers = 0;
    bool shared = false;            // gives its game to players who do not have it
    std::uint32_t packageBytes = 0; // the players' download, when shared
    crypto::Hash256 packageHash{};
    std::string serverKey;          // encodeServerKey of its identity, or empty
};

[[nodiscard]] std::vector<std::uint8_t> encodeLanQuery(std::uint64_t nonce);
[[nodiscard]] std::optional<std::uint64_t> decodeLanQuery(std::span<const std::uint8_t> datagram);
// Whether a datagram is meant for the LAN search at all (a question or an
// answer): the transport keeps these away from ENet.
[[nodiscard]] bool isLanDatagram(std::span<const std::uint8_t> datagram);
// Text longer than the limits is cut (at a whole character).
[[nodiscard]] std::vector<std::uint8_t> encodeLanAnswer(std::uint64_t nonce, const LanGameInfo& info);
[[nodiscard]] Result<std::pair<std::uint64_t, LanGameInfo>> decodeLanAnswer(std::span<const std::uint8_t> datagram);

// Whether an IPv4 address (host byte order) belongs to a local network:
// this computer (127/8), private networks (10/8, 172.16/12, 192.168/16),
// link-local (169.254/16) and carrier-grade shared space (100.64/10).
[[nodiscard]] bool isLocalAddress(std::uint32_t ipv4);
[[nodiscard]] std::string ipv4Text(std::uint32_t ipv4);

// A server's side: what it answers. Thread-safe (the game server updates
// the player count; the transport answers while it polls).
class LanBeacon {
public:
    LanBeacon();
    void set(LanGameInfo info); // keeps the beacon's serverId (and port, when info has none)
    void setPort(std::uint16_t port);
    void setPlayers(std::size_t players);
    [[nodiscard]] LanGameInfo info() const;
    // The answer to a datagram from `fromIpv4` received at `now` (seconds),
    // or nothing: not a question, not from a local network, or too many
    // questions this second.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> answer(std::span<const std::uint8_t> datagram,
                                                                  std::uint32_t fromIpv4, double now);

private:
    mutable std::mutex m_mutex;
    LanGameInfo m_info;
    double m_windowStart = -1.0;
    int m_answered = 0;
};

// A game found on the network.
struct LanGame {
    std::string host;        // "192.168.1.20"
    std::uint16_t port = 0;
    LanGameInfo info;
    double pingMs = 0.0;     // from the question to the answer
    bool thisComputer = false;
    [[nodiscard]] std::string address() const;
    // Whether this player can join (the same engine and protocol).
    [[nodiscard]] bool compatible() const;
};

struct LanSearchOptions {
    std::uint16_t firstPort = kDefaultPort;
    std::uint16_t broadcastPorts = kLanBroadcastPorts;
    std::uint16_t sweepPorts = kLanSweepPorts;
    bool broadcast = true;  // broadcast addresses
    bool loopback = true;   // this computer
    bool sweep = true;      // each address of the local networks
    std::vector<std::pair<std::string, std::uint16_t>> extraTargets; // also these (tests, a known address)
    int questionsPerPoll = 96; // pacing: a sweep is spread over several polls
};

// The launcher's side. Not thread-safe; poll() it every frame while the
// list is shown.
class LanSearch {
public:
    [[nodiscard]] static Result<std::unique_ptr<LanSearch>> create(LanSearchOptions options = {});
    ~LanSearch();
    LanSearch(const LanSearch&) = delete;
    LanSearch& operator=(const LanSearch&) = delete;

    // Starts a round of questions (sent over the next polls). Games that
    // did not answer the last two rounds are forgotten. `sweep`: also ask
    // each address of the local networks (if the options allow), which is
    // slower and busier; the launcher does it every third round.
    void start(double now, bool sweep = true);
    // Sends due questions and reads answers; `now` in seconds.
    void poll(double now);
    // The games found, by title then address.
    [[nodiscard]] const std::vector<LanGame>& games() const { return m_games; }
    [[nodiscard]] bool sending() const { return m_next < m_targets.size(); }
    [[nodiscard]] int rounds() const { return m_round; }
    // Addresses asked in the current round (for the log and tests).
    [[nodiscard]] std::size_t targetCount() const { return m_targets.size(); }

private:
    struct Target {
        std::uint32_t ip = 0; // host byte order
        std::uint16_t port = 0;
        bool broadcast = false;
        double askedAt = -1.0; // when the question went out this round
    };
    struct Found {
        LanGame game;
        int round = 0;
    };
    explicit LanSearch(LanSearchOptions options);
    void planRound(bool sweep);
    void receive(double now);
    void rebuildList();

    LanSearchOptions m_options;
    std::intptr_t m_socket = -1;
    std::vector<Target> m_targets;
    std::size_t m_next = 0;
    std::uint64_t m_nonce = 0;
    int m_round = 0;
    // On an Android emulator's network (10.0.2.0/24): its 10.0.2.3 (the
    // emulator's own DNS address) answers broadcasts for the computer but
    // cannot be joined, so such answers are kept as 10.0.2.2.
    bool m_onEmulator = false;
    std::vector<Found> m_found;
    std::vector<LanGame> m_games;
};

// The IPv4 networks of this device's interfaces (not loopback): address,
// netmask and broadcast address, host byte order.
struct LocalNetwork {
    std::uint32_t address = 0;
    std::uint32_t netmask = 0;
    std::uint32_t broadcast = 0;
};
[[nodiscard]] std::vector<LocalNetwork> localNetworks();
// The addresses a sweep asks for one network: its hosts when it is a /24
// or smaller, otherwise the /24 around this device's address.
[[nodiscard]] std::vector<std::uint32_t> sweepAddresses(const LocalNetwork& network);

} // namespace px::net
