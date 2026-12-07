#include "px/net/Lan.hpp"

#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"
#include "px/core/Version.hpp"
#include "px/net/Bytes.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <format>
#include <set>

#if PX_HAVE_ENET
#include <enet/enet.h>
#endif

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif

namespace px::net {

namespace {

constexpr std::uint32_t kQueryMagic = 0x514C5850;  // "PXLQ" in memory order
constexpr std::uint32_t kAnswerMagic = 0x414C5850; // "PXLA"
constexpr std::uint8_t kLanVersion = 1;
constexpr std::size_t kMaxEngineVersionLength = 24;

std::uint64_t randomU64() {
    std::uint64_t v = 0;
    std::array<std::uint8_t, 8> bytes{};
    if (crypto::randomBytes(bytes)) std::memcpy(&v, bytes.data(), sizeof v);
    return v != 0 ? v : 0x9E3779B97F4A7C15ull;
}

std::uint32_t readMagic(std::span<const std::uint8_t> d) {
    if (d.size() < 4) return 0;
    return static_cast<std::uint32_t>(d[0]) | static_cast<std::uint32_t>(d[1]) << 8 |
           static_cast<std::uint32_t>(d[2]) << 16 | static_cast<std::uint32_t>(d[3]) << 24;
}

} // namespace

std::vector<std::uint8_t> encodeLanQuery(std::uint64_t nonce) {
    ByteWriter w;
    w.u32(kQueryMagic);
    w.u8(kLanVersion);
    w.u64(nonce);
    auto data = std::move(w.data());
    data.resize(kLanQueryBytes, 0); // an answer is never larger than its question
    return data;
}

std::optional<std::uint64_t> decodeLanQuery(std::span<const std::uint8_t> datagram) {
    if (datagram.size() != kLanQueryBytes || readMagic(datagram) != kQueryMagic) return std::nullopt;
    ByteReader r(datagram);
    (void)r.u32();
    if (r.u8() != kLanVersion) return std::nullopt;
    const std::uint64_t nonce = r.u64();
    if (!r.ok()) return std::nullopt;
    return nonce;
}

bool isLanDatagram(std::span<const std::uint8_t> datagram) {
    const std::uint32_t magic = readMagic(datagram);
    return magic == kQueryMagic || magic == kAnswerMagic;
}

std::vector<std::uint8_t> encodeLanAnswer(std::uint64_t nonce, const LanGameInfo& info) {
    ByteWriter w;
    w.u32(kAnswerMagic);
    w.u8(kLanVersion);
    w.u64(nonce);
    w.u64(info.serverId);
    w.string(utf8::truncate(info.serverName, kMaxLanNameLength));
    w.string(utf8::truncate(info.gameTitle, kMaxLanTitleLength));
    w.string(utf8::truncate(info.engineVersion, kMaxEngineVersionLength));
    w.u16(info.protocol);
    w.u16(info.port);
    w.u16(info.players);
    w.u16(info.maxPlayers);
    w.boolean(info.shared);
    w.u32(info.shared ? info.packageBytes : 0);
    if (info.shared) w.bytes(info.packageHash);
    w.string(info.serverKey.size() <= 64 ? std::string_view(info.serverKey) : std::string_view());
    return std::move(w.data());
}

Result<std::pair<std::uint64_t, LanGameInfo>> decodeLanAnswer(std::span<const std::uint8_t> datagram) {
    if (datagram.size() > kMaxLanAnswerBytes || readMagic(datagram) != kAnswerMagic) {
        return makeError(ErrorCode::InvalidData, "Not a LAN answer");
    }
    ByteReader r(datagram);
    (void)r.u32();
    if (r.u8() != kLanVersion) return makeError(ErrorCode::Unsupported, "A LAN answer of another version");
    const std::uint64_t nonce = r.u64();
    LanGameInfo info;
    info.serverId = r.u64();
    info.serverName = r.string(kMaxLanNameLength);
    info.gameTitle = r.string(kMaxLanTitleLength);
    info.engineVersion = r.string(kMaxEngineVersionLength);
    info.protocol = r.u16();
    info.port = r.u16();
    info.players = r.u16();
    info.maxPlayers = r.u16();
    info.shared = r.boolean();
    info.packageBytes = r.u32();
    if (info.shared) {
        const auto hash = r.bytes(info.packageHash.size());
        if (r.ok()) std::copy(hash.begin(), hash.end(), info.packageHash.begin());
    }
    info.serverKey = r.string(64);
    if (!r.ok() || !r.atEnd()) return makeError(ErrorCode::InvalidData, "A malformed LAN answer");
    return std::pair<std::uint64_t, LanGameInfo>{nonce, std::move(info)};
}

bool isLocalAddress(std::uint32_t ip) {
    const auto in = [ip](std::uint32_t network, int bits) {
        const std::uint32_t mask = bits == 0 ? 0u : ~0u << (32 - bits);
        return (ip & mask) == (network & mask);
    };
    return in(0x7F000000u, 8) || in(0x0A000000u, 8) || in(0xAC100000u, 12) || in(0xC0A80000u, 16) ||
           in(0xA9FE0000u, 16) || in(0x64400000u, 10);
}

std::string ipv4Text(std::uint32_t ip) {
    return std::format("{}.{}.{}.{}", ip >> 24, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
}

// --- LanBeacon -----------------------------------------------------------------------------------

LanBeacon::LanBeacon() { m_info.serverId = randomU64(); }

void LanBeacon::set(LanGameInfo info) {
    std::lock_guard lock(m_mutex);
    info.serverId = m_info.serverId;
    if (info.port == 0) info.port = m_info.port;
    m_info = std::move(info);
}

void LanBeacon::setPort(std::uint16_t port) {
    std::lock_guard lock(m_mutex);
    m_info.port = port;
}

void LanBeacon::setPlayers(std::size_t players) {
    std::lock_guard lock(m_mutex);
    m_info.players = static_cast<std::uint16_t>(std::min<std::size_t>(players, 0xFFFF));
}

LanGameInfo LanBeacon::info() const {
    std::lock_guard lock(m_mutex);
    return m_info;
}

std::optional<std::vector<std::uint8_t>> LanBeacon::answer(std::span<const std::uint8_t> datagram, std::uint32_t fromIpv4,
                                                           double now) {
    const auto nonce = decodeLanQuery(datagram);
    if (!nonce || !isLocalAddress(fromIpv4)) return std::nullopt;
    std::lock_guard lock(m_mutex);
    if (now - m_windowStart >= 1.0 || now < m_windowStart) {
        m_windowStart = now;
        m_answered = 0;
    }
    if (m_answered >= kLanAnswersPerSecond) return std::nullopt;
    ++m_answered;
    auto bytes = encodeLanAnswer(*nonce, m_info);
    if (bytes.size() > kMaxLanAnswerBytes) return std::nullopt;
    return bytes;
}

// --- LanGame -------------------------------------------------------------------------------------

std::string LanGame::address() const { return std::format("{}:{}", host, port); }

bool LanGame::compatible() const {
    return info.protocol == kProtocolVersion && info.engineVersion == version::string;
}

// --- Local networks ------------------------------------------------------------------------------

std::vector<LocalNetwork> localNetworks() {
    std::vector<LocalNetwork> out;
#if defined(_WIN32)
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buffer;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                      nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    if (result != NO_ERROR) return out;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); a != nullptr; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next) {
            if (u->Address.lpSockaddr == nullptr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
            const std::uint32_t ip = ntohl(sin->sin_addr.s_addr);
            const int bits = std::clamp<int>(u->OnLinkPrefixLength, 0, 32);
            const std::uint32_t mask = bits == 0 ? 0u : ~0u << (32 - bits);
            out.push_back({ip, mask, ip | ~mask});
        }
    }
#elif !defined(__EMSCRIPTEN__)
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    for (ifaddrs* i = list; i != nullptr; i = i->ifa_next) {
        if (i->ifa_addr == nullptr || i->ifa_addr->sa_family != AF_INET) continue;
        if ((i->ifa_flags & IFF_UP) == 0 || (i->ifa_flags & IFF_LOOPBACK) != 0) continue;
        const std::uint32_t ip = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr);
        std::uint32_t mask = 0xFFFFFF00u;
        if (i->ifa_netmask != nullptr && i->ifa_netmask->sa_family == AF_INET) {
            mask = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr);
        }
        std::uint32_t broadcast = ip | ~mask;
        if ((i->ifa_flags & IFF_BROADCAST) != 0 && i->ifa_broadaddr != nullptr &&
            i->ifa_broadaddr->sa_family == AF_INET) {
            broadcast = ntohl(reinterpret_cast<const sockaddr_in*>(i->ifa_broadaddr)->sin_addr.s_addr);
        }
        out.push_back({ip, mask, broadcast});
    }
    freeifaddrs(list);
#endif
    return out;
}

std::vector<std::uint32_t> sweepAddresses(const LocalNetwork& network) {
    std::vector<std::uint32_t> out;
    if (!isLocalAddress(network.address) || (network.address >> 24) == 127) return out;
    std::uint32_t mask = network.netmask;
    if (mask < 0xFFFFFF00u) mask = 0xFFFFFF00u; // larger networks: the /24 around this device
    if (mask >= 0xFFFFFFFEu) return out;        // a point-to-point link
    const std::uint32_t base = network.address & mask;
    const std::uint32_t last = base | ~mask;
    for (std::uint32_t ip = base + 1; ip < last; ++ip) out.push_back(ip);
    return out;
}

// --- LanSearch -----------------------------------------------------------------------------------

LanSearch::LanSearch(LanSearchOptions options) : m_options(std::move(options)) {}

#if PX_HAVE_ENET

namespace detail {
bool initializeEnet(); // Udp.cpp
}

namespace {

ENetSocket toSocket(std::intptr_t s) { return static_cast<ENetSocket>(s); }

} // namespace

Result<std::unique_ptr<LanSearch>> LanSearch::create(LanSearchOptions options) {
    if (!detail::initializeEnet()) return makeError(ErrorCode::Unsupported, "Could not start networking (ENet)");
    std::unique_ptr<LanSearch> search(new LanSearch(std::move(options)));
    const ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if (s == ENET_SOCKET_NULL) return makeError(ErrorCode::IoError, "Could not open a UDP socket to look for games");
    search->m_socket = static_cast<std::intptr_t>(s);
    enet_socket_set_option(s, ENET_SOCKOPT_NONBLOCK, 1);
    enet_socket_set_option(s, ENET_SOCKOPT_BROADCAST, 1);
    enet_socket_set_option(s, ENET_SOCKOPT_RCVBUF, 256 * 1024);
    ENetAddress any{};
    any.host = ENET_HOST_ANY;
    any.port = 0;
    if (enet_socket_bind(s, &any) != 0) return makeError(ErrorCode::IoError, "Could not open a UDP socket to look for games");
    return search;
}

LanSearch::~LanSearch() {
    if (m_socket != -1) enet_socket_destroy(toSocket(m_socket));
}

void LanSearch::planRound(bool sweep) {
    m_targets.clear();
    m_next = 0;
    std::set<std::pair<std::uint32_t, std::uint16_t>> seen;
    const auto add = [this, &seen](std::uint32_t ip, std::uint16_t port, bool broadcast) {
        if (seen.insert({ip, port}).second) m_targets.push_back({ip, port, broadcast, -1.0});
    };
    const auto ports = [this](std::uint16_t count) {
        std::vector<std::uint16_t> p;
        for (std::uint16_t i = 0; i < count; ++i) {
            if (m_options.firstPort + i <= 65535) p.push_back(static_cast<std::uint16_t>(m_options.firstPort + i));
        }
        return p;
    };
    for (const auto& [host, port] : m_options.extraTargets) {
        ENetAddress a{};
        if (enet_address_set_host_ip(&a, host.c_str()) == 0 || enet_address_set_host(&a, host.c_str()) == 0) {
            add(ENET_NET_TO_HOST_32(a.host), port, false);
        }
    }
    const auto networks = localNetworks();
    m_onEmulator = std::any_of(networks.begin(), networks.end(),
                               [](const LocalNetwork& n) { return (n.address & 0xFFFFFF00u) == 0x0A000200u; });
    if (m_options.broadcast) {
        for (const std::uint16_t port : ports(m_options.broadcastPorts)) {
            add(0xFFFFFFFFu, port, true);
            for (const auto& n : networks) {
                if (isLocalAddress(n.address) && n.broadcast != n.address) add(n.broadcast, port, true);
            }
        }
    }
    if (m_options.loopback) {
        for (const std::uint16_t port : ports(m_options.broadcastPorts)) add(0x7F000001u, port, false);
    }
#if defined(__ANDROID__)
    // An emulated phone reaches the computer it runs on at 10.0.2.2, whatever
    // its own network looks like (creators test there too): asked every round.
    for (const std::uint16_t port : ports(m_options.broadcastPorts)) add(0x0A000202u, port, false);
#endif
    if (m_options.sweep && sweep) {
        const auto sweepPorts = ports(m_options.sweepPorts);
        for (const auto& n : networks) {
            for (const std::uint32_t ip : sweepAddresses(n)) {
                for (const std::uint16_t port : sweepPorts) add(ip, port, false);
            }
        }
    }
}

void LanSearch::start(double now, bool sweep) {
    ++m_round;
    m_nonce = randomU64();
    planRound(sweep);
    // Forget games that missed the last two rounds.
    std::erase_if(m_found, [this](const Found& f) { return f.round < m_round - 2; });
    rebuildList();
    log::debug("Looking for games on the network: {} questions", m_targets.size());
    poll(now);
}

void LanSearch::poll(double now) {
    if (m_socket == -1) return;
    for (int i = 0; i < m_options.questionsPerPoll && m_next < m_targets.size(); ++i, ++m_next) {
        Target& t = m_targets[m_next];
        // Each question says which address it went to (the round's random
        // high half, the target's index below): an answer that comes back
        // through address translation (an emulator's network) still names
        // the address that reaches the server.
        const auto query = encodeLanQuery((m_nonce & 0xFFFFFFFF00000000ull) | static_cast<std::uint32_t>(m_next));
        ENetBuffer buffer;
        buffer.data = const_cast<std::uint8_t*>(query.data());
        buffer.dataLength = query.size();
        ENetAddress to{};
        to.host = ENET_HOST_TO_NET_32(t.ip);
        to.port = t.port;
        // Errors (no route, a refused broadcast) are expected and ignored.
        (void)enet_socket_send(toSocket(m_socket), &to, &buffer, 1);
        t.askedAt = now;
    }
    receive(now);
}

void LanSearch::receive(double now) {
    std::array<std::uint8_t, kMaxLanAnswerBytes + 1> data{};
    bool changed = false;
    for (int i = 0; i < 256; ++i) {
        ENetAddress from{};
        ENetBuffer buffer;
        buffer.data = data.data();
        buffer.dataLength = data.size();
        const int n = enet_socket_receive(toSocket(m_socket), &from, &buffer, 1);
        if (n <= 0) break;
        auto decoded = decodeLanAnswer({data.data(), static_cast<std::size_t>(n)});
        if (!decoded || (decoded->first >> 32) != (m_nonce >> 32)) continue;
        const auto index = static_cast<std::size_t>(decoded->first & 0xFFFFFFFFu);
        if (index >= m_targets.size() || m_targets[index].askedAt < 0.0) continue;
        const Target& asked = m_targets[index];
        LanGame game;
        game.info = std::move(decoded->second);
        // The address asked, unless it was a broadcast: then where the answer came from.
        std::uint32_t ip = asked.broadcast ? ENET_NET_TO_HOST_32(from.host) : asked.ip;
#if defined(__ANDROID__)
        // The emulator's 10.0.2.3 is the computer it runs on, reachable only
        // at 10.0.2.2 (it once made --open lan:0 join an unreachable address).
        if (m_onEmulator && ip == 0x0A000203u) ip = 0x0A000202u;
#endif
        game.host = ipv4Text(ip);
        game.port = asked.broadcast ? (game.info.port != 0 ? game.info.port : from.port) : asked.port;
        game.thisComputer = (ip >> 24) == 127;
        game.pingMs = std::max(0.0, (now - asked.askedAt) * 1000.0);
        // One server reached at two addresses is one game, kept at the address
        // it was found at first, unless this computer's address answers (or,
        // on an emulated phone, 10.0.2.2: its other addresses, such as the
        // emulator's 10.0.2.3, answer through address translation but cannot
        // be joined).
        const auto preferred = [](const LanGame& g) {
#if defined(__ANDROID__)
            if (g.host == "10.0.2.2") return true;
#endif
            return g.thisComputer;
        };
        auto it = std::find_if(m_found.begin(), m_found.end(), [&](const Found& f) {
            return f.game.info.serverId == game.info.serverId && f.game.port == game.port;
        });
        if (it == m_found.end()) {
            m_found.push_back({std::move(game), m_round});
        } else if (it->game.host == game.host || (preferred(game) && !preferred(it->game))) {
            if (it->round == m_round && it->game.host == game.host) game.pingMs = std::min(game.pingMs, it->game.pingMs);
            it->game = std::move(game);
            it->round = m_round;
        } else {
            it->round = m_round;
        }
        changed = true;
    }
    if (changed) rebuildList();
}

#else

Result<std::unique_ptr<LanSearch>> LanSearch::create(LanSearchOptions) {
    return makeError(ErrorCode::Unsupported, "This build cannot look for games on the network");
}
LanSearch::~LanSearch() = default;
void LanSearch::planRound(bool) {}
void LanSearch::start(double, bool) {}
void LanSearch::poll(double) {}
void LanSearch::receive(double) {}

#endif

void LanSearch::rebuildList() {
    m_games.clear();
    for (const auto& f : m_found) m_games.push_back(f.game);
    std::sort(m_games.begin(), m_games.end(), [](const LanGame& a, const LanGame& b) {
        if (a.info.gameTitle != b.info.gameTitle) return a.info.gameTitle < b.info.gameTitle;
        if (a.host != b.host) return a.host < b.host;
        return a.port < b.port;
    });
}

} // namespace px::net
