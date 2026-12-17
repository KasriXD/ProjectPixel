#pragma once

#include "px/core/Guid.hpp"
#include "px/core/Result.hpp"
#include "px/physics/CollisionWorld.hpp"
#include "px/project/Animation.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/Chat.hpp"
#include "px/runtime/ClientScripts.hpp"
#include "px/runtime/Input.hpp"
#include "px/runtime/Leaderboards.hpp"
#include "px/runtime/Store.hpp"
#include "px/runtime/PlayerData.hpp"
#include "px/runtime/Movement.hpp"
#include "px/scene/Scene.hpp"
#include "px/scripting/ScriptHost.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/scripting/ScriptSystem.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace px::runtime {

struct GameEvent {
    enum class Type {
        ScoreChanged,     // value = new score
        ObjectiveChanged, // text = objective
        LevelCompleted,   // text = completion message
        PlayerRespawned,  // entity = the player
        ScriptError,      // text = description
        ScriptEvent,      // text = "name: value" of a custom script event
    };
    Type type = Type::ScoreChanged;
    Guid entity;
    std::string text;
    int value = 0;
};

// Identifies a player in a multiplayer session. 0 means "no player".
using PlayerId = std::uint16_t;
inline constexpr PlayerId kNoPlayer = 0;

// A sound a script started this tick (docs/audio.md). Sounds are output:
// they never change the simulation.
struct SoundEvent {
    assets::AssetId sound;
    float volume = 1.0f;
    float pitch = 1.0f;
    Guid entity;                  // heard from this entity, following it (nil: not)
    std::optional<Vec2> position; // heard from this point
    PlayerId player = kNoPlayer;  // only this player hears it (kNoPlayer: everyone)
};

// What music plays (Sound.playMusic): nil sound is silence.
struct MusicState {
    assets::AssetId sound;
    float volume = 1.0f;
    float fadeSeconds = 1.0f; // how the change to it fades
    bool operator==(const MusicState&) const = default;
};

inline constexpr std::size_t kMaxSoundsPerTick = 32;

// Authoritative game state that is not part of the scene. In multiplayer
// this is what the server replicates to clients.
struct GameState {
    int score = 0;
    std::string objective;
    bool levelComplete = false;
    std::string completionMessage;
    int respawns = 0;
    int scriptErrors = 0;
    std::string lastScriptError; // for on-screen display in development builds
    MusicState music;            // everyone's music
};

struct SessionOptions {
    scripting::ScriptLimits scriptLimits;
    std::uint64_t seed = 1; // deterministic randomness (math.random in scripts)
    // Multiplayer (server) mode: the scene's Player entities become templates
    // (see extractPlayerTemplates) and players are added with addPlayer.
    bool multiplayer = false;
    // Content beyond the scene; startSession passes the game's.
    std::shared_ptr<const project::PrefabLibrary> prefabs;       // scripts can spawn these (World.spawn)
    std::shared_ptr<const project::AnimationLibrary> animations; // clips Animators play
    std::shared_ptr<const project::TilesetLibrary> tilesets;     // what tiles are (collision, tags)
    // Playing alone: the saved data every character shares (Studio keeps one
    // between plays). nullptr: a fresh, empty one.
    std::shared_ptr<PlayerData> localData;
    // Leaderboard scores (Leaderboard.submit). nullptr: a fresh store in memory.
    std::shared_ptr<ILeaderboardStore> leaderboards;
    // Purchases (Store.prompt, docs/store.md). nullptr: a MemoryStore (tests: nothing is charged).
    std::shared_ptr<IStore> store;
    // Playing alone: whose scores they are.
    std::string localPlayerName = "You";
    // Playing alone: the avatar the player's character wears (docs/avatars.md);
    // empty: the scene's own look.
    std::string localAvatar;
    // Chat (docs/chat.md): words to hide besides the built-in list (the
    // platform's blocked-words.txt), and the local player's name playing alone.
    std::string blockedWords;
    std::string localName = "You";
};

// Entities scripts may create in one tick (World.spawn; a prefab's
// descendants count too). The scene as a whole is limited to
// project::kMaxEntitiesPerScene.
inline constexpr std::size_t kMaxSpawnedEntitiesPerTick = 1000;

inline constexpr std::size_t kMaxPlayers = 64;
inline constexpr std::size_t kMaxPlayerNameLength = 24;

struct PlayerSlot {
    PlayerId id = kNoPlayer;
    std::string name;
    ChatRateLimit chatLimit;        // docs/chat.md
    std::deque<std::string> said;   // their last chat lines, for reports
    InputFrame input;               // this tick's input
    scene::Entity character;        // their copy of a Player template (null if the scene has none)
    PlayerData data;                // saved data (Data.get / Data.set)
    std::vector<scripting::PlayerGroup> groups; // Groups.of: from the platform, else the project's test groups
    bool dataChanged = false;       // since takeChangedPlayerData
    std::string account;            // leaderboard identity: the platform account, else the name
    std::optional<MusicState> music; // their own music instead of everyone's (Sound.playMusicFor)
    std::string avatar{};           // their look (docs/avatars.md); empty: the game's
    std::string spawnTeam{};        // the team whose start they spawned at (docs/teams.md)
    bool away = false;              // their app is in the background or their connection is lost
};

// A message from the server's scripts to a player's client scripts
// (Events.toPlayer, Events.toAllPlayers; docs/client-scripts.md).
struct PlayerMessage {
    PlayerId to = kNoPlayer; // kNoPlayer: every player
    scripting::RemoteMessage message;
};

class ClientScripts;
struct LocalClient;

// A question for a player (Store.prompt): the program running the game shows
// it, with the price, and passes the answer to answerPurchase.
struct PurchasePrompt {
    std::uint32_t id = 0;
    PlayerId player = kNoPlayer; // playing alone: kNoPlayer
    std::string product;
    std::string name;
    std::string description;
    std::int64_t price = 0;
    project::ProductKind kind = project::ProductKind::Pass;
    bool test = false; // nothing is charged (Studio, playing alone)
};

// How a purchase ended, for the player who answered.
struct PurchaseNotice {
    std::uint32_t prompt = 0;
    PlayerId player = kNoPlayer;
    bool ok = false;
    std::string text; // "You bought VIP." or why not
};

// The scene's Player entities, removed from it to be copied for each player.
struct PlayerTemplates {
    struct Entry {
        scene::Entity root; // in `scene`
        Vec2 spawn;         // world position the template had
    };
    scene::Scene scene;
    std::vector<Entry> entries; // in scene order
};

// Removes every entity with a Player component (with its children; a
// Player inside another Player's subtree goes with it) from `scene` and
// returns them. Deterministic: clients do the same to the same scene.
[[nodiscard]] PlayerTemplates extractPlayerTemplates(scene::Scene& scene);

// What Shared and Server Vault hold (docs/game-structure.md): while a game
// runs it is not in the world; scripts copy objects out with World.spawn.
struct PlaceStorage {
    scene::Scene scene;                 // the contents, with their ids
    std::vector<scene::Entity> objects; // the top-level ones (Shared's first), in `scene`
    // The first top-level object of that name (kNullEntity if none).
    [[nodiscard]] scene::Entity find(std::string_view name) const;
    [[nodiscard]] std::vector<std::string> names() const;
};

// Takes what Shared and Server Vault hold out of the scene (the services stay,
// empty) and puts the services after the World's entities, in order. Every
// program that runs a scene does this first, so servers and clients agree on
// the world. Scenes without services are left as they are.
[[nodiscard]] PlaceStorage takeStorage(scene::Scene& scene);

// One running instance of a game: a scene plus the systems that simulate it.
// Advances only in fixed ticks and has no graphics dependencies, so the same
// code runs in a client, in tests, and (later) on a dedicated server.
//
// Each tick runs these phases in order (docs/scripting.md#execution-order):
//   1. scripts: Start (new instances), PlayerLeft/PlayerJoined, then Tick
//   2. moving solids carry the bodies standing on them
//   3. platformer controllers, 4. kinematic movement
//   5. trigger enter/exit events to scripts
//   6. kill plane, 7. animation (SpriteAnimation, Animator), 8. cameras
// After each script phase, destroyed entities are removed and queued
// script events are delivered.
class GameSession final : private scripting::IScriptHost {
public:
    [[nodiscard]] static Result<std::unique_ptr<GameSession>> create(
        const project::ProjectManifest& project, scene::Scene scene,
        std::shared_ptr<const scripting::ScriptLibrary> scripts, const SessionOptions& options = {});
    ~GameSession() override;
    GameSession(const GameSession&) = delete;
    GameSession& operator=(const GameSession&) = delete;

    // Advances the simulation by exactly one fixed step. Playing alone,
    // every character reads `input`. In multiplayer each character reads
    // its player's input (setPlayerInput) and `input` is ignored.
    void tick(const InputFrame& input);
    // Multiplayer: the same, using each player's input.
    void tick() { tick(InputFrame{}); }

    // --- Multiplayer -------------------------------------------------------------------
    [[nodiscard]] bool multiplayer() const { return m_multiplayer; }
    // Adds a player with a free id: copies a Player template (players take
    // turns over the templates) to its spawn point. Their character's scripts
    // start, and PlayerJoined is delivered, in the next tick.
    // `data` is the player's saved data (loaded from the platform).
    // `account`: their platform account id (leaderboards); empty: the name.
    // `avatar`: their look (docs/avatars.md), worn by the Avatars in their character.
    [[nodiscard]] Result<scene::Entity> addPlayer(PlayerId id, std::string name, PlayerData data = {},
                                                  std::string account = {}, std::string avatar = {});
    // The look of a player's character (the Avatars inside it that wear the player's look).
    void setCharacterAvatar(scene::Entity character, std::string_view look);
    // Removes a player: PlayerLeft is delivered and their character is
    // destroyed at the start of the next tick. Unknown ids are ignored.
    void removePlayer(PlayerId id);
    // Away (docs/multiplayer.md#staying-connected): their character stands
    // still, Player.away is set, and PlayerAway (or PlayerBack) is delivered
    // in the next tick. Unknown ids and no change are ignored.
    void setPlayerAway(PlayerId id, bool away);
    // The groups a player is in (Groups.of), from the platform; until this is
    // called a player is in the project's test groups. Unknown ids are ignored.
    void setPlayerGroups(PlayerId id, std::vector<scripting::PlayerGroup> groups);
    void setPlayerInput(PlayerId id, const InputFrame& input);
    [[nodiscard]] std::span<const PlayerSlot> players() const { return m_players; }
    [[nodiscard]] const PlayerSlot* findPlayer(PlayerId id) const;
    // Players whose saved data scripts changed since the last call.
    [[nodiscard]] std::vector<PlayerId> takeChangedPlayerData();
    // Playing alone: the shared saved data.
    [[nodiscard]] const std::shared_ptr<PlayerData>& localData() const { return m_localData; }
    [[nodiscard]] const std::shared_ptr<ILeaderboardStore>& leaderboards() const { return m_leaderboards; }

    // --- The store (docs/store.md) ---------------------------------------------------------
    // Questions scripts asked since the last call; show each to its player.
    [[nodiscard]] std::vector<PurchasePrompt> takePurchasePrompts();
    // The player's answer to a question. False when they have no such open question.
    bool answerPurchase(PlayerId player, std::uint32_t prompt, bool yes);
    // How purchases ended since the last call (show each to its player).
    [[nodiscard]] std::vector<PurchaseNotice> takePurchaseNotices();
    [[nodiscard]] const std::shared_ptr<IStore>& store() const { return m_store; }

    // --- Client scripts (docs/client-scripts.md) ---------------------------------------------
    // Multiplayer: a message from a player's client scripts (Events.toServer),
    // delivered to the server's scripts in the next tick. Messages that break
    // the limits (scripting::checkRemoteMessage) are dropped.
    void receiveFromPlayer(PlayerId id, scripting::RemoteMessage message);
    // Multiplayer: messages for the players' client scripts since the last call.
    [[nodiscard]] std::vector<PlayerMessage> takeMessagesToPlayers();
    // Playing alone: the player's client scripts, which run in each tick
    // after the world has moved (nullptr when the game has none).
    [[nodiscard]] ClientScripts* clientScripts() { return m_client.get(); }

    // --- Chat (docs/chat.md) ---------------------------------------------------------------------
    // A player says something (kNoPlayer: the local player, playing alone):
    // checked against the game's chat settings and the rate limit, cleaned,
    // passed to the scripts (Chat.onMessage) and to everyone. The error, if
    // any, is why it was not sent (for that player only).
    [[nodiscard]] Status say(PlayerId from, std::string_view text);
    // Chat lines since the last call, and who gets each.
    [[nodiscard]] std::vector<ChatDelivery> takeChat();
    // Vibrations scripts asked for since the last call (playing alone: this
    // device's; on a server: to send to players).
    [[nodiscard]] std::vector<Vibration> takeVibrations() { return std::exchange(m_vibrations, {}); }
    // What a player said lately (for reports), oldest first.
    [[nodiscard]] std::vector<std::string> recentChat(PlayerId id) const;
    [[nodiscard]] const project::ChatSettings& chatSettings() const { return m_chatSettings; }

    [[nodiscard]] scene::Scene& scene() { return m_scene; }
    [[nodiscard]] const scene::Scene& scene() const { return m_scene; }
    [[nodiscard]] const project::PrefabLibrary* prefabs() const { return m_prefabs.get(); }
    // World.spawn, also for tools and tests. See IScriptHost::spawnPrefab.
    [[nodiscard]] Result<scene::Entity> spawn(std::string_view prefab, Vec2 position,
                                              scene::Entity parent = scene::kNullEntity) {
        return spawnPrefab(prefab, position, parent);
    }
    [[nodiscard]] const GameState& state() const { return m_state; }
    // Events raised during the most recent tick.
    [[nodiscard]] const std::vector<GameEvent>& events() const { return m_events; }
    // Sounds scripts started during the most recent tick.
    [[nodiscard]] const std::vector<SoundEvent>& sounds() const { return m_sounds; }
    // The music `player` hears: their own, else everyone's (playing alone: kNoPlayer).
    [[nodiscard]] const MusicState& musicFor(PlayerId player) const;
    [[nodiscard]] const ActionSet& actions() const { return m_actions; }
    [[nodiscard]] const physics::CollisionWorld& collisionWorld() const { return m_collision; }
    [[nodiscard]] scripting::ScriptSystem& scripts() { return *m_scripts; }

    [[nodiscard]] std::uint64_t tickCount() const override { return m_tick; }
    [[nodiscard]] float fixedDelta() const { return m_dt; }
    // How much of the world the player's screen shows (game pixels): the
    // project's resolution, or larger on screens shaped unlike it with
    // "fit": "expand" (docs/input-devices.md#screen-shapes). Cameras follow it.
    void setViewSize(Vec2 size) { m_viewSize = size; }
    [[nodiscard]] Vec2 viewSize() const { return m_viewSize; }
    // The world shown this many times larger on this screen (zoom per screen
    // size, docs/cameras.md#phones): the cameras keep their bounds with it.
    void setViewZoom(float zoom) { m_viewZoom = zoom > 0.0f ? zoom : 1.0f; }
    [[nodiscard]] float viewZoom() const { return m_viewZoom; }
    [[nodiscard]] double elapsedSeconds() const { return static_cast<double>(m_tick) * m_dt; }

    // First entity with a Player component, or kNullEntity.
    [[nodiscard]] scene::Entity player() const;
    // The character of a player, or kNullEntity.
    [[nodiscard]] scene::Entity characterOf(PlayerId id) const;
    // Union of all tilemap bounds (used for camera limits); empty if none.
    [[nodiscard]] const Rect& worldBounds() const { return m_worldBounds; }

private:
    GameSession(const project::ProjectManifest& project, scene::Scene scene);

    void buildStaticCollision();
    void deliverPlayerChanges();
    void deliverPlayerMessages();
    // Multiplayer: the team a joining player is put on, and the template they spawn from.
    [[nodiscard]] std::string teamForNewPlayer() const;
    [[nodiscard]] Status startClientScripts(const project::ProjectManifest& project,
                                            std::shared_ptr<const scripting::ScriptLibrary> scripts,
                                            const SessionOptions& options, scene::ModuleTable modules);
    [[nodiscard]] Vec2 freeSpawnPoint(scene::Entity character, Vec2 wanted) const;
    [[nodiscard]] const InputFrame& inputFor(scene::Entity entity) const;
    void flushPhase();
    void flushCreated();
    void flushDestroyed();
    void updateMovingSolids();
    void updatePlatformers();
    void updateTopDown();
    void moveKinematicBodies();
    void updatePhysicsBodies();
    // A character walked into a pushable PhysicsBody: move it, then the character after it.
    void pushBody(scene::Entity pusher, scene::KinematicBody& body, Vec2 wanted, const physics::MoveResult& first);
    [[nodiscard]] scene::Entity solidEntity(physics::SolidOwner owner) const;
    // Moves a pushable body sideways by up to `dx` (less when heavy), pushing the ones it meets; how far it went.
    float shove(scene::Entity target, float dx, int depth);
    void updateTriggers();
    void updateKillPlane();
    void updateAnimations();
    void updateCameras(float dt);
    void updateAvatars();
    void deliverPurchases();
    struct Buyer {
        PlayerId id = kNoPlayer;
        std::string account;
    };
    [[nodiscard]] Result<Buyer> buyerOf(scene::Entity player) const;
    [[nodiscard]] Result<const project::ProductDef*> findProduct(std::string_view product) const;

    // IScriptHost
    int findAction(std::string_view name) const override;
    std::vector<std::string> actionNames() const override;
    bool actionHeld(int action) const override;
    bool actionPressed(int action) const override;
    bool actionHeldBy(scene::Entity character, int action) const override;
    bool actionPressedBy(scene::Entity character, int action) const override;
    void addScore(int amount) override;
    int score() const override { return m_state.score; }
    void setObjective(std::string text) override;
    std::string objective() const override { return m_state.objective; }
    void completeLevel(std::string message) override;
    bool respawnPlayer(scene::Entity entity) override;
    double timeSeconds() const override { return elapsedSeconds(); }
    void requestDestroy(scene::Entity entity) override;
    Result<scene::Entity> spawnPrefab(std::string_view prefab, Vec2 position, scene::Entity parent) override;
    std::vector<std::string> prefabNames() const override;
    assets::AssetId findAnimation(std::string_view name) const override;
    std::string animationName(assets::AssetId clip) const override;
    std::vector<std::string> animationNames() const override;
    const std::vector<std::string>* tileTags(assets::AssetId tileset, Vec2 tileSize, int tile) const override;
    Result<std::optional<scene::ScriptValue>> playerDataGet(scene::Entity player, std::string_view key) const override;
    Status playerDataSet(scene::Entity player, std::string_view key, std::optional<scene::ScriptValue> value) override;
    Result<std::vector<scripting::PlayerGroup>> playerGroups(scene::Entity player) const override;
    [[nodiscard]] const PlayerData* dataOf(scene::Entity player) const;
    Result<bool> leaderboardSubmit(scene::Entity player, std::string_view board, double score) override;
    Result<std::optional<scripting::LeaderboardRow>> leaderboardEntry(scene::Entity player,
                                                                      std::string_view board) const override;
    Result<std::vector<scripting::LeaderboardRow>> leaderboardTop(std::string_view board,
                                                                  std::size_t count) const override;
    Result<bool> storeOwns(scene::Entity player, std::string_view product) const override;
    Result<bool> storePrompt(scene::Entity player, std::string_view product) override;
    Result<std::int64_t> storePrice(std::string_view product) const override;
    // The board and who `player` is on it, or an error for the script author.
    struct Scorer {
        const project::LeaderboardDef* board = nullptr;
        std::string account;
        std::string name;
    };
    [[nodiscard]] Result<Scorer> scorer(scene::Entity player, std::string_view board) const;
    [[nodiscard]] Result<const project::LeaderboardDef*> findBoard(std::string_view board) const;
    assets::AssetId findSound(std::string_view name) const override;
    std::string soundName(assets::AssetId sound) const override;
    assets::AssetId findAsset(assets::AssetType type, std::string_view name) const override;
    std::string assetName(assets::AssetId id) const override;
    std::vector<std::string> assetNames(assets::AssetType type) const override;
    void tilemapsChanged() override { m_staticCollisionDirty = true; }
    std::optional<RayResult> raycast(Vec2 from, Vec2 to, scene::Entity ignore, bool solidsOnly) const override;
    std::optional<std::vector<Vec2>> findPath(Vec2 from, Vec2 to, Vec2 size, int maxNodes, bool diagonal) const override;
    std::vector<std::string> soundNames() const override;
    Status playSound(const scripting::SoundRequest& request) override;
    Status playMusic(scene::Entity player, assets::AssetId sound, float volume, float fadeSeconds) override;
    assets::AssetId music() const override { return m_state.music.sound; }
    Status sendToPlayers(scene::Entity player, scripting::RemoteMessage message) override;
    Status chatSend(scene::Entity player, std::string_view text) override;
    Vec2 moveInput() const override;
    Vec2 moveInputBy(scene::Entity character) const override;
    Status vibrate(scene::Entity player, float strength, float seconds) override;
    void scriptLog(log::Level level, std::string_view script, std::string_view message) override;
    void scriptError(const scripting::ScriptError& error) override;
    void scriptEvent(std::string_view name, std::string_view valueText) override;

    struct TriggerPair {
        scene::Entity trigger;
        scene::Entity other;
        bool operator==(const TriggerPair&) const = default;
    };
    struct SolidState {
        scene::Entity entity;
        Vec2 position;
    };

    scene::Scene m_scene;
    ActionSet m_actions;
    CharacterActions m_characterActions;
    Vec2 m_viewSize;
    float m_viewZoom = 1.0f;
    float m_dt;
    std::uint64_t m_tick = 0;
    InputFrame m_input; // shared input: the local player's, or (multiplayer) every player's combined
    bool m_multiplayer = false;
    PlayerTemplates m_templates;
    PlaceStorage m_storage; // Shared's and Server Vault's objects (World.spawn)
    std::vector<PlayerSlot> m_players;          // in join order
    std::shared_ptr<PlayerData> m_localData;    // playing alone
    std::vector<project::LeaderboardDef> m_boards;
    std::vector<scripting::PlayerGroup> m_testGroups; // project.json testGroups
    std::shared_ptr<ILeaderboardStore> m_leaderboards;
    std::string m_localPlayerName;
    std::uint64_t m_submitTick = 0;
    int m_submitsThisTick = 0;
    std::vector<project::ProductDef> m_products;
    std::shared_ptr<IStore> m_store;
    struct OpenPurchase {
        std::uint32_t id = 0;
        PlayerId player = kNoPlayer;
        std::string account;
        std::string product;
        bool buying = false; // answered yes; waiting for the store
    };
    std::vector<OpenPurchase> m_purchases;
    std::vector<PurchasePrompt> m_newPrompts;
    std::vector<PurchaseNotice> m_notices;
    std::uint32_t m_nextPrompt = 1;
    int m_promptsThisTick = 0;
    std::vector<scene::Entity> m_pendingJoins;  // characters whose PlayerJoined is due
    std::vector<scene::Entity> m_pendingLeaves; // characters whose PlayerLeft is due
    std::vector<std::pair<scene::Entity, bool>> m_pendingAway; // characters whose PlayerAway (true) / PlayerBack is due
    physics::CollisionWorld m_collision;
    Rect m_worldBounds{};
    GameState m_state;
    std::vector<GameEvent> m_events;
    std::vector<SoundEvent> m_sounds;
    std::vector<std::pair<std::string, assets::AssetId>> m_soundAssets; // the project's sounds by name
    struct NamedAsset {
        assets::AssetType type;
        std::string name;
        assets::AssetId id;
    };
    std::vector<NamedAsset> m_namedAssets; // every asset of the project, for scripts
    std::optional<MusicState> m_localMusic; // playing alone: Sound.playMusicFor the local character
    std::unique_ptr<scripting::ScriptSystem> m_scripts;
    // Playing alone: the player's client scripts and what they see of the session.
    std::unique_ptr<LocalClient> m_localClient;
    std::unique_ptr<ClientScripts> m_client;
    std::vector<std::pair<scene::Entity, scripting::RemoteMessage>> m_fromPlayers; // for the next tick
    std::vector<PlayerMessage> m_toPlayers;
    // Chat (docs/chat.md).
    project::ChatSettings m_chatSettings;
    TextFilter m_chatFilter;
    std::string m_localName;
    ChatRateLimit m_localChatLimit;
    std::deque<std::string> m_localSaid;
    std::vector<ChatDelivery> m_chat;
    std::vector<Vibration> m_vibrations;
    std::vector<scene::Entity> m_pendingDestroy;
    std::shared_ptr<const project::PrefabLibrary> m_prefabs;
    std::shared_ptr<const project::AnimationLibrary> m_animations;
    std::shared_ptr<const project::TilesetLibrary> m_tilesets;
    std::vector<scene::Entity> m_pendingCreated; // spawned roots whose scripts are created after the phase
    std::uint64_t m_spawnCount = 0;              // entities spawned so far (derives their ids)
    std::size_t m_spawnedThisTick = 0;
    bool m_staticCollisionDirty = false;         // a tilemap was spawned or destroyed
    std::vector<TriggerPair> m_triggerPairs;    // overlapping now, in a stable order
    std::vector<SolidState> m_solids;           // solid boxes and their positions last tick
    std::unordered_map<physics::SolidOwner, scene::Entity> m_solidOwners; // owner -> entity, for m_solids
};

} // namespace px::runtime
