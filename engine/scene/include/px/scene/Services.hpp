#pragma once

#include "px/assets/AssetId.hpp"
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
//  Shared         objects and module scripts for the server and the players'
//                 computers; not in the world (scripts copy objects out with
//                 World.spawn)
//  Server Scripts scripts that run on the server when the game starts, module
//                 scripts and folders; never sent to players
//  Server Vault   objects and module scripts only the server has; not in the
//                 world, never sent to players
//  Audio          the music that plays from the start
//  Teams, Chat    reserved for teams (Milestone 23) and chat (Milestone 24)
namespace px::scene {

enum class ServiceKind : std::uint8_t { World, Atmosphere, Shared, ServerScripts, ServerVault, Audio, Teams, Chat };
inline constexpr std::size_t kServiceCount = 8;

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

// Which entities are in the world (drawn, simulated): those that are not inside
// a service other than the World. Built in one pass over the scene.
class WorldFilter {
public:
    explicit WorldFilter(const Scene& scene);
    [[nodiscard]] bool inWorld(Entity entity) const {
        return entity.index >= m_hidden.size() || m_hidden[entity.index] == 0;
    }
    [[nodiscard]] bool anyHidden() const { return m_anyHidden; }

private:
    std::vector<std::uint8_t> m_hidden; // by entity index
    bool m_anyHidden = false;
};

// Whether an entity may be put into a service: the World takes anything;
// Shared and Server Vault anything but services; Server Scripts only scripts,
// module scripts and folders; the others nothing. `why` explains a refusal.
[[nodiscard]] bool canHold(const Scene& scene, ServiceKind service, Entity entity, std::string* why = nullptr);

// A rule of the game tree that the scene breaks.
struct PlaceProblem {
    Entity entity;       // the entity it is about
    std::string message; // "Server Scripts holds scripts, module scripts and folders: 'Crate' has a Sprite"
};
// Problems a scene loader rejects: a service twice or not at the top level,
// components on a service (other than Atmosphere's Lighting), things in the
// World entity or in a service that holds nothing, things in Server Scripts
// that are not scripts, module scripts without a name, two module scripts
// with the same name, a module script entity with other components.
[[nodiscard]] std::vector<PlaceProblem> placeProblems(const Scene& scene);

// The scene's module scripts: name -> script, in hierarchy order. Fails when
// two have the same name.
using ModuleTable = std::vector<std::pair<std::string, assets::AssetId>>;
[[nodiscard]] Result<ModuleTable> moduleScripts(const Scene& scene);

} // namespace px::scene
