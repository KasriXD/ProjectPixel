#include "px/net/GameServer.hpp"
#include "px/net/Secure.hpp"

#include "px/core/Log.hpp"
#include "px/core/Version.hpp"
#include "px/net/ConnectToken.hpp"

#include <algorithm>
#include <format>
#include <unordered_map>

namespace px::net {

namespace {

constexpr std::size_t kSnapshotHistory = 64; // about two seconds at 30 snapshots per second
constexpr std::size_t kMaxQueuedInputs = 128;
constexpr std::uint32_t kMaxInputLead = 512; // inputs further ahead than this are ignored
constexpr std::size_t kCatchUpSlack = 4;     // queued frames beyond the buffer before frames are merged

} // namespace

GameServer::GameServer(const runtime::LoadedGame& game, std::unique_ptr<INetEndpoint> endpoint,
                       const ServerOptions& options)
    : m_game(game), m_endpoint(std::move(endpoint)), m_options(options) {}

GameServer::~GameServer() { shutdown(); }

Result<std::unique_ptr<GameServer>> GameServer::create(const runtime::LoadedGame& game,
                                                       std::unique_ptr<INetEndpoint> endpoint,
                                                       const ServerOptions& options) {
    if (!endpoint) return makeError(ErrorCode::InvalidArgument, "The server needs a network endpoint");
    // Every game message is encrypted (Secure.hpp).
    SecureServerOptions secure;
    secure.identity = options.identity;
    secure.maxMessageBytes = kMaxClientMessageBytes;
    endpoint = secureServer(std::move(endpoint), std::move(secure));
    std::unique_ptr<GameServer> server(new GameServer(game, std::move(endpoint), options));
    if (server->m_options.identity) crypto::wipe(server->m_options.identity->secret); // the secure layer keeps it
    server->m_options.maxPlayers = std::clamp<std::size_t>(options.maxPlayers, 1, runtime::kMaxPlayers);
    server->m_options.snapshotInterval = std::clamp(options.snapshotInterval, 1, 60);
    server->m_tickRate = std::max(1, game.manifest.settings.tickRate);
    const runtime::ActionSet actions(game.manifest.input);
    server->m_actionMask = actions.size() >= 32 ? 0xFFFFFFFFu : (1u << actions.size()) - 1u;

    // The state every client starts from: the start scene without Shared's and
    // Server Vault's contents and without the Player templates.
    scene::Scene prepared = game.startScene;
    (void)runtime::takeStorage(prepared);
    (void)runtime::extractPlayerTemplates(prepared);
    server->m_ids.assignInitial(prepared);
    server->m_initial = captureWorld(prepared, server->m_ids, 0);
    server->m_contentHash = net::contentHash(game.manifest, server->m_initial);
    if (server->m_options.platformKey) {
        // Players get platform games from the platform, and find them there.
        server->m_options.sharedGame.reset();
        server->m_options.lanBeacon.reset();
    }
    if (options.identity) server->m_identityText = encodeServerKey(options.identity->publicKey);
    if (auto started = server->startSession(); !started) return started.error();
    server->describeToLan();
    return server;
}

Status GameServer::startSession() {
    runtime::SessionOptions options;
    options.multiplayer = true;
    options.seed = m_options.seed;
    options.prefabs = m_game.prefabs;
    options.animations = m_game.animations;
    options.tilesets = m_game.tilesets;
    // One store for every round, so scores survive level restarts.
    if (!m_options.leaderboards) m_options.leaderboards = std::make_shared<runtime::MemoryLeaderboardStore>();
    options.leaderboards = m_options.leaderboards;
    if (!m_options.store) m_options.store = std::make_shared<runtime::MemoryStore>();
    options.store = m_options.store;
    options.blockedWords = m_options.blockedWords;
    auto session = runtime::GameSession::create(m_game.manifest, m_game.startScene, m_game.scripts, options);
    if (!session) return session.error();
    m_session = std::move(session.value());
    m_history.clear();
    m_restartCountdown = -1;
    return {};
}

void GameServer::shutdown() {
    if (!m_endpoint) return;
    // Everyone's progress is saved before the server goes away.
    if (m_options.playerStore) {
        for (const auto& [peer, client] : m_clients) {
            if (client.userId.empty()) continue;
            if (client.joined) {
                if (const auto* slot = m_session->findPlayer(client.player)) {
                    m_options.playerStore->save(client.userId, slot->data, true);
                }
            } else if (client.loading) {
                m_options.playerStore->release(client.userId);
            }
        }
        for (const Held& h : m_held) {
            if (h.userId.empty()) continue;
            if (const auto* slot = m_session->findPlayer(h.player)) m_options.playerStore->save(h.userId, slot->data, true);
        }
        m_options.playerStore->flush(10.0);
    }
    for (auto& [peer, client] : m_clients) {
        const auto reject = encode(RejectMessage{DisconnectReason::ShuttingDown, "The server is shutting down"});
        (void)m_endpoint->send(peer, Delivery::Reliable, reject);
        m_endpoint->disconnect(peer, static_cast<std::uint32_t>(DisconnectReason::ShuttingDown));
    }
    m_clients.clear();
    m_endpoint->flush();
}

std::size_t GameServer::playerCount() const {
    // Players whose saved data is loading already hold a seat, and so do kept places.
    return m_held.size() +
           static_cast<std::size_t>(std::count_if(m_clients.begin(), m_clients.end(),
                                                  [](const auto& c) { return c.second.joined || c.second.loading; }));
}

std::vector<ServerClientInfo> GameServer::clients() const {
    std::vector<ServerClientInfo> out;
    for (const auto& [peer, c] : m_clients) {
        if (!c.joined && !c.loading) continue;
        ServerClientInfo info;
        info.peer = peer;
        info.player = c.player;
        info.name = c.name;
        info.userId = c.userId;
        info.address = m_endpoint->describe(peer);
        info.stats = m_endpoint->stats(peer);
        info.queuedInputs = c.inputs.size();
        info.inputBuffer = c.bufferTarget;
        info.inputStalls = c.stalls;
        info.away = c.away;
        out.push_back(std::move(info));
    }
    for (const Held& h : m_held) {
        ServerClientInfo info;
        info.player = h.player;
        info.name = h.name;
        info.userId = h.userId;
        info.away = true;
        out.push_back(std::move(info));
    }
    return out;
}

void GameServer::describeToLan() {
    if (!m_options.lanBeacon) return;
    LanGameInfo info;
    info.serverName = m_options.name;
    info.gameTitle = m_game.manifest.name;
    info.engineVersion = version::string;
    info.protocol = kProtocolVersion;
    info.players = static_cast<std::uint16_t>(playerCount());
    info.maxPlayers = static_cast<std::uint16_t>(m_options.maxPlayers);
    if (m_options.sharedGame) {
        info.shared = true;
        info.packageBytes = static_cast<std::uint32_t>(m_options.sharedGame->bytes.size());
        info.packageHash = m_options.sharedGame->hash;
    }
    info.serverKey = m_identityText;
    m_options.lanBeacon->set(std::move(info));
}

void GameServer::tick() {
    receive();
    if (m_options.lanBeacon && m_ticksRun % static_cast<std::uint64_t>(m_tickRate) == 0) {
        m_options.lanBeacon->setPlayers(playerCount());
    }
    pollLoads();

    // Connections that never introduce themselves are closed.
    const auto helloTicks = static_cast<std::uint64_t>(std::max(0.0, m_options.helloTimeoutSeconds) * m_tickRate);
    // (Getting the game counts as introducing oneself, for up to kMaxSharingSeconds.)
    const auto sharingTicks = static_cast<std::uint64_t>(kMaxSharingSeconds * m_tickRate);
    std::vector<PeerId> silent;
    for (const auto& [peer, c] : m_clients) {
        if (!c.joined && m_ticksRun - c.connectedAtTick > helloTicks) silent.push_back(peer);
        else if (c.downloading && m_ticksRun - c.downloadStartTick > sharingTicks) silent.push_back(peer);
    }
    for (const PeerId peer : silent) reject(m_clients.at(peer), DisconnectReason::Timeout, "No hello received");
    expireHeld();

    applyInputs();
    m_session->tick();
    ++m_ticksRun;
    for (const auto& event : m_session->events()) {
        if (event.type == runtime::GameEvent::Type::LevelCompleted) {
            log::info("Level complete after {:.1f} s: {}", m_session->elapsedSeconds(), event.text);
        }
    }

    if (m_session->state().levelComplete && m_options.restartDelaySeconds >= 0.0) {
        if (m_restartCountdown < 0) {
            m_restartCountdown = std::max(1, static_cast<int>(m_options.restartDelaySeconds * m_tickRate));
        } else if (--m_restartCountdown == 0) {
            restartLevel();
        }
    }

    sendSounds();
    sendStore();
    sendVibrations();
    sendScriptMessages();
    sendChat();
    saveChangedData(false);
    if (m_session->tickCount() % static_cast<std::uint64_t>(m_options.snapshotInterval) == 0) sendSnapshots();
    m_endpoint->flush();
}

void GameServer::pollLoads() {
    if (!m_options.playerStore) return;
    const auto timeoutTicks = static_cast<std::uint64_t>(std::max(1.0, m_options.loadTimeoutSeconds) * m_tickRate);
    std::vector<PeerId> peers;
    for (const auto& [peer, c] : m_clients) {
        if (c.loading) peers.push_back(peer);
    }
    for (const PeerId peer : peers) {
        Client& c = m_clients.at(peer);
        const bool storeReady = !m_options.store || m_options.store->ready(c.userId);
        auto loaded = storeReady ? m_options.playerStore->takeLoaded(c.userId) : std::nullopt;
        if (!loaded) {
            if (m_ticksRun - c.loadStarted > timeoutTicks) {
                m_options.playerStore->release(c.userId);
                c.loading = false;
                reject(c, DisconnectReason::DataUnavailable, "Your saved data could not be loaded in time; try again");
            }
            continue;
        }
        c.loading = false;
        if (!*loaded) {
            log::warn("Could not load the saved data of {}: {}", c.name, loaded->error().message);
            m_options.playerStore->release(c.userId);
            reject(c, DisconnectReason::DataUnavailable,
                   "Your saved data could not be loaded, so you cannot play now (nothing was lost); try again later");
            continue;
        }
        completeJoin(c, std::move(loaded->value()), m_options.playerStore->takeGroups(c.userId));
    }
}

void GameServer::saveChangedData(bool now) {
    if (!m_options.playerStore) return;
    for (const runtime::PlayerId id : m_session->takeChangedPlayerData()) {
        for (const auto& [peer, c] : m_clients) {
            if (c.joined && c.player == id && !c.userId.empty()) m_unsaved.insert(c.userId);
        }
    }
    const auto interval = static_cast<std::uint64_t>(std::max(1.0, m_options.saveIntervalSeconds) * m_tickRate);
    if (m_unsaved.empty() || (!now && m_ticksRun - m_lastSaveTick < interval)) return;
    m_lastSaveTick = m_ticksRun;
    for (const auto& [peer, c] : m_clients) {
        if (!c.joined || !m_unsaved.contains(c.userId)) continue;
        if (const auto* slot = m_session->findPlayer(c.player)) m_options.playerStore->save(c.userId, slot->data, false);
    }
    m_unsaved.clear();
}

void GameServer::receive() {
    m_events.clear();
    m_endpoint->poll(m_events);
    for (NetEvent& ev : m_events) {
        switch (ev.type) {
            case NetEvent::Type::Connected: {
                Client c;
                c.peer = ev.peer;
                c.connectedAtTick = m_ticksRun;
                m_clients[ev.peer] = std::move(c);
                log::debug("Connection from {}", m_endpoint->describe(ev.peer));
                break;
            }
            case NetEvent::Type::Disconnected:
                // Lost (timed out, or gone without a word): their place is kept.
                dropClient(ev.peer, describeDisconnect(ev.reason).c_str(),
                           ev.reason == kReasonLost || ev.reason == static_cast<std::uint32_t>(DisconnectReason::Timeout));
                break;
            case NetEvent::Type::Received: {
                const auto it = m_clients.find(ev.peer);
                if (it == m_clients.end()) break;
                if (ev.data.size() > kMaxClientMessageBytes) {
                    reject(it->second, DisconnectReason::BadMessage, "Message too large");
                    break;
                }
                handleMessage(it->second, ev.data);
                break;
            }
        }
    }
}

void GameServer::handleMessage(Client& client, const std::vector<std::uint8_t>& data) {
    const auto type = messageType(data);
    if (type == MessageType::Hello && !client.joined) {
        handleHello(client, data);
    } else if (type == MessageType::Input && client.joined) {
        handleInput(client, data);
    } else if (type == MessageType::StoreAnswer && client.joined) {
        handleStoreAnswer(client, data);
    } else if (type == MessageType::ToServer && client.joined) {
        handleToServer(client, data);
    } else if (type == MessageType::ChatSay && client.joined) {
        handleChatSay(client, data);
    } else if (type == MessageType::ChatReport && client.joined) {
        handleChatReport(client, data);
    } else if (type == MessageType::Away && client.joined) {
        handleAway(client, data);
    } else if (type == MessageType::PackageRequest && !client.joined && !client.loading) {
        handlePackageRequest(client, data);
    } else if (type == MessageType::Goodbye) {
        const PeerId peer = client.peer;
        m_endpoint->disconnect(peer, static_cast<std::uint32_t>(DisconnectReason::Left));
        dropClient(peer, "quit");
    } else {
        reject(client, DisconnectReason::BadMessage, "Unexpected message");
    }
}

void GameServer::handlePackageRequest(Client& client, const std::vector<std::uint8_t>& data) {
    if (!m_options.sharedGame) {
        reject(client, DisconnectReason::NotShared, "This server does not give its game to players who do not have it");
        return;
    }
    auto request = decodePackageRequest(data);
    if (!request) {
        reject(client, DisconnectReason::BadMessage, request.error().message);
        return;
    }
    const auto& bytes = m_options.sharedGame->bytes;
    if (request->offset > bytes.size()) {
        reject(client, DisconnectReason::BadMessage, "Asked for a piece past the end of the game");
        return;
    }
    if (!client.downloading) {
        const auto sharing = std::count_if(m_clients.begin(), m_clients.end(), [](const auto& c) { return c.second.downloading; });
        if (static_cast<std::size_t>(sharing) >= kMaxSharingAtOnce) {
            reject(client, DisconnectReason::NotShared, "The server is giving the game to other players; try again in a minute");
            return;
        }
        client.downloading = true;
        client.downloadStartTick = m_ticksRun;
    }
    if (request->offset == 0 && request->length > 0) {
        log::info("Giving the game to {} ({} KiB)", m_endpoint->describe(client.peer), (bytes.size() + 1023) / 1024);
    }
    client.connectedAtTick = m_ticksRun; // the Hello may come once the game is there
    PackageDataMessage piece;
    piece.total = static_cast<std::uint32_t>(bytes.size());
    piece.hash = m_options.sharedGame->hash;
    piece.offset = request->offset;
    const std::size_t length = std::min<std::size_t>(request->length, bytes.size() - request->offset);
    piece.bytes.assign(bytes.begin() + request->offset, bytes.begin() + static_cast<std::ptrdiff_t>(request->offset + length));
    (void)m_endpoint->send(client.peer, Delivery::Reliable, encode(piece));
}

void GameServer::handleHello(Client& client, const std::vector<std::uint8_t>& data) {
    client.downloading = false;
    auto hello = decodeHello(data);
    if (!hello) {
        reject(client, DisconnectReason::BadMessage, hello.error().message);
        return;
    }
    if (hello->protocol != kProtocolVersion || hello->engineVersion != version::string) {
        reject(client, DisconnectReason::VersionMismatch,
               std::format("The server runs engine {} (protocol {}); you have {} (protocol {})", version::string,
                           kProtocolVersion, hello->engineVersion, hello->protocol));
        return;
    }
    if (hello->contentHash != m_contentHash) {
        reject(client, DisconnectReason::ContentMismatch,
               std::format("The server runs a different version of '{}'", m_game.manifest.name));
        return;
    }
    // Coming back after a lost connection: to the kept place, or the place of
    // a connection that has not timed out yet (a phone that changed networks).
    if (!m_options.platformKey && !hello->resumeKey.empty()) {
        for (auto it = m_held.begin(); it != m_held.end(); ++it) {
            if (it->resumeKey != hello->resumeKey) continue;
            Held held = std::move(*it);
            m_held.erase(it);
            resume(client, std::move(held), false);
            return;
        }
        for (auto& [peer, other] : m_clients) {
            if (peer == client.peer || !other.joined || other.resumeKey != hello->resumeKey) continue;
            Held held{other.player, other.name, other.userId, other.avatar, other.resumeKey, other.blocked, m_ticksRun};
            m_endpoint->disconnect(peer, static_cast<std::uint32_t>(DisconnectReason::Left));
            m_clients.erase(peer);
            resume(client, std::move(held), true);
            return;
        }
        // Too late: their place is gone; they join as someone new.
    }
    // (Platform servers check after the token: their kept places are found by account.)
    if (!m_options.platformKey && playerCount() >= m_options.maxPlayers) {
        reject(client, DisconnectReason::ServerFull, std::format("The server is full ({} players)", m_options.maxPlayers));
        return;
    }
    if (m_options.platformKey) {
        // Only players the platform sent here, as who the platform says they are.
        auto token = verifyConnectToken(hello->token, *m_options.platformKey, unixTimeNow());
        if (!token) {
            reject(client, DisconnectReason::NotAuthorized, token.error().message);
            return;
        }
        if (token->session != m_options.sessionId) {
            reject(client, DisconnectReason::NotAuthorized, "The join ticket is for another game server");
            return;
        }
        const std::int64_t now = unixTimeNow();
        std::erase_if(m_usedNonces, [now](const auto& n) { return n.second < now; });
        if (!m_usedNonces.emplace(token->nonce, token->expires).second) {
            reject(client, DisconnectReason::NotAuthorized, "This join ticket was already used; join again");
            return;
        }
        // Their kept place, or the place of their old connection (not timed out yet).
        for (auto it = m_held.begin(); it != m_held.end(); ++it) {
            if (it->userId != token->userId) continue;
            Held held = std::move(*it);
            m_held.erase(it);
            held.blocked = token->blocked;
            resume(client, std::move(held), false);
            return;
        }
        for (auto& [peer, other] : m_clients) {
            if (peer == client.peer || !other.joined || other.userId != token->userId) continue;
            Held held{other.player, other.name, other.userId, other.avatar, other.resumeKey, token->blocked, m_ticksRun};
            m_endpoint->disconnect(peer, static_cast<std::uint32_t>(DisconnectReason::Left));
            m_clients.erase(peer);
            resume(client, std::move(held), true);
            return;
        }
        if (playerCount() >= m_options.maxPlayers) {
            reject(client, DisconnectReason::ServerFull, std::format("The server is full ({} players)", m_options.maxPlayers));
            return;
        }
        const bool present = std::any_of(m_clients.begin(), m_clients.end(), [&](const auto& c) {
            return c.second.peer != client.peer && c.second.loading && c.second.userId == token->userId;
        });
        if (present) {
            reject(client, DisconnectReason::NotAuthorized, "You are already joining this server");
            return;
        }
        client.userId = token->userId;
        client.name = token->username;
        client.avatar = token->avatar;
        client.blocked = token->blocked;
    } else {
        client.name = sanitizePlayerName(hello->playerName);
        client.avatar = hello->avatar;
    }
    if (m_options.playerStore && !client.userId.empty()) {
        client.loading = true;
        client.loadStarted = m_ticksRun;
        m_options.playerStore->beginLoad(client.userId);
        if (m_options.store) m_options.store->prepare(client.userId); // their passes, meanwhile
        log::info("{} is joining; loading their saved data", client.name);
        return;
    }
    completeJoin(client, {});
}

void GameServer::completeJoin(Client& client, runtime::PlayerData data,
                              std::optional<std::vector<scripting::PlayerGroup>> groups) {
    const runtime::PlayerId id = allocatePlayerId();
    std::string name = client.name;
    if (name.empty()) name = std::format("Player {}", id);
    name = uniqueName(std::move(name));
    auto character = m_session->addPlayer(id, name, std::move(data), client.userId, client.avatar);
    if (!character) {
        if (m_options.playerStore && !client.userId.empty()) m_options.playerStore->release(client.userId);
        reject(client, DisconnectReason::ServerFull, character.error().message);
        return;
    }
    if (groups) m_session->setPlayerGroups(id, std::move(*groups));
    client.joined = true;
    client.player = id;
    client.name = name;
    if (auto key = crypto::randomToken(18)) client.resumeKey = *key;
    WelcomeMessage welcome;
    welcome.player = id;
    welcome.tickRate = static_cast<std::uint16_t>(m_tickRate);
    welcome.snapshotInterval = static_cast<std::uint16_t>(m_options.snapshotInterval);
    welcome.serverName = m_options.name;
    welcome.resumeKey = client.resumeKey;
    (void)m_endpoint->send(client.peer, Delivery::Reliable, encode(welcome));
    log::info("{} joined as player {} from {} ({} playing)", name, id, m_endpoint->describe(client.peer),
              playerCount());
}

void GameServer::resume(Client& client, Held held, bool replaced) {
    const double gone = static_cast<double>(m_ticksRun - held.sinceTick) / m_tickRate;
    client.joined = true;
    client.player = held.player;
    client.name = held.name;
    client.userId = held.userId;
    client.avatar = held.avatar;
    client.blocked = std::move(held.blocked);
    client.resumeKey = held.resumeKey;
    if (client.resumeKey.empty()) {
        if (auto key = crypto::randomToken(18)) client.resumeKey = *key;
    }
    client.away = false;
    m_session->setPlayerAway(client.player, false);
    WelcomeMessage welcome;
    welcome.player = client.player;
    welcome.tickRate = static_cast<std::uint16_t>(m_tickRate);
    welcome.snapshotInterval = static_cast<std::uint16_t>(m_options.snapshotInterval);
    welcome.serverName = m_options.name;
    welcome.resumeKey = client.resumeKey;
    welcome.resumed = true;
    (void)m_endpoint->send(client.peer, Delivery::Reliable, encode(welcome));
    if (replaced) {
        log::info("{} came back from {} (a new connection replaced the old one)", client.name,
                  m_endpoint->describe(client.peer));
    } else {
        log::info("{} came back after {:.0f} s from {} ({} playing)", client.name, gone, m_endpoint->describe(client.peer),
                  playerCount());
    }
}

void GameServer::expireHeld() {
    const auto holdTicks = static_cast<std::uint64_t>(std::max(0.0, m_options.holdSeconds) * m_tickRate);
    for (auto it = m_held.begin(); it != m_held.end();) {
        if (m_ticksRun - it->sinceTick <= holdTicks) {
            ++it;
            continue;
        }
        if (m_options.playerStore && !it->userId.empty()) {
            if (const auto* slot = m_session->findPlayer(it->player)) m_options.playerStore->save(it->userId, slot->data, true);
            m_unsaved.erase(it->userId);
        }
        m_session->removePlayer(it->player);
        const std::string name = it->name;
        it = m_held.erase(it);
        log::info("{} did not come back; {} playing", name, playerCount());
    }
}

void GameServer::handleAway(Client& client, const std::vector<std::uint8_t>& data) {
    auto away = decodeAway(data);
    if (!away) {
        reject(client, DisconnectReason::BadMessage, away.error().message);
        return;
    }
    if (client.away == away->away) return;
    client.away = away->away;
    m_session->setPlayerAway(client.player, client.away);
    log::info("{} is {}", client.name, client.away ? "away (their app is in the background)" : "back");
}

void GameServer::handleInput(Client& client, const std::vector<std::uint8_t>& data) {
    auto input = decodeInput(data);
    if (!input) {
        reject(client, DisconnectReason::BadMessage, input.error().message);
        return;
    }
    if (input->ackEpoch == m_epoch && input->ackTick <= m_session->tickCount() &&
        (client.ackEpoch != m_epoch || input->ackTick > client.ackTick)) {
        client.ackEpoch = m_epoch;
        client.ackTick = input->ackTick;
    }
    const std::size_t n = input->frames.size();
    const std::uint32_t first = input->lastSequence - static_cast<std::uint32_t>(n) + 1;
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t sequence = first + static_cast<std::uint32_t>(i);
        if (sequence <= client.lastSequence || sequence > client.lastSequence + kMaxInputLead) continue;
        runtime::InputFrame frame = input->frames[i];
        frame.held &= m_actionMask;
        frame.pressed &= m_actionMask;
        client.inputs.emplace(sequence, frame);
    }
    while (client.inputs.size() > kMaxQueuedInputs) client.inputs.erase(client.inputs.begin());
}

void GameServer::applyInputs() {
    const std::size_t base = std::max<std::size_t>(1, m_options.inputBufferFrames);
    const std::size_t most = std::max(base, m_options.maxInputBufferFrames);
    const auto calm = static_cast<std::uint64_t>(5 * m_tickRate); // ticks without a stall before shrinking
    for (auto& [peer, c] : m_clients) {
        if (!c.joined) continue;
        if (c.bufferTarget == 0) c.bufferTarget = base;
        // A link that has been steady for a while gets a shorter buffer (less delay).
        if (c.bufferTarget > base && m_ticksRun - c.lastStallTick > calm) {
            --c.bufferTarget;
            c.lastStallTick = m_ticksRun;
        }
        const std::size_t buffer = c.bufferTarget;
        runtime::InputFrame frame{c.lastFrame.held, 0};
        if (!c.inputStarted && c.inputs.size() >= buffer) c.inputStarted = true;
        if (c.inputStarted) {
            if (c.inputs.empty()) {
                // The input for this tick is late: keep holding what was held,
                // and build a bigger buffer before going on.
                ++c.stalls;
                c.inputStarted = false;
                c.bufferTarget = std::min(most, c.bufferTarget + 1);
                c.lastStallTick = m_ticksRun;
            } else {
                auto it = c.inputs.begin();
                frame = it->second;
                c.lastSequence = it->first;
                c.inputs.erase(it);
                // Running behind (a burst arrived, or the client's clock is
                // faster): merge frames to catch up. Presses are kept.
                while (c.inputs.size() > buffer + kCatchUpSlack) {
                    auto next = c.inputs.begin();
                    frame.held = next->second.held;
                    frame.pressed |= next->second.pressed;
                    c.lastSequence = next->first;
                    c.inputs.erase(next);
                }
            }
        }
        if (c.away) frame = {};
        c.lastFrame = frame;
        m_session->setPlayerInput(c.player, frame);
    }
}

void GameServer::restartLevel() {
    struct Joined {
        runtime::PlayerId id;
        std::string name;
        runtime::PlayerData data; // saved data carries over to the new round
        std::string account;
        std::string avatar;
    };
    saveChangedData(true);
    std::vector<Joined> players;
    for (const auto& p : m_session->players()) players.push_back({p.id, p.name, p.data, p.account, p.avatar});
    if (auto started = startSession(); !started) {
        log::error("Could not restart the level: {}", started.error().message);
        return;
    }
    ++m_epoch;
    for (const Joined& p : players) {
        if (auto added = m_session->addPlayer(p.id, p.name, p.data, p.account, p.avatar); !added) {
            log::error("{}", added.error().message);
        }
    }
    // Who is away stays away.
    for (const Held& h : m_held) m_session->setPlayerAway(h.player, true);
    for (const auto& [peer, c] : m_clients) {
        if (c.joined && c.away) m_session->setPlayerAway(c.player, true);
    }
    log::info("Level restarted ({} playing)", players.size());
}

// Each player gets the sounds of this tick that are for everyone or for them.
void GameServer::handleStoreAnswer(Client& client, const std::vector<std::uint8_t>& data) {
    auto answer = decodeStoreAnswer(data);
    if (!answer) {
        reject(client, DisconnectReason::BadMessage, answer.error().message);
        return;
    }
    // Only their own open questions count; anything else is ignored.
    if (!m_session->answerPurchase(client.player, answer->prompt, answer->yes)) return;
    log::info("{} answered {} to a purchase", client.name, answer->yes ? "yes" : "no");
}

// A message from a player's client scripts (docs/client-scripts.md). Their
// program keeps to the limits; a changed one that sends more is not heard.
void GameServer::handleToServer(Client& client, const std::vector<std::uint8_t>& data) {
    auto message = decodeScriptMessage(data, MessageType::ToServer);
    if (!message) {
        reject(client, DisconnectReason::BadMessage, message.error().message);
        return;
    }
    const auto window = static_cast<std::uint64_t>(std::max(1, m_tickRate));
    if (m_ticksRun - client.messageWindowTick >= window) {
        client.messageWindowTick = m_ticksRun;
        client.messagesInWindow = 0;
    }
    if (++client.messagesInWindow > scripting::kClientMessagesPerSecond) {
        if (client.messagesInWindow == scripting::kClientMessagesPerSecond + 1) {
            log::warn("Player '{}' sent more than {} script messages in a second; the rest are dropped", client.name,
                      scripting::kClientMessagesPerSecond);
        }
        return;
    }
    m_session->receiveFromPlayer(client.player, std::move(message.value()));
}

// --- Chat (docs/chat.md) --------------------------------------------------------------------------

void GameServer::chatNotice(const Client& client, std::string text) {
    ChatLineMessage line;
    line.kind = static_cast<std::uint8_t>(runtime::ChatKind::Notice);
    line.text = std::move(text);
    line.color = Color{170, 170, 190, 255};
    (void)m_endpoint->send(client.peer, Delivery::Reliable, encode(line));
}

void GameServer::handleChatSay(Client& client, const std::vector<std::uint8_t>& data) {
    auto said = decodeChatSay(data);
    if (!said) {
        reject(client, DisconnectReason::BadMessage, said.error().message);
        return;
    }
    // The session checks the game's settings and the limits, and cleans the text.
    if (const Status ok = m_session->say(client.player, said->text); !ok) chatNotice(client, ok.error().message);
}

void GameServer::handleChatReport(Client& client, const std::vector<std::uint8_t>& data) {
    auto report = decodeChatReport(data);
    if (!report) {
        reject(client, DisconnectReason::BadMessage, report.error().message);
        return;
    }
    const auto window = static_cast<std::uint64_t>(std::max(1, m_tickRate) * 60);
    if (m_ticksRun - client.reportWindowTick >= window) {
        client.reportWindowTick = m_ticksRun;
        client.reportsInWindow = 0;
    }
    if (++client.reportsInWindow > 3) {
        chatNotice(client, "You sent several reports just now; wait a minute");
        return;
    }
    const Client* reported = nullptr;
    for (const auto& [peer, c] : m_clients) {
        if (c.joined && c.player == report->player && &c != &client) reported = &c;
    }
    if (reported == nullptr) {
        chatNotice(client, "That player has left; report them on the website");
        return;
    }
    runtime::ChatReport r;
    r.reporterAccount = client.userId;
    r.reporterName = client.name;
    r.reportedAccount = reported->userId;
    r.reportedName = reported->name;
    r.reason = report->reason.empty() ? "(no reason given)" : report->reason;
    r.said = m_session->recentChat(reported->player);
    if (m_options.chatReports && !client.userId.empty() && !reported->userId.empty()) {
        m_options.chatReports->report(std::move(r));
        chatNotice(client, std::format("Thank you. Your report about {} went to the moderators.", reported->name));
    } else {
        std::string lines;
        for (const auto& l : r.said) lines += std::format("\n  {}: {}", r.reportedName, l);
        log::warn("Chat report: {} reported {}: {}. What they said lately:{}", r.reporterName, r.reportedName,
                  r.reason, lines.empty() ? std::string(" nothing") : lines);
        chatNotice(client, std::format("Thank you. Your report about {} is in this server's log.", reported->name));
    }
}

// Chat lines go to everyone (or one player), except between players where one blocked the other.
void GameServer::sendChat() {
    const auto blocks = [](const Client& a, const Client& b) {
        const auto has = [](const std::vector<std::string>& list, const std::string& id) {
            return !id.empty() && std::find(list.begin(), list.end(), id) != list.end();
        };
        return has(a.blocked, b.userId) || has(b.blocked, a.userId);
    };
    for (runtime::ChatDelivery& d : m_session->takeChat()) {
        const Client* speaker = nullptr;
        if (d.line.kind == runtime::ChatKind::Player) {
            for (const auto& [peer, c] : m_clients) {
                if (c.joined && c.player == d.line.from) speaker = &c;
            }
        }
        ChatLineMessage line;
        line.kind = static_cast<std::uint8_t>(d.line.kind);
        line.from = d.line.from;
        line.name = d.line.name;
        line.text = d.line.text;
        line.color = d.line.color;
        const auto bytes = encode(line);
        // What was said (already cleaned) is in the log only with --verbose.
        if (d.line.kind == runtime::ChatKind::Player) log::debug("Chat: {}: {}", d.line.name, d.line.text);
        for (const auto& [peer, c] : m_clients) {
            if (!c.joined || (d.to != runtime::kNoPlayer && c.player != d.to)) continue;
            if (speaker != nullptr && speaker != &c && blocks(*speaker, c)) continue;
            (void)m_endpoint->send(peer, Delivery::Reliable, bytes);
        }
    }
}

// Messages the server's scripts sent go to the player concerned, or to everyone.
void GameServer::sendScriptMessages() {
    for (const runtime::PlayerMessage& m : m_session->takeMessagesToPlayers()) {
        const auto bytes = encodeScriptMessage(MessageType::ToPlayer, m.message);
        for (const auto& [peer, c] : m_clients) {
            if (c.joined && (m.to == runtime::kNoPlayer || c.player == m.to)) {
                (void)m_endpoint->send(peer, Delivery::Reliable, bytes);
            }
        }
    }
}

// Vibrations go to the player concerned or to everyone; several for the same
// player in one tick become one (the strongest, the longest).
void GameServer::sendVibrations() {
    const auto vibrations = m_session->takeVibrations();
    if (vibrations.empty()) return;
    for (const auto& [peer, c] : m_clients) {
        if (!c.joined) continue;
        std::optional<VibrateMessage> m;
        for (const runtime::Vibration& v : vibrations) {
            if (v.to != runtime::kNoPlayer && v.to != c.player) continue;
            if (!m) m = VibrateMessage{v.strength, v.seconds};
            m->strength = std::max(m->strength, v.strength);
            m->seconds = std::max(m->seconds, v.seconds);
        }
        if (m && m->strength > 0.0f) (void)m_endpoint->send(peer, Delivery::Reliable, encode(*m));
    }
}

// Questions scripts asked and how purchases ended go to the player concerned.
void GameServer::sendStore() {
    const auto send = [this](runtime::PlayerId player, const std::vector<std::uint8_t>& bytes) {
        for (const auto& [peer, c] : m_clients) {
            if (c.joined && c.player == player) (void)m_endpoint->send(peer, Delivery::Reliable, bytes);
        }
    };
    for (const runtime::PurchasePrompt& p : m_session->takePurchasePrompts()) {
        StorePromptMessage m;
        m.prompt = p.id;
        m.product = p.product;
        m.name = p.name;
        m.description = p.description;
        m.price = p.price;
        m.consumable = p.kind == project::ProductKind::Consumable;
        m.test = p.test;
        send(p.player, encode(m));
    }
    for (const runtime::PurchaseNotice& n : m_session->takePurchaseNotices()) {
        send(n.player, encode(StoreResultMessage{n.prompt, n.ok, n.text}));
    }
}

void GameServer::sendSounds() {
    const auto& sounds = m_session->sounds();
    if (sounds.empty()) return;
    for (const auto& [peer, c] : m_clients) {
        if (!c.joined) continue;
        SoundsMessage m;
        m.tick = static_cast<std::uint32_t>(m_session->tickCount());
        for (const runtime::SoundEvent& s : sounds) {
            if (s.player != runtime::kNoPlayer && s.player != c.player) continue;
            NetSound n;
            n.sound = s.sound;
            n.volume = s.volume;
            n.pitch = s.pitch;
            // An entity spawned since the last snapshot has no id yet: it gets
            // the one its first snapshot will carry.
            n.entity = s.entity.isNil() ? kNoNetId : m_ids.idFor(s.entity);
            n.position = s.position;
            m.sounds.push_back(n);
        }
        if (!m.sounds.empty()) (void)m_endpoint->send(peer, Delivery::Reliable, encode(m));
    }
}

NetGameState GameServer::gameState() const {
    const auto& s = m_session->state();
    NetGameState g;
    g.score = s.score;
    g.objective = s.objective;
    g.levelComplete = s.levelComplete;
    g.completionMessage = s.completionMessage;
    g.respawns = s.respawns;
    g.scriptErrors = s.scriptErrors;
    g.lastScriptError = s.lastScriptError;
    for (const auto& p : m_session->players()) g.players.push_back({p.id, p.name, p.music, p.away});
    g.restartTicks = m_restartCountdown;
    g.music = s.music;
    return g;
}

void GameServer::sendSnapshots() {
    WorldState world = captureWorld(m_session->scene(), m_ids, static_cast<std::uint32_t>(m_session->tickCount()));
    world.game = gameState();
    m_history.push_back(world);
    while (m_history.size() > kSnapshotHistory) m_history.pop_front();

    // Clients that acknowledged the same state share one encoded change.
    std::unordered_map<std::uint32_t, std::vector<std::uint8_t>> bodies;
    m_lastSnapshotBytes = 0;
    for (auto& [peer, c] : m_clients) {
        if (!c.joined) continue;
        const WorldState* baseline = &m_initial;
        if (c.ackEpoch == m_epoch && c.ackTick != 0) {
            for (const WorldState& h : m_history) {
                if (h.tick == c.ackTick) baseline = &h;
            }
        }
        auto& body = bodies[baseline->tick];
        if (body.empty()) {
            ByteWriter b;
            writeWorldDelta(b, *baseline, world);
            body = std::move(b.data());
        }
        ByteWriter w;
        writeSnapshotHeader(w, {m_epoch, world.tick, baseline->tick, c.lastSequence});
        w.bytes(body);
        m_lastSnapshotBytes = std::max(m_lastSnapshotBytes, w.size());
        (void)m_endpoint->send(peer, Delivery::Unreliable, w.data());
    }
}

void GameServer::reject(Client& client, DisconnectReason reason, const std::string& text) {
    const PeerId peer = client.peer;
    log::info("Refusing {}: {} ({})", m_endpoint->describe(peer), describeReason(reason), text);
    (void)m_endpoint->send(peer, Delivery::Reliable, encode(RejectMessage{reason, text}));
    m_endpoint->disconnect(peer, static_cast<std::uint32_t>(reason));
    dropClient(peer, describeReason(reason));
}

void GameServer::dropClient(PeerId peer, const char* why, bool lost) {
    const auto it = m_clients.find(peer);
    if (it == m_clients.end()) return;
    if (lost && it->second.joined && m_options.holdSeconds > 0.0) {
        // Their place is kept: the character stands still, shown as away.
        Client& c = it->second;
        m_session->setPlayerAway(c.player, true);
        if (m_options.playerStore && !c.userId.empty()) {
            if (const auto* slot = m_session->findPlayer(c.player)) m_options.playerStore->save(c.userId, slot->data, false);
        }
        m_held.push_back({c.player, c.name, c.userId, c.avatar, c.resumeKey, c.blocked, m_ticksRun});
        log::info("{} lost their connection ({}); keeping their place for {:.0f} s", c.name, why, m_options.holdSeconds);
        m_clients.erase(it);
        return;
    }
    // Never joined: the store forgets what it fetched for them (joined players leave through the session).
    if (m_options.store && !it->second.joined && !it->second.userId.empty()) m_options.store->playerLeft(it->second.userId);
    if (m_options.playerStore && !it->second.userId.empty()) {
        // Their data is saved one last time; then the platform may send them elsewhere.
        if (it->second.joined) {
            if (const auto* slot = m_session->findPlayer(it->second.player)) {
                m_options.playerStore->save(it->second.userId, slot->data, true);
            }
            m_unsaved.erase(it->second.userId);
        } else if (it->second.loading) {
            m_options.playerStore->release(it->second.userId);
        }
    }
    if (it->second.joined) {
        m_session->removePlayer(it->second.player);
        log::info("{} left ({}); {} playing", it->second.name, why, playerCount() - 1);
    }
    m_clients.erase(it);
}

runtime::PlayerId GameServer::allocatePlayerId() {
    for (int attempt = 0; attempt < 65536; ++attempt) {
        const runtime::PlayerId id = m_nextPlayer;
        m_nextPlayer = static_cast<runtime::PlayerId>(m_nextPlayer == 0xFFFF ? 1 : m_nextPlayer + 1);
        if (id != runtime::kNoPlayer && m_session->findPlayer(id) == nullptr) return id;
    }
    return runtime::kNoPlayer; // cannot happen: at most kMaxPlayers are in use
}

std::string GameServer::uniqueName(std::string wanted) const {
    const auto taken = [this](const std::string& name) {
        return std::any_of(m_clients.begin(), m_clients.end(),
                           [&](const auto& c) { return c.second.joined && c.second.name == name; }) ||
               std::any_of(m_held.begin(), m_held.end(), [&](const Held& h) { return h.name == name; });
    };
    if (!taken(wanted)) return wanted;
    for (int n = 2;; ++n) {
        const std::string suffix = std::format(" {}", n);
        std::string base = wanted.substr(0, runtime::kMaxPlayerNameLength - suffix.size());
        if (!taken(base + suffix)) return base + suffix;
    }
}

} // namespace px::net
