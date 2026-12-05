#pragma once

#include "px/core/Result.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Transport.hpp"
#include "px/project/Package.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Servers that give their game to the players who join them
// (docs/multiplayer.md#games-on-your-network, ADR 0050). A phone that finds
// a game on the network does not have it: the server sends the players'
// download (project::playerPackage: no server scripts) over the same
// encrypted connection, before the player says Hello, and the player checks
// it against the hash the server gave. Platform servers never do this
// (players get platform games from the platform).
namespace px::net {

// What a server gives: the players' download and its hash.
struct SharedGame {
    std::vector<std::uint8_t> bytes;
    crypto::Hash256 hash{};
};
// The players' download of a full game.
[[nodiscard]] Result<SharedGame> shareGame(const project::Package& full);

inline constexpr std::size_t kMaxSharingAtOnce = 4;          // players getting the game from one server
inline constexpr double kMaxSharingSeconds = 10.0 * 60.0;    // one player's download

struct DownloadOptions {
    // The server must prove this key (from the LAN answer, or --server-key).
    std::optional<crypto::PublicKey> serverKey;
    double stallSeconds = 15.0;  // nothing arrived for this long: give up
    std::size_t maxBytes = project::kMaxPackageBytes;
    int piecesInFlight = 4;
    // Called with the download's hash once the server said it: true stops
    // there (the player has this game already; Status::Done, no bytes).
    std::function<bool(const crypto::Hash256&)> alreadyHave;
};

// Getting a game from a server, step by step (the launcher shows how far it
// got). Wraps the endpoint in the encrypted layer, like GameClient.
class GameDownload {
public:
    enum class Status { Connecting, Downloading, Done, Failed };

    // `endpoint`: a client endpoint connecting to the server (owned).
    [[nodiscard]] static std::unique_ptr<GameDownload> start(std::unique_ptr<INetEndpoint> endpoint,
                                                             DownloadOptions options = {});
    ~GameDownload();
    GameDownload(const GameDownload&) = delete;
    GameDownload& operator=(const GameDownload&) = delete;

    // Reads the network and asks for more; `now` in seconds (monotonic).
    void step(double now);
    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] const std::string& error() const { return m_error; }
    [[nodiscard]] std::uint32_t total() const { return m_total; }       // 0 until the server said
    [[nodiscard]] std::uint32_t received() const { return m_received; }
    [[nodiscard]] const crypto::Hash256& hash() const { return m_hash; }
    [[nodiscard]] bool alreadyHad() const { return m_alreadyHad; }
    // The game (after Status::Done; empty when alreadyHad()).
    [[nodiscard]] std::vector<std::uint8_t> takeBytes() { return std::move(m_bytes); }

private:
    GameDownload(std::unique_ptr<INetEndpoint> endpoint, DownloadOptions options);
    void handle(const std::vector<std::uint8_t>& data, double now);
    void requestMore();
    void fail(std::string why);
    void finish();

    std::unique_ptr<INetEndpoint> m_endpoint;
    DownloadOptions m_options;
    Status m_status = Status::Connecting;
    std::string m_error;
    PeerId m_server = kNoPeer;
    double m_lastProgress = -1.0;
    std::uint32_t m_total = 0;
    std::uint32_t m_received = 0;
    std::uint32_t m_nextOffset = 0;
    std::map<std::uint32_t, std::uint32_t> m_waiting; // asked for: offset -> length
    crypto::Hash256 m_hash{};
    bool m_haveInfo = false;
    bool m_alreadyHad = false;
    std::vector<std::uint8_t> m_bytes;
    std::vector<NetEvent> m_events;
};

// The same, waiting until it ends: connects to `address` ("host",
// "host:port" or ws://...). `progress(received, total)` is called as pieces
// arrive; returning false stops the download.
struct DownloadedGame {
    std::vector<std::uint8_t> bytes; // empty when alreadyHad
    crypto::Hash256 hash{};
    bool alreadyHad = false;
};
[[nodiscard]] Result<DownloadedGame> downloadGame(const std::string& address, DownloadOptions options,
                                                  const std::function<bool(std::uint32_t, std::uint32_t)>& progress = {});

} // namespace px::net
