#include "px/net/GameShare.hpp"

#include "px/core/Log.hpp"
#include "px/net/Secure.hpp"
#include "px/net/WebSocket.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <thread>

namespace px::net {

Result<SharedGame> shareGame(const project::Package& full) {
    auto players = project::playerPackage(full);
    if (!players) return players.error();
    SharedGame shared;
    shared.bytes = project::encodePackage(*players);
    if (shared.bytes.size() > project::kMaxPackageBytes) {
        return makeError(ErrorCode::LimitExceeded, "The game is too large to give to players ({} bytes)", shared.bytes.size());
    }
    shared.hash = crypto::hash256(shared.bytes);
    return shared;
}

// --- GameDownload -------------------------------------------------------------------------------

std::unique_ptr<GameDownload> GameDownload::start(std::unique_ptr<INetEndpoint> endpoint, DownloadOptions options) {
    return std::unique_ptr<GameDownload>(new GameDownload(std::move(endpoint), std::move(options)));
}

GameDownload::GameDownload(std::unique_ptr<INetEndpoint> endpoint, DownloadOptions options)
    : m_options(std::move(options)) {
    m_endpoint = secureClient(std::move(endpoint), {m_options.serverKey, kMaxServerMessageBytes});
    m_options.piecesInFlight = std::clamp(m_options.piecesInFlight, 1, 16);
}

GameDownload::~GameDownload() {
    if (m_endpoint && m_server != kNoPeer) {
        m_endpoint->disconnect(m_server, static_cast<std::uint32_t>(DisconnectReason::Left));
        m_endpoint->flush();
    }
}

void GameDownload::fail(std::string why) {
    if (m_status == Status::Done || m_status == Status::Failed) return;
    m_status = Status::Failed;
    m_error = std::move(why);
    m_bytes.clear();
    if (m_server != kNoPeer) {
        m_endpoint->disconnect(m_server, static_cast<std::uint32_t>(DisconnectReason::Left));
        m_endpoint->flush();
        m_server = kNoPeer;
    }
}

void GameDownload::finish() {
    m_status = Status::Done;
    if (m_server != kNoPeer) {
        m_endpoint->send(m_server, Delivery::Reliable, encodeGoodbye());
        m_endpoint->disconnect(m_server, static_cast<std::uint32_t>(DisconnectReason::Left));
        m_endpoint->flush();
        m_server = kNoPeer;
    }
}

void GameDownload::step(double now) {
    if (m_status == Status::Done || m_status == Status::Failed) return;
    if (m_lastProgress < 0.0) m_lastProgress = now;
    m_events.clear();
    m_endpoint->poll(m_events);
    for (NetEvent& ev : m_events) {
        if (m_status == Status::Done || m_status == Status::Failed) break;
        switch (ev.type) {
            case NetEvent::Type::Connected:
                m_server = ev.peer;
                m_status = Status::Downloading;
                m_lastProgress = now;
                m_endpoint->send(m_server, Delivery::Reliable, encode(PackageRequestMessage{0, 0}));
                break;
            case NetEvent::Type::Disconnected:
                m_server = kNoPeer;
                fail(std::format("Could not get the game: {}", describeDisconnect(ev.reason)));
                break;
            case NetEvent::Type::Received:
                if (ev.peer == m_server) handle(ev.data, now);
                break;
        }
    }
    if (m_status != Status::Done && m_status != Status::Failed && now - m_lastProgress > m_options.stallSeconds) {
        fail(m_status == Status::Connecting ? "Could not reach the server" : "The server stopped sending the game");
    }
    m_endpoint->flush();
}

void GameDownload::handle(const std::vector<std::uint8_t>& data, double now) {
    const auto type = messageType(data);
    if (type == MessageType::Reject) {
        auto reject = decodeReject(data);
        fail(reject ? (reject->text.empty() ? std::string(describeReason(reject->reason)) : reject->text)
                    : std::string("The server refused"));
        return;
    }
    if (type != MessageType::PackageData) return; // nothing else is expected before Hello
    auto piece = decodePackageData(data);
    if (!piece) return fail(piece.error().message);
    if (!m_haveInfo) {
        if (piece->total == 0 || piece->total > m_options.maxBytes) {
            return fail(std::format("The server's game is too large ({} bytes)", piece->total));
        }
        m_haveInfo = true;
        m_total = piece->total;
        m_hash = piece->hash;
        m_lastProgress = now;
        if (m_options.alreadyHave && m_options.alreadyHave(m_hash)) {
            m_alreadyHad = true;
            finish();
            return;
        }
        m_bytes.assign(m_total, 0);
        requestMore();
        return;
    }
    if (piece->total != m_total || piece->hash != m_hash) return fail("The server changed its game while sending it");
    const auto it = m_waiting.find(piece->offset);
    if (it == m_waiting.end() || it->second != piece->bytes.size()) return fail("The server sent a piece that was not asked for");
    m_waiting.erase(it);
    std::memcpy(m_bytes.data() + piece->offset, piece->bytes.data(), piece->bytes.size());
    m_received += static_cast<std::uint32_t>(piece->bytes.size());
    m_lastProgress = now;
    if (m_received >= m_total) {
        if (crypto::hash256(m_bytes) != m_hash) return fail("The game that arrived does not match what the server said");
        finish();
        return;
    }
    requestMore();
}

void GameDownload::requestMore() {
    while (m_server != kNoPeer && static_cast<int>(m_waiting.size()) < m_options.piecesInFlight && m_nextOffset < m_total) {
        const std::uint32_t length = std::min(kPackagePieceBytes, m_total - m_nextOffset);
        m_waiting[m_nextOffset] = length;
        m_endpoint->send(m_server, Delivery::Reliable, encode(PackageRequestMessage{m_nextOffset, length}));
        m_nextOffset += length;
    }
}

Result<DownloadedGame> downloadGame(const std::string& address, DownloadOptions options,
                                    const std::function<bool(std::uint32_t, std::uint32_t)>& progress) {
    auto endpoint = connectToServer(address, kDefaultPort);
    if (!endpoint) return endpoint.error();
    auto download = GameDownload::start(std::move(endpoint.value()), std::move(options));
    const auto started = std::chrono::steady_clock::now();
    std::uint32_t reported = 0;
    bool told = false;
    while (true) {
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        download->step(now);
        if (download->status() == GameDownload::Status::Failed) return makeError(ErrorCode::IoError, "{}", download->error());
        if (download->status() == GameDownload::Status::Done) break;
        if (progress && download->total() > 0 && (!told || download->received() != reported)) {
            told = true;
            reported = download->received();
            if (!progress(download->received(), download->total())) {
                return makeError(ErrorCode::InvalidArgument, "Stopped getting the game");
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (progress && download->total() > 0) (void)progress(download->total(), download->total());
    DownloadedGame game;
    game.hash = download->hash();
    game.alreadyHad = download->alreadyHad();
    game.bytes = download->takeBytes();
    return game;
}

} // namespace px::net
