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
    {ServiceKind::Layers, "layers", "Layers",
     "The drawing layers: names and settings for layer numbers (parallax, repeating, hiding, sorting).", serviceId(12)},
    {ServiceKind::ScreenEffects, "screenEffects", "Screen Effects",
     "Effects on the whole picture of the game, in order: glow, colour grading, blur, distortion, an old screen, "
     "shaders.",
     serviceId(13)},
    {ServiceKind::LoadsFirst, "loadsFirst", "Loads First",
     "The loading screen, and client scripts that run first on each player's computer while the game loads.",
     serviceId(9)},
    {ServiceKind::Shared, "shared", "Shared",
     "Objects and module scripts for the server and the players' computers; not in the world until a script "
     "copies them there with World.spawn.",
     serviceId(3)},
    {ServiceKind::ServerScripts, "serverScripts", "Server Scripts",
     "Scripts that run on the server when the game starts, and module scripts; never sent to players.", serviceId(4)},
    {ServiceKind::ServerVault, "serverVault", "Server Vault",
     "Objects and module scripts only the server has; not in the world until a script copies them there.",
     serviceId(5)},
    {ServiceKind::PlayerScreen, "playerScreen", "Player Screen",
     "Each player's own screen: texts, panels, bars and buttons, and the client scripts that run them.", serviceId(10)},
    {ServiceKind::PlayerSetup, "playerSetup", "Player Setup",
     "Client scripts that run on each player's computer when they join, and module scripts for them.", serviceId(11)},
    {ServiceKind::Audio, "audio", "Audio", "The music that plays from the start.", serviceId(6)},
    {ServiceKind::Teams, "teams", "Teams", "The teams players are put on when they join.", serviceId(7)},
    {ServiceKind::Chat, "chat", "Chat", "Text chat in the game: what players may say, and the quick phrases.",
     serviceId(8)},
}};

bool onlyComponents(const Scene& scene, Entity e, std::initializer_list<std::string_view> allowed,
                    std::string* other) {
    bool ok = true;
    forEachComponent(scene, e, [&](const ComponentInfo& c, const void*) {
        if (std::find(allowed.begin(), allowed.end(), c.name) != allowed.end()) return;
        if (ok && other != nullptr) *other = std::string(c.name);
        ok = false;
    });
    return ok;
}

constexpr std::initializer_list<std::string_view> kScriptItems = {"Scripts", "ModuleScript"};
constexpr std::array<std::string_view, 6> kEffects = {"Glow",       "ColorGrade",  "Blur",
                                                      "Distortion", "RetroScreen", "ScreenShader"};
constexpr std::initializer_list<std::string_view> kScreenItems = {"Transform", "Text",    "Panel",       "Bar",
                                                                  "Button",    "Tags",    "Scripts",     "ModuleScript"};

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

WorldFilter::WorldFilter(const Scene& scene, ScreenItems screen) {
    const ServiceIndex index(scene);
    const ServiceKind shown = screen == ScreenItems::PlayerScreen    ? ServiceKind::PlayerScreen
                              : screen == ScreenItems::LoadingScreen ? ServiceKind::LoadsFirst
                                                                     : ServiceKind::World;
    for (const Entity e : scene.entities()) {
        const ServiceKind kind = index.serviceOf(e);
        const bool hidden = index.isService(e) || (kind != ServiceKind::World && kind != shown);
        if (!hidden) continue;
        if (e.index >= m_hidden.size()) m_hidden.resize(e.index + 1, 0);
        m_hidden[e.index] = 1;
        m_anyHidden = true;
    }
}

namespace {

// Whether `service` takes `e` itself (its components, not its children).
bool takes(const Scene& scene, ServiceKind service, Entity e, std::string* why) {
    const auto refuse = [&](std::string message) {
        if (why != nullptr) *why = std::move(message);
        return false;
    };
    std::string other;
    switch (service) {
        case ServiceKind::World:
        case ServiceKind::Shared:
        case ServiceKind::ServerVault: return true;
        case ServiceKind::ServerScripts:
            if (onlyComponents(scene, e, kScriptItems, &other)) return true;
            return refuse(std::format("Server Scripts holds scripts, module scripts and folders: '{}' has a {} "
                                      "(put objects in Server Vault)",
                                      nameOf(scene, e), other));
        case ServiceKind::PlayerSetup:
            if (onlyComponents(scene, e, kScriptItems, &other)) return true;
            return refuse(std::format("Player Setup holds client scripts, module scripts and folders: '{}' has a {}",
                                      nameOf(scene, e), other));
        case ServiceKind::PlayerScreen:
        case ServiceKind::LoadsFirst:
            if (onlyComponents(scene, e, kScreenItems, &other)) return true;
            return refuse(std::format("{} holds screen items (texts, panels, bars, buttons), scripts and folders: "
                                      "'{}' has a {}",
                                      serviceInfo(service).label, nameOf(scene, e), other));
        case ServiceKind::Layers:
            if (scene.tryGet<Layer>(e) != nullptr && onlyComponents(scene, e, {"Layer"}, &other)) return true;
            return refuse(std::format("Layers holds layers (an item with a Layer and nothing else): '{}' {}",
                                      nameOf(scene, e),
                                      other.empty() ? std::string("has no Layer") : std::format("has a {}", other)));
        case ServiceKind::ScreenEffects: {
            int effects = 0;
            forEachComponent(scene, e, [&](const ComponentInfo& c, const void*) {
                if (std::find(kEffects.begin(), kEffects.end(), c.name) != kEffects.end()) {
                    ++effects;
                } else if (other.empty()) {
                    other = std::string(c.name);
                }
            });
            if (effects == 1 && other.empty()) return true;
            return refuse(std::format("Screen Effects holds effects (an item with one effect: Glow, ColorGrade, "
                                      "Blur, Distortion, RetroScreen or ScreenShader): '{}' {}",
                                      nameOf(scene, e),
                                      !other.empty() ? std::format("has a {}", other)
                                      : effects == 0 ? std::string("has no effect")
                                                     : std::string("has more than one")));
        }
        case ServiceKind::Teams:
            if (scene.tryGet<Team>(e) != nullptr && onlyComponents(scene, e, {"Team"}, &other)) return true;
            return refuse(std::format("Teams holds teams (an item with a Team and nothing else): '{}' {}",
                                      nameOf(scene, e),
                                      other.empty() ? std::string("has no Team") : std::format("has a {}", other)));
        case ServiceKind::Atmosphere:
        case ServiceKind::Audio:
        case ServiceKind::Chat: return refuse(std::format("{} holds settings, not entities", serviceInfo(service).label));
    }
    return refuse("unknown service");
}

} // namespace

bool isClientService(ServiceKind kind) {
    return kind == ServiceKind::LoadsFirst || kind == ServiceKind::PlayerScreen || kind == ServiceKind::PlayerSetup;
}

bool isServerOnly(ServiceKind kind) { return kind == ServiceKind::ServerScripts || kind == ServiceKind::ServerVault; }

ServiceIndex::ServiceIndex(const Scene& scene) {
    // Parents come before their children in scene.entities().
    for (const Entity e : scene.entities()) {
        const Entity parent = scene.parent(e);
        std::uint8_t value = 0; // the World
        if (parent.isNull()) {
            if (const auto kind = serviceKindOf(scene, e)) value = static_cast<std::uint8_t>(*kind) | 0x80;
        } else if (parent.index < m_kind.size()) {
            value = m_kind[parent.index] & 0x7f;
        }
        if (value == 0) continue;
        if (e.index >= m_kind.size()) m_kind.resize(e.index + 1, 0);
        m_kind[e.index] = value;
    }
}

bool canHold(const Scene& scene, ServiceKind service, Entity entity, std::string* why) {
    for (const Entity e : scene.subtree(entity)) {
        if (isService(scene, e)) {
            if (why != nullptr) *why = "services stay where they are";
            return false;
        }
    }
    if (service == ServiceKind::Teams && scene.hasChildren(entity)) {
        if (why != nullptr) *why = "a team holds nothing";
        return false;
    }
    if (service == ServiceKind::Layers && scene.hasChildren(entity)) {
        if (why != nullptr) *why = "a layer holds nothing (the things on a layer stay in the World)";
        return false;
    }
    for (const Entity e : scene.subtree(entity)) {
        if (!takes(scene, service, e, why)) return false;
    }
    if (service != ServiceKind::Teams) {
        for (const Entity e : scene.subtree(entity)) {
            if (scene.tryGet<Team>(e) != nullptr) {
                if (why != nullptr) *why = std::format("'{}' is a team: teams go in Teams", nameOf(scene, e));
                return false;
            }
        }
    }
    if (service != ServiceKind::Layers) {
        for (const Entity e : scene.subtree(entity)) {
            if (scene.tryGet<Layer>(e) != nullptr) {
                if (why != nullptr) *why = std::format("'{}' is a layer: layers go in Layers", nameOf(scene, e));
                return false;
            }
        }
    }
    if (service == ServiceKind::ScreenEffects && scene.hasChildren(entity)) {
        if (why != nullptr) *why = "an effect holds nothing";
        return false;
    }
    if (service != ServiceKind::ScreenEffects) {
        for (const Entity e : scene.subtree(entity)) {
            if (!effectOf(scene, e).empty()) {
                if (why != nullptr) {
                    *why = std::format("'{}' is a screen effect: effects go in Screen Effects", nameOf(scene, e));
                }
                return false;
            }
        }
    }
    return true;
}

std::vector<PlaceProblem> placeProblems(const Scene& scene) {
    std::vector<PlaceProblem> out;
    std::array<int, kServiceCount> seen{};
    std::vector<std::pair<std::string, Entity>> modules;
    std::vector<std::string> teamNames;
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
                                      *kind == ServiceKind::Audio || *kind == ServiceKind::Chat;
            if (holdsNothing && scene.hasChildren(e)) {
                out.push_back({e, *kind == ServiceKind::World
                                      ? std::string("the World entity holds nothing: the World's entities are at "
                                                    "the top level")
                                      : std::format("{} holds settings, not entities", info.label)});
            } else if (!holdsNothing) {
                for (const Entity child : scene.subtree(e)) {
                    if (child == e) continue;
                    std::string why;
                    if (!takes(scene, *kind, child, &why)) out.push_back({child, why});
                    if (*kind == ServiceKind::Teams && scene.parent(child) != e) {
                        out.push_back({child, std::format("a team holds nothing: '{}' is inside a team",
                                                          nameOf(scene, child))});
                    }
                    if (*kind == ServiceKind::Layers && scene.parent(child) != e) {
                        out.push_back({child, std::format("a layer holds nothing: '{}' is inside a layer",
                                                          nameOf(scene, child))});
                    }
                    if (*kind == ServiceKind::ScreenEffects && scene.parent(child) != e) {
                        out.push_back({child, std::format("an effect holds nothing: '{}' is inside an effect",
                                                          nameOf(scene, child))});
                    }
                }
            }
        }
        if (scene.tryGet<Team>(e) != nullptr) {
            const Entity parent = scene.parent(e);
            if (parent.isNull() || serviceKindOf(scene, parent) != ServiceKind::Teams) {
                out.push_back({e, std::format("'{}' has a Team: teams go in Teams", nameOf(scene, e))});
            } else {
                const auto& name = scene.get<EntityInfo>(e).name;
                if (name.empty()) out.push_back({e, "a team needs a name"});
                const auto twin = std::find(teamNames.begin(), teamNames.end(), name);
                if (twin != teamNames.end() && !name.empty()) {
                    out.push_back({e, std::format("two teams are called '{}'; rename one", name)});
                }
                teamNames.push_back(name);
            }
        }
        if (scene.tryGet<Layer>(e) != nullptr) {
            const Entity parent = scene.parent(e);
            if (parent.isNull() || serviceKindOf(scene, parent) != ServiceKind::Layers) {
                out.push_back({e, std::format("'{}' has a Layer: layers go in Layers", nameOf(scene, e))});
            }
        }
        if (const std::string_view effect = effectOf(scene, e); !effect.empty()) {
            Entity top = e;
            for (Entity p = scene.parent(top); !p.isNull(); p = scene.parent(p))
                top = p;
            if (serviceKindOf(scene, top) != ServiceKind::ScreenEffects) {
                out.push_back(
                    {e, std::format("'{}' has a {}: screen effects go in Screen Effects", nameOf(scene, e), effect)});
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

Result<ModuleTable> moduleScripts(const Scene& scene, ModuleScope scope) {
    const ServiceIndex index(scene);
    ModuleTable table;
    for (const Entity e : scene.entities()) {
        const auto* module = scene.tryGet<ModuleScript>(e);
        if (module == nullptr) continue;
        const std::string& name = scene.get<EntityInfo>(e).name;
        if (std::any_of(table.begin(), table.end(), [&](const auto& m) { return m.first == name; })) {
            return makeError(ErrorCode::InvalidData,
                             "Two module scripts are called '{}'; rename one (require finds them by name)", name);
        }
        const ServiceKind kind = index.serviceOf(e);
        if (scope == ModuleScope::Server && isClientService(kind)) continue;
        if (scope == ModuleScope::Client && isServerOnly(kind)) continue;
        table.emplace_back(name, module->script);
    }
    return table;
}

std::vector<TeamInfo> teams(const Scene& scene) {
    std::vector<TeamInfo> out;
    const Entity service = findService(scene, ServiceKind::Teams);
    if (service.isNull()) return out;
    for (const Entity e : scene.children(service)) {
        const auto* team = scene.tryGet<Team>(e);
        if (team == nullptr) continue;
        out.push_back({scene.get<EntityInfo>(e).name, team->color, team->autoAssign, e});
    }
    return out;
}

std::string pickTeam(const std::vector<TeamInfo>& teams, const std::vector<int>& counts) {
    std::string best;
    int bestCount = 0;
    for (std::size_t i = 0; i < teams.size(); ++i) {
        if (!teams[i].autoAssign) continue;
        const int count = i < counts.size() ? counts[i] : 0;
        if (best.empty() || count < bestCount) {
            best = teams[i].name;
            bestCount = count;
        }
    }
    return best;
}

std::span<const std::string_view> effectComponents() { return kEffects; }

std::string_view effectOf(const Scene& scene, Entity entity) {
    if (scene.tryGet<Glow>(entity) != nullptr) return kEffects[0];
    if (scene.tryGet<ColorGrade>(entity) != nullptr) return kEffects[1];
    if (scene.tryGet<Blur>(entity) != nullptr) return kEffects[2];
    if (scene.tryGet<Distortion>(entity) != nullptr) return kEffects[3];
    if (scene.tryGet<RetroScreen>(entity) != nullptr) return kEffects[4];
    if (scene.tryGet<ScreenShader>(entity) != nullptr) return kEffects[5];
    return {};
}

namespace {
template <class F>
bool effectFlag(const Scene& scene, Entity entity, F&& flag) {
    if (const auto* e = scene.tryGet<Glow>(entity)) return flag(*e);
    if (const auto* e = scene.tryGet<ColorGrade>(entity)) return flag(*e);
    if (const auto* e = scene.tryGet<Blur>(entity)) return flag(*e);
    if (const auto* e = scene.tryGet<Distortion>(entity)) return flag(*e);
    if (const auto* e = scene.tryGet<RetroScreen>(entity)) return flag(*e);
    if (const auto* e = scene.tryGet<ScreenShader>(entity)) return flag(*e);
    return false;
}
} // namespace

bool effectEnabled(const Scene& scene, Entity entity) {
    return effectFlag(scene, entity, [](const auto& e) { return e.enabled; });
}

bool effectCoversScreen(const Scene& scene, Entity entity) {
    return effectFlag(scene, entity, [](const auto& e) { return e.coversScreen; });
}

} // namespace px::scene
