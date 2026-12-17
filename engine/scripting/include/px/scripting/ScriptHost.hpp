#pragma once

#include "px/assets/AssetId.hpp"
#include "px/assets/AssetRegistry.hpp"
#include "px/core/Log.hpp"
#include "px/core/Math.hpp"
#include "px/core/Result.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Registry.hpp"
#include "px/scripting/ScriptTypes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace px::scripting {

// One line of a leaderboard (Leaderboard.top, Leaderboard.best).
// A group a player is in (docs/scripting.md#groups, ADR 0078).
struct PlayerGroup {
    std::int64_t id = 0;
    std::string name;
    std::string role; // the name of their role
    int rank = 0;     // 1-255; 255 is the owner
    bool operator==(const PlayerGroup&) const = default;
};
inline constexpr std::size_t kMaxPlayerGroups = 100;

struct LeaderboardRow {
    int rank = 0; // 1 = best; equal scores share a rank
    std::string name;
    double score = 0.0;
};

// A sound a script plays (Sound.play and friends, docs/audio.md).
// A message between a player's computer and the server (Events.toServer,
// Events.toPlayer; docs/client-scripts.md): a name and one simple value.
struct RemoteMessage {
    std::string name;
    std::optional<scene::ScriptValue> value; // nil when empty
};
// Limits on remote messages. A name is 1 to 64 characters, a string value at
// most 1000 bytes; a player's computer sends at most 30 a second, the server
// each player at most 60 a second.
inline constexpr std::size_t kRemoteNameMax = 64;
inline constexpr std::size_t kRemoteStringMax = 1000;
inline constexpr int kClientMessagesPerSecond = 30;
inline constexpr int kServerMessagesPerSecond = 60;
// Checks a message that arrived from elsewhere (an empty string when it is fine).
[[nodiscard]] std::string checkRemoteMessage(const RemoteMessage& message);

struct SoundRequest {
    assets::AssetId sound;
    float volume = 1.0f;
    float pitch = 1.0f;
    scene::Entity at;             // heard from this entity, following it (kNullEntity: not)
    std::optional<Vec2> position; // heard from this world point
    scene::Entity listener;       // only this player's character hears it (kNullEntity: everyone)
};

// Services the game runtime provides to scripts. The scripting module has
// no dependency on the runtime; GameSession implements this interface.
// Every script API call that touches game state goes through here, which is
// what lets the same scripts run in a local session or on a server.
class IScriptHost {
public:
    virtual ~IScriptHost() = default;

    // --- Input actions for this tick ----------------------------------------
    // Index of the action, or -1 if the project does not define it.
    [[nodiscard]] virtual int findAction(std::string_view name) const = 0;
    [[nodiscard]] virtual std::vector<std::string> actionNames() const = 0;
    [[nodiscard]] virtual bool actionHeld(int action) const = 0;
    [[nodiscard]] virtual bool actionPressed(int action) const = 0;
    // The same for one player's character (an entity with a Player component).
    // Playing alone every character reads the local input.
    [[nodiscard]] virtual bool actionHeldBy(scene::Entity /*character*/, int action) const {
        return actionHeld(action);
    }
    [[nodiscard]] virtual bool actionPressedBy(scene::Entity /*character*/, int action) const {
        return actionPressed(action);
    }
    // The move as a vector at most 1 long: a joystick's or stick's analog
    // move, or the move_* actions (docs/input-devices.md#analog-movement).
    [[nodiscard]] virtual Vec2 moveInput() const { return {}; }
    [[nodiscard]] virtual Vec2 moveInputBy(scene::Entity /*character*/) const { return moveInput(); }

    // --- Vibration (docs/input-devices.md#vibration) ---------------------------
    // The phone (or the gamepad) of `player`'s character, or everyone's
    // (kNullEntity; on a player's own computer, that one).
    [[nodiscard]] virtual Status vibrate(scene::Entity /*player*/, float /*strength*/, float /*seconds*/) {
        return makeError(ErrorCode::Unsupported, "nothing can vibrate here");
    }

    // --- Authoritative game state (authority realm only) ----------------------
    virtual void addScore(int amount) = 0;
    [[nodiscard]] virtual int score() const = 0;
    virtual void setObjective(std::string text) = 0;
    [[nodiscard]] virtual std::string objective() const { return {}; }
    virtual void completeLevel(std::string message) = 0;
    // Puts a Player entity back at its spawn point, as after falling off the
    // level. Returns false if the entity is not a player.
    virtual bool respawnPlayer(scene::Entity /*entity*/) { return false; }

    // --- Simulation time -------------------------------------------------------
    // Seconds of simulated time at the start of the current tick.
    [[nodiscard]] virtual double timeSeconds() const = 0;
    // The clock camera shakes start on (Camera.shake, docs/cameras.md#shake):
    // the game's time, or online on a player's device the time the world on
    // its screen is at.
    [[nodiscard]] virtual double cameraTime() const { return timeSeconds(); }
    [[nodiscard]] virtual std::uint64_t tickCount() const = 0;

    // --- Entities --------------------------------------------------------------
    // Destruction is deferred until the current phase ends.
    virtual void requestDestroy(scene::Entity entity) = 0;
    // Creates an instance of the prefab named `prefab` with its root at world
    // `position`, under `parent` (kNullEntity: a root entity). The entities
    // exist at once; their scripts start at the next tick. The error message
    // is shown to the script author.
    [[nodiscard]] virtual Result<scene::Entity> spawnPrefab(std::string_view /*prefab*/, Vec2 /*position*/,
                                                            scene::Entity /*parent*/) {
        return makeError(ErrorCode::Unsupported, "spawning is not available here");
    }
    // Names of the prefabs that can be spawned (for "did you mean" hints).
    [[nodiscard]] virtual std::vector<std::string> prefabNames() const { return {}; }

    // --- Animation clips, by asset name (nil / empty when unknown) ---------------
    [[nodiscard]] virtual assets::AssetId findAnimation(std::string_view /*name*/) const { return {}; }
    [[nodiscard]] virtual std::string animationName(assets::AssetId /*clip*/) const { return {}; }
    [[nodiscard]] virtual std::vector<std::string> animationNames() const { return {}; }

    // --- Physics queries (Physics.raycast) ---------------------------------------------
    struct RayResult {
        Vec2 point{};
        Vec2 normal{};
        float distance = 0.0f;
        scene::Entity entity; // null: tiles
    };
    // The first solid (and, unless `solidsOnly`, moving body) on the segment; never `ignore`.
    [[nodiscard]] virtual std::optional<RayResult> raycast(Vec2 /*from*/, Vec2 /*to*/, scene::Entity /*ignore*/,
                                                           bool /*solidsOnly*/) const {
        return std::nullopt;
    }

    // A way around walls for a body of `size` (Physics.findPath); nothing when there is none.
    [[nodiscard]] virtual std::optional<std::vector<Vec2>> findPath(Vec2 /*from*/, Vec2 /*to*/, Vec2 /*size*/,
                                                                    int /*maxNodes*/, bool /*diagonal*/) const {
        return std::nullopt;
    }

    // --- Assets by name (entity:get / entity:set of asset fields) --------------------
    [[nodiscard]] virtual assets::AssetId findAsset(assets::AssetType /*type*/, std::string_view /*name*/) const {
        return {};
    }
    [[nodiscard]] virtual std::string assetName(assets::AssetId /*id*/) const { return {}; }
    [[nodiscard]] virtual std::vector<std::string> assetNames(assets::AssetType /*type*/) const { return {}; }

    // --- Tiles -------------------------------------------------------------------------
    // A script changed tiles or tilemaps (World.setTile, entity:set): collision is rebuilt.
    virtual void tilemapsChanged() {}
    // Tags of a tile of the tileset image `tileset` (tiles of `tileSize`), or
    // nullptr when the image has no tileset.
    [[nodiscard]] virtual const std::vector<std::string>* tileTags(assets::AssetId /*tileset*/, Vec2 /*tileSize*/,
                                                                   int /*tile*/) const {
        return nullptr;
    }

    // --- Saved player data (authority realm only) ---------------------------------------
    // `player` is a character (an entity with a Player component). Errors are
    // shown to the script author.
    [[nodiscard]] virtual Result<std::optional<scene::ScriptValue>> playerDataGet(scene::Entity /*player*/,
                                                                                std::string_view /*key*/) const {
        return makeError(ErrorCode::Unsupported, "saved data is not available here");
    }
    [[nodiscard]] virtual Status playerDataSet(scene::Entity /*player*/, std::string_view /*key*/,
                                               std::optional<scene::ScriptValue> /*value*/) {
        return makeError(ErrorCode::Unsupported, "saved data is not available here");
    }

    // --- Groups (authority realm only, docs/scripting.md#groups) ---------------------------
    // The groups of the player whose character `player` is: on the platform
    // their real groups, else the project's test groups. Errors are shown to
    // the script author.
    [[nodiscard]] virtual Result<std::vector<PlayerGroup>> playerGroups(scene::Entity /*player*/) const {
        return makeError(ErrorCode::Unsupported, "groups are not available here");
    }

    // --- Leaderboards (authority realm only, docs/leaderboards.md) -------------------------
    // `board` is a leaderboard id from project.json. Errors are shown to the script author.
    // Submit returns true when the score is the player's best so far.
    [[nodiscard]] virtual Result<bool> leaderboardSubmit(scene::Entity /*player*/, std::string_view /*board*/,
                                                         double /*score*/) {
        return makeError(ErrorCode::Unsupported, "leaderboards are not available here");
    }
    [[nodiscard]] virtual Result<std::optional<LeaderboardRow>> leaderboardEntry(scene::Entity /*player*/,
                                                                                std::string_view /*board*/) const {
        return makeError(ErrorCode::Unsupported, "leaderboards are not available here");
    }
    [[nodiscard]] virtual Result<std::vector<LeaderboardRow>> leaderboardTop(std::string_view /*board*/,
                                                                            std::size_t /*count*/) const {
        return makeError(ErrorCode::Unsupported, "leaderboards are not available here");
    }

    // --- The store (authority realm only, docs/store.md) -----------------------------------
    // `product` is a product id from project.json. Errors are shown to the script author.
    // Whether the player has a pass (always false for consumables).
    [[nodiscard]] virtual Result<bool> storeOwns(scene::Entity /*player*/, std::string_view /*product*/) const {
        return makeError(ErrorCode::Unsupported, "the store is not available here");
    }
    // Asks the player whether to buy; Purchased(player, product) follows if they do. False
    // when nothing is asked (they own the pass, or are already being asked something).
    [[nodiscard]] virtual Result<bool> storePrompt(scene::Entity /*player*/, std::string_view /*product*/) {
        return makeError(ErrorCode::Unsupported, "the store is not available here");
    }
    // The product's price in Pixels.
    [[nodiscard]] virtual Result<std::int64_t> storePrice(std::string_view /*product*/) const {
        return makeError(ErrorCode::Unsupported, "the store is not available here");
    }

    // --- Sounds and music, by asset name (authority realm only, docs/audio.md) ----------------
    [[nodiscard]] virtual assets::AssetId findSound(std::string_view /*name*/) const { return {}; }
    [[nodiscard]] virtual std::string soundName(assets::AssetId /*sound*/) const { return {}; }
    [[nodiscard]] virtual std::vector<std::string> soundNames() const { return {}; }
    // Errors (too many sounds this tick, a listener that is not a player) are
    // shown to the script author.
    [[nodiscard]] virtual Status playSound(const SoundRequest& /*request*/) {
        return makeError(ErrorCode::Unsupported, "sounds are not available here");
    }
    // `player`: that character's own music; kNullEntity: everyone's. A nil
    // sound stops everyone's music, or puts a player back on everyone's.
    [[nodiscard]] virtual Status playMusic(scene::Entity /*player*/, assets::AssetId /*sound*/, float /*volume*/,
                                           float /*fadeSeconds*/) {
        return makeError(ErrorCode::Unsupported, "music is not available here");
    }
    // Everyone's music now (nil: none).
    [[nodiscard]] virtual assets::AssetId music() const { return {}; }

    // --- Client scripts (docs/client-scripts.md) ------------------------------------------
    // The character of the player whose computer runs these client scripts.
    [[nodiscard]] virtual scene::Entity localPlayer() const { return scene::kNullEntity; }
    // Whether the game has loaded on this computer (always true on the server).
    [[nodiscard]] virtual bool gameLoaded() const { return true; }
    // Client realm: a message to the server's scripts (Events.toServer).
    [[nodiscard]] virtual Status sendToServer(RemoteMessage /*message*/) {
        return makeError(ErrorCode::Unsupported, "there is no server to send to here");
    }
    // Authority realm: a message to one player's client scripts (`player`: the
    // character), or to every player's (kNullEntity).
    [[nodiscard]] virtual Status sendToPlayers(scene::Entity /*player*/, RemoteMessage /*message*/) {
        return makeError(ErrorCode::Unsupported, "there are no players' computers to send to here");
    }

    // --- Chat (docs/chat.md) -----------------------------------------------------------------
    // Authority realm: a line from the game in the chat, for one player
    // (`player`: the character) or everyone (kNullEntity).
    [[nodiscard]] virtual Status chatSend(scene::Entity /*player*/, std::string_view /*text*/) {
        return makeError(ErrorCode::Unsupported, "there is no chat here");
    }

    // --- Reporting --------------------------------------------------------------
    virtual void scriptLog(log::Level level, std::string_view script, std::string_view message) = 0;
    virtual void scriptError(const ScriptError& error) = 0;
    // A custom event emitted by a script (for tools and logs).
    virtual void scriptEvent(std::string_view /*name*/, std::string_view /*valueText*/) {}
};

} // namespace px::scripting
