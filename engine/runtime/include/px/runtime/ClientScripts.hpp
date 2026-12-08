#pragma once

#include "px/core/Result.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/Input.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptHost.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/scripting/ScriptSystem.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Client scripts (docs/client-scripts.md): the scripts of Loads First, Player
// Setup and Player Screen, run for one player on that player's computer.
// Playing alone, a GameSession runs them over its own scene; in multiplayer a
// GameClient runs them over its view of the game.
namespace px::runtime {

// What client scripts need from the game around them.
class ClientContext {
public:
    virtual ~ClientContext() = default;
    // The player's character (kNullEntity while there is none).
    [[nodiscard]] virtual scene::Entity localPlayer() const = 0;
    // Whether the game has loaded: before, only Loads First's scripts run and
    // the loading screen shows.
    [[nodiscard]] virtual bool loaded() const = 0;
    [[nodiscard]] virtual int score() const { return 0; }
    // An error in a client script (the default logs it).
    virtual void clientScriptError(const scripting::ScriptError& error);
};

struct ClientScriptsOptions {
    scripting::ScriptLimits limits;
    std::uint64_t seed = 1;
    scene::ModuleTable modules; // the module scripts client scripts can require (ModuleScope::Client)
};

class ClientScripts final : private scripting::IScriptHost {
public:
    // Online: the time of the world shown on this screen (GameClient sets it
    // every picture), so camera shakes started here line up with the server's.
    void setViewTime(double seconds) { m_viewTime = seconds; }
    // Whether the scene has client scripts at all (nothing to run otherwise).
    [[nodiscard]] static bool present(const scene::Scene& scene);

    // Loads First's scripts are created at once (their Start runs in the first
    // tick); Player Setup's and Player Screen's when the game has loaded.
    [[nodiscard]] static Result<std::unique_ptr<ClientScripts>> create(
        scene::Scene& scene, const project::ProjectManifest& project,
        std::shared_ptr<const scripting::ScriptLibrary> library, ClientContext& context,
        const ClientScriptsOptions& options = {});
    ~ClientScripts() override;
    ClientScripts(const ClientScripts&) = delete;
    ClientScripts& operator=(const ClientScripts&) = delete;

    // One frame: starts the player's scripts once the game has loaded, tells
    // the scripts about players who came and went (PlayerJoined, PlayerLeft),
    // delivers messages from the server, then Start, Tick and events; the
    // items scripts destroyed go at the end.
    void tick(const InputFrame& input, float dt);
    // A message from the server (Events.onServer gets it in the next tick).
    void receive(scripting::RemoteMessage message);
    // Messages the scripts sent to the server since the last call.
    [[nodiscard]] std::vector<scripting::RemoteMessage> takeOutgoing();
    // Vibrations this device's scripts asked for.
    [[nodiscard]] std::vector<Vibration> takeVibrations() { return std::exchange(m_vibrations, {}); }

    [[nodiscard]] scripting::ScriptSystem& system() { return *m_system; }
    [[nodiscard]] std::size_t errorCount() const { return m_errors; }

private:
    ClientScripts(scene::Scene& scene, const project::ProjectManifest& project, ClientContext& context);
    void flushDestroyed();

    // IScriptHost
    [[nodiscard]] int findAction(std::string_view name) const override;
    [[nodiscard]] std::vector<std::string> actionNames() const override;
    [[nodiscard]] bool actionHeld(int action) const override;
    [[nodiscard]] bool actionPressed(int action) const override;
    [[nodiscard]] Vec2 moveInput() const override { return moveVector(m_input, m_actions); }
    // Client scripts vibrate this device.
    [[nodiscard]] Status vibrate(scene::Entity, float strength, float seconds) override;
    void addScore(int) override {}
    [[nodiscard]] int score() const override { return m_context.score(); }
    void setObjective(std::string) override {}
    void completeLevel(std::string) override {}
    [[nodiscard]] double timeSeconds() const override { return m_time; }
    [[nodiscard]] double cameraTime() const override { return m_viewTime >= 0.0 ? m_viewTime : m_time; }
    [[nodiscard]] std::uint64_t tickCount() const override { return m_ticks; }
    void requestDestroy(scene::Entity entity) override;
    [[nodiscard]] assets::AssetId findAsset(assets::AssetType type, std::string_view name) const override;
    [[nodiscard]] std::string assetName(assets::AssetId id) const override;
    [[nodiscard]] std::vector<std::string> assetNames(assets::AssetType type) const override;
    [[nodiscard]] scene::Entity localPlayer() const override { return m_context.localPlayer(); }
    [[nodiscard]] bool gameLoaded() const override { return m_context.loaded(); }
    [[nodiscard]] Status sendToServer(scripting::RemoteMessage message) override;
    void scriptLog(log::Level level, std::string_view script, std::string_view message) override;
    void scriptError(const scripting::ScriptError& error) override;

    struct NamedAsset {
        assets::AssetType type;
        std::string name;
        assets::AssetId id;
    };

    scene::Scene& m_scene;
    ClientContext& m_context;
    ActionSet m_actions;
    std::vector<Vibration> m_vibrations;
    std::vector<NamedAsset> m_assets;
    std::unique_ptr<scripting::ScriptSystem> m_system;
    InputFrame m_input;
    double m_time = 0.0;
    double m_viewTime = -1.0;
    std::uint64_t m_ticks = 0;
    std::size_t m_errors = 0;
    std::vector<scene::Entity> m_players;          // characters the scripts were told about
    std::vector<scene::Entity> m_pendingDestroy;   // the scripts' own items
    std::vector<scripting::RemoteMessage> m_incoming;
    std::vector<scripting::RemoteMessage> m_outgoing;
};

} // namespace px::runtime
