#include "px/scene/Services.hpp"

#include "px/scene/ComponentInfo.hpp"

#include <algorithm>
#include <array>
#include <format>

namespace px::scene {

namespace {

constexpr Guid serviceId(std::uint64_t n) { return Guid(0x5058534552564943ull, 0x4500000000000000ull + n); }

constexpr std::array<ServiceInfo, kServiceCount> kServices = {{
    {ServiceKind::World, "world", "World", "The level: everything in it is drawn and simulated.", serviceId(1)},
    {ServiceKind::Atmosphere, "atmosphere", "Atmosphere", "The background colour and the darkness of the level.",
     serviceId(2)},
    {ServiceKind::Shared, "shared", "Shared",
     "Objects and module scripts for the server and the players' computers; not in the world until a script "
     "copies them there with World.spawn.",
     serviceId(3)},
    {ServiceKind::ServerScripts, "serverScripts", "Server Scripts",
     "Scripts that run on the server when the game starts, and module scripts; never sent to players.",
     serviceId(4)},
    {ServiceKind::ServerVault, "serverVault", "Server Vault",
     "Objects and module scripts only the server has; not in the world until a script copies them there.",
     serviceId(5)},
    {ServiceKind::Audio, "audio", "Audio", "The music that plays from the start.", serviceId(6)},
    {ServiceKind::Teams, "teams", "Teams", "Teams of players (they arrive in Milestone 23).", serviceId(7)},
    {ServiceKind::Chat, "chat", "Chat", "Text chat in the game (it arrives in Milestone 24).", serviceId(8)},
}};

bool onlyScriptComponents(const Scene& scene, Entity e, std::string* other) {
    bool ok = true;
    forEachComponent(scene, e, [&](const ComponentInfo& c, const void*) {
        if (c.name == "Scripts" || c.name == "ModuleScript") return;
        if (ok && other != nullptr) *other = std::string(c.name);
        ok = false;
    });
    return ok;
}

std::string nameOf(const Scene& scene, Entity e) {
    const auto* info = scene.tryGet<EntityInfo>(e);
    return info != nullptr && !info->name.empty() ? info->name : std::string("(unnamed)");
}

} // namespace

std::span<const ServiceInfo> services() { return kServices; }

const ServiceInfo& serviceInfo(ServiceKind kind) { return kServices[static_cast<std::size_t>(kind)]; }

std::optional<ServiceKind> parseServiceKind(std::string_view id) {
    for (const ServiceInfo& s : kServices) {
        if (s.id == id) return s.kind;
    }
    return std::nullopt;
}

std::optional<ServiceKind> serviceKindOf(const Scene& scene, Entity entity) {
    const auto* service = scene.tryGet<Service>(entity);
    return service != nullptr ? parseServiceKind(service->kind) : std::nullopt;
}

bool isService(const Scene& scene, Entity entity) { return scene.tryGet<Service>(entity) != nullptr; }

Entity findService(const Scene& scene, ServiceKind kind) {
    const std::string_view id = serviceInfo(kind).id;
    for (const Entity e : scene.children(kNullEntity)) {
        const auto* service = scene.tryGet<Service>(e);
        if (service != nullptr && service->kind == id) return e;
    }
    return kNullEntity;
}

ServiceKind serviceOf(const Scene& scene, Entity entity) {
    Entity top = entity;
    for (Entity p = scene.parent(top); !p.isNull(); p = scene.parent(p)) top = p;
    return serviceKindOf(scene, top).value_or(ServiceKind::World);
}

bool ensureServices(Scene& scene) {
    bool changed = false;
    std::array<Entity, kServiceCount> roots{};
    for (const ServiceInfo& info : kServices) {
        Entity e = findService(scene, info.kind);
        if (e.isNull()) {
            auto created = scene.createEntityWithId(info.entityId, std::string(info.label));
            e = created ? created.value() : scene.createEntity(std::string(info.label));
            scene.set<Service>(e, Service{std::string(info.id)});
            changed = true;
        }
        auto& entityInfo = scene.get<EntityInfo>(e);
        if (entityInfo.name != info.label) {
            entityInfo.name = std::string(info.label);
            changed = true;
        }
        roots[static_cast<std::size_t>(info.kind)] = e;
    }
    // Entities in the World are at the top level: the World entity keeps no children.
    const Entity world = roots[static_cast<std::size_t>(ServiceKind::World)];
    for (const Entity child : scene.children(world)) {
        (void)scene.setParent(child, kNullEntity, world);
        changed = true;
    }
    // The services come last, in order.
    const std::vector<Entity> top = scene.children(kNullEntity);
    bool ordered = top.size() >= kServiceCount;
    for (std::size_t i = 0; ordered && i < kServiceCount; ++i) {
        ordered = top[top.size() - kServiceCount + i] == roots[i];
    }
    if (!ordered) {
        for (const Entity e : roots) (void)scene.setParent(e, kNullEntity);
        changed = true;
    }
    return changed;
}

WorldFilter::WorldFilter(const Scene& scene) {
    for (const Entity e : scene.entities()) {
        const Entity parent = scene.parent(e);
        const bool parentHidden = !parent.isNull() && parent.index < m_hidden.size() && m_hidden[parent.index] != 0;
        const bool hidden = parentHidden || isService(scene, e);
        if (!hidden) continue;
        if (e.index >= m_hidden.size()) m_hidden.resize(e.index + 1, 0);
        m_hidden[e.index] = 1;
        m_anyHidden = true;
    }
}

bool canHold(const Scene& scene, ServiceKind service, Entity entity, std::string* why) {
    const auto refuse = [&](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };
    for (const Entity e : scene.subtree(entity)) {
        if (isService(scene, e)) return refuse("services stay where they are");
    }
    switch (service) {
        case ServiceKind::World:
        case ServiceKind::Shared:
        case ServiceKind::ServerVault: return true;
        case ServiceKind::ServerScripts:
            for (const Entity e : scene.subtree(entity)) {
                std::string other;
                if (!onlyScriptComponents(scene, e, &other)) {
                    return refuse(std::format("Server Scripts holds scripts, module scripts and folders: '{}' has "
                                              "a {} (put objects in Server Vault)",
                                              nameOf(scene, e), other));
                }
            }
            return true;
        case ServiceKind::Atmosphere:
        case ServiceKind::Audio:
        case ServiceKind::Teams:
        case ServiceKind::Chat:
            return refuse(std::format("{} holds settings, not entities", serviceInfo(service).label));
    }
    return refuse("unknown service");
}

std::vector<PlaceProblem> placeProblems(const Scene& scene) {
    std::vector<PlaceProblem> out;
    std::array<int, kServiceCount> seen{};
    std::vector<std::pair<std::string, Entity>> modules;
    for (const Entity e : scene.entities()) {
        if (const auto* service = scene.tryGet<Service>(e)) {
            const auto kind = parseServiceKind(service->kind);
            if (!kind) {
                out.push_back({e, std::format("'{}' is not a service", service->kind)});
                continue;
            }
            const ServiceInfo& info = serviceInfo(*kind);
            if (!scene.parent(e).isNull()) {
                out.push_back({e, std::format("the {} service must be at the top level", info.label)});
            } else if (++seen[static_cast<std::size_t>(*kind)] > 1) {
                out.push_back({e, std::format("the scene has the {} service twice", info.label)});
            }
            forEachComponent(scene, e, [&](const ComponentInfo& c, const void*) {
                if (c.name == "Service" || (c.name == "Lighting" && *kind == ServiceKind::Atmosphere)) return;
                out.push_back({e, std::format("the {} service cannot have a {}", info.label, c.name)});
            });
            const bool holdsNothing = *kind == ServiceKind::World || *kind == ServiceKind::Atmosphere ||
                                      *kind == ServiceKind::Audio || *kind == ServiceKind::Teams ||
                                      *kind == ServiceKind::Chat;
            if (holdsNothing && scene.hasChildren(e)) {
                out.push_back({e, *kind == ServiceKind::World
                                      ? std::string("the World entity holds nothing: the World's entities are at "
                                                    "the top level")
                                      : std::format("{} holds settings, not entities", info.label)});
            }
            if (*kind == ServiceKind::ServerScripts) {
                for (const Entity child : scene.subtree(e)) {
                    if (child == e) continue;
                    std::string other;
                    if (!onlyScriptComponents(scene, child, &other)) {
                        out.push_back({child, std::format("Server Scripts holds scripts, module scripts and folders: "
                                                          "'{}' has a {} (put objects in Server Vault)",
                                                          nameOf(scene, child), other)});
                    }
                }
            }
        }
        if (scene.tryGet<ModuleScript>(e) != nullptr) {
            const auto& name = scene.get<EntityInfo>(e).name;
            if (name.empty()) out.push_back({e, "a module script needs a name (require finds it by name)"});
            std::string other;
            bool alone = true;
            forEachComponent(scene, e, [&](const ComponentInfo& c, const void*) {
                if (c.name != "ModuleScript" && alone) {
                    other = std::string(c.name);
                    alone = false;
                }
            });
            if (!alone) {
                out.push_back({e, std::format("module script '{}' cannot also have a {}", nameOf(scene, e), other)});
            }
            const auto twin = std::find_if(modules.begin(), modules.end(), [&](const auto& m) { return m.first == name; });
            if (twin != modules.end() && !name.empty()) {
                out.push_back({e, std::format("two module scripts are called '{}'; rename one (require finds "
                                              "them by name)",
                                              name)});
            }
            modules.emplace_back(name, e);
        }
    }
    return out;
}

Result<ModuleTable> moduleScripts(const Scene& scene) {
    ModuleTable table;
    for (const Entity e : scene.entities()) {
        const auto* module = scene.tryGet<ModuleScript>(e);
        if (module == nullptr) continue;
        const std::string& name = scene.get<EntityInfo>(e).name;
        if (std::any_of(table.begin(), table.end(), [&](const auto& m) { return m.first == name; })) {
            return makeError(ErrorCode::InvalidData,
                             "Two module scripts are called '{}'; rename one (require finds them by name)", name);
        }
        table.emplace_back(name, module->script);
    }
    return table;
}

} // namespace px::scene
