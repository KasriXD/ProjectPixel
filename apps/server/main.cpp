// px-server: the dedicated multiplayer server. Loads a project, runs its
// start scene as the only authoritative simulation and lets players join
// over UDP (docs/multiplayer.md). No graphics, no window.
//
//   px-server <project-dir or FILE.pxpkg> [--port N] [--max-players N] [--name TEXT]
//             [--snapshot-rate HZ] [--restart-delay SECONDS] [--ticks N] [--verbose]
//             [--platform URL --session ID --platform-key HEX] [--empty-timeout SECONDS]
//             [--websocket-port N | --no-websocket] [--tls-cert FILE --tls-key FILE]
//             [--identity-file FILE]
//
// Game traffic is always encrypted (docs/multiplayer.md#encryption). The
// server's identity key comes from the platform (PX_SERVER_IDENTITY), from
// --identity-file (created if missing), or is made up for this run; its
// public half is logged so players can check it with --server-key.
//
// Players join over UDP (desktop) or WebSockets (browsers) on the same port
// number (TCP for WebSockets), into the same game.
//
// With --platform the server was started by the platform (docs/platform.md):
// players need connect tokens, their saved data is loaded and saved through
// the platform (the server key comes in the PX_SERVER_KEY environment
// variable), and the server stops by itself once nobody is playing.
//
// Exit codes: 0 stopped normally, 1 could not start, 2 bad arguments.

#include "px/core/Crash.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Log.hpp"
#include "px/core/Sandbox.hpp"
#include "px/core/Version.hpp"
#include "px/crypto/Encoding.hpp"
#include "px/net/GameServer.hpp"
#include "px/net/GameShare.hpp"
#include "px/net/Lan.hpp"
#include "px/net/Secure.hpp"
#include "px/net/Udp.hpp"
#include "px/net/WebSocket.hpp"
#include "px/project/Package.hpp"
#include "px/runtime/GameLoader.hpp"
#if defined(PX_HAVE_PLATFORM)
#include "px/online/PlatformClient.hpp"
#include "px/online/PlatformLeaderboardStore.hpp"
#include "px/online/PlatformChatReports.hpp"
#include "px/online/PlatformPlayerStore.hpp"
#include "px/online/PlatformStore.hpp"
#endif

#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

using namespace px;

namespace {

std::atomic<bool> g_stop{false};

void onSignal(int) { g_stop = true; }

struct Options {
    std::string projectDir;
    int port = net::kDefaultPort;
    int maxPlayers = 8;
    std::string name;
    int snapshotRate = 30;
    double restartDelay = 8.0;
    long long ticks = 0; // 0: run until stopped
    bool verbose = false;
    // Started by the platform.
    std::string platformUrl;
    std::string sessionId;
    std::string platformKey; // hex
    std::string blockedWords; // --blocked-words FILE: words to hide in chat besides the built-in list
    double emptyTimeout = -1.0; // seconds without players before stopping (platform default 30)
    int webSocketPort = -1;     // -1: the same number as the UDP port; 0: none
    std::string tlsCert;        // wss:// for browsers on https:// pages
    std::string tlsKey;
    std::string identityFile;   // the server's identity key for encrypted traffic (kept across restarts)
    bool sandbox = false;       // lock the process down once the game is read (platform servers)
    bool share = true;          // give the game to players who do not have it (not platform servers)
    bool lan = true;            // answer the launcher's search for games on the network
};

std::filesystem::path fromUtf8(const std::string& path) {
    return std::filesystem::path(std::u8string(path.begin(), path.end()));
}

Result<std::vector<std::uint8_t>> readBinaryFile(const std::string& path) {
    std::ifstream in(fromUtf8(path), std::ios::binary);
    if (!in) return makeError(ErrorCode::IoError, "Cannot read {}", path);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// The TCP port of an http(s) URL (the platform the server reports to).
std::optional<std::uint16_t> urlPort(std::string_view url) {
    if (url.empty()) return std::nullopt;
    const bool https = url.starts_with("https://");
    const std::size_t hostStart = url.find("://");
    if (hostStart == std::string_view::npos) return std::nullopt;
    std::string_view rest = url.substr(hostStart + 3);
    rest = rest.substr(0, rest.find('/'));
    const std::size_t colon = rest.rfind(':');
    if (colon == std::string_view::npos || rest.ends_with(']')) return static_cast<std::uint16_t>(https ? 443 : 80);
    int port = 0;
    const auto digits = rest.substr(colon + 1);
    const auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
    if (ec != std::errc() || ptr != digits.data() + digits.size() || port < 1 || port > 65535) return std::nullopt;
    return static_cast<std::uint16_t>(port);
}

Result<std::string> readTextFile(const std::string& path) {
    std::ifstream in(fromUtf8(path), std::ios::binary);
    if (!in) return makeError(ErrorCode::IoError, "Cannot read {}", path);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// A file only its owner can read: made empty and restricted before the secret goes in.
Status writeSecretFile(const std::string& path, const std::string& content) {
    const auto file = fromUtf8(path);
    {
        std::ofstream create(file, std::ios::binary | std::ios::trunc);
        if (!create) return makeError(ErrorCode::IoError, "Cannot write {}", path);
    }
    std::error_code ec;
    std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << content;
    if (!out) return makeError(ErrorCode::IoError, "Cannot write {}", path);
    return {};
}

// The server's identity for encrypted game traffic: from the platform, a
// key file, or new for this run.
Result<crypto::KeyExchangeKey> loadIdentity(const Options& o) {
    if (const char* given = std::getenv("PX_SERVER_IDENTITY"); given != nullptr && *given != 0) {
        auto key = net::decodeIdentity(given);
#if defined(_WIN32)
        _putenv_s("PX_SERVER_IDENTITY", "");
#else
        unsetenv("PX_SERVER_IDENTITY");
#endif
        return key;
    }
    if (o.identityFile.empty()) return crypto::KeyExchangeKey::generate();
    std::error_code ec;
    if (std::filesystem::exists(o.identityFile, ec)) {
        auto text = readTextFile(o.identityFile);
        if (!text) return text.error();
        std::string trimmed = *text;
        while (!trimmed.empty() && (trimmed.back() == '\n' || trimmed.back() == '\r' || trimmed.back() == ' ')) trimmed.pop_back();
        auto key = net::decodeIdentity(trimmed);
        if (!key) return makeError(ErrorCode::InvalidArgument, "{}: {}", o.identityFile, key.error().message);
        return key;
    }
    auto key = crypto::KeyExchangeKey::generate();
    if (!key) return key.error();
    if (auto written = writeSecretFile(o.identityFile, net::encodeIdentity(*key) + "\n"); !written) return written.error();
    log::info("Made a new server identity in {}", o.identityFile);
    return key;
}

void printUsage() {
    std::fprintf(stderr,
                 "%s dedicated server %s\n"
                 "usage: px-server <project-dir> [--port N] [--max-players N] [--name TEXT]\n"
                 "                 [--snapshot-rate HZ] [--restart-delay SECONDS] [--ticks N] [--verbose]\n"
                 "\n"
                 "  --port N             UDP port to listen on (default %d)\n"
                 "  --max-players N      players allowed at once, 1-64 (default 8)\n"
                 "  --name TEXT          server name shown to players\n"
                 "  --snapshot-rate HZ   world updates sent per second (default 30)\n"
                 "  --restart-delay S    seconds after the level is complete before it restarts\n"
                 "                       (default 8; -1: never)\n"
                 "  --ticks N            stop after N simulation ticks (for tests)\n"
                 "  --platform URL       started by the platform at URL (with --session and\n"
                 "                       --platform-key; the server key is in PX_SERVER_KEY)\n"
                 "  --empty-timeout S    stop after S seconds without players\n"
                 "  --blocked-words FILE words to hide in chat, one per line, besides the built-in list\n"
                 "                       (docs/chat.md)\n"
                 "  --websocket-port N   TCP port for browsers (WebSockets; default: the UDP port number)\n"
                 "  --no-websocket       UDP only\n"
                 "  --tls-cert FILE      with --tls-key: secure WebSockets (wss://), for https:// pages\n"
                 "  --identity-file FILE the server's key for encrypted traffic, kept in FILE (made if\n"
                 "                       missing), so players can check it with --server-key\n"
                 "  --no-share           do not give the game to players who do not have it (phones\n"
                 "                       that find this server get it from here otherwise)\n"
                 "  --no-lan             do not show up in the launcher's list of games on the network\n"
                 "  --sandbox            once the game is read, lock the process down (Linux: no new\n"
                 "                       programs or processes, files read-only as needed, TCP ports\n"
                 "                       limited; the platform starts its servers this way)\n"
                 "\n"
                 "Players find the server in the launcher (On your network), or join with:\n"
                 "  px-player --connect <address>[:port] [project-dir]\n"
                 "Stop the server with Ctrl+C.\n",
                 version::productName, version::string, net::kDefaultPort);
}

template <class T>
bool parseNumber(const char* v, T& out) {
    if (v == nullptr) return false;
    const std::string_view s(v);
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && ptr == s.data() + s.size();
}

std::optional<Options> parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (arg == "--port") {
            if (!parseNumber(value(), o.port) || o.port < 1 || o.port > 65535) return std::nullopt;
        } else if (arg == "--max-players") {
            if (!parseNumber(value(), o.maxPlayers) || o.maxPlayers < 1 || o.maxPlayers > 64) return std::nullopt;
        } else if (arg == "--name") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            o.name = v;
        } else if (arg == "--snapshot-rate") {
            if (!parseNumber(value(), o.snapshotRate) || o.snapshotRate < 1 || o.snapshotRate > 240) return std::nullopt;
        } else if (arg == "--restart-delay") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            try {
                o.restartDelay = std::stod(v);
            } catch (...) {
                return std::nullopt;
            }
        } else if (arg == "--ticks") {
            if (!parseNumber(value(), o.ticks) || o.ticks < 1) return std::nullopt;
        } else if (arg == "--verbose") {
            o.verbose = true;
        } else if (arg == "--platform" || arg == "--session" || arg == "--platform-key") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            (arg == "--platform" ? o.platformUrl : arg == "--session" ? o.sessionId : o.platformKey) = v;
        } else if (arg == "--websocket-port") {
            if (!parseNumber(value(), o.webSocketPort) || o.webSocketPort < 1 || o.webSocketPort > 65535) return std::nullopt;
        } else if (arg == "--no-websocket") {
            o.webSocketPort = 0;
        } else if (arg == "--tls-cert" || arg == "--tls-key") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            (arg == "--tls-cert" ? o.tlsCert : o.tlsKey) = v;
        } else if (arg == "--sandbox") {
            o.sandbox = true;
        } else if (arg == "--no-share") {
            o.share = false;
        } else if (arg == "--no-lan") {
            o.lan = false;
        } else if (arg == "--blocked-words") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            o.blockedWords = v;
        } else if (arg == "--identity-file") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            o.identityFile = v;
        } else if (arg == "--empty-timeout") {
            const char* v = value();
            if (v == nullptr) return std::nullopt;
            try {
                o.emptyTimeout = std::stod(v);
            } catch (...) {
                return std::nullopt;
            }
        } else if (arg == "--help" || arg == "-h") {
            return std::nullopt;
        } else if (!arg.starts_with("--") && o.projectDir.empty()) {
            o.projectDir = arg;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return std::nullopt;
        }
    }
    if (o.projectDir.empty()) return std::nullopt;
    if (!o.platformUrl.empty() && (o.sessionId.empty() || o.platformKey.empty())) return std::nullopt;
    return o;
}

} // namespace

int main(int argc, char** argv) {
    reportCrashesOnConsole();
    const auto options = parseArgs(argc, argv);
    if (!options) {
        printUsage();
        return 2;
    }
    if (options->verbose) log::setMinLevel(log::Level::Debug);

    auto identity = loadIdentity(*options);
    if (!identity) {
        log::error("{}", identity.error().message);
        return 1;
    }

    // The game's bytes are read before the sandbox and only looked at inside it.
    const bool isPackage = options->projectDir.ends_with(".pxpkg");
    std::vector<std::uint8_t> packageBytes;
    if (isPackage) {
        auto bytes = readBinaryFile(options->projectDir);
        if (!bytes) {
            log::error("{}", bytes.error().message);
            return 1;
        }
        packageBytes = std::move(*bytes);
    }
    // The word list is read before the sandbox closes the file system.
    std::string blockedWords;
    if (!options->blockedWords.empty()) {
        auto words = readTextFile(options->blockedWords);
        if (!words) {
            log::warn("No extra words for chat: {}", words.error().message);
        } else {
            blockedWords = std::move(*words);
        }
    }
    const int wsPort = options->webSocketPort < 0 ? options->port : options->webSocketPort;
    if (options->sandbox) {
        sandbox::Rules rules;
        rules.readable = sandbox::systemReadablePaths();
        if (!isPackage) rules.readable.emplace_back(fromUtf8(options->projectDir));
        for (const std::string* f : {&options->tlsCert, &options->tlsKey}) {
            if (!f->empty()) rules.readable.emplace_back(fromUtf8(*f));
        }
        if (wsPort > 0) rules.bindPorts.push_back(static_cast<std::uint16_t>(wsPort));
        if (const auto port = urlPort(options->platformUrl)) rules.connectPorts = {*port, 53};
        auto entered = sandbox::enter(rules);
        if (!entered) {
            log::error("Sandbox: {}", entered.error().message);
            return 1;
        }
        log::info("Sandbox: {}", entered->describe());
    }

    std::unique_ptr<IFileSystem> files;
    if (isPackage) {
        auto package = project::decodePackage(packageBytes);
        if (!package) {
            log::error("{}: {}", options->projectDir, package.error().message);
            return 1;
        }
        files = package->toFileSystem();
    } else {
        files = std::make_unique<DirectoryFileSystem>(options->projectDir);
    }
    const bool managed = !options->platformUrl.empty();
    auto game = runtime::loadGame(*files);
    if (!game) {
        log::error("{}", game.error().message);
        return 1;
    }
    for (const auto& w : game->warnings) log::warn("{}", w);

    // Games on the network (docs/multiplayer.md#games-on-your-network): the
    // launcher finds this server, and players who do not have the game get it
    // from here. Platform servers do neither.
    std::shared_ptr<const net::SharedGame> shared;
    std::shared_ptr<net::LanBeacon> beacon;
    if (!managed && options->share) {
        auto full = project::collectPackage(*files);
        auto giving = full ? net::shareGame(*full) : Result<net::SharedGame>(full.error());
        if (!giving) {
            log::warn("Players who do not have the game cannot get it from this server: {}", giving.error().message);
        } else {
            shared = std::make_shared<const net::SharedGame>(std::move(*giving));
        }
    }
    if (!managed && options->lan) beacon = std::make_shared<net::LanBeacon>();

    std::vector<std::unique_ptr<net::INetEndpoint>> endpoints;
    if (net::udpSupported()) {
        auto udp = net::listenUdp(static_cast<std::uint16_t>(options->port),
                                  static_cast<std::size_t>(options->maxPlayers), beacon);
        if (!udp) {
            log::error("{}", udp.error().message);
            return 1;
        }
        endpoints.push_back(std::move(udp.value()));
    }
    if (wsPort > 0 && net::webSocketServerSupported()) {
        net::WebSocketServerOptions ws;
        ws.port = static_cast<std::uint16_t>(wsPort);
        ws.maxPeers = static_cast<std::size_t>(options->maxPlayers) + 4; // room to refuse politely
        ws.tlsCert = options->tlsCert;
        ws.tlsKey = options->tlsKey;
        auto listening = net::listenWebSocket(ws);
        if (!listening) {
            log::error("{}", listening.error().message);
            return 1;
        }
        endpoints.push_back(std::move(listening.value()));
        log::info("Browsers join with {}://<this computer's address>:{}/play", ws.tlsCert.empty() ? "ws" : "wss", wsPort);
    }
    if (endpoints.empty()) {
        log::error("This build can listen neither for UDP nor for WebSockets");
        return 1;
    }
    auto endpoint = Result<std::unique_ptr<net::INetEndpoint>>(net::combineEndpoints(std::move(endpoints)));
    net::ServerOptions serverOptions;
    serverOptions.name = options->name.empty() ? game->manifest.name : options->name;
    serverOptions.maxPlayers = static_cast<std::size_t>(options->maxPlayers);
    const int tickRate = std::max(1, game->manifest.settings.tickRate);
    serverOptions.snapshotInterval = std::max(1, tickRate / std::min(options->snapshotRate, tickRate));
    serverOptions.restartDelaySeconds = options->restartDelay;
    serverOptions.identity = *identity;
    serverOptions.blockedWords = blockedWords;
    serverOptions.sharedGame = shared;
    serverOptions.lanBeacon = beacon;
    const std::string identityText = net::encodeServerKey(identity->publicKey);
    crypto::wipe(identity->secret);

    // Platform mode: tokens, saved data, heartbeats.
#if defined(PX_HAVE_PLATFORM)
    std::unique_ptr<online::PlatformClient> platform;
    std::shared_ptr<online::PlatformLeaderboardStore> boardStore;
    std::shared_ptr<online::PlatformStore> store;
    if (managed) {
        const auto key = crypto::fromHex(options->platformKey);
        const char* serverKey = std::getenv("PX_SERVER_KEY");
        if (!key || key->size() != 32 || serverKey == nullptr || *serverKey == 0) {
            log::error("--platform needs --platform-key (64 hex digits) and the PX_SERVER_KEY environment variable");
            return 2;
        }
        crypto::PublicKey publicKey{};
        std::copy(key->begin(), key->end(), publicKey.begin());
        serverOptions.platformKey = publicKey;
        serverOptions.sessionId = options->sessionId;
        platform = std::make_unique<online::PlatformClient>(options->platformUrl);
        platform->setServerKey(serverKey);
        platform->setTimeoutSeconds(10);
        serverOptions.playerStore = std::make_shared<online::PlatformPlayerStore>(*platform);
        boardStore = std::make_shared<online::PlatformLeaderboardStore>(*platform, game->manifest.leaderboards);
        serverOptions.leaderboards = boardStore;
        // The platform charges purchases (docs/store.md); without it they are tests.
        store = std::make_shared<online::PlatformStore>(*platform);
        serverOptions.store = store;
        // Chat reports go to the platform's moderators (docs/chat.md).
        serverOptions.chatReports = std::make_shared<online::PlatformChatReports>(*platform);
    }
#else
    if (managed) {
        log::error("This build has no platform support");
        return 2;
    }
#endif
    auto created = net::GameServer::create(game.value(), std::move(endpoint.value()), serverOptions);
    if (!created) {
        log::error("{}", created.error().message);
        return 1;
    }
    net::GameServer& server = *created.value();
    log::info("{} server {}: '{}' on UDP port {}, up to {} players, {} ticks/s, {} snapshots/s",
              version::productName, version::string, game->manifest.name, options->port, options->maxPlayers,
              tickRate, tickRate / serverOptions.snapshotInterval);
    log::info("Game traffic is encrypted; the server's key is {}", identityText);
    if (!managed) {
        if (beacon) {
            log::info("Phones and computers on this network find the game in the launcher (On your network){}",
                      shared ? std::format(" and get it from here ({} KiB)", (shared->bytes.size() + 1023) / 1024)
                             : std::string("; players need their own copy (--no-share)"));
        }
        log::info("Players join with: px-player --connect <this computer's address>:{} <project>, and can check "
                  "this server with --server-key {}. Ctrl+C stops.",
                  options->port, identityText);
    }

#if defined(PX_HAVE_PLATFORM)
    // Tell the platform the server is ready, then report who is playing every
    // few seconds on a separate thread (the simulation never waits for HTTP).
    std::mutex playersMutex;
    std::vector<std::string> playing;
    std::atomic<bool> linkStop{false};
    std::thread link;
    if (managed) {
        Status ready = makeError(ErrorCode::IoError, "not tried");
        for (int attempt = 0; attempt < 5 && !ready; ++attempt) {
            ready = platform->serverReady(static_cast<std::uint16_t>(options->port));
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
        if (!ready) {
            log::error("Cannot reach the platform: {}", ready.error().message);
            return 1;
        }
        link = std::thread([&] {
            online::PlatformClient beat(*platform);
            int failures = 0;
            while (!linkStop && !g_stop) {
                std::vector<std::string> ids;
                {
                    std::lock_guard lock(playersMutex);
                    ids = playing;
                }
                auto stop = beat.serverHeartbeat(ids);
                if (stop && stop.value()) {
                    log::info("The platform asked this server to stop");
                    g_stop = true;
                } else if (!stop) {
                    // A platform that stays unreachable means nobody can save; stop cleanly.
                    if (++failures >= 6) {
                        log::error("Lost the platform: {}", stop.error().message);
                        g_stop = true;
                    }
                } else {
                    failures = 0;
                }
                for (int i = 0; i < 25 && !linkStop && !g_stop; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
        });
    }
#endif
    const double emptyTimeout = options->emptyTimeout >= 0.0 ? options->emptyTimeout : (managed ? 30.0 : -1.0);
    long long emptyTicks = 0;
    bool hadPlayers = false;

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#ifdef _WIN32
    timeBeginPeriod(1); // 1 ms sleep resolution instead of ~16 ms
#endif

    using Clock = std::chrono::steady_clock;
    const auto tickLength = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / tickRate));
    auto next = Clock::now();
    auto lastReport = Clock::now();
    long long ticks = 0;
    while (!g_stop) {
        server.tick();
        ++ticks;
        if (options->ticks > 0 && ticks >= options->ticks) break;
        next += tickLength;
        const auto now = Clock::now();
        if (now < next) {
            std::this_thread::sleep_until(next);
        } else if (now - next > std::chrono::seconds(1)) {
            log::warn("The server fell {:.1f} s behind; skipping ahead",
                      std::chrono::duration<double>(now - next).count());
            next = now;
        }
        if (emptyTimeout >= 0.0) {
            if (server.playerCount() > 0) {
                hadPlayers = true;
                emptyTicks = 0;
            } else {
                ++emptyTicks;
                // Before anyone arrives the first player gets twice as long.
                const double limit = hadPlayers ? emptyTimeout : 2.0 * emptyTimeout;
                if (static_cast<double>(emptyTicks) / tickRate > limit) {
                    log::info("Nobody is playing; stopping");
                    break;
                }
            }
        }
#if defined(PX_HAVE_PLATFORM)
        if (managed && ticks % tickRate == 0) {
            std::lock_guard lock(playersMutex);
            playing.clear();
            for (const auto& c : server.clients()) {
                if (!c.userId.empty()) playing.push_back(c.userId);
            }
        }
#endif
        if (Clock::now() - lastReport > std::chrono::minutes(1)) {
            lastReport = Clock::now();
            log::info("{} playing, tick {}, largest snapshot {} bytes", server.playerCount(), server.ticksRun(),
                      server.lastSnapshotBytes());
        }
    }
#ifdef _WIN32
    timeEndPeriod(1);
#endif
    log::info("Stopping after {} ticks", ticks);
    server.shutdown(); // saves everyone's data first
#if defined(PX_HAVE_PLATFORM)
    if (managed) {
        linkStop = true;
        if (link.joinable()) link.join();
        serverOptions.playerStore.reset();
        if (boardStore) boardStore->flush(5.0); // the last scores, while the session still exists
        if (store) store->flush(5.0);           // purchases players already said yes to
        (void)platform->serverEnded();
    }
#endif
    return 0;
}
