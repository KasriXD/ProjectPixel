#pragma once

#include "px/assets/AssetId.hpp"
#include "px/core/Color.hpp"
#include "px/core/Guid.hpp"
#include "px/core/Result.hpp"
#include "px/scene/Scene.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The game tree's services (docs/game-structure.md): fixed top-level parts of
// every scene, each an entity with a Service component, always in this order
// after the scene's other top-level entities.
//
//  World          the level: every top-level entity that is not a service is
//                 in the World (the World entity itself has no children)
//  Atmosphere     the background colour and the darkness (a Lighting component)
//  Layers         the drawing layers: a name and settings (parallax, repeating,
//                 hiding, ...) for layer numbers (docs/layers.md)
//  Screen Effects effects on the whole picture of the game: glow, colour
//                 grading, blur, distortion, a retro screen, shaders
//                 (docs/screen-effects.md), in order
//  Loads First    the loading screen and the client scripts that run first, on
//                 each player's computer, while the game loads
//  Shared         objects and module scripts for the server and the players'
//                 computers; not in the world (scripts copy objects out with
//                 World.spawn)
//  Server Scripts scripts that run on the server when the game starts, module
//                 scripts and folders; never sent to players
//  Server Vault   objects and module scripts only the server has; not in the
//                 world, never sent to players
//  Player Screen  each player's own screen: texts, panels, bars and buttons,
//                 and the client scripts that run them
//  Player Setup   client scripts (and module scripts) that run on each
//                 player's computer when they join
//  Audio          the music that plays from the start
//  Teams          the teams players are put on
//  Chat           text chat: its settings are the project's (docs/chat.md)
//
// Client services (Loads First, Player Screen, Player Setup) are each player's
// own: their scripts run on that player's computer, see the World but change
// only these items, and the server never has them (docs/client-scripts.md).
namespace px::scene {

enum class ServiceKind : std::uint8_t {
    World,
    Atmosphere,
    Layers,
    ScreenEffects,
    LoadsFirst,
    Shared,
    ServerScripts,
    ServerVault,
    PlayerScreen,
    PlayerSetup,
    Audio,
    Teams,
    Chat
};
inline constexpr std::size_t kServiceCount = 13;

struct ServiceInfo {
    ServiceKind kind;
    std::string_view id;          // in files: "serverScripts"
    std::string_view label;       // the entity's name and what Studio shows: "Server Scripts"
    std::string_view description; // one sentence
    Guid entityId;                // the same in every scene
};

// Every service, in tree order.
[[nodiscard]] std::span<const ServiceInfo> services();
[[nodiscard]] const ServiceInfo& serviceInfo(ServiceKind kind);
[[nodiscard]] std::optional<ServiceKind> parseServiceKind(std::string_view id);

// The service `entity` is (it has a Service component of a known kind).
[[nodiscard]] std::optional<ServiceKind> serviceKindOf(const Scene& scene, Entity entity);
[[nodiscard]] bool isService(const Scene& scene, Entity entity);
// The service entity of that kind at the top level (kNullEntity when the scene has none).
[[nodiscard]] Entity findService(const Scene& scene, ServiceKind kind);
// Which service `entity` is in: that of its top-level ancestor (or its own, for
// a service); top-level entities that are not services are in the World.
[[nodiscard]] ServiceKind serviceOf(const Scene& scene, Entity entity);

// Adds the services the scene lacks, names them as they should be and puts
// them, in order, after every other top-level entity. True when it changed
// anything. Scene files get this when they are read.
bool ensureServices(Scene& scene);

// Client services: what they hold is each player's own and runs on the
// player's computer (Loads First, Player Screen, Player Setup).
[[nodiscard]] bool isClientService(ServiceKind kind);
// Services only the server has: Server Scripts and Server Vault.
[[nodiscard]] bool isServerOnly(ServiceKind kind);

// Which service each entity is in, worked out in one pass over the scene.
class ServiceIndex {
public:
    explicit ServiceIndex(const Scene& scene);
    // The service the entity is in: its top-level ancestor's (or its own, for
    // a service); the World for everything else.
    [[nodiscard]] ServiceKind serviceOf(Entity entity) const {
        return entity.index < m_kind.size() ? static_cast<ServiceKind>(m_kind[entity.index] & 0x7f)
                                            : ServiceKind::World;
    }
    // Whether the entity is a service's own entity.
    [[nodiscard]] bool isService(Entity entity) const {
        return entity.index < m_kind.size() && (m_kind[entity.index] & 0x80) != 0;
    }
    // Inside a service (not the service's own entity) other than the World.
    [[nodiscard]] bool inside(Entity entity, ServiceKind kind) const {
        return !isService(entity) && serviceOf(entity) == kind && kind != ServiceKind::World;
    }

private:
    std::vector<std::uint8_t> m_kind; // by entity index: the kind, 0x80 for the service itself
};

// Screen items that are drawn as well as the world (their buttons pressed):
// a player's own screen, or the loading screen while the game loads.
enum class ScreenItems : std::uint8_t { None, PlayerScreen, LoadingScreen };

// Which entities are in the world (drawn, simulated): those that are not inside
// a service other than the World, plus the screen items asked for. Built in one
// pass over the scene.
class WorldFilter {
public:
    explicit WorldFilter(const Scene& scene, ScreenItems screen = ScreenItems::None);
    [[nodiscard]] bool inWorld(Entity entity) const {
        return entity.index >= m_hidden.size() || m_hidden[entity.index] == 0;
    }
    [[nodiscard]] bool anyHidden() const { return m_anyHidden; }

private:
    std::vector<std::uint8_t> m_hidden; // by entity index
    bool m_anyHidden = false;
};

// Whether an entity may be put into a service: the World, Shared and Server
// Vault take anything but services; Server Scripts and Player Setup only
// scripts, module scripts and folders; Player Screen and Loads First screen
// items (texts, panels, bars, buttons), scripts, module scripts and folders;
// Teams only teams (an entity with a Team and nothing else), Layers only
// layers (an entity with a Layer and nothing else), Screen Effects only
// effects (an entity with one effect component and nothing else); the
// others nothing. `why` explains a refusal.
[[nodiscard]] bool canHold(const Scene& scene, ServiceKind service, Entity entity, std::string* why = nullptr);

// A rule of the game tree that the scene breaks.
struct PlaceProblem {
    Entity entity;       // the entity it is about
    std::string message; // "Server Scripts holds scripts, module scripts and folders: 'Crate' has a Sprite"
};
// Problems a scene loader rejects: a service twice or not at the top level,
// components on a service (other than Atmosphere's Lighting), things in the
// World entity or in a service that holds nothing, things in a service that
// it does not take (canHold), module scripts without a name, two module
// scripts with the same name, a module script entity with other components,
// a Team outside Teams, teams without a name or with the same name, a Layer
// outside Layers, an effect outside Screen Effects.
[[nodiscard]] std::vector<PlaceProblem> placeProblems(const Scene& scene);

// The scene's module scripts: name -> script, in hierarchy order. Fails when
// two have the same name. Server scripts can require those that are not in a
// client service; client scripts those that are not in a server-only service.
enum class ModuleScope : std::uint8_t { All, Server, Client };
using ModuleTable = std::vector<std::pair<std::string, assets::AssetId>>;
[[nodiscard]] Result<ModuleTable> moduleScripts(const Scene& scene, ModuleScope scope = ModuleScope::All);

// The scene's teams (the Team items in Teams), in tree order.
struct TeamInfo {
    std::string name;
    Color color;
    bool autoAssign = true;
    Entity entity;
};
[[nodiscard]] std::vector<TeamInfo> teams(const Scene& scene);
// The auto-assign team with the fewest players (`counts` by team, same order as
// `teams`); the first one wins a tie. Empty when there is no auto-assign team.
[[nodiscard]] std::string pickTeam(const std::vector<TeamInfo>& teams, const std::vector<int>& counts);

// The screen effect components (docs/screen-effects.md): Glow, ColorGrade,
// Blur, Distortion, RetroScreen, ScreenShader.
[[nodiscard]] std::span<const std::string_view> effectComponents();
// The effect component `entity` has (empty when none).
[[nodiscard]] std::string_view effectOf(const Scene& scene, Entity entity);
// Whether that effect is on (its `enabled`), and whether it covers the screen items too.
[[nodiscard]] bool effectEnabled(const Scene& scene, Entity entity);
[[nodiscard]] bool effectCoversScreen(const Scene& scene, Entity entity);

} // namespace px::scene
