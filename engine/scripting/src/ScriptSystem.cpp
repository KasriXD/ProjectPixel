#include "px/scripting/ScriptSystem.hpp"

#include "Internal.hpp"
#include "px/scene/Services.hpp"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace px::scripting {

using scene::Entity;

namespace {

const char* valueTypeName(const scene::ScriptValue& v) {
    switch (v.index()) {
        case 0: return "number";
        case 1: return "boolean";
        case 2: return "string";
        case 3: return "vector";
    }
    return "?";
}

void pushScriptValue(lua_State* L, const scene::ScriptValue& value) {
    std::visit(
        [L](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, double>) {
                lua_pushnumber(L, v);
            } else if constexpr (std::is_same_v<T, bool>) {
                lua_pushboolean(L, v);
            } else if constexpr (std::is_same_v<T, std::string>) {
                lua_pushlstring(L, v.data(), v.size());
            } else {
                lua_pushvector(L, v.x, v.y, 0.0f);
            }
        },
        value);
}

} // namespace

ScriptSystem::ScriptSystem(scene::Scene& scene, std::shared_ptr<const ScriptLibrary> library, IScriptHost& host,
                           const ScriptSystemOptions& options)
    : m_scene(scene), m_library(std::move(library)), m_host(host), m_options(options) {}

ScriptSystem::~ScriptSystem() = default; // closing the VM releases every reference

Result<std::unique_ptr<ScriptSystem>> ScriptSystem::create(scene::Scene& scene,
                                                           std::shared_ptr<const ScriptLibrary> library,
                                                           IScriptHost& host, const ScriptSystemOptions& options) {
    if (!library) library = std::make_shared<ScriptLibrary>();
    std::unique_ptr<ScriptSystem> system(new ScriptSystem(scene, std::move(library), host, options));
    ScriptSystem* raw = system.get();
    auto vm = ScriptVm::create(options.realm, options.limits, options.seed,
                               [raw](lua_State* L) { registerScriptApi(L, *raw); }, raw);
    if (!vm) return vm.error();
    system->m_vm = std::move(vm.value());

    // Instances are created in hierarchy order, then attachment order; this
    // is also the order in which their handlers run. (The list is copied:
    // module code runs while instances are created.) A client system goes
    // through Loads First, then Player Setup and Player Screen.
    std::vector<Entity> entities;
    if (options.realm == Realm::Authority) {
        entities = scene.entities();
    } else {
        for (const auto kind : {scene::ServiceKind::LoadsFirst, scene::ServiceKind::PlayerSetup,
                                scene::ServiceKind::PlayerScreen}) {
            const Entity service = scene::findService(scene, kind);
            if (service.isNull()) continue;
            for (const Entity e : scene.subtree(service)) {
                if (e != service) entities.push_back(e);
            }
        }
    }
    for (const Entity e : entities) {
        const auto* scripts = scene.tryGet<scene::Scripts>(e);
        if (scripts == nullptr || !system->runs(e)) continue;
        const std::vector<scene::AttachedScript> items = scripts->items;
        for (const auto& attached : items) {
            if (auto status = system->createInstance(e, attached); !status) return status.error();
        }
    }
    return system;
}

bool ScriptSystem::canSee(Entity entity) const {
    const scene::ServiceKind kind = scene::serviceOf(m_scene, entity);
    return m_options.realm == Realm::Authority ? !scene::isClientService(kind) : !scene::isServerOnly(kind);
}

bool ScriptSystem::canChange(Entity entity) const {
    if (m_options.realm == Realm::Authority) return canSee(entity);
    if (scene::isService(m_scene, entity)) return false;
    // Their own items, the layers and the screen effects: how this device's
    // picture looks (docs/layers.md#scripts, docs/screen-effects.md#from-a-script).
    const scene::ServiceKind kind = scene::serviceOf(m_scene, entity);
    return scene::isClientService(kind) || kind == scene::ServiceKind::Layers ||
           kind == scene::ServiceKind::ScreenEffects;
}

bool ScriptSystem::runs(Entity entity) const {
    const scene::ServiceKind kind = scene::serviceOf(m_scene, entity);
    if (m_options.realm == Realm::Authority) return !scene::isClientService(kind);
    if (kind == scene::ServiceKind::LoadsFirst) return true;
    return m_options.playerScripts && (kind == scene::ServiceKind::PlayerSetup || kind == scene::ServiceKind::PlayerScreen);
}

void ScriptSystem::startPlayerScripts() {
    if (m_options.realm != Realm::Client || m_options.playerScripts) return;
    m_options.playerScripts = true;
    for (const auto kind : {scene::ServiceKind::PlayerSetup, scene::ServiceKind::PlayerScreen}) {
        const Entity service = scene::findService(m_scene, kind);
        if (service.isNull()) continue;
        for (const Entity child : m_scene.children(service)) entityCreated(child);
    }
}

void ScriptSystem::deliverFromPlayer(Entity character, RemoteMessage message) {
    if (m_options.realm != Realm::Authority) return;
    EventValue value;
    if (message.value) std::visit([&](const auto& v) { value = v; }, *message.value);
    m_eventQueue.push_back({std::move(message.name), std::move(value), EventSource::Player, character});
}

void ScriptSystem::deliverChat(Entity character, std::string text) {
    if (m_options.realm != Realm::Authority) return;
    m_eventQueue.push_back({"chat", EventValue{std::move(text)}, EventSource::Chat, character});
}

void ScriptSystem::deliverFromServer(RemoteMessage message) {
    if (m_options.realm != Realm::Client) return;
    EventValue value;
    if (message.value) std::visit([&](const auto& v) { value = v; }, *message.value);
    m_eventQueue.push_back({std::move(message.name), std::move(value), EventSource::Server, {}});
}

std::string checkRemoteMessage(const RemoteMessage& message) {
    if (message.name.empty() || message.name.size() > kRemoteNameMax) {
        return std::format("message names are 1 to {} characters", kRemoteNameMax);
    }
    if (message.value) {
        if (const auto* text = std::get_if<std::string>(&*message.value); text != nullptr && text->size() > kRemoteStringMax) {
            return std::format("a message's text is at most {} bytes (this one is {})", kRemoteStringMax, text->size());
        }
        if (const auto* number = std::get_if<double>(&*message.value); number != nullptr && !std::isfinite(*number)) {
            return "a message's number must be finite";
        }
    }
    return {};
}

namespace {

// Host for describe(): no game, no input; output is discarded.
struct NullHost final : IScriptHost {
    int findAction(std::string_view) const override { return -1; }
    std::vector<std::string> actionNames() const override { return {}; }
    bool actionHeld(int) const override { return false; }
    bool actionPressed(int) const override { return false; }
    void addScore(int) override {}
    int score() const override { return 0; }
    void setObjective(std::string) override {}
    void completeLevel(std::string) override {}
    double timeSeconds() const override { return 0.0; }
    std::uint64_t tickCount() const override { return 0; }
    void requestDestroy(Entity) override {}
    void scriptLog(log::Level, std::string_view, std::string_view) override {}
    void scriptError(const ScriptError&) override {}
};

} // namespace

Result<BehaviourDescription> ScriptSystem::describe(std::shared_ptr<const ScriptLibrary> library,
                                                     assets::AssetId script, const ScriptLimits& limits,
                                                     const ModuleList& modules, Realm realm) {
    if (!library) return makeError(ErrorCode::NotFound, "No scripts are loaded");
    const CompiledScript* compiled = library->find(script);
    if (compiled == nullptr) return makeError(ErrorCode::NotFound, "Script {} is not loaded", script.toString());
    scene::Scene empty;
    NullHost host;
    ScriptSystemOptions options;
    options.limits = limits;
    options.modules = modules;
    options.realm = realm;
    auto system = create(empty, library, host, options);
    if (!system) return system.error();
    auto index = system.value()->loadBehaviour(*compiled);
    if (!index) return index.error();
    const Behaviour& behaviour = system.value()->m_behaviours[index.value()];
    BehaviourDescription description;
    description.properties = behaviour.defaults;
    for (std::size_t i = 0; i < kLifecycleEventCount; ++i) {
        if (behaviour.handlers[i] != 0) description.events.emplace_back(kLifecycleEventNames[i]);
    }
    return description;
}

Result<std::size_t> ScriptSystem::loadBehaviour(const CompiledScript& script) {
    if (const auto it = m_behaviourIndex.find(script.id); it != m_behaviourIndex.end()) return it->second;

    m_loadingScript = &script;
    auto moduleRef = m_vm->loadModule(script);
    m_loadingScript = nullptr;
    if (!moduleRef) {
        // Runtime errors already carry "file:line:"; prefix only bare messages.
        const std::string& message = moduleRef.error().message;
        if (message.starts_with(script.name)) return moduleRef.error();
        return makeError(moduleRef.error().code, "{}: {}", script.name, message);
    }

    Behaviour behaviour;
    behaviour.script = &script;
    behaviour.moduleRef = moduleRef.value();
    std::string problem;
    std::vector<std::string> typoWarnings;

    const ScriptVm::CallResult result = m_vm->runProtected([&](lua_State* L) {
        lua_getref(L, behaviour.moduleRef);
        if (!lua_istable(L, -1)) {
            problem = std::format("the script must end with `return <behaviour table>`, but it returned {}",
                                  luaL_typename(L, -1));
            return 0;
        }
        const int module = lua_gettop(L);

        std::vector<std::string> eventNames(kLifecycleEventNames.begin(), kLifecycleEventNames.end());
        for (std::size_t i = 0; i < kLifecycleEventCount; ++i) {
            lua_rawgetfield(L, module, kLifecycleEventNames[i]);
            if (lua_isfunction(L, -1)) {
                behaviour.handlers[i] = lua_ref(L, -1);
            } else if (!lua_isnil(L, -1)) {
                problem = std::format("'{}' must be a function (it is a {})", kLifecycleEventNames[i],
                                      luaL_typename(L, -1));
                return 0;
            }
            lua_pop(L, 1);
        }

        // Catch misspelled handlers ("Tik"), which would otherwise silently never run.
        lua_pushnil(L);
        while (lua_next(L, module) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_isfunction(L, -1)) {
                const std::string key = lua_tostring(L, -2);
                if (std::find(eventNames.begin(), eventNames.end(), key) == eventNames.end()) {
                    const std::string hint = suggestName(key, eventNames);
                    if (!hint.empty()) {
                        typoWarnings.push_back(std::format("function '{}' is not a lifecycle event{}", key, hint));
                    }
                }
            }
            lua_pop(L, 1);
        }

        lua_rawgetfield(L, module, "properties");
        if (lua_istable(L, -1)) {
            const int props = lua_gettop(L);
            lua_pushnil(L);
            while (lua_next(L, props) != 0) {
                if (lua_type(L, -2) != LUA_TSTRING) {
                    problem = "properties keys must be names";
                    return 0;
                }
                const std::string name = lua_tostring(L, -2);
                if (name == "entity") {
                    problem = "'entity' is reserved and cannot be a property name";
                    return 0;
                }
                switch (lua_type(L, -1)) {
                    case LUA_TNUMBER: behaviour.defaults.emplace_back(name, lua_tonumber(L, -1)); break;
                    case LUA_TBOOLEAN: behaviour.defaults.emplace_back(name, lua_toboolean(L, -1) != 0); break;
                    case LUA_TSTRING: behaviour.defaults.emplace_back(name, std::string(lua_tostring(L, -1))); break;
                    case LUA_TVECTOR: {
                        const float* v = lua_tovector(L, -1);
                        behaviour.defaults.emplace_back(name, Vec2{v[0], v[1]});
                        break;
                    }
                    default:
                        problem = std::format("property '{}' must default to a number, boolean, string or "
                                              "Vec2 (it is a {})",
                                              name, luaL_typename(L, -1));
                        return 0;
                }
                lua_pop(L, 1);
            }
            std::sort(behaviour.defaults.begin(), behaviour.defaults.end(),
                      [](const auto& a, const auto& b) { return a.first < b.first; });
        } else if (!lua_isnil(L, -1)) {
            problem = std::format("'properties' must be a table (it is a {})", luaL_typename(L, -1));
            return 0;
        }
        lua_pop(L, 1);

        // Shared metatable that makes instances inherit the behaviour's functions.
        lua_createtable(L, 0, 1);
        lua_pushvalue(L, module);
        lua_setfield(L, -2, "__index");
        lua_setreadonly(L, -1, true);
        behaviour.instanceMetatableRef = lua_ref(L, -1);
        return 0;
    });
    if (!result.ok) return makeError(ErrorCode::InvalidData, "{}: {}", script.name, result.message);
    if (!problem.empty()) return makeError(ErrorCode::InvalidData, "{}: {}", script.name, problem);
    for (const auto& w : typoWarnings) m_host.scriptLog(log::Level::Warn, script.name, w);

    m_behaviourIndex.emplace(script.id, m_behaviours.size());
    m_behaviours.push_back(std::move(behaviour));
    return m_behaviours.size() - 1;
}

Status ScriptSystem::createInstance(Entity entity, const scene::AttachedScript& component) {
    const auto* info = m_scene.tryGet<scene::EntityInfo>(entity);
    const std::string entityName = info != nullptr ? info->name : std::string("?");
    const CompiledScript* script = m_library->find(component.script);
    if (script == nullptr) {
        return makeError(ErrorCode::NotFound, "Entity '{}': Scripts refers to {}, which is not a loaded script asset",
                         entityName, component.script.toString());
    }
    auto behaviourIndex = loadBehaviour(*script);
    if (!behaviourIndex) return behaviourIndex.error();
    const Behaviour& behaviour = m_behaviours[behaviourIndex.value()];

    // Validate overrides against the declared properties.
    std::vector<std::string> declared;
    for (const auto& [name, value] : behaviour.defaults) declared.push_back(name);
    for (const auto& prop : component.properties) {
        const auto it = std::find_if(behaviour.defaults.begin(), behaviour.defaults.end(),
                                     [&](const auto& d) { return d.first == prop.name; });
        if (it == behaviour.defaults.end()) {
            return makeError(ErrorCode::InvalidData, "Entity '{}': {} has no property '{}'{}", entityName,
                             script->name, prop.name, suggestName(prop.name, declared));
        }
        if (it->second.index() != prop.value.index()) {
            return makeError(ErrorCode::InvalidData, "Entity '{}': property '{}' of {} must be a {}, not a {}",
                             entityName, prop.name, script->name, valueTypeName(it->second),
                             valueTypeName(prop.value));
        }
    }

    Instance instance;
    instance.entity = entity;
    instance.behaviour = behaviourIndex.value();
    instance.entityName = entityName;
    const ScriptVm::CallResult result = m_vm->runProtected([&](lua_State* L) {
        lua_createtable(L, 0, static_cast<int>(behaviour.defaults.size()) + 1);
        pushEntity(L, entity);
        lua_setfield(L, -2, "entity");
        for (const auto& [name, value] : behaviour.defaults) {
            pushScriptValue(L, value);
            lua_setfield(L, -2, name.c_str());
        }
        for (const auto& prop : component.properties) {
            pushScriptValue(L, prop.value);
            lua_setfield(L, -2, prop.name.c_str());
        }
        lua_getref(L, behaviour.instanceMetatableRef);
        lua_setmetatable(L, -2);
        instance.tableRef = lua_ref(L, -1);
        return 0;
    });
    if (!result.ok) {
        return makeError(ErrorCode::LimitExceeded, "Entity '{}': could not create script instance: {}", entityName,
                         result.message);
    }
    m_byEntity[entity.index].push_back(m_instances.size());
    m_instances.push_back(std::move(instance));
    return {};
}

void ScriptSystem::beginTick() {
    m_logLinesThisTick = 0;
    m_logLimitReported = false;
    // Compact instances of destroyed entities.
    if (std::any_of(m_instances.begin(), m_instances.end(), [](const Instance& i) { return i.destroyed; })) {
        // Listener owners are instance indices; remap them.
        std::vector<int> remap(m_instances.size(), -1);
        std::vector<Instance> kept;
        kept.reserve(m_instances.size());
        for (std::size_t i = 0; i < m_instances.size(); ++i) {
            if (m_instances[i].destroyed) continue;
            remap[i] = static_cast<int>(kept.size());
            kept.push_back(std::move(m_instances[i]));
        }
        m_instances = std::move(kept);
        m_byEntity.clear();
        for (std::size_t i = 0; i < m_instances.size(); ++i) m_byEntity[m_instances[i].entity.index].push_back(i);
        for (auto& l : m_listeners) {
            if (l.ownerInstance >= 0) l.ownerInstance = remap[static_cast<std::size_t>(l.ownerInstance)];
        }
    }
}

std::vector<std::size_t> ScriptSystem::instancesOf(Entity entity) const {
    std::vector<std::size_t> out;
    const auto it = m_byEntity.find(entity.index);
    if (it == m_byEntity.end()) return out;
    for (const std::size_t i : it->second) {
        const Instance& inst = m_instances[i];
        if (!inst.destroyed && inst.entity == entity) out.push_back(i);
    }
    return out;
}

bool ScriptSystem::hasScript(Entity entity) const { return !instancesOf(entity).empty(); }

std::string ScriptSystem::currentScriptName() const {
    if (!m_requireStack.empty()) return m_requireStack.back()->name; // a module's top-level code
    if (m_currentInstance >= 0) {
        const Instance& inst = m_instances[static_cast<std::size_t>(m_currentInstance)];
        return m_behaviours[inst.behaviour].script->name;
    }
    if (m_loadingScript != nullptr) return m_loadingScript->name;
    return "script";
}

void ScriptSystem::reportError(const std::string& script, const std::string& entity, const std::string& phase,
                               const ScriptVm::CallResult& result) {
    ++m_errorCount;
    ScriptError error;
    error.script = script;
    error.entity = entity;
    error.phase = phase;
    error.message = result.message;
    if (const CompiledScript* compiled = m_library->findByName(script)) error.message = compiled->locate(result.message);
    error.traceback = result.traceback;
    m_host.scriptError(error);
}

void ScriptSystem::disable(std::size_t index) {
    Instance& inst = m_instances[index];
    inst.enabled = false;
    const int owner = static_cast<int>(index);
    // Their tweens go on; their callbacks do not.
    for (Tween& t : m_tweens) {
        if (t.ownerInstance == owner && t.doneRef != 0) {
            m_vm->releaseRef(t.doneRef);
            t.doneRef = 0;
        }
    }
    std::erase_if(m_listeners, [&](const Listener& l) {
        if (l.ownerInstance != owner) return false;
        m_vm->releaseRef(l.functionRef);
        return true;
    });
}

void ScriptSystem::call(std::size_t index, LifecycleEvent event, Entity other, float dt, const std::string* text) {
    {
        const Instance& inst = m_instances[index];
        if (!inst.enabled || inst.destroyed) return;
    }
    const std::size_t behaviourIndex = m_instances[index].behaviour;
    const int handler = m_behaviours[behaviourIndex].handlers[static_cast<std::size_t>(event)];
    if (handler == 0) return;
    const int tableRef = m_instances[index].tableRef;

    m_currentInstance = static_cast<int>(index);
    const ScriptVm::CallResult result = m_vm->call(handler, [&](lua_State* L) {
        lua_getref(L, tableRef);
        switch (event) {
            case LifecycleEvent::Tick: lua_pushnumber(L, dt); return 2;
            case LifecycleEvent::TriggerEnter:
            case LifecycleEvent::TriggerExit:
            case LifecycleEvent::PlayerJoined:
            case LifecycleEvent::PlayerLeft:
            case LifecycleEvent::PlayerAway:
            case LifecycleEvent::PlayerBack: pushEntity(L, other); return 2;
            case LifecycleEvent::Purchased:
                pushEntity(L, other);
                if (text != nullptr) lua_pushlstring(L, text->data(), text->size());
                else lua_pushnil(L);
                return 3;
            default: return 1;
        }
    });
    m_currentInstance = -1;
    if (!result.ok) {
        reportError(m_behaviours[behaviourIndex].script->name, m_instances[index].entityName,
                    kLifecycleEventNames[static_cast<std::size_t>(event)], result);
        disable(index);
    }
}

void ScriptSystem::start() {
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        Instance& inst = m_instances[i];
        if (inst.started || inst.destroyed || !inst.enabled) continue;
        inst.started = true;
        call(i, LifecycleEvent::Start);
    }
}

void ScriptSystem::tick(float dt) {
    advanceTweens(dt);
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        const Instance& inst = m_instances[i];
        if (!inst.started) continue;
        call(i, LifecycleEvent::Tick, scene::kNullEntity, dt);
    }
}

void ScriptSystem::triggerEnter(Entity self, Entity other) {
    for (const std::size_t i : instancesOf(self)) {
        if (m_instances[i].started) call(i, LifecycleEvent::TriggerEnter, other);
    }
}

void ScriptSystem::triggerExit(Entity self, Entity other) {
    for (const std::size_t i : instancesOf(self)) {
        if (m_instances[i].started) call(i, LifecycleEvent::TriggerExit, other);
    }
}

void ScriptSystem::entityDestroyed(Entity entity) {
    const std::vector<std::size_t> instances = instancesOf(entity);
    for (const std::size_t i : instances) {
        if (m_instances[i].started) call(i, LifecycleEvent::Destroy);
    }
    for (const std::size_t i : instances) {
        disable(i);
        m_instances[i].destroyed = true;
        m_vm->releaseRef(m_instances[i].tableRef);
        m_instances[i].tableRef = 0;
    }
    if (!instances.empty()) m_byEntity.erase(entity.index);
    if (const auto it = m_entityHandles.find(entity.index);
        it != m_entityHandles.end() && it->second.generation == entity.generation) {
        m_vm->releaseRef(it->second.ref);
        m_entityHandles.erase(it);
    }
}

void ScriptSystem::entityCreated(Entity root) {
    if (!m_scene.isAlive(root) || !runs(root)) return;
    for (const Entity e : m_scene.subtree(root)) {
        const auto* scripts = m_scene.tryGet<scene::Scripts>(e);
        if (scripts == nullptr || !instancesOf(e).empty()) continue;
        const std::vector<scene::AttachedScript> items = scripts->items; // module code may run
        for (const auto& attached : items) {
            if (auto status = createInstance(e, attached); !status) {
                ++m_errorCount;
                ScriptError error;
                const auto* info = m_scene.tryGet<scene::EntityInfo>(e);
                error.entity = info != nullptr ? info->name : std::string("?");
                const CompiledScript* script = m_library->find(attached.script);
                error.script = script != nullptr ? script->name : attached.script.toString();
                error.phase = "create";
                error.message = status.error().message;
                m_host.scriptError(error);
            }
        }
    }
}

void ScriptSystem::playerJoined(Entity character) {
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (m_instances[i].started) call(i, LifecycleEvent::PlayerJoined, character);
    }
}

void ScriptSystem::purchased(Entity character, const std::string& product) {
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (m_instances[i].started) call(i, LifecycleEvent::Purchased, character, 0.0f, &product);
    }
}

void ScriptSystem::playerAway(Entity character) {
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (m_instances[i].started) call(i, LifecycleEvent::PlayerAway, character);
    }
}

void ScriptSystem::playerBack(Entity character) {
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (m_instances[i].started) call(i, LifecycleEvent::PlayerBack, character);
    }
}

void ScriptSystem::playerLeft(Entity character) {
    const std::size_t count = m_instances.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (m_instances[i].started) call(i, LifecycleEvent::PlayerLeft, character);
    }
}

bool ScriptSystem::deliverEvents() {
    if (m_eventQueue.empty()) return false;
    const int maxDeliveries = m_options.limits.maxEventDeliveriesPerTick;
    int deliveries = 0;
    for (std::size_t q = 0; q < m_eventQueue.size(); ++q) {
        const QueuedEvent event = m_eventQueue[q]; // copy: handlers may emit more events
        std::string valueText = std::visit(
            [this](const auto& v) -> std::string {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, std::monostate>) return "nil";
                else if constexpr (std::is_same_v<T, double>) return std::format("{}", v);
                else if constexpr (std::is_same_v<T, bool>) return v ? "true" : "false";
                else if constexpr (std::is_same_v<T, std::string>) return v;
                else if constexpr (std::is_same_v<T, Vec2>) return std::format("({}, {})", v.x, v.y);
                else {
                    const auto* info = m_scene.tryGet<scene::EntityInfo>(v);
                    return "Entity(" + (info ? info->name : std::string("destroyed")) + ")";
                }
            },
            event.value);
        const char* prefix = event.source == EventSource::Player   ? "from a player: "
                             : event.source == EventSource::Server ? "from the server: "
                             : event.source == EventSource::Chat   ? "chat: "
                                                                   : "";
        m_host.scriptEvent(prefix + event.name, valueText);

        std::vector<int> ids;
        for (const Listener& l : m_listeners) {
            if (l.event == event.name && l.source == event.source) ids.push_back(l.id);
        }
        for (const int id : ids) {
            const auto it = std::find_if(m_listeners.begin(), m_listeners.end(),
                                         [id](const Listener& l) { return l.id == id; });
            if (it == m_listeners.end()) continue; // removed by an earlier handler
            if (++deliveries > maxDeliveries) {
                ScriptVm::CallResult overflow;
                overflow.ok = false;
                overflow.limitExceeded = true;
                overflow.message = std::format("more than {} event deliveries in one tick; remaining events "
                                               "were dropped (events triggering each other endlessly?)",
                                               maxDeliveries);
                reportError(it->script, "", "event '" + event.name + "'", overflow);
                m_eventQueue.clear();
                return true;
            }
            const int owner = it->ownerInstance;
            const int functionRef = it->functionRef;
            const std::string script = it->script;
            m_currentInstance = owner;
            const ScriptVm::CallResult result = m_vm->call(functionRef, [&](lua_State* L) {
                if (event.source == EventSource::Player || event.source == EventSource::Chat) {
                    // The player's character (nil once it has gone), then the value.
                    if (m_scene.isAlive(event.from)) {
                        pushEntity(L, event.from);
                    } else {
                        lua_pushnil(L);
                    }
                    pushEventValue(L, event.value);
                    return 2;
                }
                pushEventValue(L, event.value);
                return 1;
            });
            m_currentInstance = -1;
            if (!result.ok) {
                const std::string entity =
                    owner >= 0 ? m_instances[static_cast<std::size_t>(owner)].entityName : std::string();
                reportError(script, entity, "event '" + event.name + "'", result);
                if (owner >= 0) {
                    disable(static_cast<std::size_t>(owner));
                } else {
                    std::erase_if(m_listeners, [&](const Listener& l) {
                        if (l.id != id) return false;
                        m_vm->releaseRef(l.functionRef);
                        return true;
                    });
                }
            }
        }
    }
    m_eventQueue.clear();
    return true;
}

ScriptStats ScriptSystem::stats() const {
    ScriptStats s;
    s.behaviours = m_behaviours.size();
    for (const Instance& i : m_instances) {
        if (i.destroyed) continue;
        ++s.instances;
        if (!i.enabled) ++s.disabledInstances;
        if (m_behaviours[i.behaviour].handlers[static_cast<std::size_t>(LifecycleEvent::Tick)] != 0) ++s.tickHandlers;
    }
    s.errors = m_errorCount;
    s.memoryBytes = m_vm->memoryUsed();
    return s;
}

} // namespace px::scripting

namespace px::scripting {

// --- Tweens ---------------------------------------------------------------------------------

std::span<const std::string_view> ScriptSystem::easingNames() {
    static constexpr std::string_view names[] = {"linear",  "inQuad",   "outQuad",   "inOutQuad", "inCubic",
                                                 "outCubic", "inOutCubic", "inSine",  "outSine",   "inOutSine",
                                                 "inBack",  "outBack",  "inOutBack", "outBounce", "outElastic"};
    return names;
}

float ScriptSystem::ease(Easing easing, float t) {
    constexpr float kPi = 3.14159265358979f;
    t = std::clamp(t, 0.0f, 1.0f);
    const auto bounceOut = [](float x) {
        constexpr float n = 7.5625f;
        constexpr float d = 2.75f;
        if (x < 1.0f / d) return n * x * x;
        if (x < 2.0f / d) {
            x -= 1.5f / d;
            return n * x * x + 0.75f;
        }
        if (x < 2.5f / d) {
            x -= 2.25f / d;
            return n * x * x + 0.9375f;
        }
        x -= 2.625f / d;
        return n * x * x + 0.984375f;
    };
    constexpr float c1 = 1.70158f;
    constexpr float c2 = c1 * 1.525f;
    constexpr float c3 = c1 + 1.0f;
    switch (easing) {
        case Easing::Linear: return t;
        case Easing::InQuad: return t * t;
        case Easing::OutQuad: return 1.0f - (1.0f - t) * (1.0f - t);
        case Easing::InOutQuad: return t < 0.5f ? 2.0f * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) / 2.0f;
        case Easing::InCubic: return t * t * t;
        case Easing::OutCubic: return 1.0f - std::pow(1.0f - t, 3.0f);
        case Easing::InOutCubic: return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
        case Easing::InSine: return 1.0f - std::cos(t * kPi / 2.0f);
        case Easing::OutSine: return std::sin(t * kPi / 2.0f);
        case Easing::InOutSine: return -(std::cos(kPi * t) - 1.0f) / 2.0f;
        case Easing::InBack: return c3 * t * t * t - c1 * t * t;
        case Easing::OutBack: return 1.0f + c3 * std::pow(t - 1.0f, 3.0f) + c1 * std::pow(t - 1.0f, 2.0f);
        case Easing::InOutBack:
            return t < 0.5f ? (std::pow(2.0f * t, 2.0f) * ((c2 + 1.0f) * 2.0f * t - c2)) / 2.0f
                            : (std::pow(2.0f * t - 2.0f, 2.0f) * ((c2 + 1.0f) * (t * 2.0f - 2.0f) + c2) + 2.0f) / 2.0f;
        case Easing::OutBounce: return bounceOut(t);
        case Easing::OutElastic: {
            if (t == 0.0f || t == 1.0f) return t;
            const float c4 = (2.0f * kPi) / 3.0f;
            return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * c4) + 1.0f;
        }
    }
    return t;
}

bool ScriptSystem::readTrack(Entity entity, TweenTrack& track, std::array<double, 4>& out) {
    using FK = scene::FieldKind;
    switch (track.target) {
        case TweenTrack::Target::WorldPosition: {
            if (m_scene.tryGet<scene::Transform>(entity) == nullptr) return false;
            const Vec2 p = m_scene.worldPosition(entity);
            out = {p.x, p.y, 0.0, 0.0};
            return true;
        }
        case TweenTrack::Target::Alpha: {
            if (const auto* sprite = m_scene.tryGet<scene::Sprite>(entity)) {
                out[0] = sprite->tint.a / 255.0;
                return true;
            }
            if (const auto* text = m_scene.tryGet<scene::Text>(entity)) {
                out[0] = text->color.a / 255.0;
                return true;
            }
            return false;
        }
        case TweenTrack::Target::Field: {
            void* c = track.component->get(m_scene, entity);
            if (c == nullptr) return false;
            const scene::FieldInfo& f = *track.field;
            if (f.kind == FK::Float) out[0] = f.ref<float>(c);
            else if (f.kind == FK::Int) out[0] = f.ref<int>(c);
            else if (f.kind == FK::Vec2) out = {f.ref<Vec2>(c).x, f.ref<Vec2>(c).y, 0.0, 0.0};
            else if (f.kind == FK::Color) {
                const Color col = f.ref<Color>(c);
                out = {static_cast<double>(col.r), static_cast<double>(col.g), static_cast<double>(col.b),
                       static_cast<double>(col.a)};
            } else {
                return false;
            }
            return true;
        }
    }
    return false;
}

void ScriptSystem::writeTrack(Entity entity, const TweenTrack& track, const std::array<double, 4>& v) {
    using FK = scene::FieldKind;
    const auto byte = [](double x) { return static_cast<std::uint8_t>(std::clamp(std::lround(x), 0L, 255L)); };
    switch (track.target) {
        case TweenTrack::Target::WorldPosition:
            if (m_scene.tryGet<scene::Transform>(entity) != nullptr) {
                m_scene.setWorldPosition(entity, {static_cast<float>(v[0]), static_cast<float>(v[1])});
            }
            return;
        case TweenTrack::Target::Alpha:
            if (auto* sprite = m_scene.tryGet<scene::Sprite>(entity)) {
                sprite->tint.a = byte(v[0] * 255.0);
            } else if (auto* text = m_scene.tryGet<scene::Text>(entity)) {
                text->color.a = byte(v[0] * 255.0);
            }
            return;
        case TweenTrack::Target::Field: {
            void* c = track.component->get(m_scene, entity);
            if (c == nullptr) return;
            const scene::FieldInfo& f = *track.field;
            const auto clampTo = [&f](double x) {
                if (f.range.min != -scene::kUnbounded) x = std::max(x, f.range.min);
                if (f.range.max != scene::kUnbounded) x = std::min(x, f.range.max);
                return x;
            };
            if (f.kind == FK::Float) f.ref<float>(c) = static_cast<float>(clampTo(v[0]));
            else if (f.kind == FK::Int) f.ref<int>(c) = static_cast<int>(std::lround(clampTo(v[0])));
            else if (f.kind == FK::Vec2) f.ref<Vec2>(c) = {static_cast<float>(clampTo(v[0])), static_cast<float>(clampTo(v[1]))};
            else if (f.kind == FK::Color) f.ref<Color>(c) = Color{byte(v[0]), byte(v[1]), byte(v[2]), byte(v[3])};
            return;
        }
    }
}

void ScriptSystem::releaseTween(Tween& tween) {
    if (tween.doneRef != 0) m_vm->releaseRef(tween.doneRef);
    tween.doneRef = 0;
}

void ScriptSystem::advanceTweens(float dt) {
    if (m_tweens.empty()) return;
    struct Done {
        int ref;
        int owner;
        Entity entity;
        std::string script;
    };
    std::vector<Done> done;
    for (Tween& t : m_tweens) {
        if (!m_scene.isAlive(t.entity)) {
            t.tracks.clear(); // removed below, without its callback
            continue;
        }
        t.time += dt;
        if (t.time < t.delay) continue;
        if (!t.started) {
            t.started = true;
            std::erase_if(t.tracks, [&](TweenTrack& track) { return !readTrack(t.entity, track, track.from); });
        }
        // (Sums of tick lengths are a little off: a run within a millionth of its end has ended.)
        float run = t.duration > 0.0f ? (t.time - t.delay) / t.duration : 1.0f;
        const bool finishedRun = run >= 1.0f - 1.0e-5f;
        if (finishedRun) run = 1.0f;
        const float e = ease(t.easing, t.forward ? std::min(run, 1.0f) : 1.0f - std::min(run, 1.0f));
        for (const TweenTrack& track : t.tracks) {
            std::array<double, 4> v{};
            for (int i = 0; i < track.size; ++i) {
                v[static_cast<std::size_t>(i)] = track.from[static_cast<std::size_t>(i)] +
                                                 (track.to[static_cast<std::size_t>(i)] - track.from[static_cast<std::size_t>(i)]) * e;
            }
            writeTrack(t.entity, track, v);
        }
        if (!finishedRun) continue;
        if (t.loops != 0) {
            if (t.loops > 0) --t.loops;
            t.time = 0.0f;
            t.delay = 0.0f; // the delay is only before the first run
            if (t.yoyo) t.forward = !t.forward;
            continue;
        }
        if (t.doneRef != 0) {
            done.push_back({t.doneRef, t.ownerInstance, t.entity, t.script});
            t.doneRef = 0;
        }
        t.tracks.clear();
    }
    std::erase_if(m_tweens, [this](Tween& t) {
        if (!t.tracks.empty() || !t.started) {
            if (m_scene.isAlive(t.entity)) return false;
        }
        releaseTween(t);
        return true;
    });
    for (const Done& d : done) {
        if (d.owner >= 0) {
            const Instance& inst = m_instances[static_cast<std::size_t>(d.owner)];
            if (!inst.enabled || inst.destroyed) {
                m_vm->releaseRef(d.ref);
                continue;
            }
        }
        m_currentInstance = d.owner;
        const ScriptVm::CallResult result = m_vm->call(d.ref, [&](lua_State* L) {
            if (m_scene.isAlive(d.entity)) {
                pushEntity(L, d.entity);
            } else {
                lua_pushnil(L);
            }
            return 1;
        });
        m_currentInstance = -1;
        m_vm->releaseRef(d.ref);
        if (!result.ok) {
            const std::string entity =
                d.owner >= 0 ? m_instances[static_cast<std::size_t>(d.owner)].entityName : std::string();
            reportError(d.script, entity, "a tween's done function", result);
            if (d.owner >= 0) disable(static_cast<std::size_t>(d.owner));
        }
    }
}

} // namespace px::scripting
