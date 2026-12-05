#include "px/runtime/ClientScripts.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace px::runtime {

using scene::Entity;
using scene::ServiceKind;

bool ClientScripts::present(const scene::Scene& scene) {
    for (const auto kind : {ServiceKind::LoadsFirst, ServiceKind::PlayerSetup, ServiceKind::PlayerScreen}) {
        const Entity service = scene::findService(scene, kind);
        if (service.isNull()) continue;
        for (const Entity e : scene.subtree(service)) {
            if (const auto* scripts = scene.tryGet<scene::Scripts>(e); scripts != nullptr && !scripts->items.empty()) {
                return true;
            }
        }
    }
    return false;
}

ClientScripts::ClientScripts(scene::Scene& scene, const project::ProjectManifest& project, ClientContext& context)
    : m_scene(scene), m_context(context), m_actions(project.input) {
    for (const auto& entry : project.assets.entries()) m_assets.push_back({entry.type, entry.name, entry.id});
}

ClientScripts::~ClientScripts() {
    // The scripts hold handles into the scene; release them first.
    m_system.reset();
}

Result<std::unique_ptr<ClientScripts>> ClientScripts::create(scene::Scene& scene,
                                                             const project::ProjectManifest& project,
                                                             std::shared_ptr<const scripting::ScriptLibrary> library,
                                                             ClientContext& context,
                                                             const ClientScriptsOptions& options) {
    std::unique_ptr<ClientScripts> client(new ClientScripts(scene, project, context));
    scripting::ScriptSystemOptions scriptOptions;
    scriptOptions.realm = scripting::Realm::Client;
    scriptOptions.limits = options.limits;
    scriptOptions.seed = options.seed;
    scriptOptions.modules = options.modules;
    scriptOptions.playerScripts = false; // Loads First's only, until the game has loaded
    auto system = scripting::ScriptSystem::create(scene, std::move(library), *client, scriptOptions);
    if (!system) return system.error();
    client->m_system = std::move(system.value());
    return client;
}

void ClientScripts::tick(const InputFrame& input, float dt) {
    m_input = input;
    scripting::ScriptSystem& s = *m_system;
    s.beginTick();
    if (!s.playerScriptsStarted() && m_context.loaded()) s.startPlayerScripts();
    s.start();
    s.deliverEvents();

    // Players who came and went since the last frame.
    std::vector<Entity> now;
    for (const Entity e : m_scene.entities()) {
        if (m_scene.tryGet<scene::Player>(e) != nullptr && s.canSee(e)) now.push_back(e);
    }
    for (const Entity e : m_players) {
        if (std::find(now.begin(), now.end(), e) == now.end()) s.playerLeft(e);
    }
    for (const Entity e : now) {
        if (std::find(m_players.begin(), m_players.end(), e) == m_players.end()) s.playerJoined(e);
    }
    m_players = std::move(now);
    s.deliverEvents();

    for (auto& message : m_incoming) s.deliverFromServer(std::move(message));
    m_incoming.clear();
    s.deliverEvents();

    s.tick(dt);
    s.deliverEvents();
    flushDestroyed();
    m_time += static_cast<double>(dt);
    ++m_ticks;
}

void ClientScripts::receive(scripting::RemoteMessage message) {
    // A flood from the server is bounded like the server bounds a player's.
    if (m_incoming.size() >= static_cast<std::size_t>(4 * scripting::kServerMessagesPerSecond)) return;
    m_incoming.push_back(std::move(message));
}

std::vector<scripting::RemoteMessage> ClientScripts::takeOutgoing() { return std::exchange(m_outgoing, {}); }

void ClientScripts::requestDestroy(Entity entity) {
    if (!m_scene.isAlive(entity)) return;
    if (std::find(m_pendingDestroy.begin(), m_pendingDestroy.end(), entity) != m_pendingDestroy.end()) return;
    m_pendingDestroy.push_back(entity);
}

void ClientScripts::flushDestroyed() {
    for (std::size_t i = 0; i < m_pendingDestroy.size(); ++i) {
        const Entity root = m_pendingDestroy[i];
        if (!m_scene.isAlive(root) || !m_system->canChange(root)) continue;
        for (const Entity e : m_scene.subtree(root)) m_system->entityDestroyed(e);
        m_scene.destroyEntity(root);
    }
    m_pendingDestroy.clear();
}

int ClientScripts::findAction(std::string_view name) const {
    const ActionId id = m_actions.find(name);
    return id == kInvalidAction ? -1 : static_cast<int>(id);
}

std::vector<std::string> ClientScripts::actionNames() const {
    std::vector<std::string> names;
    for (std::size_t i = 0; i < m_actions.size(); ++i) names.emplace_back(m_actions.name(static_cast<ActionId>(i)));
    return names;
}

Status ClientScripts::vibrate(scene::Entity, float strength, float seconds) {
    if (!(strength >= 0.0f && strength <= 1.0f)) return makeError(ErrorCode::InvalidArgument, "strength is 0 to 1");
    if (!(seconds > 0.0f && seconds <= kMaxVibrationSeconds)) {
        return makeError(ErrorCode::InvalidArgument, "seconds: more than 0, at most {}", kMaxVibrationSeconds);
    }
    if (m_vibrations.size() < 64) m_vibrations.push_back({0, strength, seconds});
    return {};
}

bool ClientScripts::actionHeld(int action) const { return m_input.isHeld(static_cast<ActionId>(action)); }
bool ClientScripts::actionPressed(int action) const { return m_input.wasPressed(static_cast<ActionId>(action)); }

assets::AssetId ClientScripts::findAsset(assets::AssetType type, std::string_view name) const {
    for (const NamedAsset& a : m_assets) {
        if (a.type == type && a.name == name) return a.id;
    }
    return {};
}

std::string ClientScripts::assetName(assets::AssetId id) const {
    for (const NamedAsset& a : m_assets) {
        if (a.id == id) return a.name;
    }
    return {};
}

std::vector<std::string> ClientScripts::assetNames(assets::AssetType type) const {
    std::vector<std::string> out;
    for (const NamedAsset& a : m_assets) {
        if (a.type == type) out.push_back(a.name);
    }
    return out;
}

Status ClientScripts::sendToServer(scripting::RemoteMessage message) {
    m_outgoing.push_back(std::move(message));
    return {};
}

void ClientScripts::scriptLog(log::Level level, std::string_view script, std::string_view message) {
    log::write(level, std::format("[{}] {}", script, message));
}

void ClientScripts::scriptError(const scripting::ScriptError& error) {
    ++m_errors;
    m_context.clientScriptError(error);
}

void ClientContext::clientScriptError(const scripting::ScriptError& error) {
    log::error("{}", error.describe());
    if (!error.traceback.empty()) log::debug("Traceback:\n{}", error.traceback);
}

} // namespace px::runtime
