#pragma once

#include "px/core/Result.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Scene.hpp"
#include "px/scripting/ScriptHost.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/scripting/ScriptTypes.hpp"
#include "px/scripting/ScriptVm.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace px::scripting {

// Lifecycle events a behaviour can handle. Order matches kEventNames.
enum class LifecycleEvent : std::uint8_t {
    Start,
    Tick,
    TriggerEnter,
    TriggerExit,
    Destroy,
    PlayerJoined,
    PlayerLeft,
    Purchased,
    PlayerAway,
    PlayerBack,
    Count
};
inline constexpr std::size_t kLifecycleEventCount = static_cast<std::size_t>(LifecycleEvent::Count);
inline constexpr std::array<const char*, kLifecycleEventCount> kLifecycleEventNames = {
    "Start", "Tick", "TriggerEnter", "TriggerExit", "Destroy", "PlayerJoined", "PlayerLeft", "Purchased",
    "PlayerAway", "PlayerBack"};

// Module scripts `require` can find: name -> script (scene::moduleScripts).
using ModuleList = std::vector<std::pair<std::string, assets::AssetId>>;

// How deep module scripts may require each other.
inline constexpr std::size_t kMaxRequireDepth = 32;

struct ScriptSystemOptions {
    Realm realm = Realm::Authority;
    ScriptLimits limits;
    std::uint64_t seed = 1; // seeds math.random; same seed, same numbers
    ModuleList modules;     // for require(name)
    // Client realm: run Player Setup's and Player Screen's scripts from the
    // start (false: only Loads First's, until startPlayerScripts()).
    bool playerScripts = true;
};

// What a behaviour declares, for tools such as Studio's inspector.
struct BehaviourDescription {
    std::vector<std::pair<std::string, scene::ScriptValue>> properties; // declared defaults, sorted by name
    std::vector<std::string> events;                                     // lifecycle events it handles
};

struct ScriptStats {
    std::size_t behaviours = 0;      // script modules loaded
    std::size_t instances = 0;       // live script instances
    std::size_t disabledInstances = 0;
    std::size_t errors = 0;          // errors reported so far
    std::size_t tickHandlers = 0;    // instances whose behaviour defines Tick
    std::size_t memoryBytes = 0;
};

// Runs the Luau behaviours attached to scene entities (Scripts components).
//
// Lifecycle (see docs/scripting.md#lifecycle):
//  * create(): modules are loaded and one instance is created per attached
//    script, in hierarchy order and then attachment order. Property errors and
//    module errors fail creation (they are content errors, like bad JSON).
//  * start(): Start() runs once per instance before its first Tick.
//  * tick(dt): Tick(dt) runs for instances whose behaviour defines it.
//  * triggerEnter/Exit: delivered by the runtime's trigger detection.
//  * entityDestroyed(): Destroy() runs, then the instance is released.
//  * entityCreated(): instances for an entity added while the game runs
//    (a player's character); their Start runs in the next start().
//  * playerJoined/playerLeft: delivered to every started instance.
// A runtime error disables only the failing instance; the game continues.
//
// Realms (docs/client-scripts.md): an authority system runs the scripts of the
// World and Server Scripts and its scripts see everything but the client
// services. A client system runs the scripts of Loads First, then Player Setup
// and Player Screen; its scripts see everything but the server-only services
// and change only the client services' items.
class ScriptSystem {
public:
    [[nodiscard]] static Result<std::unique_ptr<ScriptSystem>> create(scene::Scene& scene,
                                                                      std::shared_ptr<const ScriptLibrary> library,
                                                                      IScriptHost& host,
                                                                      const ScriptSystemOptions& options = {});
    ~ScriptSystem();
    ScriptSystem(const ScriptSystem&) = delete;

    // Loads one behaviour in a throwaway sandbox (its top-level code runs,
    // under the usual limits, against an empty scene) and reports what it
    // declares. Errors are the same as when a game loads the script.
    // `modules` are those require can find (the open scene's); `realm` is
    // where the script runs (client scripts get the client functions).
    [[nodiscard]] static Result<BehaviourDescription> describe(std::shared_ptr<const ScriptLibrary> library,
                                                               assets::AssetId script,
                                                               const ScriptLimits& limits = {},
                                                               const ModuleList& modules = {},
                                                               Realm realm = Realm::Authority);
    ScriptSystem& operator=(const ScriptSystem&) = delete;

    void beginTick();             // resets per-tick budgets
    void start();                 // Start for instances that have not started yet
    void tick(float dt);
    void triggerEnter(scene::Entity self, scene::Entity other);
    void triggerExit(scene::Entity self, scene::Entity other);
    // Called before the entity is removed from the scene (it is still alive).
    void entityDestroyed(scene::Entity entity);
    // Creates instances for the Scripts of `root` and its descendants, added to
    // the scene after the system was created. Content errors (unknown
    // properties) are reported through the host and skip that script.
    void entityCreated(scene::Entity root);
    // PlayerJoined(character) / PlayerLeft(character) for every started instance.
    void playerJoined(scene::Entity character);
    void playerLeft(scene::Entity character);
    // PlayerAway(character) / PlayerBack(character): their app went to the
    // background or their connection was lost, and they came back.
    void playerAway(scene::Entity character);
    void playerBack(scene::Entity character);
    // Purchased(character, product) for every started instance: the player bought a
    // product (docs/store.md).
    void purchased(scene::Entity character, const std::string& product);
    // Delivers queued custom events (Events.emit) and messages from the other
    // side. Returns true if any were delivered.
    bool deliverEvents();
    // A message from a player's client scripts (authority: Events.onPlayer) or
    // from the server (client: Events.onServer), queued for deliverEvents().
    void deliverFromPlayer(scene::Entity character, RemoteMessage message);
    void deliverFromServer(RemoteMessage message);
    // Authority: a player said something in the chat (Chat.onMessage), queued for deliverEvents().
    void deliverChat(scene::Entity character, std::string text);
    // Client realm: runs Player Setup's and Player Screen's scripts (when the
    // game has loaded); their Start runs in the next start().
    void startPlayerScripts();
    [[nodiscard]] bool playerScriptsStarted() const { return m_options.playerScripts; }
    // Whether this system's scripts see an entity, and may change it.
    [[nodiscard]] bool canSee(scene::Entity entity) const;
    [[nodiscard]] bool canChange(scene::Entity entity) const;
    // Whether this system runs the scripts on an entity.
    [[nodiscard]] bool runs(scene::Entity entity) const;

    [[nodiscard]] bool hasScript(scene::Entity entity) const;
    [[nodiscard]] ScriptStats stats() const;
    [[nodiscard]] Realm realm() const { return m_options.realm; }
    [[nodiscard]] ScriptVm& vm() { return *m_vm; }

private:
    friend struct Bindings;

    struct Behaviour {
        const CompiledScript* script = nullptr;
        int moduleRef = 0;
        int instanceMetatableRef = 0;
        std::array<int, kLifecycleEventCount> handlers{}; // registry refs, 0 = not defined
        std::vector<std::pair<std::string, scene::ScriptValue>> defaults; // declared properties
    };
    struct Instance {
        scene::Entity entity;
        std::size_t behaviour = 0;
        int tableRef = 0;
        std::string entityName;
        bool started = false;
        bool enabled = true;
        bool destroyed = false;
    };
    using EventValue = std::variant<std::monostate, double, bool, std::string, Vec2, scene::Entity>;
    // Where an event comes from: this system's scripts, a player's computer, the server.
    enum class EventSource : std::uint8_t { Local, Player, Server, Chat };
    struct QueuedEvent {
        std::string name;
        EventValue value;
        EventSource source = EventSource::Local;
        scene::Entity from; // EventSource::Player: the character
    };
    struct Listener {
        int id = 0;
        EventSource source = EventSource::Local;
        std::string event;
        int functionRef = 0;
        int ownerInstance = -1; // -1: registered by module code, lives for the session
        std::string script;     // for error messages
    };
    struct EntityHandle {
        std::uint32_t generation = 0;
        int ref = 0;
    };
    // Tweens (Tween.to): values that change smoothly over time (docs/scripting.md#tweens).
  public:
    enum class Easing : std::uint8_t {
        Linear, InQuad, OutQuad, InOutQuad, InCubic, OutCubic, InOutCubic, InSine, OutSine, InOutSine,
        InBack, OutBack, InOutBack, OutBounce, OutElastic
    };
    [[nodiscard]] static float ease(Easing easing, float t);
    [[nodiscard]] static std::span<const std::string_view> easingNames();
  private:
    struct TweenTrack {
        enum class Target : std::uint8_t { WorldPosition, Field, Alpha } target = Target::Field;
        const scene::ComponentInfo* component = nullptr;
        const scene::FieldInfo* field = nullptr;
        std::string key;    // as the script wrote it ("position", "Light.radius")
        int size = 1;       // numbers 1, vectors 2, colours 4
        std::array<double, 4> from{};
        std::array<double, 4> to{};
    };
    struct Tween {
        int id = 0;
        scene::Entity entity;
        std::vector<TweenTrack> tracks;
        float duration = 1.0f;
        float delay = 0.0f;
        float time = 0.0f; // seconds since it was made (the delay included, once)
        Easing easing = Easing::OutQuad;
        int loops = 0;     // more runs after the first (-1: forever)
        bool yoyo = false;
        bool forward = true;
        bool started = false; // `from` values were read
        int doneRef = 0;
        int ownerInstance = -1;
        std::string script;
    };
    void advanceTweens(float dt);
    [[nodiscard]] bool readTrack(scene::Entity entity, TweenTrack& track, std::array<double, 4>& out);
    void writeTrack(scene::Entity entity, const TweenTrack& track, const std::array<double, 4>& value);
    void releaseTween(Tween& tween);

    ScriptSystem(scene::Scene& scene, std::shared_ptr<const ScriptLibrary> library, IScriptHost& host,
                 const ScriptSystemOptions& options);

    Result<std::size_t> loadBehaviour(const CompiledScript& script);
    Status createInstance(scene::Entity entity, const scene::AttachedScript& attached);
    void call(std::size_t instance, LifecycleEvent event, scene::Entity other = scene::kNullEntity, float dt = 0.0f,
              const std::string* text = nullptr);
    void reportError(const std::string& script, const std::string& entity, const std::string& phase,
                     const ScriptVm::CallResult& result);
    void disable(std::size_t instance);
    // Live instances of the entity, in attachment order.
    [[nodiscard]] std::vector<std::size_t> instancesOf(scene::Entity entity) const;
    [[nodiscard]] std::string currentScriptName() const;

    // Used by the bindings (Bindings is a friend).
    // Pushes nil for a service unless `service` (World.atmosphere).
    void pushEntity(lua_State* L, scene::Entity entity, bool service = false);
    void pushEventValue(lua_State* L, const EventValue& value);

    scene::Scene& m_scene;
    std::shared_ptr<const ScriptLibrary> m_library;
    IScriptHost& m_host;
    ScriptSystemOptions m_options;
    std::unique_ptr<ScriptVm> m_vm;

    std::vector<Behaviour> m_behaviours;
    std::unordered_map<assets::AssetId, std::size_t> m_behaviourIndex;
    std::vector<Instance> m_instances;                          // creation order
    std::unordered_map<std::uint32_t, std::vector<std::size_t>> m_byEntity; // entity index -> instances
    std::unordered_map<std::uint32_t, EntityHandle> m_entityHandles;
    std::vector<QueuedEvent> m_eventQueue;
    std::vector<Listener> m_listeners;
    int m_nextListenerId = 1;
    // Remote messages sent in the current second (rate limits): to the server,
    // or to each player (by character; kNullEntity counts toward everyone).
    double m_remoteWindow = -1.0;
    int m_sentToServer = 0;
    std::vector<std::pair<scene::Entity, int>> m_sentToPlayers;
    std::vector<Tween> m_tweens;
    int m_nextTweenId = 1;
    int m_entityMethodsRef = 0;

    // Module scripts (require): what each returned, by script id, in a table
    // in the VM; the modules being run right now (a loop is an error).
    int m_modulesRef = 0;
    std::vector<const CompiledScript*> m_requireStack;

    // Execution context, for bindings.
    int m_currentInstance = -1;
    const CompiledScript* m_loadingScript = nullptr;
    std::size_t m_errorCount = 0;
    int m_logLinesThisTick = 0;
    bool m_logLimitReported = false;
};

} // namespace px::scripting
