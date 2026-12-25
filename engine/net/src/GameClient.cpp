#include "px/net/GameClient.hpp"
#include "px/net/Secure.hpp"

#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"
#include "px/core/Version.hpp"
#include "px/runtime/TextTyping.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <format>
#include <utility>

namespace px::net {

using namespace px::scene;

namespace {

constexpr std::size_t kMaxStates = 128;          // received snapshots kept (about four seconds)
constexpr std::size_t kMaxPendingInputs = 256;   // unconfirmed inputs kept for prediction
constexpr std::size_t kInputsPerMessage = 16;    // newest frames repeated in every input message
constexpr float kSmoothingSeconds = 0.1f;        // corrections fade out over about this long
constexpr std::size_t kMaxPendingSounds = 256;    // sounds waiting for the view
constexpr double kStaleSoundTicks = 30.0;         // sounds this far behind the view are dropped
constexpr float kCorrectionEpsilon = 0.01f;

Scene prepare(const runtime::LoadedGame& game) {
    // As the server does (GameServer::create), so both start from the same world.
    Scene scene = game.startScene;
    (void)runtime::takeStorage(scene);
    (void)runtime::extractPlayerTemplates(scene);
    return scene;
}

template <class T>
bool readInto(const SceneReplica& replica, const EntityState& entity, std::string_view component, T& out) {
    const ComponentInfo* info = findComponentType(component);
    return info != nullptr && replica.readComponent(entity, *info, &out);
}

} // namespace

// What the client scripts see of the game: this player's character, and
// whether the game has loaded.
struct GameClient::ScriptContext final : runtime::ClientContext {
    explicit ScriptContext(GameClient& c) : client(c) {}
    [[nodiscard]] Entity localPlayer() const override { return client.character(); }
    [[nodiscard]] bool loaded() const override { return client.loaded(); }
    [[nodiscard]] int score() const override { return client.game().score; }
    GameClient& client;
};

GameClient::GameClient(const runtime::LoadedGame& game, std::unique_ptr<INetEndpoint> endpoint,
                       const ClientOptions& options)
    : m_loaded(game),
      m_endpoint(std::move(endpoint)),
      m_options(options),
      m_actions(game.manifest.input),
      m_characterActions(runtime::CharacterActions::from(m_actions)),
      m_tickRate(std::max(1, game.manifest.settings.tickRate)),
      m_viewSize(static_cast<float>(game.manifest.settings.display.virtualResolution.x),
                 static_cast<float>(game.manifest.settings.display.virtualResolution.y)),
      m_view(prepare(game)),
      m_viewReplica(m_view),
      m_latest(prepare(game)),
      m_latestReplica(m_latest) {}

GameClient::~GameClient() {
    disconnect();
    m_clientScripts.reset(); // before the view they hold handles into
}

void GameClient::say(std::string_view text) {
    if (m_status != Status::Playing || text.empty()) return;
    ChatSayMessage m;
    m.text = std::string(utf8::truncate(text, kMaxChatTypedBytes));
    (void)m_endpoint->send(m_server, Delivery::Reliable, encode(m));
    m_endpoint->flush();
}

void GameClient::reportChat(runtime::PlayerId player, std::string_view reason) {
    if (m_status != Status::Playing) return;
    ChatReportMessage m;
    m.player = player;
    m.reason = std::string(utf8::truncate(reason, kMaxChatReasonBytes));
    (void)m_endpoint->send(m_server, Delivery::Reliable, encode(m));
    m_endpoint->flush();
}

std::vector<runtime::ChatLine> GameClient::takeChat() { return std::exchange(m_chat, {}); }

bool GameClient::loaded() const { return m_status == Status::Playing && m_viewApplied; }

Result<std::unique_ptr<GameClient>> GameClient::create(const runtime::LoadedGame& game,
                                                       std::unique_ptr<INetEndpoint> endpoint,
                                                       const ClientOptions& options) {
    if (!endpoint) return makeError(ErrorCode::InvalidArgument, "The client needs a network endpoint");
    // Every game message is encrypted (Secure.hpp).
    endpoint = secureClient(std::move(endpoint), {options.serverKey, kMaxServerMessageBytes});
    std::unique_ptr<GameClient> client(new GameClient(game, std::move(endpoint), options));
    client->m_resumeKey = options.resumeKey;
    client->m_ids.assignInitial(client->m_view);
    client->m_initial = captureWorld(client->m_view, client->m_ids, 0);
    client->m_contentHash = net::contentHash(game.manifest, client->m_initial);
    client->rebuildCollision();
    runtime::CameraStep placed;
    placed.bounds = client->m_worldBounds;
    placed.viewSize = client->m_viewSize;
    placed.viewZoom = client->m_viewZoom;
    runtime::updateCameras(client->m_view, placed);
    if (runtime::ClientScripts::present(client->m_view)) {
        // The module scripts are found before Shared leaves the world (as the session does).
        auto modules = scene::moduleScripts(game.startScene, scene::ModuleScope::Client);
        if (!modules) return modules.error();
        client->m_scriptContext = std::make_unique<ScriptContext>(*client);
        runtime::ClientScriptsOptions scriptOptions;
        scriptOptions.modules = std::move(modules.value());
        auto scripts = runtime::ClientScripts::create(client->m_view, game.manifest, game.scripts,
                                                      *client->m_scriptContext, scriptOptions);
        if (!scripts) return scripts.error();
        client->m_clientScripts = std::move(scripts.value());
    }
    return client;
}

void GameClient::setDisconnected(std::string why) {
    if (m_status == Status::Disconnected) return;
    m_status = Status::Disconnected;
    m_statusText = std::move(why);
    m_predicted.reset();
    log::info("Disconnected: {}", m_statusText);
}

void GameClient::disconnect() {
    if (m_status == Status::Disconnected) return;
    if (m_server != kNoPeer) {
        (void)m_endpoint->send(m_server, Delivery::Reliable, encodeGoodbye());
        m_endpoint->flush();
        m_endpoint->disconnect(m_server, static_cast<std::uint32_t>(DisconnectReason::Left));
        m_endpoint->flush();
    }
    setDisconnected("Left the game");
}

bool GameClient::canReconnect() const {
    if (m_status != Status::Disconnected) return false;
    switch (m_disconnectCode) {
        case kReasonLost:
        case kReasonRefused:
        case static_cast<std::uint32_t>(DisconnectReason::Timeout): return true; // (kReasonLost is None too)
        default: return false;
    }
}

void GameClient::reconnect(std::unique_ptr<INetEndpoint> endpoint, const std::string& token,
                           std::optional<crypto::PublicKey> serverKey) {
    if (!endpoint) return;
    if (serverKey) m_options.serverKey = serverKey;
    if (!token.empty()) m_options.token = token;
    m_endpoint = secureClient(std::move(endpoint), {m_options.serverKey, kMaxServerMessageBytes});
    m_server = kNoPeer;
    m_status = Status::Connecting;
    m_statusText = "Reconnecting...";
    m_startTime = -1.0;
    m_disconnectCode = 0;
    // What the old connection knew does not apply to the new one; the view
    // stays as it is until the first new snapshot.
    m_states.clear();
    m_epoch = 0;
    m_haveClock = false;
    m_pending.clear();
    m_sequence = 0;
    m_predicted.reset();
    m_smoothing = {};
    ++m_reconnects;
}

void GameClient::setAway(bool away) {
    if (m_away == away) return;
    m_away = away;
    if (m_status != Status::Playing || m_server == kNoPeer) return;
    (void)m_endpoint->send(m_server, Delivery::Reliable, encode(AwayMessage{away}));
    m_endpoint->flush();
}

void GameClient::dropConnection(const std::string& why) {
    if (m_status == Status::Disconnected) return;
    if (m_server != kNoPeer) m_endpoint->disconnect(m_server, kReasonLost);
    m_server = kNoPeer;
    m_disconnectCode = kReasonLost;
    setDisconnected(why);
}

void GameClient::receive(double now) {
    if (m_startTime < 0.0) m_startTime = now;
    m_events.clear();
    m_endpoint->poll(m_events);
    for (NetEvent& ev : m_events) {
        switch (ev.type) {
            case NetEvent::Type::Connected: {
                if (m_status != Status::Connecting) break;
                m_server = ev.peer;
                m_lastHeard = now;
                m_status = Status::Joining;
                m_statusText = m_joinedOnce ? "Getting back in..." : "Joining...";
                HelloMessage hello;
                hello.engineVersion = version::string;
                hello.contentHash = m_contentHash;
                hello.playerName = m_options.playerName;
                hello.avatar = m_options.avatar;
                hello.token = m_options.token;
                hello.resumeKey = m_resumeKey;
                (void)m_endpoint->send(m_server, Delivery::Reliable, encode(hello));
                m_endpoint->flush();
                break;
            }
            case NetEvent::Type::Disconnected: {
                if (m_status != Status::Disconnected) m_disconnectCode = ev.reason;
                std::string why = describeDisconnect(ev.reason);
                why[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(why[0])));
                setDisconnected(std::move(why));
                break;
            }
            case NetEvent::Type::Received:
                m_lastHeard = now;
                if (ev.data.size() <= kMaxServerMessageBytes) handleMessage(ev.data, now);
                break;
        }
    }
    if (m_status == Status::Connecting && now - m_startTime > m_options.connectTimeoutSeconds) {
        m_disconnectCode = kReasonRefused;
        setDisconnected("Could not connect (timed out)");
    }
}

void GameClient::handleMessage(const std::vector<std::uint8_t>& data, double now) {
    switch (messageType(data).value_or(MessageType::Goodbye)) {
        case MessageType::Welcome: {
            if (m_status != Status::Joining) return;
            auto welcome = decodeWelcome(data);
            if (!welcome) return;
            if (welcome->tickRate != m_tickRate) {
                setDisconnected("The server runs the game at a different speed");
                return;
            }
            if (m_joinedOnce && welcome->player != m_player) m_predicted.reset(); // a new place: predicted afresh
            m_player = welcome->player;
            m_snapshotInterval = welcome->snapshotInterval;
            m_serverName = welcome->serverName;
            m_resumeKey = welcome->resumeKey;
            m_resumed = welcome->resumed;
            m_status = Status::Playing;
            m_statusText = std::format("Playing on {}", m_serverName);
            if (welcome->resumed) {
                log::info("Back in '{}' as player {} (reconnected)", m_serverName, m_player);
            } else if (m_joinedOnce) {
                log::info("Joined '{}' again as player {} (the old place was gone)", m_serverName, m_player);
            } else {
                log::info("Joined '{}' as player {}", m_serverName, m_player);
            }
            m_joinedOnce = true;
            if (m_away) (void)m_endpoint->send(m_server, Delivery::Reliable, encode(AwayMessage{true}));
            break;
        }
        case MessageType::Reject: {
            auto reject = decodeReject(data);
            if (reject) m_disconnectCode = static_cast<std::uint32_t>(reject->reason);
            setDisconnected(reject && !reject->text.empty() ? reject->text
                                                             : std::string("The server refused the connection"));
            break;
        }
        case MessageType::Snapshot:
            if (m_status == Status::Playing) handleSnapshot(data, now);
            break;
        case MessageType::Sounds:
            if (m_status == Status::Playing) handleSounds(data);
            break;
        case MessageType::StorePrompt:
            if (auto m = decodeStorePrompt(data); m && m_status == Status::Playing && m_storePrompts.size() < 8) {
                m_storePrompts.push_back(std::move(*m));
            }
            break;
        case MessageType::Vibrate:
            if (auto m = decodeVibrate(data); m && m_vibrations.size() < 8) {
                m_vibrations.push_back({0, m->strength, m->seconds});
            }
            break;
        case MessageType::StoreResult:
            if (auto m = decodeStoreResult(data); m && m_storeResults.size() < 8) m_storeResults.push_back(std::move(*m));
            break;
        case MessageType::ChatLine:
            if (auto m = decodeChatLine(data); m && m_chat.size() < 200) {
                runtime::ChatLine line;
                line.kind = static_cast<runtime::ChatKind>(m->kind);
                line.from = m->from;
                line.name = std::move(m->name);
                line.text = std::move(m->text);
                line.color = m->color;
                m_chat.push_back(std::move(line));
            }
            break;
        case MessageType::ToPlayer:
            if (auto m = decodeScriptMessage(data, MessageType::ToPlayer); m && m_clientScripts) {
                m_clientScripts->receive(std::move(*m));
            }
            break;
        default: break;
    }
}

void GameClient::answerStore(std::uint32_t prompt, bool yes) {
    if (m_status != Status::Playing) return;
    (void)m_endpoint->send(m_server, Delivery::Reliable, encode(StoreAnswerMessage{prompt, yes}));
    m_endpoint->flush();
}

void GameClient::handleSounds(const std::vector<std::uint8_t>& data) {
    auto message = decodeSounds(data);
    if (!message) {
        log::warn("Ignoring sounds: {}", message.error().message);
        return;
    }
    for (const NetSound& s : message->sounds) {
        m_pendingSounds.push_back({message->tick, s});
        // A client that is not drawing (minimised, say) must not pile them up.
        while (m_pendingSounds.size() > kMaxPendingSounds) m_pendingSounds.pop_front();
    }
}

void GameClient::releaseSounds(double renderTick) {
    const Entity own = character();
    for (auto it = m_pendingSounds.begin(); it != m_pendingSounds.end();) {
        const NetSound& s = it->sound;
        const bool ownSound = !own.isNull() && s.entity != kNoNetId && m_viewReplica.entityOf(s.entity) == own;
        // Sounds far older than the view (after a stall) are dropped, not played late.
        if (static_cast<double>(it->tick) < renderTick - kStaleSoundTicks) {
            it = m_pendingSounds.erase(it);
            continue;
        }
        if (!ownSound && static_cast<double>(it->tick) > renderTick) {
            ++it;
            continue;
        }
        runtime::SoundEvent e;
        e.sound = s.sound;
        e.volume = s.volume;
        e.pitch = s.pitch;
        e.position = s.position;
        e.player = m_player;
        if (s.entity != kNoNetId) {
            if (const Entity v = m_viewReplica.entityOf(s.entity); !v.isNull()) e.entity = m_view.get<EntityInfo>(v).id;
        }
        m_dueSounds.push_back(e);
        it = m_pendingSounds.erase(it);
    }
}

std::vector<runtime::SoundEvent> GameClient::takeSounds() { return std::exchange(m_dueSounds, {}); }

runtime::MusicState GameClient::music() const {
    for (const NetPlayer& p : m_game.players) {
        if (p.id == m_player && p.music) return *p.music;
    }
    return m_game.music;
}

void GameClient::handleSnapshot(const std::vector<std::uint8_t>& data, double now) {
    ByteReader r(data);
    auto header = readSnapshotHeader(r);
    if (!header || header->epoch < m_epoch) {
        ++m_stats.snapshotsDropped;
        return;
    }
    if (header->epoch > m_epoch) {
        // The server restarted the level: older states no longer apply.
        m_epoch = header->epoch;
        m_states.clear();
    }
    if (m_states.contains(header->tick)) {
        ++m_stats.snapshotsDropped;
        return;
    }
    const WorldState* baseline = &m_initial;
    if (header->baselineTick != 0) {
        const auto it = m_states.find(header->baselineTick);
        if (it == m_states.end()) {
            ++m_stats.snapshotsDropped;
            return;
        }
        baseline = &it->second;
    }
    auto state = readWorldDelta(r, *baseline);
    if (!state) {
        ++m_stats.snapshotsDropped;
        log::warn("Ignoring a snapshot: {}", state.error().message);
        return;
    }
    state->tick = header->tick;
    ++m_stats.snapshots;
    m_stats.lastSnapshotBytes = data.size();
    const bool newest = m_states.empty() || header->tick > m_states.rbegin()->first;
    m_states.emplace(header->tick, std::move(state.value()));
    while (m_states.size() > kMaxStates) m_states.erase(m_states.begin());

    // Estimate the server clock. Messages that arrive quickly say the most,
    // so the estimate moves up fast and down slowly.
    const double sample = static_cast<double>(header->tick) - now * m_tickRate;
    if (!m_haveClock || std::abs(sample - m_clockOffset) > 2.0 * m_tickRate) {
        m_clockOffset = sample;
        m_haveClock = true;
    } else {
        m_clockOffset += (sample - m_clockOffset) * (sample > m_clockOffset ? 0.25 : 0.02);
    }

    if (newest) {
        const WorldState& s = m_states.rbegin()->second;
        m_game = s.game;
        m_latestReplica.apply(s);
        rebuildCollision();
        reconcile(s, header->lastInputSequence);
    }
}

void GameClient::rebuildCollision() {
    Fnv1a64 h;
    for (const Entity e : m_latest.entities()) {
        const auto* map = m_latest.tryGet<Tilemap>(e);
        if (map == nullptr || m_latest.tryGet<Transform>(e) == nullptr) continue;
        const Vec2 p = m_latest.worldPosition(e);
        h.addU64(std::bit_cast<std::uint32_t>(p.x));
        h.addU64(std::bit_cast<std::uint32_t>(p.y));
        h.addU64(static_cast<std::uint64_t>(map->width));
        h.addU64(map->solid ? 1 : 0);
        h.addU64(std::bit_cast<std::uint32_t>(map->tileSize.x));
        h.addU64(std::bit_cast<std::uint32_t>(map->tileSize.y));
        for (const int t : map->tiles) h.addU64(t >= 0 ? 1 : 0);
    }
    if (h.value() != m_tilemapHash || m_collision.grids().empty()) {
        m_tilemapHash = h.value();
        m_collision.clear();
        runtime::addTilemapCollision(m_latest, m_collision, m_loaded.tilesets.get());
        m_worldBounds = runtime::tilemapBounds(m_latest);
    }
    m_solids.rebuild(m_latest, m_collision);
}

NetId GameClient::ownNetId(const WorldState& state) const {
    const auto comps = replicatedComponents();
    std::size_t playerBit = comps.size();
    for (std::size_t i = 0; i < comps.size(); ++i) {
        if (comps[i].info->name == "Player") playerBit = i;
    }
    for (const EntityState& e : state.entities) {
        if (playerBit >= comps.size() || ((e.components >> playerBit) & 1u) == 0) continue;
        Player p;
        if (readInto(m_viewReplica, e, "Player", p) && p.owner == m_player) return e.id;
    }
    return kNoNetId;
}

Entity GameClient::character() const {
    if (m_player == runtime::kNoPlayer) return kNullEntity;
    for (const Entity e : m_view.entities()) {
        const auto* p = m_view.tryGet<Player>(e);
        if (p != nullptr && p->owner == m_player) return e;
    }
    return kNullEntity;
}

std::optional<Vec2> GameClient::predictedPosition() const {
    if (!m_predicted) return std::nullopt;
    return m_predicted->transform.position;
}

void GameClient::reconcile(const WorldState& newest, std::uint32_t lastInputSequence) {
    // Inputs the server has used no longer need predicting (or resending).
    while (!m_pending.empty() && m_pending.front().sequence <= lastInputSequence) m_pending.pop_front();
    if (!m_options.predict) return;

    const NetId own = ownNetId(newest);
    const EntityState* es = own != kNoNetId ? newest.find(own) : nullptr;
    // Only characters at the top of the hierarchy are predicted (players are).
    if (es == nullptr || es->parent != kNoNetId) {
        m_predicted.reset();
        return;
    }
    Predicted p;
    Player player;
    PlatformerController platformer;
    TopDownController topDown;
    const auto read = [&](std::string_view component, auto& into) {
        return readInto(m_viewReplica, *es, component, into);
    };
    const auto readIfThere = [&]<typename T>(std::string_view component, std::optional<T>& into) {
        T value;
        if (read(component, value)) into = std::move(value);
    };
    readIfThere("BoxCollider", p.box);
    readIfThere("CircleCollider", p.circle);
    readIfThere("CapsuleCollider", p.capsule);
    readIfThere("PolygonCollider", p.polygon);
    if (!read("Transform", p.transform) || !read("KinematicBody", p.body) || p.colliders().empty() ||
        !read("Player", player)) {
        m_predicted.reset();
        return;
    }
    if (readInto(m_viewReplica, *es, "PlatformerController", platformer)) p.platformer = platformer;
    if (readInto(m_viewReplica, *es, "TopDownController", topDown)) p.topDown = topDown;
    if (!p.platformer && !p.topDown) {
        m_predicted.reset();
        return;
    }
    Sprite sprite;
    if (readInto(m_viewReplica, *es, "Sprite", sprite)) p.flipX = sprite.flipX;
    p.spawnPoint = player.spawnPoint;
    // What it holds is not in its way, and neither is a body it is in: one that was put
    // into it (thrown from its hand) goes through it until they have parted.
    m_solids.appendHeldBy(m_latestReplica.entityOf(own), p.ignored);
    m_collision.bodiesInside(runtime::characterShape(p.colliders(), p.transform), 0.5f, p.ignored);

    // Replay what the server has not seen yet.
    for (const PendingInput& in : m_pending) step(p, in.frame);

    if (m_predicted) {
        const Vec2 error = m_predicted->transform.position - p.transform.position;
        const float distance = std::sqrt(error.x * error.x + error.y * error.y);
        if (distance > kTeleportDistance) {
            m_smoothing = {};
            m_predictedBefore.reset();
        } else {
            m_smoothing += error;
            // The place a tick ago moves with the correction, so what is drawn
            // between the two does not jump (the smoothing takes it away slowly).
            if (m_predictedBefore) *m_predictedBefore -= error;
        }
        if (distance > kCorrectionEpsilon) {
            ++m_stats.corrections;
            m_stats.lastCorrection = distance;
        }
    } else {
        m_predictedBefore.reset(); // predicted afresh: nothing to draw between yet
    }
    m_predicted = p;
}

ColliderSet GameClient::Predicted::colliders() const {
    return {box ? &*box : nullptr, circle ? &*circle : nullptr, capsule ? &*capsule : nullptr,
            polygon ? &*polygon : nullptr};
}

void GameClient::step(Predicted& p, const runtime::InputFrame& input) const {
    const float dt = 1.0f / static_cast<float>(m_tickRate);
    Sprite sprite;
    sprite.flipX = p.flipX;
    if (p.platformer) runtime::stepPlatformerControl(*p.platformer, p.body, &sprite, input, m_characterActions, dt);
    if (p.topDown) runtime::stepTopDownControl(*p.topDown, p.body, &sprite, input, m_characterActions, dt);
    p.flipX = sprite.flipX;
    Vec2& position = p.transform.position;
    const runtime::Gait gait = runtime::gaitOf(p.body, p.topDown ? &*p.topDown : nullptr);
    const auto shape = runtime::characterShape(p.colliders(), p.transform);
    position += runtime::moveBody(m_collision, p.body, shape, gait, dt, p.ignored).moved;
    if (const auto& kill = m_latest.settings().killPlaneY; kill && position.y > *kill) {
        position = p.spawnPoint;
        runtime::resetMotion(&p.body, p.platformer ? &*p.platformer : nullptr);
    }
}

void GameClient::tick(const runtime::InputFrame& input) {
    if (m_status == Status::Playing) {
        ++m_sequence;
        m_pending.push_back({m_sequence, input});
        while (m_pending.size() > kMaxPendingInputs) m_pending.pop_front();
        sendInputs();
        if (m_predicted) {
            m_predictedBefore = m_predicted->transform.position;
            step(*m_predicted, input);
        }
    }
    if (!m_clientScripts || m_status == Status::Disconnected) return;
    m_clientScripts->tick(m_status == Status::Playing ? input : runtime::InputFrame{}, 1.0f / static_cast<float>(m_tickRate));
    for (auto& message : m_clientScripts->takeOutgoing()) {
        if (m_unsentMessages.size() < 64) m_unsentMessages.push_back(std::move(message));
    }
    if (m_status != Status::Playing || m_unsentMessages.empty()) return;
    for (const auto& message : m_unsentMessages) {
        (void)m_endpoint->send(m_server, Delivery::Reliable, encodeScriptMessage(MessageType::ToServer, message));
    }
    m_unsentMessages.clear();
    m_endpoint->flush();
}

void GameClient::sendInputs() {
    InputMessage m;
    m.ackEpoch = m_epoch;
    m.ackTick = m_states.empty() ? 0 : m_states.rbegin()->first;
    m.lastSequence = m_sequence;
    const std::size_t n = std::min(kInputsPerMessage, m_pending.size());
    for (std::size_t i = m_pending.size() - n; i < m_pending.size(); ++i) m.frames.push_back(m_pending[i].frame);
    (void)m_endpoint->send(m_server, Delivery::Unreliable, encode(m));
    m_endpoint->flush();
}

double GameClient::serverTickAt(double now) const { return now * m_tickRate + m_clockOffset; }

void GameClient::updateView(double now, float tickProgress) {
    const double dt = m_lastViewTime < 0.0 ? 0.0 : std::max(0.0, now - m_lastViewTime);
    m_lastViewTime = now;
    if (m_states.empty()) return;
    m_viewApplied = true;

    const double delayTicks = m_options.interpolationDelaySeconds >= 0.0
                                  ? m_options.interpolationDelaySeconds * m_tickRate
                                  : 2.0 * m_snapshotInterval + 2.0;
    const double renderTick = serverTickAt(now) - delayTicks;
    const auto key = static_cast<std::uint32_t>(std::clamp(std::floor(renderTick), 0.0, 4294967295.0));
    auto after = m_states.upper_bound(key);
    if (after == m_states.begin()) {
        m_viewReplica.apply(after->second); // older than anything we have: show the oldest
    } else {
        const auto before = std::prev(after);
        if (after == m_states.end()) {
            m_viewReplica.apply(before->second); // no newer state yet: hold the newest
        } else {
            const double span = static_cast<double>(after->first - before->first);
            const auto alpha = static_cast<float>(std::clamp((renderTick - before->first) / span, 0.0, 1.0));
            m_viewReplica.apply(before->second, &after->second, alpha);
        }
    }

    // The own character is shown where it is predicted to be now.
    const Entity own = character();
    if (!own.isNull() && m_predicted) {
        m_smoothing = m_smoothing * static_cast<float>(std::exp(-dt / kSmoothingSeconds));
        Vec2 at = m_predicted->transform.position;
        if (m_predictedBefore && tickProgress < 1.0f) {
            // Smooth movement: between the last two predicted ticks (a jump
            // further than a teleport is shown at once).
            if (const auto blended = blendTransforms(Transform{*m_predictedBefore}, Transform{at},
                                                     std::max(tickProgress, 0.0f), kTeleportDistance)) {
                at = blended->position;
            }
        }
        m_view.setWorldPosition(own, at + m_smoothing);
        if (auto* sprite = m_view.tryGet<Sprite>(own)) sprite->flipX = m_predicted->flipX;
    }
    animateAvatars(static_cast<float>(dt), own);
    // Every client's camera that follows a player (or nothing) follows its
    // own character; one that follows something else (a boss, a door) keeps
    // following that.
    if (!own.isNull()) {
        const Guid id = m_view.get<EntityInfo>(own).id;
        m_view.registry().each<Camera>([&](Entity, Camera& cam) {
            const Entity followed = cam.follow.isNil() ? kNullEntity : m_view.findById(cam.follow);
            if (followed.isNull() || m_view.tryGet<Player>(followed) != nullptr) cam.follow = id;
        });
    }
    runtime::CameraStep step;
    step.bounds = m_worldBounds;
    step.viewSize = m_viewSize;
    step.viewZoom = m_viewZoom;
    step.dt = static_cast<float>(dt);
    m_viewSeconds = std::max(0.0, renderTick) / m_tickRate;
    step.time = static_cast<float>(m_viewSeconds);
    if (m_clientScripts) m_clientScripts->setViewTime(step.time);
    runtime::updateCameras(m_view, step);
    // Texts the client's own scripts made start typing out now (the server's start when it typed).
    runtime::startTyping(m_view, m_viewSeconds);
    releaseSounds(renderTick);
}

void GameClient::animateAvatars(float dt, Entity own) {
    auto& reg = m_view.registry();
    const std::uint32_t frame = ++m_avatarFrame;
    reg.each<Avatar>([&](Entity e, Avatar& a) {
        const bool predicted = e == own && m_predicted.has_value();
        const auto* body = predicted ? &m_predicted->body : reg.tryGet<KinematicBody>(e);
        if (body == nullptr) return; // standing still: as the server says
        const bool platformer = predicted ? m_predicted->platformer.has_value()
                                          : reg.tryGet<PlatformerController>(e) != nullptr;
        auto [it, fresh] = m_avatarMotion.try_emplace(m_view.get<EntityInfo>(e).id);
        AvatarMotion& m = it->second;
        if (fresh) {
            m.facing = a.facing;
            m.pose = a.pose;
            m.time = a.time;
        }
        a.facing = m.facing;
        a.pose = m.pose;
        a.time = m.time;
        runtime::animateAvatar(a, body, platformer, dt);
        m.facing = a.facing;
        m.pose = a.pose;
        m.time = a.time;
        m.seen = frame;
    });
    std::erase_if(m_avatarMotion, [frame](const auto& entry) { return entry.second.seen != frame; });
}

ClientStats GameClient::stats() const {
    ClientStats s = m_stats;
    if (m_server != kNoPeer) {
        const PeerStats p = m_endpoint->stats(m_server);
        s.roundTripMs = p.roundTripMs;
        s.packetLoss = p.packetLoss;
        s.bytesReceived = p.bytesReceived;
        s.bytesSent = p.bytesSent;
    }
    s.pendingInputs = m_pending.size();
    return s;
}

std::vector<runtime::Vibration> GameClient::takeVibrations() {
    std::vector<runtime::Vibration> out = std::exchange(m_vibrations, {});
    if (m_clientScripts) {
        for (const runtime::Vibration& v : m_clientScripts->takeVibrations()) {
            if (out.size() < 16) out.push_back(v);
        }
    }
    return out;
}

} // namespace px::net
