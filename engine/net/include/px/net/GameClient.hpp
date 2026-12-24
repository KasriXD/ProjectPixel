#pragma once

#include "px/core/Result.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Replication.hpp"
#include "px/net/Transport.hpp"
#include "px/physics/CollisionWorld.hpp"
#include "px/runtime/ClientScripts.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/Movement.hpp"
#include "px/runtime/ScenePhysics.hpp"

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

// The client side of a multiplayer game (docs/multiplayer.md). It sends
// the player's input every tick and shows the world from the server's
// snapshots: other entities are drawn slightly in the past, blended between
// snapshots; the player's own character is predicted with the same movement
// code the server runs, and corrected smoothly when the server disagrees.
namespace px::net {

struct ClientOptions {
    std::string playerName;
    std::string avatar{}; // your look (docs/avatars.md); platform servers use the ticket's
    std::string token; // connect token from the platform (online::JoinTicket), for platform servers
    // The server must prove this key (online::JoinTicket::serverKey). Without
    // it the traffic is encrypted but any server is accepted.
    std::optional<crypto::PublicKey> serverKey;
    // How far in the past other entities are drawn. Negative: automatic
    // (two snapshot intervals plus two ticks, about 100 ms by default).
    double interpolationDelaySeconds = -1.0;
    bool predict = true;
    double connectTimeoutSeconds = 10.0;
    std::string resumeKey{}; // come back to the place this key names (normally the Welcome's, kept by the client)
};

struct ClientStats {
    double roundTripMs = 0.0;
    double packetLoss = 0.0;
    std::uint64_t bytesReceived = 0;
    std::uint64_t bytesSent = 0;
    std::uint64_t snapshots = 0;          // snapshots used
    std::uint64_t snapshotsDropped = 0;   // late, duplicated or without their baseline
    std::size_t lastSnapshotBytes = 0;
    std::uint64_t corrections = 0;        // times the prediction was off by more than a hair
    float lastCorrection = 0.0f;          // distance of the latest correction, world units
    std::size_t pendingInputs = 0;        // sent but not yet confirmed by the server
};

class GameClient {
public:
    enum class Status { Connecting, Joining, Playing, Disconnected };

    // `endpoint` is a client endpoint connecting to a server (owned by the client).
    [[nodiscard]] static Result<std::unique_ptr<GameClient>> create(const runtime::LoadedGame& game,
                                                                   std::unique_ptr<INetEndpoint> endpoint,
                                                                   const ClientOptions& options = {});
    ~GameClient();
    GameClient(const GameClient&) = delete;
    GameClient& operator=(const GameClient&) = delete;

    // Reads the network. `now` is a monotonic time in seconds.
    void receive(double now);
    // One client tick (1 / tickRate s): sends `input` and predicts the own
    // character, then runs the client scripts. Until the server has let us
    // in it only runs the client scripts (Loads First's: the loading screen).
    void tick(const runtime::InputFrame& input);
    // Whether the game has loaded: the server let us in and sent the world.
    // Until then the loading screen (Loads First) shows instead of the
    // player's screen (docs/client-scripts.md).
    [[nodiscard]] bool loaded() const;
    // Chat (docs/chat.md): says something (the server checks and cleans it;
    // a refusal comes back as a note), reports a player for what they said,
    // and the chat lines that arrived since the last call.
    void say(std::string_view text);
    void reportChat(runtime::PlayerId player, std::string_view reason);
    [[nodiscard]] std::vector<runtime::ChatLine> takeChat();

    // The client scripts (Loads First, Player Setup, Player Screen), nullptr
    // when the game has none.
    [[nodiscard]] runtime::ClientScripts* clientScripts() { return m_clientScripts.get(); }
    // Brings view() up to date for drawing at time `now`. With smooth
    // movement, `tickProgress` (0..1) is how far the picture is from the last
    // tick to the next: the own character is drawn that part of the way from
    // where it was predicted a tick ago (1: where it is predicted now).
    void updateView(double now, float tickProgress = 1.0f);
    // The game's time the view shows (seconds of server ticks, behind the
    // server by the interpolation delay; nothing before the first view):
    // what texts typing out show (SceneRenderOptions::gameTime).
    [[nodiscard]] std::optional<double> viewTime() const {
        return m_viewSeconds >= 0.0 ? std::optional<double>(m_viewSeconds) : std::nullopt;
    }
    // How much of the world this screen shows (see GameSession::setViewSize).
    void setViewSize(Vec2 size) { m_viewSize = size; }
    // The world shown this many times larger (see GameSession::setViewZoom).
    void setViewZoom(float zoom) { m_viewZoom = zoom > 0.0f ? zoom : 1.0f; }
    // Says goodbye to the server.
    void disconnect();

    // Staying connected (docs/multiplayer.md#staying-connected). After a lost
    // connection: connects again over `endpoint` (a new client endpoint to
    // the same server, or to the one a fresh platform ticket names, with its
    // `token` and `serverKey`), presenting the Welcome's resume key; the view
    // stays as it was until the server's first new snapshot. The server puts
    // the player back in their place if it kept it.
    void reconnect(std::unique_ptr<INetEndpoint> endpoint, const std::string& token = {},
                   std::optional<crypto::PublicKey> serverKey = std::nullopt);
    // The app went to the background (or came back): the server shows the
    // player as away and their character stands still.
    void setAway(bool away);
    // Drops the connection without a goodbye (it is not answering): the
    // server keeps the place; reconnect() follows.
    void dropConnection(const std::string& why);
    // Seconds since anything arrived from the server (0 before connecting).
    [[nodiscard]] double secondsSinceHeard(double now) const { return m_lastHeard < 0.0 ? 0.0 : now - m_lastHeard; }
    // Why the last connection ended (a DisconnectReason, kReasonLost or kReasonRefused).
    [[nodiscard]] std::uint32_t disconnectCode() const { return m_disconnectCode; }
    // Whether trying again can help: the connection was lost or not answered,
    // not refused for a reason (full, a different game, kicked, left).
    [[nodiscard]] bool canReconnect() const;
    [[nodiscard]] int reconnects() const { return m_reconnects; }
    // Whether the server ever let this client in (only then is there a place to go back to).
    [[nodiscard]] bool joinedOnce() const { return m_joinedOnce; }
    [[nodiscard]] bool resumed() const { return m_resumed; }
    [[nodiscard]] const std::string& resumeKey() const { return m_resumeKey; }

    [[nodiscard]] Status status() const { return m_status; }
    // Why the client is disconnected (or what it is waiting for).
    [[nodiscard]] const std::string& statusText() const { return m_statusText; }
    [[nodiscard]] scene::Scene& view() { return m_view; }
    [[nodiscard]] const NetGameState& game() const { return m_game; }
    [[nodiscard]] runtime::PlayerId player() const { return m_player; }
    // The own character in view(), or kNullEntity.
    [[nodiscard]] scene::Entity character() const;
    [[nodiscard]] const runtime::ActionSet& actions() const { return m_actions; }
    [[nodiscard]] int tickRate() const { return m_tickRate; }
    [[nodiscard]] const std::string& serverName() const { return m_serverName; }
    [[nodiscard]] std::uint64_t contentHash() const { return m_contentHash; }
    [[nodiscard]] ClientStats stats() const;
    [[nodiscard]] const Rect& worldBounds() const { return m_worldBounds; }
    // Where the own character is predicted to be now (world), if known.
    [[nodiscard]] std::optional<Vec2> predictedPosition() const;
    // Sounds that are due now: they are held back until the view reaches the
    // tick they were played on, except those of the own character, which is
    // shown ahead of the rest. Entities are view() entity GUIDs.
    [[nodiscard]] std::vector<runtime::SoundEvent> takeSounds();
    // The store (docs/store.md): questions the server asks this player, to show (the
    // program draws them, not the game), and how purchases they said yes to ended.
    [[nodiscard]] std::vector<StorePromptMessage> takeStorePrompts() { return std::exchange(m_storePrompts, {}); }
    [[nodiscard]] std::vector<StoreResultMessage> takeStoreResults() { return std::exchange(m_storeResults, {}); }
    // Vibrations for this device: from the server's scripts and from client scripts.
    [[nodiscard]] std::vector<runtime::Vibration> takeVibrations();
    void answerStore(std::uint32_t prompt, bool yes);
    // The music this player should hear.
    [[nodiscard]] runtime::MusicState music() const;

private:
    struct Predicted {
        scene::Transform transform;
        scene::KinematicBody body;
        std::optional<scene::BoxCollider> box;
        std::optional<scene::CircleCollider> circle;
        std::optional<scene::CapsuleCollider> capsule;
        std::optional<scene::PolygonCollider> polygon;
        std::optional<scene::PlatformerController> platformer;
        std::optional<scene::TopDownController> topDown;
        Vec2 spawnPoint;
        bool flipX = false;
        std::vector<physics::SolidOwner> ignored; // solids that are not in its way

        [[nodiscard]] scene::ColliderSet colliders() const;
    };

    GameClient(const runtime::LoadedGame& game, std::unique_ptr<INetEndpoint> endpoint, const ClientOptions& options);

    void handleMessage(const std::vector<std::uint8_t>& data, double now);
    void handleSnapshot(const std::vector<std::uint8_t>& data, double now);
    void handleSounds(const std::vector<std::uint8_t>& data);
    void releaseSounds(double renderTick);
    void animateAvatars(float dt, scene::Entity own);
    void setDisconnected(std::string why);
    void sendInputs();
    void reconcile(const WorldState& newest, std::uint32_t lastInputSequence);
    void step(Predicted& p, const runtime::InputFrame& input) const;
    void rebuildCollision();
    [[nodiscard]] NetId ownNetId(const WorldState& state) const;
    [[nodiscard]] double serverTickAt(double now) const;

    runtime::LoadedGame m_loaded;
    std::unique_ptr<INetEndpoint> m_endpoint;
    ClientOptions m_options;
    runtime::ActionSet m_actions;
    runtime::CharacterActions m_characterActions;
    int m_tickRate = 60;
    int m_snapshotInterval = 2;
    Vec2 m_viewSize;
    float m_viewZoom = 1.0f;

    Status m_status = Status::Connecting;
    std::string m_statusText = "Connecting...";
    std::string m_resumeKey;        // from the Welcome
    std::uint32_t m_disconnectCode = 0;
    double m_lastHeard = -1.0;
    bool m_away = false;
    bool m_joinedOnce = false;
    bool m_resumed = false;         // the last Welcome put us back in our place
    int m_reconnects = 0;
    double m_startTime = -1.0;
    PeerId m_server = kNoPeer;
    runtime::PlayerId m_player = runtime::kNoPlayer;
    std::string m_serverName;

    NetIdMap m_ids;
    WorldState m_initial;
    std::uint64_t m_contentHash = 0;
    std::uint32_t m_epoch = 0;
    std::map<std::uint32_t, WorldState> m_states; // received, by tick (this epoch)
    NetGameState m_game;

    scene::Scene m_view;   // what is drawn
    SceneReplica m_viewReplica;
    scene::Scene m_latest; // the newest snapshot, for prediction collision
    SceneReplica m_latestReplica;
    physics::CollisionWorld m_collision;
    runtime::SceneSolids m_solids; // the solids in m_collision
    std::uint64_t m_tilemapHash = 0;
    Rect m_worldBounds{};

    // Time: server ticks are estimated from snapshot arrival times.
    bool m_haveClock = false;
    double m_clockOffset = 0.0; // server tick = now * tickRate + offset
    double m_lastViewTime = -1.0;
    double m_viewSeconds = -1.0; // viewTime()

    // Input and prediction.
    std::uint32_t m_sequence = 0;
    struct PendingInput {
        std::uint32_t sequence;
        runtime::InputFrame frame;
    };
    std::deque<PendingInput> m_pending;
    std::optional<Predicted> m_predicted;
    // Where the prediction was a tick before (smooth movement draws between
    // the two), moved with every correction as the prediction is.
    std::optional<Vec2> m_predictedBefore;
    Vec2 m_smoothing{}; // visual offset that decays after a correction

    // Avatars that move are posed here, from what the view shows (the own character: from
    // its prediction), so their legs match where they are drawn; snapshots arrive late.
    struct AvatarMotion {
        std::string facing;
        int pose = 0;
        float time = 0.0f;
        std::uint32_t seen = 0;
    };
    std::unordered_map<Guid, AvatarMotion> m_avatarMotion;
    std::uint32_t m_avatarFrame = 0;

    // Sounds waiting for the view to catch up, and those that are due.
    struct PendingSound {
        std::uint32_t tick;
        NetSound sound;
    };
    std::deque<PendingSound> m_pendingSounds;
    std::vector<runtime::SoundEvent> m_dueSounds;
    std::vector<StorePromptMessage> m_storePrompts;
    std::vector<StoreResultMessage> m_storeResults;
    std::vector<runtime::Vibration> m_vibrations;

    // Client scripts (docs/client-scripts.md) over view(), and messages to the
    // server that wait until we have joined.
    struct ScriptContext;
    std::unique_ptr<ScriptContext> m_scriptContext;
    std::unique_ptr<runtime::ClientScripts> m_clientScripts;
    std::vector<scripting::RemoteMessage> m_unsentMessages;
    std::vector<runtime::ChatLine> m_chat; // arrived, not yet taken
    bool m_viewApplied = false; // view() has shown the world at least once

    ClientStats m_stats;
    std::vector<NetEvent> m_events;
};

} // namespace px::net
