#pragma once

#include "px/core/Result.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/net/GameShare.hpp"
#include "px/net/Lan.hpp"
#include "px/net/PlayerStore.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Replication.hpp"
#include "px/net/Transport.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/Chat.hpp"
#include "px/runtime/GameSession.hpp"

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <memory>
#include <string>
#include <vector>

// The authoritative side of a multiplayer game (docs/multiplayer.md). It
// runs the only real simulation, fed with each player's input frames, and
// sends every client snapshots of the result. Clients never send state.
namespace px::net {

struct ServerOptions {
    std::string name = "Project Pixel server";
    std::size_t maxPlayers = 8;
    int snapshotInterval = 2;            // ticks between snapshots (2 = 30 per second at 60 ticks)
    double restartDelaySeconds = 8.0;    // after the level is complete; negative: never restart
    double helloTimeoutSeconds = 5.0;    // a connection must introduce itself within this time
    std::size_t inputBufferFrames = 2;   // frames a client's input is kept ahead, to absorb jitter
    std::size_t maxInputBufferFrames = 8; // the buffer grows up to this for clients with uneven links
    std::uint64_t seed = 1;              // session randomness (math.random)

    // Platform servers (docs/platform.md#joining-a-game): every player must
    // present a connect token signed with this key for this session; their
    // name and account come from the token.
    std::optional<crypto::PublicKey> platformKey;
    std::string sessionId;
    // Saved player data (nullptr: none is loaded or saved).
    std::shared_ptr<IPlayerStore> playerStore;
    // Leaderboard scores (nullptr: in memory, for this server's life).
    std::shared_ptr<runtime::ILeaderboardStore> leaderboards;
    // Purchases (docs/store.md). nullptr: test purchases in memory (nothing is charged).
    std::shared_ptr<runtime::IStore> store;
    double saveIntervalSeconds = 30.0;
    double loadTimeoutSeconds = 15.0;
    // The server's long-lived key for encrypted traffic (Secure.hpp): the
    // platform gives its servers one and tells players to expect it. Without
    // one, traffic is still encrypted but players cannot check the server.
    std::optional<crypto::KeyExchangeKey> identity;
    // Chat (docs/chat.md): words to hide besides the built-in list (the
    // platform's blocked-words.txt), and where reports go (nullptr: the log).
    std::string blockedWords;
    std::shared_ptr<runtime::IChatReports> chatReports;
    // Games on the network (docs/multiplayer.md#games-on-your-network): the
    // players' download, given to players who do not have the game (nullptr:
    // not given), and the answer to the launcher's search, which the server
    // keeps up to date (nullptr: none; pass the same beacon to listenUdp).
    // Platform servers use neither.
    std::shared_ptr<const SharedGame> sharedGame;
    std::shared_ptr<LanBeacon> lanBeacon;
    // Staying connected (docs/multiplayer.md#staying-connected): a player
    // whose connection is lost (not one who leaves) keeps their place this
    // long: their character stands still and is shown as away, and when they
    // connect again (the resume key from their Welcome, or on platform
    // servers their account) they are back in it. 0: no place is kept.
    double holdSeconds = 60.0;
};

struct ServerClientInfo {
    PeerId peer = kNoPeer;
    runtime::PlayerId player = runtime::kNoPlayer; // kNoPlayer while their data loads
    std::string name;
    std::string userId; // platform account (empty without a platform)
    std::string address;          // empty while away without a connection
    bool away = false;            // app in the background, or connection lost and place kept
    PeerStats stats;
    std::size_t queuedInputs = 0;
    std::size_t inputBuffer = 0;   // frames currently kept ahead for this client
    std::uint64_t inputStalls = 0; // ticks the client's input had not arrived in time
};

class GameServer {
public:
    // `endpoint` must be a listening endpoint (it is owned by the server).
    [[nodiscard]] static Result<std::unique_ptr<GameServer>> create(const runtime::LoadedGame& game,
                                                                   std::unique_ptr<INetEndpoint> endpoint,
                                                                   const ServerOptions& options = {});
    ~GameServer();
    GameServer(const GameServer&) = delete;
    GameServer& operator=(const GameServer&) = delete;

    // One server tick: reads the network, runs one simulation tick with each
    // player's input, restarts the level when due, sends snapshots.
    void tick();
    // Tells every client the server is closing and disconnects them.
    void shutdown();

    [[nodiscard]] runtime::GameSession& session() { return *m_session; }
    [[nodiscard]] const runtime::GameSession& session() const { return *m_session; }
    [[nodiscard]] std::uint32_t epoch() const { return m_epoch; }
    [[nodiscard]] int tickRate() const { return m_tickRate; }
    [[nodiscard]] std::uint64_t contentHash() const { return m_contentHash; }
    [[nodiscard]] std::vector<ServerClientInfo> clients() const;
    [[nodiscard]] std::size_t playerCount() const;
    [[nodiscard]] std::uint64_t ticksRun() const { return m_ticksRun; }
    [[nodiscard]] std::size_t lastSnapshotBytes() const { return m_lastSnapshotBytes; }

private:
    struct Client {
        PeerId peer = kNoPeer;
        bool joined = false;
        std::uint64_t connectedAtTick = 0;
        runtime::PlayerId player = runtime::kNoPlayer;
        std::string name;
        std::string userId;          // platform account
        std::string avatar;          // their look (from the platform's ticket, else their Hello)
        bool loading = false;        // waiting for saved data before joining
        std::uint64_t loadStarted = 0;
        std::map<std::uint32_t, runtime::InputFrame> inputs; // by sequence number
        std::uint32_t lastSequence = 0; // newest input used
        bool inputStarted = false;
        runtime::InputFrame lastFrame;
        std::uint32_t ackEpoch = 0;
        std::uint32_t ackTick = 0;
        std::uint64_t stalls = 0;
        std::size_t bufferTarget = 0;      // frames kept ahead; grows when input arrives unevenly
        std::uint64_t lastStallTick = 0;
        // Script messages (Events.toServer) in the current second.
        std::uint64_t messageWindowTick = 0;
        int messagesInWindow = 0;
        // Chat (docs/chat.md): accounts they blocked (from the platform's
        // ticket), and their reports in the current minute.
        std::vector<std::string> blocked;
        std::uint64_t reportWindowTick = 0;
        int reportsInWindow = 0;
        // Getting the game from this server before saying Hello.
        bool downloading = false;
        std::uint64_t downloadStartTick = 0;
        std::string resumeKey; // given in the Welcome: coming back after a lost connection
        bool away = false;     // their app is in the background
    };
    // A player whose connection was lost: their place, kept for holdSeconds.
    struct Held {
        runtime::PlayerId player = runtime::kNoPlayer;
        std::string name;
        std::string userId;
        std::string avatar;
        std::string resumeKey;
        std::vector<std::string> blocked;
        std::uint64_t sinceTick = 0;
    };

    GameServer(const runtime::LoadedGame& game, std::unique_ptr<INetEndpoint> endpoint, const ServerOptions& options);

    [[nodiscard]] Status startSession();
    void receive();
    void handleMessage(Client& client, const std::vector<std::uint8_t>& data);
    void handleStoreAnswer(Client& client, const std::vector<std::uint8_t>& data);
    void handleToServer(Client& client, const std::vector<std::uint8_t>& data);
    void sendScriptMessages();
    void handleChatSay(Client& client, const std::vector<std::uint8_t>& data);
    void handleChatReport(Client& client, const std::vector<std::uint8_t>& data);
    void sendChat();
    void chatNotice(const Client& client, std::string text);
    void sendStore();
    void sendVibrations();
    void handleHello(Client& client, const std::vector<std::uint8_t>& data);
    void handlePackageRequest(Client& client, const std::vector<std::uint8_t>& data);
    void describeToLan();
    void handleInput(Client& client, const std::vector<std::uint8_t>& data);
    void completeJoin(Client& client, runtime::PlayerData data,
                      std::optional<std::vector<scripting::PlayerGroup>> groups = std::nullopt);
    void pollLoads();
    void saveChangedData(bool now);
    void reject(Client& client, DisconnectReason reason, const std::string& text);
    // `lost`: the connection broke (not a goodbye or a refusal): the place is kept.
    void dropClient(PeerId peer, const char* why, bool lost = false);
    // Puts `client` back in a kept place (or the place of a connection it replaces).
    void resume(Client& client, Held held, bool replaced);
    void expireHeld();
    void handleAway(Client& client, const std::vector<std::uint8_t>& data);
    void applyInputs();
    void restartLevel();
    void sendSnapshots();
    void sendSounds();
    [[nodiscard]] NetGameState gameState() const;
    [[nodiscard]] runtime::PlayerId allocatePlayerId();
    [[nodiscard]] std::string uniqueName(std::string wanted) const;

    runtime::LoadedGame m_game;
    std::unique_ptr<INetEndpoint> m_endpoint;
    ServerOptions m_options;
    int m_tickRate = 60;
    std::uint32_t m_actionMask = 0; // bits of the defined input actions
    std::unique_ptr<runtime::GameSession> m_session;
    NetIdMap m_ids;
    WorldState m_initial; // the prepared start scene (snapshot baseline 0)
    std::uint64_t m_contentHash = 0;
    std::deque<WorldState> m_history; // recent snapshots of this epoch, oldest first
    std::uint32_t m_epoch = 1;
    std::map<PeerId, Client> m_clients;
    runtime::PlayerId m_nextPlayer = 1;
    std::uint64_t m_ticksRun = 0;
    int m_restartCountdown = -1;
    std::size_t m_lastSnapshotBytes = 0;
    std::vector<NetEvent> m_events;
    std::map<std::string, std::int64_t> m_usedNonces; // connect tokens seen, until they expire
    std::set<std::string> m_unsaved;                  // accounts whose data changed since the last save
    std::string m_identityText;                       // encodeServerKey of the identity, for the LAN answer
    std::vector<Held> m_held;                         // places kept for players whose connection was lost
    std::uint64_t m_lastSaveTick = 0;
};

} // namespace px::net
