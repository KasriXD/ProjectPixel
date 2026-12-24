// The gameplay scripting API (version 1).
//
// Every function, property, method and lifecycle event is described once in
// kBindings below. That table registers the Luau functions, decides what
// exists in each realm, and generates docs/scripting-api.md. Add new API
// here, then regenerate the reference (see CONTRIBUTING.md).

#include "Internal.hpp"

#include "px/physics/RigidWorld.hpp"
#include "px/scene/Colliders.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ApiReference.hpp"
#include "px/scripting/ScriptSystem.hpp"
#include "px/shading/Shader.hpp"
#include "px/text/RichText.hpp"
#include "px/text/Typing.hpp"

#include "px/core/Guid.hpp"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <optional>
#include <variant>
#include <string>
#include <unordered_map>
#include <vector>

namespace px::scripting {

namespace {

constexpr int kEntityTag = 1;

struct EntityRef {
    std::uint32_t index;
    std::uint32_t generation;
};

std::size_t editDistance(std::string_view a, std::string_view b) {
    std::vector<std::size_t> prev(b.size() + 1);
    std::vector<std::size_t> cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = j;
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
            const std::size_t cost = lower(a[i - 1]) == lower(b[j - 1]) ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

} // namespace

// " (did you mean 'x'?)" when a candidate is a close spelling of `name`.
std::string suggestName(std::string_view name, const std::vector<std::string>& candidates) {
    std::string best;
    std::size_t bestDistance = 3;
    for (const auto& c : candidates) {
        const std::size_t d = editDistance(name, c);
        if (d < bestDistance) {
            bestDistance = d;
            best = c;
        }
    }
    return best.empty() ? std::string() : std::format(" (did you mean '{}'?)", best);
}

using Getter = void (*)(lua_State*, ScriptSystem&, scene::Entity);
using Setter = void (*)(lua_State*, ScriptSystem&, scene::Entity, int valueIndex);

struct Binding {
    ApiMember info;
    lua_CFunction function = nullptr; // Function, Method, Global
    Getter get = nullptr;             // Property
    Setter set = nullptr;             // Property (writable)
};

struct Bindings {
    static ScriptSystem& system(lua_State* L) { return *static_cast<ScriptSystem*>(ScriptVm::from(L).owner()); }

    // --- argument helpers ---------------------------------------------------------

    static scene::Entity checkEntity(lua_State* L, int idx) {
        auto* ref = static_cast<EntityRef*>(lua_touserdatatagged(L, idx, kEntityTag));
        if (ref == nullptr) luaL_typeerrorL(L, idx, "Entity");
        return scene::Entity{ref->index, ref->generation};
    }

    static scene::Entity checkLiveEntity(lua_State* L, int idx) {
        const scene::Entity e = checkEntity(L, idx);
        if (!system(L).m_scene.isAlive(e)) {
            luaL_errorL(L, "this entity has been destroyed (check with entity:isValid())");
        }
        return e;
    }

    static std::string entityName(ScriptSystem& s, scene::Entity e) {
        const auto* info = s.m_scene.tryGet<scene::EntityInfo>(e);
        return info != nullptr ? info->name : std::string("?");
    }

    template <class T>
    static T& need(lua_State* L, ScriptSystem& s, scene::Entity e, const char* component) {
        T* c = s.m_scene.tryGet<T>(e);
        if (c == nullptr) {
            const std::string name = entityName(s, e);
            luaL_errorL(L, "entity '%s' has no %s component", name.c_str(), component);
        }
        return *c;
    }

    static Vec2 checkVec2(lua_State* L, int idx) {
        const float* v = luaL_checkvector(L, idx);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1])) luaL_argerrorL(L, idx, "vector must be finite");
        return {v[0], v[1]};
    }

    static double checkFinite(lua_State* L, int idx) {
        const double n = luaL_checknumber(L, idx);
        if (!std::isfinite(n)) luaL_argerrorL(L, idx, "number must be finite");
        return n;
    }

    static void requireAuthority(lua_State* L, const char* what) {
        if (system(L).realm() != Realm::Authority) {
            luaL_errorL(L, "%s is only available to authority (server) scripts", what);
        }
    }
    static void requireClient(lua_State* L, const char* what) {
        if (system(L).realm() != Realm::Client) {
            luaL_errorL(L, "%s is only available to client scripts (in Player Screen, Player Setup or Loads First)",
                        what);
        }
    }
    // The client side of the boundary (docs/client-scripts.md): client scripts
    // change only their own items.
    static void checkChangeable(lua_State* L, scene::Entity e, const char* what) {
        ScriptSystem& s = system(L);
        if (s.canChange(e)) return;
        const auto* info = s.m_scene.tryGet<scene::EntityInfo>(e);
        luaL_errorL(L,
                    "%s: client scripts change only their own items (in Player Screen, Player Setup or Loads "
                    "First), and '%s' is not one; ask the server's scripts with Events.toServer",
                    what, info != nullptr ? info->name.c_str() : "?");
    }

    static int checkAction(lua_State* L, int idx) {
        const char* name = luaL_checkstring(L, idx);
        ScriptSystem& s = system(L);
        const int action = s.m_host.findAction(name);
        if (action < 0) {
            const std::string hint = suggestName(name, s.m_host.actionNames());
            luaL_errorL(L, "unknown input action '%s'%s", name, hint.c_str());
        }
        return action;
    }

    // --- globals ------------------------------------------------------------------

    static int vec2(lua_State* L) {
        const double x = checkFinite(L, 1);
        const double y = checkFinite(L, 2);
        lua_pushvector(L, static_cast<float>(x), static_cast<float>(y), 0.0f);
        return 1;
    }

    static int logLine(lua_State* L, log::Level level) {
        ScriptSystem& s = system(L);
        const ScriptLimits& limits = s.m_options.limits;
        if (s.m_logLinesThisTick >= limits.maxLogLinesPerTick) {
            if (!s.m_logLimitReported) {
                s.m_logLimitReported = true;
                s.m_host.scriptLog(log::Level::Warn, s.currentScriptName(),
                                   std::format("more than {} lines printed this tick; further output is dropped",
                                               limits.maxLogLinesPerTick));
            }
            return 0;
        }
        ++s.m_logLinesThisTick;
        std::string text;
        const int n = lua_gettop(L);
        for (int i = 1; i <= n && text.size() < limits.maxLogLineLength; ++i) {
            size_t len = 0;
            const char* part = luaL_tolstring(L, i, &len);
            if (i > 1) text += '\t';
            text.append(part, len);
            lua_pop(L, 1);
        }
        if (text.size() > limits.maxLogLineLength) {
            text.resize(limits.maxLogLineLength);
            text += "...";
        }
        s.m_host.scriptLog(level, s.currentScriptName(), text);
        return 0;
    }
    static int print(lua_State* L) { return logLine(L, log::Level::Info); }
    static int warn(lua_State* L) { return logLine(L, log::Level::Warn); }

    // --- Game -----------------------------------------------------------------------

    static int gameAddScore(lua_State* L) {
        const double amount = checkFinite(L, 1);
        if (amount != std::floor(amount) || std::abs(amount) > 1.0e9) {
            luaL_argerrorL(L, 1, "score amount must be a whole number");
        }
        system(L).m_host.addScore(static_cast<int>(amount));
        return 0;
    }
    static int gameGetScore(lua_State* L) {
        lua_pushinteger(L, system(L).m_host.score());
        return 1;
    }
    static int gameGetObjective(lua_State* L) {
        const std::string text = system(L).m_host.objective();
        lua_pushlstring(L, text.data(), text.size());
        return 1;
    }
    static int gameSetObjective(lua_State* L) {
        size_t len = 0;
        const char* text = luaL_checklstring(L, 1, &len);
        if (len > 200) luaL_argerrorL(L, 1, "objective text is limited to 200 characters");
        system(L).m_host.setObjective(std::string(text, len));
        return 0;
    }
    static int gameCompleteLevel(lua_State* L) {
        size_t len = 0;
        const char* text = luaL_optlstring(L, 1, "Level complete!", &len);
        if (len > 200) luaL_argerrorL(L, 1, "message is limited to 200 characters");
        system(L).m_host.completeLevel(std::string(text, len));
        return 0;
    }
    static int gameIsLoaded(lua_State* L) {
        lua_pushboolean(L, system(L).m_host.gameLoaded());
        return 1;
    }
    static int gameTime(lua_State* L) {
        lua_pushnumber(L, system(L).m_host.timeSeconds());
        return 1;
    }
    static int gameTickCount(lua_State* L) {
        lua_pushnumber(L, static_cast<double>(system(L).m_host.tickCount()));
        return 1;
    }

    // --- World ----------------------------------------------------------------------

    static int worldFind(lua_State* L) {
        const char* name = luaL_checkstring(L, 1);
        ScriptSystem& s = system(L);
        // Services are not entities to scripts: the first entity of that name that is not one
        // (and that this side sees).
        for (const scene::Entity e : s.m_scene.entities()) {
            const auto& info = s.m_scene.get<scene::EntityInfo>(e);
            if (info.name != name || s.m_scene.tryGet<scene::Service>(e) != nullptr || !s.canSee(e)) continue;
            s.pushEntity(L, e);
            return 1;
        }
        lua_pushnil(L);
        return 1;
    }

    // --- Module scripts -------------------------------------------------------------

    // Runs a module's code in its own environment (inside require's protected call).
    static int runModule(lua_State* L) {
        const auto* script = static_cast<const CompiledScript*>(lua_tolightuserdata(L, 1));
        lua_settop(L, 0);
        lua_State* thread = lua_newthread(L);
        luaL_sandboxthread(thread);
        const std::string chunkName = "@" + script->name;
        if (luau_load(thread, chunkName.c_str(), script->bytecode.data(), script->bytecode.size(), 0) != 0) {
            lua_xmove(thread, L, 1);
            lua_error(L);
        }
        lua_xmove(thread, L, 1); // the chunk
        lua_remove(L, 1);        // the thread (the chunk keeps what it needs)
        lua_call(L, 0, LUA_MULTRET);
        return lua_gettop(L);
    }

    static int require(lua_State* L) {
        size_t length = 0;
        const char* raw = luaL_checklstring(L, 1, &length);
        const std::string name(raw, length);
        ScriptSystem& s = system(L);
        const auto& modules = s.m_options.modules;
        const auto found = std::find_if(modules.begin(), modules.end(), [&](const auto& m) { return m.first == name; });
        if (found == modules.end()) {
            std::vector<std::string> names;
            for (const auto& m : modules) names.push_back(m.first);
            const std::string hint = suggestName(name, names);
            luaL_errorL(L, "no module script is called '%s'%s (require finds module scripts by their name in the "
                           "Explorer)",
                        name.c_str(), hint.c_str());
        }
        const CompiledScript* script = s.m_library->find(found->second);
        if (script == nullptr) luaL_errorL(L, "module script '%s': its script is not loaded", name.c_str());
        const std::string key = script->id.toString();

        if (s.m_modulesRef == 0) {
            lua_createtable(L, 0, 4);
            s.m_modulesRef = lua_ref(L, -1);
            lua_pop(L, 1);
        }
        lua_getref(L, s.m_modulesRef);
        lua_getfield(L, -1, key.c_str());
        if (!lua_isnil(L, -1)) return 1; // run before: the same value for everyone
        lua_pop(L, 2);

        if (std::find(s.m_requireStack.begin(), s.m_requireStack.end(), script) != s.m_requireStack.end()) {
            std::string chain;
            for (const CompiledScript* m : s.m_requireStack) chain += m->name + " -> ";
            chain += script->name;
            luaL_errorL(L, "module scripts require each other in a loop: %s", chain.c_str());
        }
        if (s.m_requireStack.size() >= kMaxRequireDepth) {
            luaL_errorL(L, "module scripts require each other more than %d deep", static_cast<int>(kMaxRequireDepth));
        }

        // Protected, so the module is always taken off the stack; its error is then raised here.
        const int base = lua_gettop(L);
        s.m_requireStack.push_back(script);
        lua_pushcfunction(L, &Bindings::runModule, "require");
        lua_pushlightuserdata(L, const_cast<CompiledScript*>(script));
        const int status = lua_pcall(L, 1, LUA_MULTRET, 0);
        s.m_requireStack.pop_back();
        if (status != LUA_OK) lua_error(L);
        const int results = lua_gettop(L) - base;
        if (results != 1 || lua_isnil(L, -1)) {
            luaL_errorL(L, "module script '%s' (%s) must end with `return` and one value (it returned %d)", name.c_str(),
                        script->name.c_str(), results == 1 ? 0 : results);
        }
        lua_getref(L, s.m_modulesRef);
        lua_pushvalue(L, -2);
        lua_setfield(L, -2, key.c_str());
        lua_pop(L, 1);
        return 1;
    }
    static int worldAtmosphere(lua_State* L) {
        ScriptSystem& s = system(L);
        const scene::Entity atmosphere = scene::findService(s.m_scene, scene::ServiceKind::Atmosphere);
        if (atmosphere.isNull()) {
            lua_pushnil(L);
        } else {
            s.pushEntity(L, atmosphere, true);
        }
        return 1;
    }
    static int worldFindById(lua_State* L) {
        const char* text = luaL_checkstring(L, 1);
        ScriptSystem& s = system(L);
        const auto id = Guid::parse(text);
        const scene::Entity e = id ? s.m_scene.findById(*id) : scene::kNullEntity;
        if (e.isNull()) {
            lua_pushnil(L);
        } else {
            s.pushEntity(L, e);
        }
        return 1;
    }
    static int worldFindWithTag(lua_State* L) {
        const char* tag = luaL_checkstring(L, 1);
        ScriptSystem& s = system(L);
        lua_createtable(L, 0, 0);
        int n = 0;
        for (const scene::Entity e : s.m_scene.entities()) {
            const auto* tags = s.m_scene.tryGet<scene::Tags>(e);
            if (tags == nullptr || !tags->has(tag) || !s.canSee(e)) continue;
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }

    static int worldSpawn(lua_State* L) {
        requireAuthority(L, "World.spawn");
        size_t length = 0;
        const char* name = luaL_checklstring(L, 1, &length);
        ScriptSystem& s = system(L);
        const scene::Entity parent = lua_isnoneornil(L, 3) ? scene::kNullEntity : checkLiveEntity(L, 3);
        Vec2 position{};
        if (!lua_isnoneornil(L, 2)) {
            position = checkVec2(L, 2);
        } else if (!parent.isNull()) {
            position = s.m_scene.worldPosition(parent);
        }
        auto spawned = s.m_host.spawnPrefab(std::string_view(name, length), position, parent);
        if (!spawned) luaL_errorL(L, "World.spawn: %s", spawned.error().message.c_str());
        s.pushEntity(L, spawned.value());
        return 1;
    }

    // --- Sound: sounds and music (docs/audio.md) --------------------------------------

    static assets::AssetId checkSound(lua_State* L, int idx, const char* what) {
        size_t length = 0;
        const char* name = luaL_checklstring(L, idx, &length);
        ScriptSystem& s = system(L);
        const assets::AssetId id = s.m_host.findSound(std::string_view(name, length));
        if (id.isNil()) {
            const std::string hint = suggestName(name, s.m_host.soundNames());
            luaL_errorL(L, "%s: no sound named '%s'%s", what, name, hint.c_str());
        }
        return id;
    }
    static float optionalLevel(lua_State* L, int idx, double fallback, double lo, double hi) {
        if (lua_isnoneornil(L, idx)) return static_cast<float>(fallback);
        return static_cast<float>(std::clamp(checkFinite(L, idx), lo, hi));
    }
    static void play(lua_State* L, const char* what, SoundRequest request) {
        if (auto played = system(L).m_host.playSound(request); !played) {
            luaL_errorL(L, "%s: %s", what, played.error().message.c_str());
        }
    }
    static int soundPlay(lua_State* L) {
        requireAuthority(L, "Sound.play");
        SoundRequest r;
        r.sound = checkSound(L, 1, "Sound.play");
        r.volume = optionalLevel(L, 2, 1.0, 0.0, 4.0);
        r.pitch = optionalLevel(L, 3, 1.0, 0.25, 4.0);
        play(L, "Sound.play", r);
        return 0;
    }
    static int soundPlayAt(lua_State* L) {
        requireAuthority(L, "Sound.playAt");
        SoundRequest r;
        r.sound = checkSound(L, 1, "Sound.playAt");
        r.position = checkVec2(L, 2);
        r.volume = optionalLevel(L, 3, 1.0, 0.0, 4.0);
        r.pitch = optionalLevel(L, 4, 1.0, 0.25, 4.0);
        play(L, "Sound.playAt", r);
        return 0;
    }
    static int soundPlayFor(lua_State* L) {
        requireAuthority(L, "Sound.playFor");
        SoundRequest r;
        r.listener = checkLiveEntity(L, 1);
        r.sound = checkSound(L, 2, "Sound.playFor");
        r.volume = optionalLevel(L, 3, 1.0, 0.0, 4.0);
        r.pitch = optionalLevel(L, 4, 1.0, 0.25, 4.0);
        play(L, "Sound.playFor", r);
        return 0;
    }
    static int entityPlaySound(lua_State* L) {
        requireAuthority(L, "Entity:playSound");
        SoundRequest r;
        r.at = checkLiveEntity(L, 1);
        r.sound = checkSound(L, 2, "playSound");
        r.volume = optionalLevel(L, 3, 1.0, 0.0, 4.0);
        r.pitch = optionalLevel(L, 4, 1.0, 0.25, 4.0);
        play(L, "playSound", r);
        return 0;
    }
    static void music(lua_State* L, const char* what, scene::Entity player, int nameIdx) {
        const assets::AssetId sound = lua_isnoneornil(L, nameIdx) ? assets::AssetId{} : checkSound(L, nameIdx, what);
        const float volume = optionalLevel(L, nameIdx + 1, 1.0, 0.0, 4.0);
        const float fade = optionalLevel(L, nameIdx + 2, 1.0, 0.0, 60.0);
        if (auto ok = system(L).m_host.playMusic(player, sound, volume, fade); !ok) {
            luaL_errorL(L, "%s: %s", what, ok.error().message.c_str());
        }
    }
    static int soundPlayMusic(lua_State* L) {
        requireAuthority(L, "Sound.playMusic");
        (void)luaL_checkstring(L, 1);
        music(L, "Sound.playMusic", scene::kNullEntity, 1);
        return 0;
    }
    static int soundPlayMusicFor(lua_State* L) {
        requireAuthority(L, "Sound.playMusicFor");
        music(L, "Sound.playMusicFor", checkLiveEntity(L, 1), 2);
        return 0;
    }
    static int soundStopMusic(lua_State* L) {
        requireAuthority(L, "Sound.stopMusic");
        const float fade = optionalLevel(L, 1, 1.0, 0.0, 60.0);
        if (auto ok = system(L).m_host.playMusic(scene::kNullEntity, {}, 1.0f, fade); !ok) {
            luaL_errorL(L, "Sound.stopMusic: %s", ok.error().message.c_str());
        }
        return 0;
    }
    static int soundMusic(lua_State* L) {
        ScriptSystem& s = system(L);
        const std::string name = s.m_host.soundName(s.m_host.music());
        lua_pushlstring(L, name.data(), name.size());
        return 1;
    }

    // The tile of `map` (on entity e) at world point p, if there is one.
    static std::optional<int> tileAt(const scene::Scene& scene, scene::Entity e, const scene::Tilemap& map, Vec2 p) {
        if (map.tileSize.x <= 0.0f || map.tileSize.y <= 0.0f) return std::nullopt;
        const Vec2 origin = scene.worldPosition(e);
        const float fx = (p.x - origin.x) / map.tileSize.x;
        const float fy = (p.y - origin.y) / map.tileSize.y;
        if (!(fx >= 0.0f) || !(fy >= 0.0f) || fx >= static_cast<float>(map.width) || fy >= static_cast<float>(map.height)) {
            return std::nullopt;
        }
        const auto index = static_cast<std::size_t>(fy) * static_cast<std::size_t>(map.width) + static_cast<std::size_t>(fx);
        if (index >= map.tiles.size() || map.tiles[index] < 0) return std::nullopt;
        return map.tiles[index];
    }
    static int worldTileAt(lua_State* L) {
        const Vec2 p = checkVec2(L, 1);
        ScriptSystem& s = system(L);
        std::optional<int> best;
        int bestLayer = 0;
        for (const scene::Entity e : s.m_scene.entities()) {
            const auto* map = s.m_scene.tryGet<scene::Tilemap>(e);
            if (map == nullptr || s.m_scene.tryGet<scene::Transform>(e) == nullptr) continue;
            const auto tile = tileAt(s.m_scene, e, *map, p);
            if (tile && (!best || map->layer >= bestLayer)) {
                best = tile;
                bestLayer = map->layer;
            }
        }
        if (best) {
            lua_pushnumber(L, *best);
        } else {
            lua_pushnil(L);
        }
        return 1;
    }
    static int worldTileHasTag(lua_State* L) {
        const Vec2 p = checkVec2(L, 1);
        const char* tag = luaL_checkstring(L, 2);
        ScriptSystem& s = system(L);
        for (const scene::Entity e : s.m_scene.entities()) {
            const auto* map = s.m_scene.tryGet<scene::Tilemap>(e);
            if (map == nullptr || s.m_scene.tryGet<scene::Transform>(e) == nullptr) continue;
            const auto tile = tileAt(s.m_scene, e, *map, p);
            if (!tile) continue;
            const auto* tags = s.m_host.tileTags(map->tileset, map->tileSize, *tile);
            if (tags != nullptr && std::find(tags->begin(), tags->end(), tag) != tags->end()) {
                lua_pushboolean(L, 1);
                return 1;
            }
        }
        lua_pushboolean(L, 0);
        return 1;
    }

    static int worldSetTile(lua_State* L) {
        requireAuthority(L, "World.setTile");
        const Vec2 p = checkVec2(L, 1);
        const double tile = checkFinite(L, 2);
        if (tile != std::floor(tile) || tile < -1.0 || tile > 65535.0) {
            luaL_argerrorL(L, 2, "tile must be a whole number from -1 (empty) to 65535");
        }
        ScriptSystem& s = system(L);
        scene::Entity target = scene::kNullEntity;
        if (!lua_isnoneornil(L, 3)) {
            target = checkLiveEntity(L, 3);
            (void)need<scene::Tilemap>(L, s, target, "Tilemap");
        } else {
            // The tilemap drawn on top at that point.
            int bestLayer = 0;
            for (const scene::Entity e : s.m_scene.entities()) {
                const auto* map = s.m_scene.tryGet<scene::Tilemap>(e);
                if (map == nullptr || s.m_scene.tryGet<scene::Transform>(e) == nullptr) continue;
                if (!map->worldBounds(s.m_scene.worldPosition(e)).contains(p)) continue;
                if (target.isNull() || map->layer >= bestLayer) {
                    target = e;
                    bestLayer = map->layer;
                }
            }
        }
        if (target.isNull()) {
            lua_pushboolean(L, 0);
            return 1;
        }
        auto& map = s.m_scene.get<scene::Tilemap>(target);
        const Vec2 origin = s.m_scene.worldPosition(target);
        if (map.tileSize.x <= 0.0f || map.tileSize.y <= 0.0f) {
            lua_pushboolean(L, 0);
            return 1;
        }
        const float fx = std::floor((p.x - origin.x) / map.tileSize.x);
        const float fy = std::floor((p.y - origin.y) / map.tileSize.y);
        if (!(fx >= 0.0f) || !(fy >= 0.0f) || fx >= static_cast<float>(map.width) || fy >= static_cast<float>(map.height)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        const auto index = static_cast<std::size_t>(fy) * static_cast<std::size_t>(map.width) + static_cast<std::size_t>(fx);
        if (index < map.tiles.size() && map.tiles[index] != static_cast<int>(tile)) {
            map.tiles[index] = static_cast<int>(tile);
            s.m_host.tilemapsChanged();
        }
        lua_pushboolean(L, 1);
        return 1;
    }

    // --- Input ----------------------------------------------------------------------

    // A player character: a live entity with a Player component.
    static scene::Entity checkPlayer(lua_State* L, int idx) {
        const scene::Entity e = checkLiveEntity(L, idx);
        if (system(L).m_scene.tryGet<scene::Player>(e) == nullptr) {
            luaL_argerrorL(L, idx, "expected a player character (an entity with a Player component)");
        }
        return e;
    }

    static int inputIsDown(lua_State* L) {
        const int action = checkAction(L, 1);
        ScriptSystem& s = system(L);
        if (lua_isnoneornil(L, 2)) {
            lua_pushboolean(L, s.m_host.actionHeld(action));
        } else {
            lua_pushboolean(L, s.m_host.actionHeldBy(checkPlayer(L, 2), action));
        }
        return 1;
    }
    static int inputWasPressed(lua_State* L) {
        const int action = checkAction(L, 1);
        ScriptSystem& s = system(L);
        if (lua_isnoneornil(L, 2)) {
            lua_pushboolean(L, s.m_host.actionPressed(action));
        } else {
            lua_pushboolean(L, s.m_host.actionPressedBy(checkPlayer(L, 2), action));
        }
        return 1;
    }

    static int inputMoveVector(lua_State* L) {
        ScriptSystem& s = system(L);
        const Vec2 v = lua_isnoneornil(L, 1) ? s.m_host.moveInput() : s.m_host.moveInputBy(checkPlayer(L, 1));
        lua_pushvector(L, v.x, v.y, 0.0f);
        return 1;
    }
    static int inputVibrate(lua_State* L) {
        const auto strength = static_cast<float>(luaL_checknumber(L, 1));
        const auto seconds = static_cast<float>(luaL_optnumber(L, 2, 0.1));
        const scene::Entity player = lua_isnoneornil(L, 3) ? scene::kNullEntity : checkPlayer(L, 3);
        if (auto done = system(L).m_host.vibrate(player, strength, seconds); !done) {
            luaL_errorL(L, "Input.vibrate: %s", done.error().message.c_str());
        }
        return 0;
    }

    // --- Camera ---------------------------------------------------------------------

    // Cameras in the world, in the scene's order (enabled ones only, or all).
    static std::vector<scene::Entity> worldCameras(ScriptSystem& s, bool enabledOnly) {
        std::vector<scene::Entity> out;
        const scene::WorldFilter world(s.m_scene);
        for (const scene::Entity e : s.m_scene.entities()) {
            if (!world.inWorld(e)) continue;
            const auto* c = s.m_scene.tryGet<scene::Camera>(e);
            if (c != nullptr && (c->enabled || !enabledOnly)) out.push_back(e);
        }
        return out;
    }
    static int cameraMain(lua_State* L) {
        ScriptSystem& s = system(L);
        const auto cameras = worldCameras(s, true);
        if (cameras.empty()) {
            lua_pushnil(L);
        } else {
            s.pushEntity(L, cameras.front());
        }
        return 1;
    }
    static int cameraGetAll(lua_State* L) {
        ScriptSystem& s = system(L);
        lua_createtable(L, 0, 0);
        int n = 0;
        for (const scene::Entity e : worldCameras(s, false)) {
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }
    static int cameraShake(lua_State* L) {
        const double strength = luaL_checknumber(L, 1);
        const double seconds = luaL_optnumber(L, 2, 0.4);
        if (!(strength >= 0.0 && strength <= 1000.0)) {
            luaL_errorL(L, "Camera.shake: strength must be between 0 and 1000 (world units)");
        }
        if (!(seconds > 0.0 && seconds <= 10.0)) luaL_errorL(L, "Camera.shake: seconds must be above 0 and at most 10");
        ScriptSystem& s = system(L);
        const auto now = static_cast<float>(s.m_host.cameraTime());
        std::vector<scene::Entity> cameras;
        if (lua_isnoneornil(L, 3)) {
            cameras = worldCameras(s, true);
        } else {
            const scene::Entity e = checkEntity(L, 3);
            if (s.m_scene.tryGet<scene::Camera>(e) == nullptr)
                luaL_errorL(L, "Camera.shake: that entity has no Camera");
            cameras.push_back(e);
        }
        for (const scene::Entity e : cameras) {
            scene::shakeCamera(s.m_scene.get<scene::Camera>(e), static_cast<float>(strength),
                               static_cast<float>(seconds), now);
        }
        return 0;
    }

    // --- Players --------------------------------------------------------------------

    static int playersGetAll(lua_State* L) {
        ScriptSystem& s = system(L);
        lua_createtable(L, 0, 0);
        int n = 0;
        for (const scene::Entity e : s.m_scene.entities()) {
            if (s.m_scene.tryGet<scene::Player>(e) == nullptr) continue;
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }
    static int playersLocalPlayer(lua_State* L) {
        requireClient(L, "Players.localPlayer");
        ScriptSystem& s = system(L);
        const scene::Entity e = s.m_host.localPlayer();
        if (e.isNull() || !s.m_scene.isAlive(e)) {
            lua_pushnil(L);
        } else {
            s.pushEntity(L, e);
        }
        return 1;
    }

    // --- Teams (docs/teams.md) -------------------------------------------------------------

    // --- Layers ----------------------------------------------------------------------

    // The Layer items in the Layers service, in the tree's order (docs/layers.md).
    static std::vector<scene::Entity> layerItems(ScriptSystem& s) {
        std::vector<scene::Entity> out;
        const scene::Entity service = scene::findService(s.m_scene, scene::ServiceKind::Layers);
        if (service.isNull()) return out;
        for (const scene::Entity e : s.m_scene.children(service)) {
            if (s.m_scene.tryGet<scene::Layer>(e) != nullptr) out.push_back(e);
        }
        return out;
    }
    static int layersGet(lua_State* L) {
        ScriptSystem& s = system(L);
        scene::Entity found = scene::kNullEntity;
        if (lua_type(L, 1) == LUA_TNUMBER) {
            const double number = lua_tonumber(L, 1);
            if (!(std::floor(number) == number && std::abs(number) <= 100000.0)) {
                luaL_errorL(L, "Layers.get: a layer number is a whole number from -100000 to 100000");
            }
            for (const scene::Entity e : layerItems(s)) {
                if (s.m_scene.get<scene::Layer>(e).number == static_cast<int>(number)) {
                    found = e;
                    break;
                }
            }
        } else {
            const std::string_view name = luaL_checkstring(L, 1);
            for (const scene::Entity e : layerItems(s)) {
                if (s.m_scene.get<scene::EntityInfo>(e).name == name) {
                    found = e;
                    break;
                }
            }
        }
        if (found.isNull()) {
            lua_pushnil(L);
        } else {
            s.pushEntity(L, found);
        }
        return 1;
    }
    static int layersGetAll(lua_State* L) {
        ScriptSystem& s = system(L);
        lua_createtable(L, 0, 0);
        int n = 0;
        for (const scene::Entity e : layerItems(s)) {
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }

    // --- Screen effects (docs/screen-effects.md) ---------------------------------------------

    // The effects in the Screen Effects service, in their order.
    static std::vector<scene::Entity> effectItems(ScriptSystem& s) {
        std::vector<scene::Entity> out;
        const scene::Entity service = scene::findService(s.m_scene, scene::ServiceKind::ScreenEffects);
        if (service.isNull()) return out;
        for (const scene::Entity e : s.m_scene.children(service)) {
            if (!scene::effectOf(s.m_scene, e).empty()) out.push_back(e);
        }
        return out;
    }
    static int screenEffectsGet(lua_State* L) {
        ScriptSystem& s = system(L);
        const std::string_view name = luaL_checkstring(L, 1);
        for (const scene::Entity e : effectItems(s)) {
            if (s.m_scene.get<scene::EntityInfo>(e).name == name) {
                s.pushEntity(L, e);
                return 1;
            }
        }
        lua_pushnil(L);
        return 1;
    }
    static int screenEffectsGetAll(lua_State* L) {
        ScriptSystem& s = system(L);
        lua_createtable(L, 0, 0);
        int n = 0;
        for (const scene::Entity e : effectItems(s)) {
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }

    static int teamsGetAll(lua_State* L) {
        const auto list = scene::teams(system(L).m_scene);
        lua_createtable(L, static_cast<int>(list.size()), 0);
        int n = 0;
        for (const auto& t : list) {
            lua_pushlstring(L, t.name.data(), t.name.size());
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }
    static const scene::TeamInfo* checkTeam(lua_State* L, int idx, const std::vector<scene::TeamInfo>& list) {
        const std::string name = luaL_checkstring(L, idx);
        for (const auto& t : list) {
            if (t.name == name) return &t;
        }
        std::vector<std::string> names;
        for (const auto& t : list) names.push_back(t.name);
        const std::string hint = suggestName(name, names);
        luaL_errorL(L, "there is no team called '%s'%s", name.c_str(), hint.c_str());
    }
    static int teamsColor(lua_State* L) {
        const auto list = scene::teams(system(L).m_scene);
        pushColor(L, checkTeam(L, 1, list)->color);
        return 1;
    }
    static int teamsPlayers(lua_State* L) {
        ScriptSystem& s = system(L);
        const auto list = scene::teams(s.m_scene);
        const std::string name = checkTeam(L, 1, list)->name;
        lua_createtable(L, 0, 0);
        int n = 0;
        for (const scene::Entity e : s.m_scene.entities()) {
            const auto* player = s.m_scene.tryGet<scene::Player>(e);
            if (player == nullptr || player->team != name || !s.canSee(e)) continue;
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }

    static int playersCount(lua_State* L) {
        lua_pushnumber(L, static_cast<double>(system(L).m_scene.registry().count<scene::Player>()));
        return 1;
    }

    // --- Data: saved player data -------------------------------------------------------

    static scene::ScriptValue checkDataValue(lua_State* L, int idx) {
        switch (lua_type(L, idx)) {
            case LUA_TNUMBER: return checkFinite(L, idx);
            case LUA_TBOOLEAN: return lua_toboolean(L, idx) != 0;
            case LUA_TSTRING: {
                size_t len = 0;
                const char* text = lua_tolstring(L, idx, &len);
                return std::string(text, len);
            }
            case LUA_TVECTOR: return checkVec2(L, idx);
            default: break;
        }
        luaL_errorL(L, "saved values must be a number, boolean, string or vector (got %s)", luaL_typename(L, idx));
    }

    static void pushDataValue(lua_State* L, const scene::ScriptValue& value) {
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

    static std::string checkDataKey(lua_State* L, int idx) {
        size_t len = 0;
        const char* key = luaL_checklstring(L, idx, &len);
        return std::string(key, len);
    }

    static int dataGet(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string key = checkDataKey(L, 2);
        auto value = system(L).m_host.playerDataGet(player, key);
        if (!value) luaL_errorL(L, "Data.get: %s", value.error().message.c_str());
        if (!value.value()) {
            lua_pushnil(L);
        } else {
            pushDataValue(L, *value.value());
        }
        return 1;
    }

    static int dataSet(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string key = checkDataKey(L, 2);
        std::optional<scene::ScriptValue> value;
        if (!lua_isnoneornil(L, 3)) value = checkDataValue(L, 3);
        auto done = system(L).m_host.playerDataSet(player, key, std::move(value));
        if (!done) luaL_errorL(L, "Data.set: %s", done.error().message.c_str());
        return 0;
    }

    static int dataIncrement(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string key = checkDataKey(L, 2);
        const double amount = lua_isnoneornil(L, 3) ? 1.0 : checkFinite(L, 3);
        IScriptHost& host = system(L).m_host;
        auto current = host.playerDataGet(player, key);
        if (!current) luaL_errorL(L, "Data.increment: %s", current.error().message.c_str());
        double base = 0.0;
        if (current.value()) {
            const auto* number = std::get_if<double>(&*current.value());
            if (number == nullptr) luaL_errorL(L, "Data.increment: '%s' does not hold a number", key.c_str());
            base = *number;
        }
        const double next = base + amount;
        if (!std::isfinite(next)) luaL_errorL(L, "Data.increment: the result is not a finite number");
        auto done = host.playerDataSet(player, key, scene::ScriptValue(next));
        if (!done) luaL_errorL(L, "Data.increment: %s", done.error().message.c_str());
        lua_pushnumber(L, next);
        return 1;
    }

    // --- Groups -----------------------------------------------------------------------

    static std::vector<PlayerGroup> groupsOf(lua_State* L, const char* what) {
        const scene::Entity player = checkEntity(L, 1);
        auto groups = system(L).m_host.playerGroups(player);
        if (!groups) luaL_errorL(L, "%s: %s", what, groups.error().message.c_str());
        return std::move(groups.value());
    }

    static std::int64_t checkGroupId(lua_State* L, int idx) {
        const double id = checkFinite(L, idx);
        if (id < 1 || id > 9.0e15 || id != std::floor(id))
            luaL_argerrorL(L, idx, "a group's number is a whole number, 1 or more");
        return static_cast<std::int64_t>(id);
    }

    static const PlayerGroup* findGroup(const std::vector<PlayerGroup>& groups, std::int64_t id) {
        for (const auto& g : groups) {
            if (g.id == id) return &g;
        }
        return nullptr;
    }

    static int groupsOfPlayer(lua_State* L) {
        const auto groups = groupsOf(L, "Groups.of");
        lua_createtable(L, static_cast<int>(groups.size()), 0);
        for (std::size_t i = 0; i < groups.size(); ++i) {
            const auto& g = groups[i];
            lua_createtable(L, 0, 4);
            lua_pushnumber(L, static_cast<double>(g.id));
            lua_setfield(L, -2, "id");
            lua_pushlstring(L, g.name.data(), g.name.size());
            lua_setfield(L, -2, "name");
            lua_pushlstring(L, g.role.data(), g.role.size());
            lua_setfield(L, -2, "role");
            lua_pushinteger(L, g.rank);
            lua_setfield(L, -2, "rank");
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        return 1;
    }

    static int groupsRankIn(lua_State* L) {
        const auto groups = groupsOf(L, "Groups.rankIn");
        const auto* g = findGroup(groups, checkGroupId(L, 2));
        lua_pushinteger(L, g != nullptr ? g->rank : 0);
        return 1;
    }

    static int groupsRoleIn(lua_State* L) {
        const auto groups = groupsOf(L, "Groups.roleIn");
        const auto* g = findGroup(groups, checkGroupId(L, 2));
        if (g == nullptr) {
            lua_pushnil(L);
        } else {
            lua_pushlstring(L, g->role.data(), g->role.size());
        }
        return 1;
    }

    static int groupsIsIn(lua_State* L) {
        const auto groups = groupsOf(L, "Groups.isIn");
        lua_pushboolean(L, findGroup(groups, checkGroupId(L, 2)) != nullptr ? 1 : 0);
        return 1;
    }

    // --- Leaderboards ---------------------------------------------------------------

    static std::string checkBoard(lua_State* L, int idx) {
        size_t len = 0;
        const char* board = luaL_checklstring(L, idx, &len);
        return std::string(board, len);
    }

    static void pushRow(lua_State* L, const LeaderboardRow& row) {
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, row.rank);
        lua_setfield(L, -2, "rank");
        lua_pushlstring(L, row.name.data(), row.name.size());
        lua_setfield(L, -2, "name");
        lua_pushnumber(L, row.score);
        lua_setfield(L, -2, "score");
    }

    static int leaderboardSubmit(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string board = checkBoard(L, 2);
        const double score = checkFinite(L, 3);
        auto best = system(L).m_host.leaderboardSubmit(player, board, score);
        if (!best) luaL_errorL(L, "Leaderboard.submit: %s", best.error().message.c_str());
        lua_pushboolean(L, best.value() ? 1 : 0);
        return 1;
    }

    static int leaderboardBest(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string board = checkBoard(L, 2);
        auto entry = system(L).m_host.leaderboardEntry(player, board);
        if (!entry) luaL_errorL(L, "Leaderboard.best: %s", entry.error().message.c_str());
        if (entry.value()) {
            lua_pushnumber(L, entry.value()->score);
        } else {
            lua_pushnil(L);
        }
        return 1;
    }

    static int leaderboardRank(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string board = checkBoard(L, 2);
        auto entry = system(L).m_host.leaderboardEntry(player, board);
        if (!entry) luaL_errorL(L, "Leaderboard.rank: %s", entry.error().message.c_str());
        if (entry.value()) {
            lua_pushinteger(L, entry.value()->rank);
        } else {
            lua_pushnil(L);
        }
        return 1;
    }

    // --- The store -------------------------------------------------------------------------

    static int storeOwns(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string product = checkBoard(L, 2);
        auto owns = system(L).m_host.storeOwns(player, product);
        if (!owns) luaL_errorL(L, "Store.owns: %s", owns.error().message.c_str());
        lua_pushboolean(L, owns.value() ? 1 : 0);
        return 1;
    }

    static int storePrompt(lua_State* L) {
        const scene::Entity player = checkEntity(L, 1);
        const std::string product = checkBoard(L, 2);
        auto asked = system(L).m_host.storePrompt(player, product);
        if (!asked) luaL_errorL(L, "Store.prompt: %s", asked.error().message.c_str());
        lua_pushboolean(L, asked.value() ? 1 : 0);
        return 1;
    }

    static int storePrice(lua_State* L) {
        const std::string product = checkBoard(L, 1);
        auto price = system(L).m_host.storePrice(product);
        if (!price) luaL_errorL(L, "Store.price: %s", price.error().message.c_str());
        lua_pushnumber(L, static_cast<double>(price.value()));
        return 1;
    }

    static int leaderboardTop(lua_State* L) {
        const std::string board = checkBoard(L, 1);
        const double count = lua_isnoneornil(L, 2) ? 10.0 : checkFinite(L, 2);
        if (count < 1 || count > 100) luaL_argerrorL(L, 2, "count must be 1 to 100");
        auto rows = system(L).m_host.leaderboardTop(board, static_cast<std::size_t>(count));
        if (!rows) luaL_errorL(L, "Leaderboard.top: %s", rows.error().message.c_str());
        lua_createtable(L, static_cast<int>(rows.value().size()), 0);
        for (std::size_t i = 0; i < rows.value().size(); ++i) {
            pushRow(L, rows.value()[i]);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        return 1;
    }

    // --- Events ---------------------------------------------------------------------

    static ScriptSystem::EventValue checkEventValue(lua_State* L, int idx) {
        switch (lua_type(L, idx)) {
            case LUA_TNONE:
            case LUA_TNIL: return std::monostate{};
            case LUA_TNUMBER: return lua_tonumber(L, idx);
            case LUA_TBOOLEAN: return lua_toboolean(L, idx) != 0;
            case LUA_TSTRING: {
                size_t len = 0;
                const char* text = lua_tolstring(L, idx, &len);
                if (len > 1000) luaL_argerrorL(L, idx, "event text is limited to 1000 characters");
                return std::string(text, len);
            }
            case LUA_TVECTOR: return checkVec2(L, idx);
            case LUA_TUSERDATA:
                if (lua_touserdatatagged(L, idx, kEntityTag) != nullptr) return checkEntity(L, idx);
                break;
            default: break;
        }
        luaL_errorL(L, "event values must be nil, a number, boolean, string, vector or Entity (got %s); "
                       "events must be serializable so they can later cross the network",
                    luaL_typename(L, idx));
    }

    static void checkEventName(lua_State* L, int idx, std::string& out) {
        size_t len = 0;
        const char* name = luaL_checklstring(L, idx, &len);
        if (len == 0 || len > 64) luaL_argerrorL(L, idx, "event names must be 1 to 64 characters");
        out.assign(name, len);
    }

    static int eventsEmit(lua_State* L) {
        std::string name;
        checkEventName(L, 1, name);
        ScriptSystem::EventValue value = checkEventValue(L, 2);
        ScriptSystem& s = system(L);
        // Bounds host memory if one callback emits in a loop; deliveries have their own limit.
        const std::size_t maxQueued = 4u * static_cast<std::size_t>(s.m_options.limits.maxEventDeliveriesPerTick);
        if (s.m_eventQueue.size() >= maxQueued) {
            luaL_errorL(L, "too many events queued this tick (limit %d)", static_cast<int>(maxQueued));
        }
        s.m_eventQueue.push_back({std::move(name), std::move(value), ScriptSystem::EventSource::Local, {}});
        return 0;
    }

    static int eventsOn(lua_State* L) {
        std::string name;
        checkEventName(L, 1, name);
        luaL_checktype(L, 2, LUA_TFUNCTION);
        ScriptSystem& s = system(L);
        if (s.m_listeners.size() >= 100000) luaL_errorL(L, "too many event listeners");
        ScriptSystem::Listener listener;
        listener.id = s.m_nextListenerId++;
        listener.event = std::move(name);
        listener.functionRef = lua_ref(L, 2);
        listener.ownerInstance = s.m_currentInstance;
        listener.script = s.currentScriptName();
        s.m_listeners.push_back(std::move(listener));
        lua_pushinteger(L, s.m_listeners.back().id);
        return 1;
    }

    // --- Messages between the server and players' computers (docs/client-scripts.md) --------

    static RemoteMessage checkRemote(lua_State* L, int nameIdx, int valueIdx) {
        RemoteMessage message;
        checkEventName(L, nameIdx, message.name);
        switch (lua_type(L, valueIdx)) {
            case LUA_TNONE:
            case LUA_TNIL: break;
            case LUA_TNUMBER: message.value = checkFinite(L, valueIdx); break;
            case LUA_TBOOLEAN: message.value = lua_toboolean(L, valueIdx) != 0; break;
            case LUA_TSTRING: {
                size_t length = 0;
                const char* text = lua_tolstring(L, valueIdx, &length);
                if (length > kRemoteStringMax) {
                    luaL_argerrorL(L, valueIdx, "a message's text is at most 1000 bytes");
                }
                message.value = std::string(text, length);
                break;
            }
            case LUA_TVECTOR: {
                const float* v = lua_tovector(L, valueIdx);
                message.value = Vec2{v[0], v[1]};
                break;
            }
            default:
                luaL_argerrorL(L, valueIdx,
                               "a message carries nil, a number, a boolean, a string or a vector (to point at an "
                               "entity, send its id and use World.findById)");
        }
        return message;
    }
    // Counts a message toward this second's limit; false when it is over.
    static bool countRemote(ScriptSystem& s, scene::Entity to) {
        const double now = s.m_host.timeSeconds();
        if (s.m_remoteWindow < 0.0 || now - s.m_remoteWindow >= 1.0 || now < s.m_remoteWindow) {
            s.m_remoteWindow = now;
            s.m_sentToServer = 0;
            s.m_sentToPlayers.clear();
        }
        if (s.realm() == Realm::Client) return ++s.m_sentToServer <= kClientMessagesPerSecond;
        // Per player: what was sent to them plus what was sent to everyone.
        const auto countFor = [&](scene::Entity who) -> int& {
            for (auto& [entity, count] : s.m_sentToPlayers) {
                if (entity == who) return count;
            }
            return s.m_sentToPlayers.emplace_back(who, 0).second;
        };
        ++countFor(to);
        const int everyone = countFor(scene::kNullEntity);
        int most = 0;
        if (to.isNull()) {
            for (const auto& [entity, count] : s.m_sentToPlayers) {
                if (!entity.isNull()) most = std::max(most, count);
            }
        }
        return (to.isNull() ? everyone + most : everyone + countFor(to)) <= kServerMessagesPerSecond;
    }
    static int listenRemote(lua_State* L, ScriptSystem::EventSource source) {
        std::string name;
        checkEventName(L, 1, name);
        luaL_checktype(L, 2, LUA_TFUNCTION);
        ScriptSystem& s = system(L);
        if (s.m_listeners.size() >= 100000) luaL_errorL(L, "too many event listeners");
        ScriptSystem::Listener listener;
        listener.id = s.m_nextListenerId++;
        listener.source = source;
        listener.event = std::move(name);
        listener.functionRef = lua_ref(L, 2);
        listener.ownerInstance = s.m_currentInstance;
        listener.script = s.currentScriptName();
        s.m_listeners.push_back(std::move(listener));
        lua_pushinteger(L, s.m_listeners.back().id);
        return 1;
    }
    static int eventsToServer(lua_State* L) {
        requireClient(L, "Events.toServer");
        RemoteMessage message = checkRemote(L, 1, 2);
        ScriptSystem& s = system(L);
        if (!countRemote(s, scene::kNullEntity)) {
            luaL_errorL(L, "Events.toServer: a player's computer sends at most %d messages a second",
                        kClientMessagesPerSecond);
        }
        if (const Status sent = s.m_host.sendToServer(std::move(message)); !sent) {
            luaL_errorL(L, "Events.toServer: %s", sent.error().message.c_str());
        }
        return 0;
    }
    static int eventsOnServer(lua_State* L) {
        requireClient(L, "Events.onServer");
        return listenRemote(L, ScriptSystem::EventSource::Server);
    }
    static int eventsOnPlayer(lua_State* L) {
        requireAuthority(L, "Events.onPlayer");
        return listenRemote(L, ScriptSystem::EventSource::Player);
    }
    static int sendToPlayers(lua_State* L, scene::Entity player, int nameIdx, const char* what) {
        RemoteMessage message = checkRemote(L, nameIdx, nameIdx + 1);
        ScriptSystem& s = system(L);
        if (!countRemote(s, player)) {
            luaL_errorL(L, "%s: the server sends each player at most %d messages a second", what,
                        kServerMessagesPerSecond);
        }
        if (const Status sent = s.m_host.sendToPlayers(player, std::move(message)); !sent) {
            luaL_errorL(L, "%s: %s", what, sent.error().message.c_str());
        }
        return 0;
    }
    static int eventsToPlayer(lua_State* L) {
        requireAuthority(L, "Events.toPlayer");
        const scene::Entity player = checkPlayer(L, 1);
        return sendToPlayers(L, player, 2, "Events.toPlayer");
    }
    static int eventsToAllPlayers(lua_State* L) {
        requireAuthority(L, "Events.toAllPlayers");
        return sendToPlayers(L, scene::kNullEntity, 1, "Events.toAllPlayers");
    }

    // --- Chat (docs/chat.md) ----------------------------------------------------------------

    // Rich text (docs/text.md#rich-text): helpers for texts with tags.
    static std::string_view checkRichText(lua_State* L, const char* function) {
        std::size_t length = 0;
        const char* text = luaL_checklstring(L, 1, &length);
        // A rich text's longest useful input: a Text holds kMaxTextLength bytes.
        if (length > 4 * scene::kMaxTextLength) {
            luaL_errorL(L, "%s: at most %d bytes", function, static_cast<int>(4 * scene::kMaxTextLength));
        }
        return {text, length};
    }
    static int richTextEscape(lua_State* L) {
        const std::string out = text::escapeRichText(checkRichText(L, "RichText.escape"));
        lua_pushlstring(L, out.data(), out.size());
        return 1;
    }
    static int richTextPlain(lua_State* L) {
        const std::string out = text::stripRichText(checkRichText(L, "RichText.plain"));
        lua_pushlstring(L, out.data(), out.size());
        return 1;
    }

    static int chatSend(lua_State* L) {
        requireAuthority(L, "Chat.send");
        const char* text = luaL_checkstring(L, 1);
        if (const Status sent = system(L).m_host.chatSend(scene::kNullEntity, text); !sent) {
            luaL_errorL(L, "Chat.send: %s", sent.error().message.c_str());
        }
        return 0;
    }
    static int chatSendTo(lua_State* L) {
        requireAuthority(L, "Chat.sendTo");
        const scene::Entity player = checkPlayer(L, 1);
        const char* text = luaL_checkstring(L, 2);
        if (const Status sent = system(L).m_host.chatSend(player, text); !sent) {
            luaL_errorL(L, "Chat.sendTo: %s", sent.error().message.c_str());
        }
        return 0;
    }
    static int chatOnMessage(lua_State* L) {
        requireAuthority(L, "Chat.onMessage");
        luaL_checktype(L, 1, LUA_TFUNCTION);
        ScriptSystem& s = system(L);
        if (s.m_listeners.size() >= 100000) luaL_errorL(L, "too many event listeners");
        ScriptSystem::Listener listener;
        listener.id = s.m_nextListenerId++;
        listener.source = ScriptSystem::EventSource::Chat;
        listener.event = "chat";
        listener.functionRef = lua_ref(L, 1);
        listener.ownerInstance = s.m_currentInstance;
        listener.script = s.currentScriptName();
        s.m_listeners.push_back(std::move(listener));
        lua_pushinteger(L, s.m_listeners.back().id);
        return 1;
    }

    static int eventsOff(lua_State* L) {
        const int id = luaL_checkinteger(L, 1);
        ScriptSystem& s = system(L);
        auto it = std::find_if(s.m_listeners.begin(), s.m_listeners.end(),
                               [id](const ScriptSystem::Listener& l) { return l.id == id; });
        if (it == s.m_listeners.end()) {
            lua_pushboolean(L, false);
            return 1;
        }
        lua_unref(L, it->functionRef);
        s.m_listeners.erase(it);
        lua_pushboolean(L, true);
        return 1;
    }

    // --- Entity properties ------------------------------------------------------------

    static void getId(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const std::string id = need<scene::EntityInfo>(L, s, e, "EntityInfo").id.toString();
        lua_pushlstring(L, id.data(), id.size());
    }
    static void getName(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const std::string& name = need<scene::EntityInfo>(L, s, e, "EntityInfo").name;
        lua_pushlstring(L, name.data(), name.size());
    }
    static void getPosition(lua_State* L, ScriptSystem& s, scene::Entity e) {
        (void)need<scene::Transform>(L, s, e, "Transform");
        const Vec2 p = s.m_scene.worldPosition(e);
        lua_pushvector(L, p.x, p.y, 0.0f);
    }
    static void setPosition(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        (void)need<scene::Transform>(L, s, e, "Transform");
        s.m_scene.setWorldPosition(e, checkVec2(L, idx));
    }
    static void getLocalPosition(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const Vec2 p = need<scene::Transform>(L, s, e, "Transform").position;
        lua_pushvector(L, p.x, p.y, 0.0f);
    }
    static void setLocalPosition(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        need<scene::Transform>(L, s, e, "Transform").position = checkVec2(L, idx);
    }
    static void getRotation(lua_State* L, ScriptSystem& s, scene::Entity e) {
        (void)need<scene::Transform>(L, s, e, "Transform");
        lua_pushnumber(L, s.m_scene.worldTransform(e).rotation);
    }
    static void setRotation(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        (void)need<scene::Transform>(L, s, e, "Transform");
        s.m_scene.setWorldRotation(e, static_cast<float>(checkFinite(L, idx)));
    }
    static void getLocalRotation(lua_State* L, ScriptSystem& s, scene::Entity e) {
        lua_pushnumber(L, need<scene::Transform>(L, s, e, "Transform").rotation);
    }
    static void setLocalRotation(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        need<scene::Transform>(L, s, e, "Transform").rotation = static_cast<float>(checkFinite(L, idx));
    }
    static void getParent(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const scene::Entity parent = s.m_scene.parent(e);
        if (parent.isNull()) {
            lua_pushnil(L);
        } else {
            s.pushEntity(L, parent);
        }
    }
    static void getScale(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const Vec2 v = need<scene::Transform>(L, s, e, "Transform").scale;
        lua_pushvector(L, v.x, v.y, 0.0f);
    }
    static void setScale(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        need<scene::Transform>(L, s, e, "Transform").scale = checkVec2(L, idx);
    }
    // The PhysicsBody that moves the entity (nullptr: none, or its KinematicBody does).
    static scene::PhysicsBody* physicsBody(ScriptSystem& s, scene::Entity e) {
        return s.m_scene.tryGet<scene::KinematicBody>(e) == nullptr ? s.m_scene.tryGet<scene::PhysicsBody>(e) : nullptr;
    }
    static Vec2& velocityOf(lua_State* L, ScriptSystem& s, scene::Entity e) {
        if (auto* p = physicsBody(s, e)) return p->velocity;
        return need<scene::KinematicBody>(L, s, e, "KinematicBody or PhysicsBody").velocity;
    }
    static void getVelocity(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const Vec2 v = velocityOf(L, s, e);
        lua_pushvector(L, v.x, v.y, 0.0f);
    }
    static void setVelocity(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        velocityOf(L, s, e) = checkVec2(L, idx);
    }
    static void getOnGround(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const auto* p = physicsBody(s, e);
        lua_pushboolean(L, p != nullptr ? p->onGround
                                        : need<scene::KinematicBody>(L, s, e, "KinematicBody or PhysicsBody").onGround);
    }
    static void getSpin(lua_State* L, ScriptSystem& s, scene::Entity e) {
        lua_pushnumber(L, need<scene::PhysicsBody>(L, s, e, "PhysicsBody").spin);
    }
    static void setSpin(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        need<scene::PhysicsBody>(L, s, e, "PhysicsBody").spin = static_cast<float>(checkFinite(L, idx));
    }
    // The first of Sprite, Text, Panel, Bar and Button the entity has.
    static bool* visibleFlag(ScriptSystem& s, scene::Entity e) {
        if (auto* c = s.m_scene.tryGet<scene::Sprite>(e)) return &c->visible;
        if (auto* c = s.m_scene.tryGet<scene::Text>(e)) return &c->visible;
        if (auto* c = s.m_scene.tryGet<scene::Panel>(e)) return &c->visible;
        if (auto* c = s.m_scene.tryGet<scene::Bar>(e)) return &c->visible;
        if (auto* c = s.m_scene.tryGet<scene::Button>(e)) return &c->visible;
        return nullptr;
    }
    static void getVisible(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const bool* flag = visibleFlag(s, e);
        if (flag == nullptr) (void)need<scene::Sprite>(L, s, e, "Sprite, Text, Panel, Bar or Button");
        lua_pushboolean(L, flag != nullptr && *flag);
    }
    static void setVisible(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        luaL_checktype(L, idx, LUA_TBOOLEAN);
        const bool visible = lua_toboolean(L, idx) != 0;
        if (visibleFlag(s, e) == nullptr) (void)need<scene::Sprite>(L, s, e, "Sprite, Text, Panel, Bar or Button");
        if (auto* c = s.m_scene.tryGet<scene::Sprite>(e)) c->visible = visible;
        if (auto* c = s.m_scene.tryGet<scene::Text>(e)) c->visible = visible;
        if (auto* c = s.m_scene.tryGet<scene::Panel>(e)) c->visible = visible;
        if (auto* c = s.m_scene.tryGet<scene::Bar>(e)) c->visible = visible;
        if (auto* c = s.m_scene.tryGet<scene::Button>(e)) c->visible = visible;
    }
    // entity.team: the character's team (docs/teams.md).
    static void getTeam(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const std::string& team = need<scene::Player>(L, s, e, "Player").team;
        lua_pushlstring(L, team.data(), team.size());
    }
    static void setTeam(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        const std::string team = luaL_checkstring(L, idx);
        auto& player = need<scene::Player>(L, s, e, "Player");
        if (!team.empty()) {
            const auto list = scene::teams(s.m_scene);
            if (std::none_of(list.begin(), list.end(), [&](const scene::TeamInfo& t) { return t.name == team; })) {
                std::vector<std::string> names;
                for (const auto& t : list) names.push_back(t.name);
                const std::string hint = suggestName(team, names);
                luaL_errorL(L, "there is no team called '%s'%s", team.c_str(), hint.c_str());
            }
        }
        player.team = team;
    }
    static void getText(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const std::string& text = need<scene::Text>(L, s, e, "Text").text;
        lua_pushlstring(L, text.data(), text.size());
    }
    static void setText(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        size_t length = 0;
        const char* text = luaL_checklstring(L, idx, &length);
        if (length > scene::kMaxTextLength) {
            luaL_errorL(L, "entity.text: at most %d bytes", static_cast<int>(scene::kMaxTextLength));
        }
        scene::Text& t = need<scene::Text>(L, s, e, "Text");
        if (std::string_view(t.text) == std::string_view(text, length)) return;
        t.text.assign(text, length);
        restartTyping(s, t);
    }
    // A text that changes types out again (docs/text.md#typing-out), from the
    // time this tick shows (a client script's: the time its picture shows).
    static void restartTyping(ScriptSystem& s, scene::Text& t) {
        t.typingStart = static_cast<float>(s.m_host.cameraTime());
    }
    static void getTextColor(lua_State* L, ScriptSystem& s, scene::Entity e) {
        pushColor(L, need<scene::Text>(L, s, e, "Text").color);
    }
    static void setTextColor(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        const Color c = checkColor(L, idx, "entity.textColor");
        need<scene::Text>(L, s, e, "Text").color = c;
    }
    static void getSoundPlaying(lua_State* L, ScriptSystem& s, scene::Entity e) {
        lua_pushboolean(L, need<scene::AudioSource>(L, s, e, "AudioSource").playing);
    }
    static void setSoundPlaying(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        luaL_checktype(L, idx, LUA_TBOOLEAN);
        need<scene::AudioSource>(L, s, e, "AudioSource").playing = lua_toboolean(L, idx) != 0;
    }
    static void getSpawnPoint(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const Vec2 v = need<scene::Player>(L, s, e, "Player").spawnPoint;
        lua_pushvector(L, v.x, v.y, 0.0f);
    }
    static void setSpawnPoint(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        need<scene::Player>(L, s, e, "Player").spawnPoint = checkVec2(L, idx);
    }
    static void getPlayerName(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const std::string& name = need<scene::Player>(L, s, e, "Player").name;
        // Playing alone there is no player name; the character's name stands in.
        const std::string& shown = name.empty() ? need<scene::EntityInfo>(L, s, e, "EntityInfo").name : name;
        lua_pushlstring(L, shown.data(), shown.size());
    }
    static void getAnimation(lua_State* L, ScriptSystem& s, scene::Entity e) {
        const std::string name = s.m_host.animationName(need<scene::Animator>(L, s, e, "Animator").current);
        lua_pushlstring(L, name.data(), name.size());
    }
    static int entityPlayAnimation(lua_State* L) {
        requireAuthority(L, "Entity:playAnimation");
        const scene::Entity e = checkLiveEntity(L, 1);
        ScriptSystem& s = system(L);
        scene::Animator& animator = need<scene::Animator>(L, s, e, "Animator");
        if (lua_isnoneornil(L, 2)) {
            animator.scripted = {}; // back to the automatic choice
            return 0;
        }
        const char* name = luaL_checkstring(L, 2);
        const assets::AssetId clip = s.m_host.findAnimation(name);
        if (clip.isNil()) {
            const std::string hint = suggestName(name, s.m_host.animationNames());
            luaL_errorL(L, "playAnimation: no animation named '%s'%s", name, hint.c_str());
        }
        animator.scripted = clip;
        animator.current = clip;
        animator.time = 0.0f;
        return 0;
    }
    static void getPlayerId(lua_State* L, ScriptSystem& s, scene::Entity e) {
        lua_pushnumber(L, need<scene::Player>(L, s, e, "Player").owner);
    }
    static void getFlipX(lua_State* L, ScriptSystem& s, scene::Entity e) {
        lua_pushboolean(L, need<scene::Sprite>(L, s, e, "Sprite").flipX);
    }
    static void setFlipX(lua_State* L, ScriptSystem& s, scene::Entity e, int idx) {
        luaL_checktype(L, idx, LUA_TBOOLEAN);
        need<scene::Sprite>(L, s, e, "Sprite").flipX = lua_toboolean(L, idx) != 0;
    }

    // --- Entity methods ---------------------------------------------------------------

    static int entityIsValid(lua_State* L) {
        lua_pushboolean(L, system(L).m_scene.isAlive(checkEntity(L, 1)));
        return 1;
    }
    static int entityDestroy(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Entity:destroy");
        if (system(L).m_scene.tryGet<scene::Service>(e) != nullptr) luaL_errorL(L, "services cannot be destroyed");
        system(L).m_host.requestDestroy(e);
        return 0;
    }
    static int entityRespawn(lua_State* L) {
        requireAuthority(L, "Entity:respawn");
        const scene::Entity e = checkLiveEntity(L, 1);
        if (!system(L).m_host.respawnPlayer(e)) {
            luaL_errorL(L, "respawn: the entity has no Player component (only players respawn)");
        }
        return 0;
    }
    static int entityHasTag(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        const char* tag = luaL_checkstring(L, 2);
        const auto* tags = system(L).m_scene.tryGet<scene::Tags>(e);
        lua_pushboolean(L, tags != nullptr && tags->has(tag));
        return 1;
    }
    static int entityHasComponent(lua_State* L);
    static int entityGetChildren(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        ScriptSystem& s = system(L);
        const std::vector<scene::Entity> children = s.m_scene.children(e);
        lua_createtable(L, static_cast<int>(children.size()), 0);
        int n = 0;
        for (const scene::Entity child : children) {
            s.pushEntity(L, child);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }
    static int entitySetParent(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        const scene::Entity parent = lua_isnoneornil(L, 2) ? scene::kNullEntity : checkLiveEntity(L, 2);
        const auto& sc = system(L).m_scene;
        if (sc.tryGet<scene::Service>(e) != nullptr || (!parent.isNull() && sc.tryGet<scene::Service>(parent) != nullptr)) {
            luaL_errorL(L, "services stay where they are, and hold nothing scripts put in them");
        }
        checkChangeable(L, e, "Entity:setParent");
        if (system(L).realm() == Realm::Client) {
            // A client's items stay among its items (nil would put one in the World).
            if (parent.isNull()) {
                luaL_errorL(L, "Entity:setParent: client scripts cannot put their items in the World");
            }
            checkChangeable(L, parent, "Entity:setParent");
        }
        const Status status = system(L).m_scene.setParent(e, parent, scene::kNullEntity, true);
        if (!status) luaL_errorL(L, "%s", status.error().message.c_str());
        return 0;
    }

    // --- Components by name (entity:get / entity:set) ------------------------------------

    static Color checkColor(lua_State* L, int idx, const char* what) {
        const std::string hex = luaL_checkstring(L, idx);
        const auto digit = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        const auto byteAt = [&](std::size_t i) { return digit(hex[i]) * 16 + digit(hex[i + 1]); };
        bool ok = (hex.size() == 7 || hex.size() == 9) && hex[0] == '#';
        for (std::size_t i = 1; ok && i < hex.size(); ++i) ok = digit(hex[i]) >= 0;
        if (!ok) luaL_errorL(L, "%s: expected \"#rrggbb\" or \"#rrggbbaa\" (got \"%s\")", what, hex.c_str());
        return Color{static_cast<std::uint8_t>(byteAt(1)), static_cast<std::uint8_t>(byteAt(3)),
                     static_cast<std::uint8_t>(byteAt(5)), static_cast<std::uint8_t>(hex.size() == 9 ? byteAt(7) : 255)};
    }
    static void pushColor(lua_State* L, Color c) {
        const std::string hex = std::format("#{:02x}{:02x}{:02x}{:02x}", c.r, c.g, c.b, c.a);
        lua_pushlstring(L, hex.data(), hex.size());
    }

    static const scene::ComponentInfo& checkComponentName(lua_State* L, int idx) {
        std::string name = luaL_checkstring(L, idx);
        if (name == "Script") name = "Scripts";
        const scene::ComponentInfo* info = scene::findComponentType(name);
        if (info == nullptr) {
            const std::string hint = suggestName(name, scene::componentTypeNames());
            luaL_errorL(L, "unknown component '%s'%s", name.c_str(), hint.c_str());
        }
        return *info;
    }
    static const scene::FieldInfo& checkFieldName(lua_State* L, const scene::ComponentInfo& info, int idx) {
        const char* name = luaL_checkstring(L, idx);
        const scene::FieldInfo* f = info.findField(name);
        if (f == nullptr) {
            std::vector<std::string> names;
            for (const auto& field : info.fields) names.emplace_back(field.name);
            const std::string hint = suggestName(name, names);
            const std::string component(info.name);
            luaL_errorL(L, "%s has no field '%s'%s", component.c_str(), name, hint.c_str());
        }
        return *f;
    }
    // The component of a live entity (an error if it has none).
    static void* componentOf(lua_State* L, ScriptSystem& s, scene::Entity e, const scene::ComponentInfo& info) {
        void* c = info.get(s.m_scene, e);
        if (c == nullptr) {
            const std::string name = entityName(s, e);
            const std::string component(info.name);
            luaL_errorL(L, "entity '%s' has no %s component", name.c_str(), component.c_str());
        }
        return c;
    }

    static void pushField(lua_State* L, ScriptSystem& s, const scene::FieldInfo& f, void* c) {
        using FK = scene::FieldKind;
        switch (f.kind) {
            case FK::Float: lua_pushnumber(L, f.ref<float>(c)); return;
            case FK::Int: lua_pushnumber(L, f.ref<int>(c)); return;
            case FK::Bool: lua_pushboolean(L, f.ref<bool>(c)); return;
            case FK::String: {
                const std::string& v = f.ref<std::string>(c);
                lua_pushlstring(L, v.data(), v.size());
                return;
            }
            case FK::Vec2: {
                const Vec2 v = f.ref<Vec2>(c);
                lua_pushvector(L, v.x, v.y, 0.0f);
                return;
            }
            case FK::Rect: {
                const Rect r = f.ref<Rect>(c);
                lua_createtable(L, 0, 4);
                lua_pushnumber(L, r.x);
                lua_setfield(L, -2, "x");
                lua_pushnumber(L, r.y);
                lua_setfield(L, -2, "y");
                lua_pushnumber(L, r.w);
                lua_setfield(L, -2, "w");
                lua_pushnumber(L, r.h);
                lua_setfield(L, -2, "h");
                return;
            }
            case FK::Color: pushColor(L, f.ref<Color>(c)); return;
            case FK::Asset: {
                const assets::AssetId id = f.ref<assets::AssetId>(c);
                if (id.isNil()) {
                    lua_pushnil(L);
                } else {
                    std::string name = s.m_host.assetName(id);
                    if (name.empty()) name = id.toString();
                    lua_pushlstring(L, name.data(), name.size());
                }
                return;
            }
            case FK::EntityRef: {
                const Guid id = f.ref<Guid>(c);
                const scene::Entity other = id.isNil() ? scene::kNullEntity : s.m_scene.findById(id);
                if (other.isNull()) {
                    lua_pushnil(L);
                } else {
                    s.pushEntity(L, other);
                }
                return;
            }
            case FK::StringList: {
                const auto& list = f.ref<std::vector<std::string>>(c);
                lua_createtable(L, static_cast<int>(list.size()), 0);
                int n = 0;
                for (const std::string& v : list) {
                    lua_pushlstring(L, v.data(), v.size());
                    lua_rawseti(L, -2, ++n);
                }
                return;
            }
            case FK::PointList: {
                const auto& list = f.ref<std::vector<Vec2>>(c);
                lua_createtable(L, static_cast<int>(list.size()), 0);
                int n = 0;
                for (const Vec2 p : list) {
                    lua_pushvector(L, p.x, p.y, 0.0f);
                    lua_rawseti(L, -2, ++n);
                }
                return;
            }
            case FK::RectList:
            case FK::TileGrid:
            case FK::ScriptList: break;
        }
        const std::string name(f.name);
        luaL_errorL(L, "the field '%s' cannot be read from scripts", name.c_str());
    }

    static double checkFieldNumber(lua_State* L, const scene::FieldInfo& f, int idx, double v) {
        if (!f.range.contains(v)) {
            const std::string name(f.name);
            const std::string why = f.range.describe();
            luaL_errorL(L, "%s %s", name.c_str(), why.c_str());
        }
        (void)idx;
        return v;
    }

    static void setField(lua_State* L, ScriptSystem& s, const scene::FieldInfo& f, void* c, int idx) {
        using FK = scene::FieldKind;
        const std::string name(f.name);
        switch (f.kind) {
            case FK::Float:
                f.ref<float>(c) = static_cast<float>(checkFieldNumber(L, f, idx, checkFinite(L, idx)));
                return;
            case FK::Int: {
                const double v = checkFinite(L, idx);
                if (v != std::floor(v) || std::abs(v) > 2.0e9) luaL_errorL(L, "%s must be a whole number", name.c_str());
                f.ref<int>(c) = static_cast<int>(checkFieldNumber(L, f, idx, v));
                return;
            }
            case FK::Bool:
                luaL_checktype(L, idx, LUA_TBOOLEAN);
                f.ref<bool>(c) = lua_toboolean(L, idx) != 0;
                return;
            case FK::String: {
                size_t length = 0;
                const char* text = luaL_checklstring(L, idx, &length);
                const std::size_t maxLength = std::min<std::size_t>(f.maxLength, scene::kMaxTextLength);
                if (length > maxLength || length < f.minLength) {
                    luaL_errorL(L, "%s must be %d to %d bytes long", name.c_str(), static_cast<int>(f.minLength),
                                static_cast<int>(maxLength));
                }
                if (!f.allows(std::string_view(text, length))) {
                    const std::string choices = scene::describeChoices(f);
                    luaL_errorL(L, "%s %s", name.c_str(), choices.c_str());
                }
                f.ref<std::string>(c).assign(text, length);
                return;
            }
            case FK::Vec2: {
                const Vec2 v = checkVec2(L, idx);
                (void)checkFieldNumber(L, f, idx, v.x);
                (void)checkFieldNumber(L, f, idx, v.y);
                f.ref<Vec2>(c) = v;
                return;
            }
            case FK::Rect: {
                luaL_checktype(L, idx, LUA_TTABLE);
                Rect r;
                float* parts[] = {&r.x, &r.y, &r.w, &r.h};
                const char* keys[] = {"x", "y", "w", "h"};
                for (int i = 0; i < 4; ++i) {
                    lua_getfield(L, idx, keys[i]);
                    const double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
                    lua_pop(L, 1);
                    if (!std::isfinite(v)) luaL_errorL(L, "%s.%s must be finite", name.c_str(), keys[i]);
                    *parts[i] = static_cast<float>(v);
                }
                if (r.w < 0.0f || r.h < 0.0f) luaL_errorL(L, "%s: w and h cannot be negative", name.c_str());
                f.ref<Rect>(c) = r;
                return;
            }
            case FK::Color: f.ref<Color>(c) = checkColor(L, idx, name.c_str()); return;
            case FK::Asset: {
                if (lua_isnil(L, idx)) {
                    if (f.isRequired()) luaL_errorL(L, "%s needs an asset", name.c_str());
                    f.ref<assets::AssetId>(c) = {};
                    return;
                }
                const char* assetName = luaL_checkstring(L, idx);
                const assets::AssetId id = s.m_host.findAsset(f.assetType, assetName);
                if (id.isNil()) {
                    const std::string hint = suggestName(assetName, s.m_host.assetNames(f.assetType));
                    const std::string type(assets::assetTypeName(f.assetType));
                    luaL_errorL(L, "%s: no %s named '%s'%s", name.c_str(), type.c_str(), assetName, hint.c_str());
                }
                f.ref<assets::AssetId>(c) = id;
                return;
            }
            case FK::EntityRef: {
                if (lua_isnil(L, idx)) {
                    f.ref<Guid>(c) = {};
                    return;
                }
                const scene::Entity other = checkLiveEntity(L, idx);
                f.ref<Guid>(c) = need<scene::EntityInfo>(L, s, other, "EntityInfo").id;
                return;
            }
            case FK::StringList: {
                luaL_checktype(L, idx, LUA_TTABLE);
                std::vector<std::string> list;
                const int n = lua_objlen(L, idx);
                if (static_cast<std::size_t>(n) > f.maxCount) {
                    luaL_errorL(L, "%s holds at most %d values", name.c_str(), static_cast<int>(f.maxCount));
                }
                for (int i = 1; i <= n; ++i) {
                    lua_rawgeti(L, idx, i);
                    size_t length = 0;
                    const char* text = lua_tolstring(L, -1, &length);
                    if (text == nullptr || length > f.maxLength || length == 0) {
                        luaL_errorL(L, "%s: values must be text of 1 to %d bytes", name.c_str(),
                                    static_cast<int>(std::min<std::size_t>(f.maxLength, 100000)));
                    }
                    if (f.checkItem != nullptr) {
                        const std::string why = f.checkItem(std::string_view(text, length));
                        if (!why.empty()) luaL_errorL(L, "%s: %s", name.c_str(), why.c_str());
                    }
                    list.emplace_back(text, length);
                    lua_pop(L, 1);
                }
                f.ref<std::vector<std::string>>(c) = std::move(list);
                return;
            }
            case FK::PointList: {
                luaL_checktype(L, idx, LUA_TTABLE);
                const int n = lua_objlen(L, idx);
                if (static_cast<std::size_t>(n) > f.maxCount) {
                    luaL_errorL(L, "%s holds at most %d points", name.c_str(), static_cast<int>(f.maxCount));
                }
                std::vector<Vec2> points;
                points.reserve(static_cast<std::size_t>(n));
                for (int i = 1; i <= n; ++i) {
                    lua_rawgeti(L, idx, i);
                    const float* v = lua_tovector(L, -1);
                    if (v == nullptr) luaL_errorL(L, "%s: point %d is not a vector", name.c_str(), i);
                    points.push_back({v[0], v[1]});
                    lua_pop(L, 1);
                }
                if (const std::string why = scene::pointsProblem(f, points); !why.empty()) {
                    luaL_errorL(L, "%s: %s", name.c_str(), why.c_str());
                }
                f.ref<std::vector<Vec2>>(c) = std::move(points);
                return;
            }
            case FK::RectList:
            case FK::TileGrid:
            case FK::ScriptList: break;
        }
        luaL_errorL(L, "the field '%s' cannot be changed from scripts", name.c_str());
    }

    static int entityGet(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        ScriptSystem& s = system(L);
        const scene::ComponentInfo& info = checkComponentName(L, 2);
        const scene::FieldInfo& f = checkFieldName(L, info, 3);
        pushField(L, s, f, componentOf(L, s, e, info));
        return 1;
    }
    static int entitySet(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Entity:set");
        ScriptSystem& s = system(L);
        const scene::ComponentInfo& info = checkComponentName(L, 2);
        const scene::FieldInfo& f = checkFieldName(L, info, 3);
        if (lua_gettop(L) < 4) luaL_errorL(L, "Entity:set needs a value");
        auto* text = info.name == "Text" && f.name == "text" ? s.m_scene.tryGet<scene::Text>(e) : nullptr;
        const std::string before = text != nullptr ? text->text : std::string{};
        setField(L, s, f, componentOf(L, s, e, info), 4);
        if (info.name == "Tilemap") s.m_host.tilemapsChanged();
        if (text != nullptr && text->text != before) restartTyping(s, *text);
        return 0;
    }

    // Components scripts may not add or remove: they change who plays and what runs.
    // Layers are made in Studio's Layers service (docs/layers.md): a Layer anywhere else would be wrong.
    static bool lockedComponent(std::string_view name) {
        return name == "Scripts" || name == "Player" || name == "PrefabInstance" || name == "Service" ||
               name == "ModuleScript" || name == "Layer";
    }
    // The Atmosphere service (World.atmosphere) takes and loses only its darkness.
    static void checkServiceComponent(lua_State* L, ScriptSystem& s, scene::Entity e, std::string_view component,
                                      const char* what) {
        if (s.m_scene.tryGet<scene::Service>(e) != nullptr && component != "Lighting") {
            luaL_errorL(L, "%s: the Atmosphere has only its darkness (Lighting)", what);
        }
    }
    static int entityAddComponent(lua_State* L) {
        requireAuthority(L, "Entity:addComponent");
        const scene::Entity e = checkLiveEntity(L, 1);
        ScriptSystem& s = system(L);
        const scene::ComponentInfo& info = checkComponentName(L, 2);
        const std::string name(info.name);
        if (lockedComponent(info.name)) luaL_errorL(L, "addComponent: scripts cannot add %s", name.c_str());
        checkServiceComponent(L, s, e, info.name, "addComponent");
        if (info.has(s.m_scene, e)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        // What it needs comes with it (as in Studio).
        for (const scene::ComponentInfo* missing : scene::missingRequirements(s.m_scene, e, info)) {
            if (lockedComponent(missing->name)) luaL_errorL(L, "addComponent: %s needs a component scripts cannot add", name.c_str());
            missing->add(s.m_scene, e);
        }
        info.add(s.m_scene, e);
        if (info.name == "Tilemap") s.m_host.tilemapsChanged();
        lua_pushboolean(L, 1);
        return 1;
    }
    static int entityRemoveComponent(lua_State* L) {
        requireAuthority(L, "Entity:removeComponent");
        const scene::Entity e = checkLiveEntity(L, 1);
        ScriptSystem& s = system(L);
        const scene::ComponentInfo& info = checkComponentName(L, 2);
        const std::string name(info.name);
        checkServiceComponent(L, s, e, info.name, "removeComponent");
        if (lockedComponent(info.name) || info.name == "Transform") {
            luaL_errorL(L, "removeComponent: scripts cannot remove %s", name.c_str());
        }
        if (!info.has(s.m_scene, e)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        const auto needing = scene::dependents(s.m_scene, e, info);
        if (!needing.empty()) {
            const std::string other(needing.front()->name);
            luaL_errorL(L, "removeComponent: %s needs %s; remove it first", other.c_str(), name.c_str());
        }
        if (info.name == "Tilemap") s.m_host.tilemapsChanged();
        info.remove(s.m_scene, e);
        lua_pushboolean(L, 1);
        return 1;
    }

    // --- Physics -------------------------------------------------------------------------

    static int physicsRaycast(lua_State* L) {
        const Vec2 from = checkVec2(L, 1);
        const Vec2 to = checkVec2(L, 2);
        scene::Entity ignore = scene::kNullEntity;
        bool solidsOnly = false;
        if (!lua_isnoneornil(L, 3)) {
            luaL_checktype(L, 3, LUA_TTABLE);
            lua_getfield(L, 3, "ignore");
            if (!lua_isnil(L, -1)) ignore = checkEntity(L, -1);
            lua_pop(L, 1);
            lua_getfield(L, 3, "solidsOnly");
            solidsOnly = lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
        }
        ScriptSystem& s = system(L);
        const auto hit = s.m_host.raycast(from, to, ignore, solidsOnly);
        if (!hit) {
            lua_pushnil(L);
            return 1;
        }
        lua_createtable(L, 0, 4);
        lua_pushvector(L, hit->point.x, hit->point.y, 0.0f);
        lua_setfield(L, -2, "position");
        lua_pushvector(L, hit->normal.x, hit->normal.y, 0.0f);
        lua_setfield(L, -2, "normal");
        lua_pushnumber(L, hit->distance);
        lua_setfield(L, -2, "distance");
        if (!hit->entity.isNull() && s.m_scene.isAlive(hit->entity)) {
            s.pushEntity(L, hit->entity);
            lua_setfield(L, -2, "entity");
        }
        return 1;
    }

    static int physicsOverlap(lua_State* L) {
        const Vec2 centre = checkVec2(L, 1);
        const Vec2 size = checkVec2(L, 2);
        if (size.x < 0.0f || size.y < 0.0f) luaL_argerrorL(L, 2, "size cannot be negative");
        const Rect area = Rect::fromCenter(centre, size);
        ScriptSystem& s = system(L);
        lua_createtable(L, 0, 0);
        int n = 0;
        std::vector<scene::ColliderPiece> pieces;
        for (const scene::Entity e : s.m_scene.entities()) {
            pieces.clear();
            scene::appendColliders(s.m_scene, e, pieces);
            const bool there = std::any_of(pieces.begin(), pieces.end(), [&](const scene::ColliderPiece& p) {
                if (!physics::boundsOf(p.shape).intersects(area)) return false;
                return physics::uprightBox(p.shape) || physics::overlaps(p.shape, areaShape(area));
            });
            if (!there) continue;
            s.pushEntity(L, e);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }
    // `area` as a shape: also one without a width or a height (a line, a point).
    static physics::Convex areaShape(const Rect& area) {
        if (area.w > 0.0f && area.h > 0.0f) return physics::boxShape(area);
        physics::Convex line = physics::circleShape({area.left(), area.top()}, 0.0f);
        if (area.w > 0.0f || area.h > 0.0f)
            line.points[static_cast<std::size_t>(line.count++)] = {area.right(), area.bottom()};
        return line;
    }

    static int physicsFindPath(lua_State* L) {
        const Vec2 from = checkVec2(L, 1);
        const Vec2 to = checkVec2(L, 2);
        Vec2 size{12.0f, 12.0f};
        int maxNodes = 4000;
        bool diagonal = true;
        if (!lua_isnoneornil(L, 3)) {
            luaL_checktype(L, 3, LUA_TTABLE);
            lua_getfield(L, 3, "size");
            if (!lua_isnil(L, -1)) {
                size = checkVec2(L, -1);
                if (size.x <= 0.0f || size.y <= 0.0f || size.x > 1024.0f || size.y > 1024.0f) {
                    luaL_errorL(L, "Physics.findPath: size must be between 0 and 1024");
                }
            }
            lua_pop(L, 1);
            lua_getfield(L, 3, "maxNodes");
            if (!lua_isnil(L, -1)) maxNodes = static_cast<int>(std::clamp(checkFinite(L, -1), 1.0, 20000.0));
            lua_pop(L, 1);
            lua_getfield(L, 3, "diagonal");
            if (!lua_isnil(L, -1)) diagonal = lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
        }
        const auto path = system(L).m_host.findPath(from, to, size, maxNodes, diagonal);
        if (!path) {
            lua_pushnil(L);
            return 1;
        }
        lua_createtable(L, static_cast<int>(path->size()), 0);
        int n = 0;
        for (const Vec2 p : *path) {
            lua_pushvector(L, p.x, p.y, 0.0f);
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }

    static int entityEmit(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Entity:emit");
        const double count = lua_isnoneornil(L, 2) ? 10.0 : checkFinite(L, 2);
        if (count != std::floor(count) || count < 1.0 || count > 500.0) {
            luaL_argerrorL(L, 2, "count must be a whole number from 1 to 500");
        }
        auto& emitter = need<scene::ParticleEmitter>(L, system(L), e, "ParticleEmitter");
        // A running total: each screen makes the particles it has not made yet.
        emitter.emitted = static_cast<int>((static_cast<long long>(emitter.emitted) + static_cast<long long>(count)) % 1000000000LL);
        return 0;
    }

    // Typing out (docs/text.md#typing-out).
    static int entitySkipTyping(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Entity:skipTyping");
        need<scene::Text>(L, system(L), e, "Text").typingStart = scene::kTypingSkipped;
        return 0;
    }
    static int entityRestartTyping(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Entity:restartTyping");
        ScriptSystem& s = system(L);
        restartTyping(s, need<scene::Text>(L, s, e, "Text"));
        return 0;
    }
    static int entityIsTyping(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        ScriptSystem& s = system(L);
        const scene::Text& t = need<scene::Text>(L, s, e, "Text");
        bool typing = false;
        if (t.typingSpeed > 0.0f && t.typingStart != scene::kTypingSkipped) {
            const text::RichText rich = t.richText ? text::parseRichText(t.text) : text::plainRichText(t.text);
            const text::TypingTimeline timeline = text::typingTimeline(rich, t.typingSpeed);
            typing = text::typingProgress(timeline, t.typingSpeed, t.typingStart, s.m_host.cameraTime()).typing;
        }
        lua_pushboolean(L, typing ? 1 : 0);
        return 1;
    }

    // A sprite's shader setting (docs/shaders.md#params): a number, a vector or text ("#ff8800", "1, 0.5").
    static int entitySetShaderParam(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Entity:setShaderParam");
        size_t nameLength = 0;
        const char* name = luaL_checklstring(L, 2, &nameLength);
        if (nameLength == 0 || nameLength > 32) luaL_argerrorL(L, 2, "a param name of 1 to 32 letters");
        std::string text;
        if (lua_type(L, 3) == LUA_TNUMBER) {
            const float value = static_cast<float>(checkFinite(L, 3));
            text = shading::formatSetting({name, nameLength}, std::span<const float>(&value, 1));
        } else if (lua_isvector(L, 3)) {
            const Vec2 v = checkVec2(L, 3);
            const float values[2] = {v.x, v.y};
            text = shading::formatSetting({name, nameLength}, values);
        } else if (lua_type(L, 3) == LUA_TSTRING) {
            text = std::string(name, nameLength) + "=" + lua_tostring(L, 3);
        } else {
            luaL_argerrorL(L, 3, "a number, a vector, or text like \"#ff8800\" or \"1, 0.5, 0\"");
        }
        if (text.size() > 200) luaL_argerrorL(L, 3, "the setting is longer than 200 letters");
        if (const std::string why = shading::checkSetting(text); !why.empty()) luaL_errorL(L, "%s", why.c_str());
        auto& sprite = need<scene::Sprite>(L, system(L), e, "Sprite");
        const auto split = shading::splitSetting(text);
        for (std::string& setting : sprite.shaderParams) {
            const auto old = shading::splitSetting(setting);
            if (old && old->name == split->name) {
                setting = text;
                return 0;
            }
        }
        if (sprite.shaderParams.size() >= scene::kMaxShaderParams) {
            luaL_errorL(L, "a sprite holds at most %d shader settings", static_cast<int>(scene::kMaxShaderParams));
        }
        sprite.shaderParams.push_back(std::move(text));
        return 0;
    }

    static int entityGetShaderParam(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        const char* name = luaL_checkstring(L, 2);
        const auto& sprite = need<scene::Sprite>(L, system(L), e, "Sprite");
        const auto value = shading::findSetting(sprite.shaderParams, name);
        if (!value) {
            lua_pushnil(L);
            return 1;
        }
        const auto parsed = shading::parseValue(*value);
        if (parsed && value->find(',') == std::string_view::npos && value->find('#') == std::string_view::npos) {
            lua_pushnumber(L, (*parsed)[0]);
        } else {
            lua_pushlstring(L, value->data(), value->size());
        }
        return 1;
    }

    // How much faster a body turns (degrees per second) after a push at a point in the world.
    static float spinFrom(ScriptSystem& s, scene::Entity e, const scene::PhysicsBody& body, Vec2 impulse, Vec2 at) {
        const scene::BodyShape shape = scene::bodyShape(s.m_scene, e);
        if (!body.turns || shape.upright || shape.pieces.empty()) return 0.0f;
        const physics::RigidMass mass = physics::massOf(shape.pieces);
        const scene::Transform world = s.m_scene.worldTransform(e);
        const Vec2 middle = world.position + turnOf(static_cast<double>(world.rotation)).apply(mass.centre);
        constexpr float kDegrees = 57.29577951f;
        return mass.inertia > 0.0f ? cross(at - middle, impulse) / (body.mass * mass.inertia) * kDegrees : 0.0f;
    }

    static int entityApplyImpulse(lua_State* L) {
        requireAuthority(L, "Entity:applyImpulse");
        const scene::Entity e = checkLiveEntity(L, 1);
        const Vec2 impulse = checkVec2(L, 2);
        ScriptSystem& s = system(L);
        if (auto* p = physicsBody(s, e)) {
            p->velocity = p->velocity + impulse * (1.0f / p->mass);
            p->onGround = false;
            if (!lua_isnoneornil(L, 3)) p->spin += spinFrom(s, e, *p, impulse, checkVec2(L, 3));
            return 0;
        }
        if (auto* k = s.m_scene.tryGet<scene::KinematicBody>(e)) {
            k->velocity = k->velocity + impulse;
            if (impulse.y < 0.0f) k->onGround = false;
            return 0;
        }
        (void)need<scene::PhysicsBody>(L, s, e, "PhysicsBody or KinematicBody");
        return 0;
    }

    // --- Tween ---------------------------------------------------------------------------

    static constexpr std::size_t kMaxTweens = 4096;
    static constexpr int kMaxTweenTracks = 16;

    // One goal of Tween.to: what changes, read from its key and the target value at the top of the stack.
    static ScriptSystem::TweenTrack tweenTrack(lua_State* L, ScriptSystem& s, scene::Entity e, const std::string& key,
                                               int valueIdx) {
        using Track = ScriptSystem::TweenTrack;
        using FK = scene::FieldKind;
        Track track;
        track.key = key;
        std::string component;
        std::string field;
        if (key == "position") {
            track.target = Track::Target::WorldPosition;
            (void)need<scene::Transform>(L, s, e, "Transform");
        } else if (key == "alpha") {
            track.target = Track::Target::Alpha;
            if (s.m_scene.tryGet<scene::Sprite>(e) == nullptr && s.m_scene.tryGet<scene::Text>(e) == nullptr) {
                (void)need<scene::Sprite>(L, s, e, "Sprite or Text");
            }
        } else if (key == "localPosition") {
            component = "Transform", field = "position";
        } else if (key == "rotation" || key == "scale") {
            component = "Transform", field = key;
        } else if (key == "tint") {
            component = "Sprite", field = "tint";
        } else if (key == "textColor") {
            component = "Text", field = "color";
        } else if (const auto dot = key.find('.'); dot != std::string::npos) {
            component = key.substr(0, dot);
            field = key.substr(dot + 1);
        } else {
            luaL_errorL(L, "Tween.to: unknown goal '%s' (use position, localPosition, rotation, scale, tint, alpha, "
                           "textColor or \"Component.field\")",
                        key.c_str());
        }
        if (!component.empty()) {
            const scene::ComponentInfo* info = scene::findComponentType(component);
            if (info == nullptr) {
                const std::string hint = suggestName(component, scene::componentTypeNames());
                luaL_errorL(L, "Tween.to: unknown component '%s'%s", component.c_str(), hint.c_str());
            }
            const scene::FieldInfo* f = info->findField(field);
            if (f == nullptr || (f->kind != FK::Float && f->kind != FK::Int && f->kind != FK::Vec2 && f->kind != FK::Color)) {
                luaL_errorL(L, "Tween.to: '%s' is not a number, vector or colour field", key.c_str());
            }
            (void)componentOf(L, s, e, *info);
            track.target = Track::Target::Field;
            track.component = info;
            track.field = f;
        }
        const bool color = track.target == Track::Target::Field && track.field->kind == FK::Color;
        const bool vector = track.target == Track::Target::WorldPosition ||
                            (track.target == Track::Target::Field && track.field->kind == FK::Vec2);
        if (color) {
            const Color c = checkColor(L, valueIdx, ("Tween.to " + key).c_str());
            track.size = 4;
            track.to = {static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b), static_cast<double>(c.a)};
        } else if (vector) {
            const Vec2 v = checkVec2(L, valueIdx);
            track.size = 2;
            track.to = {v.x, v.y, 0.0, 0.0};
        } else {
            const double v = checkFinite(L, valueIdx);
            track.size = 1;
            track.to[0] = track.target == Track::Target::Alpha ? std::clamp(v, 0.0, 1.0) : v;
        }
        return track;
    }

    static ScriptSystem::Easing checkEasing(lua_State* L, const char* name) {
        const auto names = ScriptSystem::easingNames();
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (names[i] == name) return static_cast<ScriptSystem::Easing>(i);
        }
        std::vector<std::string> all(names.begin(), names.end());
        const std::string hint = suggestName(name, all);
        luaL_errorL(L, "Tween.to: unknown easing '%s'%s", name, hint.c_str());
    }

    static int tweenTo(lua_State* L) {
        const scene::Entity e = checkLiveEntity(L, 1);
        checkChangeable(L, e, "Tween.to");
        luaL_checktype(L, 2, LUA_TTABLE);
        const double seconds = checkFinite(L, 3);
        if (seconds < 0.0 || seconds > 3600.0) luaL_argerrorL(L, 3, "seconds must be 0 to 3600");
        ScriptSystem& s = system(L);
        if (s.m_tweens.size() >= kMaxTweens) {
            luaL_errorL(L, "Tween.to: too many tweens at once (the limit is %d)", static_cast<int>(kMaxTweens));
        }
        ScriptSystem::Tween tween;
        tween.entity = e;
        tween.duration = static_cast<float>(seconds);
        // The goals, in a stable (sorted) order.
        std::vector<std::string> keys;
        lua_pushnil(L);
        while (lua_next(L, 2) != 0) {
            if (lua_type(L, -2) != LUA_TSTRING) luaL_errorL(L, "Tween.to: goals are named, e.g. {position = Vec2(10, 0)}");
            keys.emplace_back(lua_tostring(L, -2));
            lua_pop(L, 1);
        }
        if (keys.empty()) luaL_argerrorL(L, 2, "give at least one goal, e.g. {position = Vec2(10, 0)}");
        if (static_cast<int>(keys.size()) > kMaxTweenTracks) luaL_argerrorL(L, 2, "at most 16 goals per tween");
        std::sort(keys.begin(), keys.end());
        for (const std::string& key : keys) {
            lua_getfield(L, 2, key.c_str());
            tween.tracks.push_back(tweenTrack(L, s, e, key, lua_gettop(L)));
            lua_pop(L, 1);
        }
        if (!lua_isnoneornil(L, 4)) {
            luaL_checktype(L, 4, LUA_TTABLE);
            lua_getfield(L, 4, "easing");
            if (!lua_isnil(L, -1)) tween.easing = checkEasing(L, luaL_checkstring(L, -1));
            lua_pop(L, 1);
            lua_getfield(L, 4, "delay");
            if (!lua_isnil(L, -1)) {
                const double delay = checkFinite(L, -1);
                if (delay < 0.0 || delay > 3600.0) luaL_errorL(L, "Tween.to: delay must be 0 to 3600 seconds");
                tween.delay = static_cast<float>(delay);
            }
            lua_pop(L, 1);
            lua_getfield(L, 4, "loops");
            if (!lua_isnil(L, -1)) {
                const double loops = checkFinite(L, -1);
                if (loops != std::floor(loops) || loops < -1.0 || loops > 1.0e6) {
                    luaL_errorL(L, "Tween.to: loops is a whole number (-1: forever)");
                }
                tween.loops = static_cast<int>(loops);
            }
            lua_pop(L, 1);
            lua_getfield(L, 4, "yoyo");
            tween.yoyo = lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
            lua_getfield(L, 4, "done");
            if (!lua_isnil(L, -1)) {
                if (!lua_isfunction(L, -1)) luaL_errorL(L, "Tween.to: done must be a function");
                tween.doneRef = lua_ref(L, -1);
            }
            lua_pop(L, 1);
        }
        // A newer tween of the same thing takes over from older ones.
        for (ScriptSystem::Tween& old : s.m_tweens) {
            if (old.entity != e) continue;
            std::erase_if(old.tracks, [&](const ScriptSystem::TweenTrack& t) {
                for (const auto& mine : tween.tracks) {
                    if (mine.target == t.target && mine.component == t.component && mine.field == t.field) return true;
                }
                return false;
            });
        }
        tween.id = s.m_nextTweenId++;
        tween.ownerInstance = s.m_currentInstance;
        tween.script = s.currentScriptName();
        s.m_tweens.push_back(std::move(tween));
        lua_pushinteger(L, s.m_tweens.back().id);
        return 1;
    }

    static int tweenCancel(lua_State* L) {
        ScriptSystem& s = system(L); // each side cancels only its own tweens
        int cancelled = 0;
        if (lua_isnumber(L, 1)) {
            const int id = lua_tointeger(L, 1);
            std::erase_if(s.m_tweens, [&](ScriptSystem::Tween& t) {
                if (t.id != id) return false;
                s.releaseTween(t);
                ++cancelled;
                return true;
            });
        } else {
            const scene::Entity e = checkEntity(L, 1);
            std::erase_if(s.m_tweens, [&](ScriptSystem::Tween& t) {
                if (t.entity != e) return false;
                s.releaseTween(t);
                ++cancelled;
                return true;
            });
        }
        lua_pushinteger(L, cancelled);
        return 1;
    }

    static int tweenIsPlaying(lua_State* L) {
        const int id = luaL_checkinteger(L, 1);
        const ScriptSystem& s = system(L);
        const bool playing = std::any_of(s.m_tweens.begin(), s.m_tweens.end(),
                                         [&](const ScriptSystem::Tween& t) { return t.id == id && !t.tracks.empty(); });
        lua_pushboolean(L, playing);
        return 1;
    }

    // --- Entity metatable -------------------------------------------------------------

    static const Binding* findEntityMember(std::string_view name);
    static std::vector<std::string> entityMemberNames();

    static int entityIndex(lua_State* L) {
        const scene::Entity e = checkEntity(L, 1);
        const char* key = luaL_checkstring(L, 2);
        ScriptSystem& s = system(L);
        const Binding* b = findEntityMember(key);
        if (b == nullptr) {
            const std::string hint = suggestName(key, entityMemberNames());
            luaL_errorL(L, "Entity has no member '%s'%s", key, hint.c_str());
        }
        if (b->info.kind == ApiKind::Method) {
            if (b->info.availability == ApiAvailability::AuthorityOnly && s.realm() != Realm::Authority) {
                luaL_errorL(L, "Entity:%s is only available to authority (server) scripts", key);
            }
            if (b->info.availability == ApiAvailability::ClientOnly && s.realm() != Realm::Client) {
                luaL_errorL(L, "Entity:%s is only available to client scripts", key);
            }
            lua_getref(L, s.m_entityMethodsRef);
            lua_rawgetfield(L, -1, key);
            return 1;
        }
        if (!s.m_scene.isAlive(e)) luaL_errorL(L, "cannot read '%s': this entity has been destroyed", key);
        b->get(L, s, e);
        return 1;
    }

    static int entityNewIndex(lua_State* L) {
        const scene::Entity e = checkEntity(L, 1);
        const char* key = luaL_checkstring(L, 2);
        ScriptSystem& s = system(L);
        const Binding* b = findEntityMember(key);
        if (b == nullptr) {
            const std::string hint = suggestName(key, entityMemberNames());
            luaL_errorL(L, "Entity has no member '%s'%s (entities cannot hold custom fields; use the script's "
                           "self table)",
                        key, hint.c_str());
        }
        if (b->info.kind != ApiKind::Property || !b->info.writable || b->set == nullptr) {
            luaL_errorL(L, "Entity.%s is read-only", key);
        }
        if (!s.m_scene.isAlive(e)) luaL_errorL(L, "cannot set '%s': this entity has been destroyed", key);
        if (b->info.availability == ApiAvailability::AuthorityOnly) requireAuthority(L, ("Entity." + std::string(key)).c_str());
        if (!s.canChange(e)) {
            const auto* info = s.m_scene.tryGet<scene::EntityInfo>(e);
            luaL_errorL(L,
                        "cannot set Entity.%s: client scripts change only their own items (in Player Screen, "
                        "Player Setup or Loads First), and '%s' is not one; ask the server's scripts with "
                        "Events.toServer",
                        key, info != nullptr ? info->name.c_str() : "?");
        }
        b->set(L, s, e, 3);
        return 0;
    }

    static int entityEq(lua_State* L) {
        const auto* a = static_cast<EntityRef*>(lua_touserdatatagged(L, 1, kEntityTag));
        const auto* b = static_cast<EntityRef*>(lua_touserdatatagged(L, 2, kEntityTag));
        lua_pushboolean(L, a != nullptr && b != nullptr && a->index == b->index && a->generation == b->generation);
        return 1;
    }

    static int entityToString(lua_State* L) {
        const scene::Entity e = checkEntity(L, 1);
        ScriptSystem& s = system(L);
        if (!s.m_scene.isAlive(e)) {
            lua_pushstring(L, "Entity(destroyed)");
        } else {
            const std::string text = "Entity(" + entityName(s, e) + ")";
            lua_pushlstring(L, text.data(), text.size());
        }
        return 1;
    }

    static void registerApi(lua_State* L, ScriptSystem& s);
};

int Bindings::entityHasComponent(lua_State* L) {
    const scene::Entity e = checkLiveEntity(L, 1);
    std::string name = luaL_checkstring(L, 2);
    if (name == "Script") name = "Scripts"; // scene format 2 name, still accepted
    const scene::ComponentInfo* info = scene::findComponentType(name);
    if (info == nullptr) {
        const std::string hint = suggestName(name, scene::componentTypeNames());
        luaL_errorL(L, "unknown component '%s'%s", name.c_str(), hint.c_str());
    }
    lua_pushboolean(L, info->has(system(L).m_scene, e));
    return 1;
}

namespace {

using K = ApiKind;
using A = ApiAvailability;

// clang-format off
const Binding kBindings[] = {
    // Physics: queries and pushes.
    {{"Physics", "raycast", K::Function, A::Everywhere,
      "Physics.raycast(from: vector, to: vector, options: table?): table?",
      "The first thing on the line from `from` to `to`: solid tiles, solid things of any shape (physics bodies "
      "too) and, unless options.solidsOnly, characters. nil if nothing. The answer has position, normal (the side hit), distance and "
      "entity (nil for tiles). options.ignore: an entity to see through (usually the one looking). One-way "
      "platforms and triggers never stop it.", false, true},
     &Bindings::physicsRaycast},
    {{"Physics", "overlap", K::Function, A::Everywhere, "Physics.overlap(position: vector, size: vector): {Entity}",
      "Every entity with a collider (solid or trigger, of any shape) that overlaps the box of `size` centred on "
      "`position`.", false, true},
     &Bindings::physicsOverlap},
    {{"Physics", "findPath", K::Function, A::Everywhere,
      "Physics.findPath(from: vector, to: vector, options: table?): {vector}?",
      "A way around walls from `from` to `to`: the points to walk to, in order, ending at `to` (straight lines "
      "between them are clear). nil when there is none or `to` is inside a wall. For top-down games and things "
      "that fly (it knows nothing of gravity). options: size (the body that must fit, default Vec2(12, 12)), "
      "maxNodes (how hard to look, default 4000, at most 20000), diagonal (default true).", false, true},
     &Bindings::physicsFindPath},

    // Tween: values that change smoothly over time.
    {{"Tween", "to", K::Function, A::OwnOnClient,
      "Tween.to(entity: Entity, goals: table, seconds: number, options: table?): number",
      "Changes values smoothly to the goals over `seconds`, e.g. `Tween.to(door, {position = Vec2(0, -32)}, 0.5)`. "
      "Goals: position (in the world), localPosition, rotation, scale, tint, alpha (0-1, Sprite or Text), "
      "textColor, or \"Component.field\" for any number, vector or colour field (\"Light.radius\"). Options: "
      "easing (linear, inQuad, outQuad (default), inOutQuad, inCubic, outCubic, inOutCubic, inSine, outSine, "
      "inOutSine, inBack, outBack, inOutBack, outBounce, outElastic), delay (seconds), loops (more runs; -1 "
      "forever), yoyo (every other run goes back), done (a function called with the entity when it ends). A new "
      "tween of the same value replaces the old one. Returns its id. At most 4096 at once."},
     &Bindings::tweenTo},
    {{"Tween", "cancel", K::Function, A::OwnOnClient, "Tween.cancel(tween: any): number",
      "Stops a tween (by its id) or every tween of an entity where they are; done is not called. Returns how "
      "many stopped."},
     &Bindings::tweenCancel},
    {{"Tween", "isPlaying", K::Function, A::Everywhere, "Tween.isPlaying(id: number): boolean",
      "Whether the tween is still running (or waiting for its delay).", false, true},
     &Bindings::tweenIsPlaying},

    // Lifecycle: functions a behaviour table may define.
    {{"Lifecycle", "Start", K::Event, A::Everywhere, "function Behaviour:Start()",
      "Runs once, before the first Tick, after every entity of the scene exists. Set up state here."}},
    {{"Lifecycle", "Tick", K::Event, A::Everywhere, "function Behaviour:Tick(dt: number)",
      "Runs every simulation tick (60 per second by default). dt is the fixed tick length in seconds. Only "
      "behaviours that define Tick cost anything per tick."}},
    {{"Lifecycle", "TriggerEnter", K::Event, A::Everywhere, "function Behaviour:TriggerEnter(other: Entity)",
      "A character (KinematicBody) or a physics body started overlapping a trigger collider. Both entities "
      "receive it."}},
    {{"Lifecycle", "TriggerExit", K::Event, A::Everywhere, "function Behaviour:TriggerExit(other: Entity)",
      "The overlap ended, or the other entity was destroyed."}},
    {{"Lifecycle", "Destroy", K::Event, A::Everywhere, "function Behaviour:Destroy()",
      "The entity is about to be removed. It is still readable here. Not called when the whole session ends."}},
    {{"Lifecycle", "PlayerJoined", K::Event, A::Everywhere, "function Behaviour:PlayerJoined(player: Entity)",
      "A player joined; `player` is their character. Every behaviour receives it, after the character's own "
      "Start. Playing alone, it runs once for the player at the start."}},
    {{"Lifecycle", "PlayerLeft", K::Event, A::Everywhere, "function Behaviour:PlayerLeft(player: Entity)",
      "A player left the game. Their character is still readable here and is removed right after."}},
    {{"Lifecycle", "PlayerAway", K::Event, A::AuthorityOnly, "function Behaviour:PlayerAway(player: Entity)",
      "A player's app went to the background (a call, the home button) or their connection was lost. Their "
      "character stays, standing still, and Player.away is true; the server keeps their place for a minute "
      "(docs/multiplayer.md#staying-connected). Pause a turn or wait for them here."}},
    {{"Lifecycle", "PlayerBack", K::Event, A::AuthorityOnly, "function Behaviour:PlayerBack(player: Entity)",
      "The player came back to their place (their app is in front again, or they reconnected). If they do "
      "not come back in time, PlayerLeft follows instead."}},
    {{"Lifecycle", "Purchased", K::Event, A::AuthorityOnly, "function Behaviour:Purchased(player: Entity, product: string)",
      "A player bought a product of the game (docs/store.md), after Store.prompt and their yes. Every behaviour "
      "receives it; give them what they bought here. Passes stay theirs (Store.owns); consumables can be bought "
      "again."}},

    // Globals
    {{"Globals", "Vec2", K::Global, A::Everywhere, "Vec2(x: number, y: number): vector",
      "Creates a 2D vector (a Luau vector with z = 0). Supports + - * / and the vector library.", false, true},
     &Bindings::vec2},
    {{"Globals", "print", K::Global, A::Everywhere, "print(...: any)",
      "Writes a line to the game log, prefixed with the script name. Limited to 100 lines per tick."},
     &Bindings::print},
    {{"Globals", "warn", K::Global, A::Everywhere, "warn(...: any)", "Like print, as a warning."},
     &Bindings::warn},
    {{"Globals", "require", K::Global, A::Everywhere, "require(name: string): any",
      "What the module script called `name` (its name in the Explorer) returns: its code runs the first time it is "
      "required, and every script gets the same value after that. Share functions and tables between scripts this "
      "way: `local Utils = require(\"Utils\")`. Errors when there is no module of that name, when modules require "
      "each other in a loop, or when the module does not end with `return` and one value."},
     &Bindings::require},

    // Game: authoritative game state.
    {{"Game", "addScore", K::Function, A::AuthorityOnly, "Game.addScore(amount: number)",
      "Adds a whole number (may be negative) to the score."},
     &Bindings::gameAddScore},
    {{"Game", "getScore", K::Function, A::Everywhere, "Game.getScore(): number", "The current score.", false, true},
     &Bindings::gameGetScore},
    {{"Game", "getObjective", K::Function, A::Everywhere, "Game.getObjective(): string",
      "The objective line currently shown on the HUD (empty if none).", false, true},
     &Bindings::gameGetObjective},
    {{"Game", "setObjective", K::Function, A::AuthorityOnly, "Game.setObjective(text: string)",
      "Sets the objective line shown on the HUD (at most 200 characters)."},
     &Bindings::gameSetObjective},
    {{"Game", "completeLevel", K::Function, A::AuthorityOnly, "Game.completeLevel(message: string?)",
      "Ends the level successfully and shows the message."},
     &Bindings::gameCompleteLevel},
    {{"Game", "isLoaded", K::Function, A::Everywhere, "Game.isLoaded(): boolean",
      "Whether the game has loaded on this computer (always true for server scripts). The loading screen "
      "(Loads First) shows until it has.",
      false, true},
     &Bindings::gameIsLoaded},
    {{"Game", "time", K::Function, A::Everywhere, "Game.time(): number",
      "Simulated seconds since the session started (deterministic; not the wall clock).", false, true},
     &Bindings::gameTime},
    {{"Game", "tickCount", K::Function, A::Everywhere, "Game.tickCount(): number",
      "Number of ticks simulated so far.", false, true},
     &Bindings::gameTickCount},

    // World: finding entities.
    {{"World", "find", K::Function, A::Everywhere, "World.find(name: string): Entity?",
      "The first entity with this name (in hierarchy order), or nil.", false, true},
     &Bindings::worldFind},
    {{"World", "atmosphere", K::Function, A::Everywhere, "World.atmosphere(): Entity?",
      "The Atmosphere service (docs/game-structure.md), whose darkness scripts can read and change: "
      "`World.atmosphere():set(\"Lighting\", \"ambient\", \"#202040\")`, or tween \"Lighting.ambient\" for a "
      "sunset. It cannot be destroyed or moved, and takes no other component. nil in a scene without services.",
      false, true},
     &Bindings::worldAtmosphere},
    {{"World", "findById", K::Function, A::Everywhere, "World.findById(id: string): Entity?",
      "The entity with this id, or nil.", false, true},
     &Bindings::worldFindById},
    {{"World", "findWithTag", K::Function, A::Everywhere, "World.findWithTag(tag: string): {Entity}",
      "All entities with the tag, in hierarchy order.", false, true},
     &Bindings::worldFindWithTag},
    {{"World", "tileAt", K::Function, A::Everywhere, "World.tileAt(position: vector): number?",
      "The tile number at a world position (from the tilemap drawn on top there), or nil where there is no "
      "tile.", false, true},
     &Bindings::worldTileAt},
    {{"World", "tileHasTag", K::Function, A::Everywhere, "World.tileHasTag(position: vector, tag: string): boolean",
      "True if a tile at the world position has the tag in its tileset (e.g. \"water\"; see docs/tilesets.md).",
      false, true},
     &Bindings::worldTileHasTag},
    {{"World", "setTile", K::Function, A::AuthorityOnly, "World.setTile(position: vector, tile: number, tilemap: Entity?): boolean",
      "Changes the tile at a world position (-1 empties it) in `tilemap`, or in the tilemap drawn on top there. "
      "Solid tiles block from the next movement on. Returns false when no tilemap covers the position."},
     &Bindings::worldSetTile},
    {{"World", "spawn", K::Function, A::AuthorityOnly,
      "World.spawn(prefab: string, position: vector?, parent: Entity?): Entity",
      "Creates a copy of an object in Shared or Server Vault, or else of a prefab (by its name in the Explorer or "
      "the project), in the level and returns its root. It is placed at `position` (world; default: the parent's "
      "position, or [0, 0]), under `parent` if given. The entities exist at once; their scripts start at the next "
      "tick. At most 1000 entities can be spawned per tick."},
     &Bindings::worldSpawn},

    // Input: named actions from the project's input settings.
    {{"Input", "isDown", K::Function, A::Everywhere, "Input.isDown(action: string, player: Entity?): boolean",
      "True while the action is held this tick: by `player` (a character) if given, otherwise by any player. "
      "Unknown action names are errors.", false, true},
     &Bindings::inputIsDown},
    {{"Input", "wasPressed", K::Function, A::Everywhere, "Input.wasPressed(action: string, player: Entity?): boolean",
      "True on the tick the action went down (for `player`, or for any player).", false, true},
     &Bindings::inputWasPressed},
    {{"Input", "moveVector", K::Function, A::Everywhere, "Input.moveVector(player: Entity?): Vec2",
      "Where the player is pushing, as a vector at most 1 long (right and down positive): a touch joystick's "
      "or gamepad stick's direction and how far it is pushed, or else the move_ actions (a diagonal is 1 "
      "long). For `player` (a character) if given, otherwise any player. Built-in controllers already walk "
      "slower when it is pushed only part of the way (docs/input-devices.md#analog-movement).", false, true},
     &Bindings::inputMoveVector},
    {{"Input", "vibrate", K::Function, A::Everywhere, "Input.vibrate(strength: number, seconds: number?, player: Entity?)",
      "Makes the phone (or the gamepad) vibrate: `strength` from 0 to 1, for `seconds` (default 0.1, at most 2). "
      "On the server, `player`'s device, or everyone's without it; in client scripts and playing alone, this "
      "device. Players who turned vibration off feel nothing; computers without a vibrating device ignore it "
      "(docs/input-devices.md#vibration).", false, false},
     &Bindings::inputVibrate},

    // Camera: the views of the game (docs/cameras.md).
    {{"Camera", "main", K::Function, A::Everywhere, "Camera.main(): Entity?",
      "The main camera: the first enabled Camera in the world (sounds are heard from it). Change its settings "
      "with entity:set, e.g. `Camera.main():set(\"Camera\", \"zoom\", 2)`.", false, true},
     &Bindings::cameraMain},
    {{"Camera", "getAll", K::Function, A::Everywhere, "Camera.getAll(): {Entity}",
      "Every camera in the world, enabled or not, in the scene's order: turn one on and the others off to switch "
      "views.", false, true},
     &Bindings::cameraGetAll},
    {{"Camera", "shake", K::Function, A::Everywhere, "Camera.shake(strength: number, seconds: number?, camera: Entity?)",
      "Shakes the view `strength` world units (0 to 1000) for `seconds` (default 0.4, at most 10), fading out; "
      "every enabled camera, or only `camera`. A weaker shake than the one going on is not noticed. On the server "
      "every player sees it; in client scripts only this device. Players can make shakes weaker or turn them off "
      "in the menu (docs/cameras.md#shake).", false, false},
     &Bindings::cameraShake},

    // Players: the characters of the people playing.
    {{"Players", "getAll", K::Function, A::Everywhere, "Players.getAll(): {Entity}",
      "Every player character (entities with a Player component), in the order they joined.", false, true},
     &Bindings::playersGetAll},
    {{"Players", "count", K::Function, A::Everywhere, "Players.count(): number",
      "How many player characters there are.", false, true},
     &Bindings::playersCount},
    {{"Players", "localPlayer", K::Function, A::ClientOnly, "Players.localPlayer(): Entity?",
      "The character of the player whose computer runs this client script (nil until it has spawned).", false,
      true},
     &Bindings::playersLocalPlayer},

    // Layers: drawing layers and parallax (docs/layers.md).
    {{"Layers", "get", K::Function, A::Everywhere, "Layers.get(layer: string | number): Entity?",
      "The layer with this name or number (its Layer item in the Layers service; the first one), or nil. Change "
      "how it looks with entity:set, e.g. `Layers.get(\"Clouds\"):set(\"Layer\", \"scroll\", Vec2(-20, 0))`, "
      "or tween \"Layer.tint\" to fade it. Client scripts may change layers too, for this device only.",
      false, true},
     &Bindings::layersGet},
    {{"Layers", "getAll", K::Function, A::Everywhere, "Layers.getAll(): {Entity}",
      "Every layer (the Layer items in the Layers service), in the order of the tree.", false, true},
     &Bindings::layersGetAll},

    // Screen effects (docs/screen-effects.md).
    {{"ScreenEffects", "get", K::Function, A::Everywhere, "ScreenEffects.get(name: string): Entity?",
      "The screen effect with this name in the Screen Effects service (the first one), or nil. Turn it on or off "
      "or change it with entity:set, e.g. `ScreenEffects.get(\"Blur\"):set(\"Blur\", \"enabled\", true)`, or tween "
      "\"ColorGrade.saturation\". Client scripts may change effects too, for this device only.",
      false, true},
     &Bindings::screenEffectsGet},
    {{"ScreenEffects", "getAll", K::Function, A::Everywhere, "ScreenEffects.getAll(): {Entity}",
      "Every screen effect in the Screen Effects service, in the order they are worked out.", false, true},
     &Bindings::screenEffectsGetAll},

    // Teams (docs/teams.md).
    {{"Teams", "getAll", K::Function, A::Everywhere, "Teams.getAll(): {string}",
      "The names of the teams in Teams, in order.", false, true},
     &Bindings::teamsGetAll},
    {{"Teams", "color", K::Function, A::Everywhere, "Teams.color(team: string): string",
      "A team's colour, as \"#rrggbbaa\".", false, true},
     &Bindings::teamsColor},
    {{"Teams", "players", K::Function, A::Everywhere, "Teams.players(team: string): {Entity}",
      "The characters of the players on a team.", false, true},
     &Bindings::teamsPlayers},

    // Data: saved player data.
    {{"Data", "get", K::Function, A::AuthorityOnly, "Data.get(player: Entity, key: string): any?",
      "The value saved for `player` (a character) under `key`, or nil. On the platform saved data is kept per "
      "game and account; played locally it lasts until the program closes.", false, true},
     &Bindings::dataGet},
    {{"Data", "set", K::Function, A::AuthorityOnly, "Data.set(player: Entity, key: string, value: any?)",
      "Saves a number, boolean, string or vector for `player` under `key`; nil removes it. Keys are 1-50 "
      "letters, digits, '_', '-' or '.'; a player has at most 200 values (64 KiB) per game."},
     &Bindings::dataSet},
    {{"Data", "increment", K::Function, A::AuthorityOnly,
      "Data.increment(player: Entity, key: string, amount: number?): number",
      "Adds `amount` (default 1) to a saved number (missing counts as 0) and returns the new value."},
     &Bindings::dataIncrement},

    // Groups: the groups a player is in (ADR 0078).
    {{"Groups", "of", K::Function, A::AuthorityOnly,
      "Groups.of(player: Entity): { {id: number, name: string, role: string, rank: number} }",
      "The groups `player` (a character) is in, as tables with the group's number, its name, the name of the "
      "player's role and its rank (1 to 255; 255 is the owner). On the platform these are the player's real "
      "groups (only their main group and the game's own group when they keep their groups to themselves); "
      "elsewhere they are the project's test groups (Project Settings > Groups When Testing).", false, true},
     &Bindings::groupsOfPlayer},
    {{"Groups", "rankIn", K::Function, A::AuthorityOnly, "Groups.rankIn(player: Entity, group: number): number",
      "The rank of `player`'s role in the group with this number (1 to 255; 255 is the owner), or 0 when they "
      "are not in it. The number is on the group's page (its address ends in #group=NUMBER).", false, true},
     &Bindings::groupsRankIn},
    {{"Groups", "roleIn", K::Function, A::AuthorityOnly, "Groups.roleIn(player: Entity, group: number): string?",
      "The name of `player`'s role in the group, or nil when they are not in it.", false, true},
     &Bindings::groupsRoleIn},
    {{"Groups", "isIn", K::Function, A::AuthorityOnly, "Groups.isIn(player: Entity, group: number): boolean",
      "Whether `player` is in the group with this number.", false, true},
     &Bindings::groupsIsIn},

    // Leaderboard: best scores shared between players.
    {{"Leaderboard", "submit", K::Function, A::AuthorityOnly,
      "Leaderboard.submit(player: Entity, board: string, score: number): boolean",
      "Records a score for `player` (a character) on a leaderboard declared in project.json; each player keeps "
      "their best. Returns true when the score is their new best. On the platform the scores of every player "
      "of the game are kept; played locally they last until the program closes."},
     &Bindings::leaderboardSubmit},
    {{"Leaderboard", "best", K::Function, A::AuthorityOnly, "Leaderboard.best(player: Entity, board: string): number?",
      "The player's best score on the board, or nil.", false, true},
     &Bindings::leaderboardBest},
    {{"Leaderboard", "rank", K::Function, A::AuthorityOnly, "Leaderboard.rank(player: Entity, board: string): number?",
      "The player's place on the board (1 is best; equal scores share a place), or nil without a score.", false, true},
     &Bindings::leaderboardRank},
    {{"Leaderboard", "top", K::Function, A::AuthorityOnly,
      "Leaderboard.top(board: string, count: number?): { {rank: number, name: string, score: number} }",
      "The best `count` (default 10, at most 100) scores, best first, as tables with rank, name and score. "
      "On the platform the list is refreshed from it every few seconds.", false, true},
     &Bindings::leaderboardTop},

    // Store: things the game sells for Pixels (docs/store.md).
    {{"Store", "prompt", K::Function, A::AuthorityOnly, "Store.prompt(player: Entity, product: string): boolean",
      "Asks the player whether to buy a product declared in project.json (`products`); the engine shows the "
      "question with the price, not the game. If they buy it, Purchased(player, product) runs. Returns false "
      "when nothing is asked: they own that pass already, or are being asked about something else."},
     &Bindings::storePrompt},
    {{"Store", "owns", K::Function, A::AuthorityOnly, "Store.owns(player: Entity, product: string): boolean",
      "Whether the player has a pass (bought before, here or on the website). Always false for consumables.",
      false, true},
     &Bindings::storeOwns},
    {{"Store", "price", K::Function, A::AuthorityOnly, "Store.price(product: string): number",
      "The product's price in Pixels, as declared in project.json.", false, true},
     &Bindings::storePrice},

    // Sound: sounds and music (docs/audio.md).
    {{"Sound", "play", K::Function, A::AuthorityOnly, "Sound.play(name: string, volume: number?, pitch: number?)",
      "Plays a sound (by its name in the project) for everyone, the same everywhere. volume 1 is as it is (0 to "
      "4); pitch 2 is an octave up and twice as fast (0.25 to 4). At most 32 sounds start per tick."},
     &Bindings::soundPlay},
    {{"Sound", "playAt", K::Function, A::AuthorityOnly,
      "Sound.playAt(name: string, position: vector, volume: number?, pitch: number?)",
      "Plays a sound from a point in the world: full volume while it is on screen, fading out beyond, and "
      "panned to its side."},
     &Bindings::soundPlayAt},
    {{"Sound", "playFor", K::Function, A::AuthorityOnly,
      "Sound.playFor(player: Entity, name: string, volume: number?, pitch: number?)",
      "Plays a sound only `player` (a character) hears, the same everywhere: a reward, a warning."},
     &Bindings::soundPlayFor},
    {{"Sound", "playMusic", K::Function, A::AuthorityOnly,
      "Sound.playMusic(name: string, volume: number?, fadeSeconds: number?)",
      "Plays music for everyone, looping, fading over from the music before (default 1 second). The same music "
      "again only changes its volume."},
     &Bindings::soundPlayMusic},
    {{"Sound", "playMusicFor", K::Function, A::AuthorityOnly,
      "Sound.playMusicFor(player: Entity, name: string?, volume: number?, fadeSeconds: number?)",
      "Plays music only `player` hears instead of everyone's (an area of the level, a boss). nil puts them back "
      "on everyone's music."},
     &Bindings::soundPlayMusicFor},
    {{"Sound", "stopMusic", K::Function, A::AuthorityOnly, "Sound.stopMusic(fadeSeconds: number?)",
      "Fades everyone's music out (default 1 second)."},
     &Bindings::soundStopMusic},
    {{"Sound", "music", K::Function, A::AuthorityOnly, "Sound.music(): string",
      "The name of everyone's music now (empty: none).", false, true},
     &Bindings::soundMusic},

    // Events: messages between scripts.
    {{"Events", "emit", K::Function, A::Everywhere, "Events.emit(name: string, value: any?)",
      "Queues an event. Listeners run after the current phase, in registration order. value must be nil, "
      "number, boolean, string, vector or Entity."},
     &Bindings::eventsEmit},
    {{"Events", "on", K::Function, A::Everywhere, "Events.on(name: string, handler: (value: any?) -> ()): number",
      "Registers a listener and returns its id. Listeners registered by a behaviour are removed when its "
      "entity is destroyed or its script fails."},
     &Bindings::eventsOn},
    {{"Events", "off", K::Function, A::Everywhere, "Events.off(id: number): boolean",
      "Removes a listener (of Events.on, Events.onServer or Events.onPlayer). Returns false if it did not exist."},
     &Bindings::eventsOff},
    {{"Chat", "send", K::Function, A::AuthorityOnly, "Chat.send(text: string)",
      "Says something in the chat from the game, to everyone (the word list applies)."},
     &Bindings::chatSend},
    {{"Chat", "sendTo", K::Function, A::AuthorityOnly, "Chat.sendTo(player: Entity, text: string)",
      "Says something in the chat from the game, to one player only."},
     &Bindings::chatSendTo},
    {{"Chat", "onMessage", K::Function, A::AuthorityOnly,
      "Chat.onMessage(handler: (player: Entity, text: string) -> ()): number",
      "Calls `handler` with the speaker's character and the text (as others see it, words hidden) of each chat "
      "message players send; for chat commands. Returns an id for Events.off."},
     &Bindings::chatOnMessage},
    // Rich text (docs/text.md#rich-text).
    {{"RichText", "escape", K::Function, A::Everywhere, "RichText.escape(text: string): string",
      "The text written so that a Text with richText shows it as it is: each `[` doubled. Use it for words "
      "players typed (a name, a chat line) inside a rich text: "
      "`entity.text = \"[b]\" .. RichText.escape(name) .. \"[/b] joined\"`.", false, true},
     &Bindings::richTextEscape},
    {{"RichText", "plain", K::Function, A::Everywhere, "RichText.plain(text: string): string",
      "The words of a rich text without its tags (pictures left out): `RichText.plain(\"[b]Hi[/b] [icon=coin]\")` "
      "is `\"Hi \"`. For counting letters, logs and chat.", false, true},
     &Bindings::richTextPlain},
    {{"Events", "toServer", K::Function, A::ClientOnly, "Events.toServer(name: string, value: any?)",
      "Sends a message to the server's scripts (Events.onPlayer gets it with this player's character). It "
      "arrives on the server's next tick."},
     &Bindings::eventsToServer},
    {{"Events", "onServer", K::Function, A::ClientOnly,
      "Events.onServer(name: string, handler: (value: any?) -> ()): number",
      "Calls `handler` with each message of that name the server sends this player (Events.toPlayer, "
      "Events.toAllPlayers). Returns an id for Events.off."},
     &Bindings::eventsOnServer},
    {{"Events", "toPlayer", K::Function, A::AuthorityOnly, "Events.toPlayer(player: Entity, name: string, value: any?)",
      "Sends a message to one player's client scripts (Events.onServer)."},
     &Bindings::eventsToPlayer},
    {{"Events", "toAllPlayers", K::Function, A::AuthorityOnly, "Events.toAllPlayers(name: string, value: any?)",
      "Sends a message to every player's client scripts (Events.onServer)."},
     &Bindings::eventsToAllPlayers},
    {{"Events", "onPlayer", K::Function, A::AuthorityOnly,
      "Events.onPlayer(name: string, handler: (player: Entity, value: any?) -> ()): number",
      "Calls `handler` with the sender's character and the value of each message of that name a player's client "
      "scripts send (Events.toServer). Check what players send: a changed client can send anything. Returns an "
      "id for Events.off."},
     &Bindings::eventsOnPlayer},

    // Entity: handles to scene entities.
    {{"Entity", "id", K::Property, A::Everywhere, "entity.id: string", "Stable unique id (from the scene file).",
      false, true}, nullptr, &Bindings::getId},
    {{"Entity", "name", K::Property, A::Everywhere, "entity.name: string", "Display name.", false, true},
     nullptr, &Bindings::getName},
    {{"Entity", "position", K::Property, A::Everywhere, "entity.position: vector",
      "World position (Transform). Y points down. Assigning teleports the entity; its children move with it.",
      true, true},
     nullptr, &Bindings::getPosition, &Bindings::setPosition},
    {{"Entity", "localPosition", K::Property, A::Everywhere, "entity.localPosition: vector",
      "Position relative to the parent (the Transform's own value). Same as position for entities without a "
      "parent.", true, true},
     nullptr, &Bindings::getLocalPosition, &Bindings::setLocalPosition},
    {{"Entity", "rotation", K::Property, A::Everywhere, "entity.rotation: number",
      "World rotation in degrees, clockwise (Transform).", true, true},
     nullptr, &Bindings::getRotation, &Bindings::setRotation},
    {{"Entity", "localRotation", K::Property, A::Everywhere, "entity.localRotation: number",
      "Rotation relative to the parent, in degrees.", true, true},
     nullptr, &Bindings::getLocalRotation, &Bindings::setLocalRotation},
    {{"Entity", "scale", K::Property, A::Everywhere, "entity.scale: vector",
      "Scale relative to the parent (Transform). Negative values mirror.", true, true},
     nullptr, &Bindings::getScale, &Bindings::setScale},
    {{"Entity", "parent", K::Property, A::Everywhere, "entity.parent: Entity?",
      "The parent entity, or nil for top-level entities. Change it with setParent.", false, true},
     nullptr, &Bindings::getParent},
    {{"Entity", "velocity", K::Property, A::Everywhere, "entity.velocity: vector",
      "Velocity in units per second (KinematicBody or PhysicsBody). Players' devices are not told how fast "
      "physics bodies move: there it is 0 for them.", true, true},
     nullptr, &Bindings::getVelocity, &Bindings::setVelocity},
    {{"Entity", "onGround", K::Property, A::Everywhere, "entity.onGround: boolean",
      "True if the body is standing or lying on something (KinematicBody or PhysicsBody).", false, true},
     nullptr, &Bindings::getOnGround},
    {{"Entity", "spin", K::Property, A::Everywhere, "entity.spin: number",
      "How fast a PhysicsBody turns, in degrees per second, clockwise.", true, true},
     nullptr, &Bindings::getSpin, &Bindings::setSpin},
    {{"Entity", "visible", K::Property, A::Everywhere, "entity.visible: boolean",
      "Whether the entity is drawn (its Sprite, Text, Panel, Bar or Button).",
      true, true}, nullptr, &Bindings::getVisible, &Bindings::setVisible},
    {{"Entity", "flipX", K::Property, A::Everywhere, "entity.flipX: boolean", "Mirrors the Sprite horizontally.",
      true, true}, nullptr, &Bindings::getFlipX, &Bindings::setFlipX},
    {{"Entity", "text", K::Property, A::Everywhere, "entity.text: string",
      "What the entity's Text says. Assign to change it (at most 2000 bytes), e.g. "
      "`self.entity.text = \"Coins: \" .. coins`.", true, true},
     nullptr, &Bindings::getText, &Bindings::setText},
    {{"Entity", "skipTyping", K::Method, A::OwnOnClient, "entity:skipTyping()",
      "Shows the whole of a Text that is typing out (docs/text.md#typing-out): when the player taps to hurry a "
      "talking character. It stays whole until its text changes or `restartTyping` is called."},
     &Bindings::entitySkipTyping},
    {{"Entity", "restartTyping", K::Method, A::OwnOnClient, "entity:restartTyping()",
      "Types the entity's Text out again from its first letter (changing the text does this by itself)."},
     &Bindings::entityRestartTyping},
    {{"Entity", "isTyping", K::Method, A::Everywhere, "entity:isTyping(): boolean",
      "Whether the entity's Text is still typing out: letters still to come, or a [pause] after the last one. "
      "False for a Text with a typingSpeed of 0. E.g. tap once to `skipTyping`, again for the next line.",
      false, true},
     &Bindings::entityIsTyping},
    {{"Entity", "textColor", K::Property, A::Everywhere, "entity.textColor: string",
      "The colour of the Text as \"#rrggbbaa\"; assign \"#rrggbb\" or \"#rrggbbaa\".", true, true},
     nullptr, &Bindings::getTextColor, &Bindings::setTextColor},
    {{"Entity", "soundPlaying", K::Property, A::Everywhere, "entity.soundPlaying: boolean",
      "Whether the entity's AudioSource plays. Assign to start or stop it.", true, true},
     nullptr, &Bindings::getSoundPlaying, &Bindings::setSoundPlaying},
    {{"Entity", "animation", K::Property, A::Everywhere, "entity.animation: string",
      "Asset name of the animation clip the Animator is playing (empty if none).", false, true},
     nullptr, &Bindings::getAnimation},
    {{"Entity", "spawnPoint", K::Property, A::Everywhere, "entity.spawnPoint: vector",
      "Where a Player respawns (its starting position unless changed). Set it in a checkpoint to make the player "
      "come back there.", true, true},
     nullptr, &Bindings::getSpawnPoint, &Bindings::setSpawnPoint},
    {{"Entity", "playerName", K::Property, A::Everywhere, "entity.playerName: string",
      "The name of the player controlling this character (playing alone: the character's name).", false, true},
     nullptr, &Bindings::getPlayerName, nullptr},
    {{"Entity", "team", K::Property, A::Everywhere, "entity.team: string",
      "The team this character's player is on (a team's name; \"\" for none). Server scripts can change it; "
      "the character respawns at its new team's start when it next respawns.",
      true, true},
     nullptr, &Bindings::getTeam, &Bindings::setTeam},
    {{"Entity", "playerId", K::Property, A::Everywhere, "entity.playerId: number",
      "The id of the player controlling this character in multiplayer (1, 2, ...; 0 when playing alone).",
      false, true},
     nullptr, &Bindings::getPlayerId, nullptr},
    {{"Entity", "isValid", K::Method, A::Everywhere, "entity:isValid(): boolean",
      "False once the entity has been destroyed. Other members raise an error on destroyed entities.", false,
      true}, &Bindings::entityIsValid},
    {{"Entity", "destroy", K::Method, A::OwnOnClient, "entity:destroy()",
      "Removes the entity and its children at the end of the current phase (after the running handlers)."},
     &Bindings::entityDestroy},
    {{"Entity", "respawn", K::Method, A::AuthorityOnly, "entity:respawn()",
      "Sends a Player back to its spawn point and stops it, as when it falls off the level (counts as a "
      "respawn). Use it for hazards and enemies. Errors for entities without a Player component."},
     &Bindings::entityRespawn},
    {{"Entity", "hasTag", K::Method, A::Everywhere, "entity:hasTag(tag: string): boolean",
      "True if the entity's Tags component contains the tag.", false, true},
     &Bindings::entityHasTag},
    {{"Entity", "hasComponent", K::Method, A::Everywhere, "entity:hasComponent(name: string): boolean",
      "True if the entity has the named component, e.g. \"Player\" (see docs/components.md).", false, true},
     &Bindings::entityHasComponent},
    {{"Entity", "emit", K::Method, A::OwnOnClient, "entity:emit(count: number?)",
      "A burst of `count` particles (default 10, at most 500) from the entity's ParticleEmitter, even when it is "
      "not emitting: an explosion, a puff of dust, coins sparkling."},
     &Bindings::entityEmit},
    {{"Entity", "setShaderParam", K::Method, A::OwnOnClient, "entity:setShaderParam(name: string, value: any)",
      "Changes one of the sprite's shader settings (a `param` of its shader, docs/shaders.md#params): a number, "
      "a vector, or text like \"#ff8800\" (a colour) or \"1, 0.5, 0\". E.g. "
      "`entity:setShaderParam(\"flash\", 1)` when the player is hit."},
     &Bindings::entitySetShaderParam},
    {{"Entity", "getShaderParam", K::Method, A::Everywhere, "entity:getShaderParam(name: string): any",
      "The sprite's shader setting with this name: a number, or the setting's text (\"#ff8800\", \"1, 0.5\"); "
      "nil when the sprite does not set it (its shader's starting value is used).", false, true},
     &Bindings::entityGetShaderParam},
    {{"Entity", "applyImpulse", K::Method, A::AuthorityOnly, "entity:applyImpulse(impulse: vector, at: vector?)",
      "Pushes a PhysicsBody (its velocity changes by impulse / mass) or a character's KinematicBody (by impulse: "
      "knock-back, launch pads). Y points down: Vec2(0, -300) throws it up. With `at`, a point in the world, the "
      "push lands there: beside its middle, it also makes the body spin."},
     &Bindings::entityApplyImpulse},
    {{"Entity", "get", K::Method, A::Everywhere, "entity:get(component: string, field: string): any",
      "Reads any field of a component by name, as in docs/components.md: numbers, booleans, text, vectors, "
      "colours (\"#rrggbbaa\"), assets (by name), entities and lists of text. "
      "E.g. `entity:get(\"Light\", \"radius\")`.", false, true},
     &Bindings::entityGet},
    {{"Entity", "set", K::Method, A::OwnOnClient, "entity:set(component: string, field: string, value: any)",
      "Changes any field of a component by name, checked like a scene file (ranges, choices, lengths). Assets "
      "are given by name. E.g. `entity:set(\"Sprite\", \"tint\", \"#ff0000\")`."},
     &Bindings::entitySet},
    {{"Entity", "addComponent", K::Method, A::AuthorityOnly, "entity:addComponent(component: string): boolean",
      "Adds a component with its default values (and any it needs). False if the entity has it already. Not "
      "Scripts, Player or PrefabInstance."},
     &Bindings::entityAddComponent},
    {{"Entity", "removeComponent", K::Method, A::AuthorityOnly, "entity:removeComponent(component: string): boolean",
      "Removes a component. False if the entity does not have it; an error if another component needs it. Not "
      "Transform, Scripts, Player or PrefabInstance."},
     &Bindings::entityRemoveComponent},
    {{"Entity", "playAnimation", K::Method, A::AuthorityOnly, "entity:playAnimation(name: string?)",
      "Plays the animation clip with this asset name from its start (needs an Animator). A looping clip plays "
      "until another is chosen; a clip that does not loop plays once, then the Animator chooses again (idle, "
      "run, ...). nil goes back to the automatic choice at once."},
     &Bindings::entityPlayAnimation},
    {{"Entity", "playSound", K::Method, A::AuthorityOnly, "entity:playSound(name: string, volume: number?, pitch: number?)",
      "Plays a sound from the entity, following it while it plays (louder on screen, panned to its side)."},
     &Bindings::entityPlaySound},
    {{"Entity", "getChildren", K::Method, A::Everywhere, "entity:getChildren(): {Entity}",
      "The entity's direct children, in hierarchy order.", false, true},
     &Bindings::entityGetChildren},
    {{"Entity", "setParent", K::Method, A::OwnOnClient, "entity:setParent(parent: Entity?)",
      "Moves the entity (with its children) under another entity, or to the top level with nil. It stays where "
      "it is in the world. Errors if the parent is the entity itself or one of its descendants."},
     &Bindings::entitySetParent},
};
// clang-format on

} // namespace

const Binding* Bindings::findEntityMember(std::string_view name) {
    static const std::unordered_map<std::string_view, const Binding*> members = [] {
        std::unordered_map<std::string_view, const Binding*> m;
        for (const Binding& b : kBindings) {
            if (b.info.group == "Entity") m.emplace(b.info.name, &b);
        }
        return m;
    }();
    const auto it = members.find(name);
    return it == members.end() ? nullptr : it->second;
}

std::vector<std::string> Bindings::entityMemberNames() {
    std::vector<std::string> names;
    for (const Binding& b : kBindings) {
        if (b.info.group == "Entity") names.emplace_back(b.info.name);
    }
    return names;
}

void Bindings::registerApi(lua_State* L, ScriptSystem& s) {
    const bool authority = s.realm() == Realm::Authority;
    const auto available = [authority](const Binding& b) {
        switch (b.info.availability) {
            case ApiAvailability::Everywhere:
            case ApiAvailability::OwnOnClient: return true;
            case ApiAvailability::AuthorityOnly: return authority;
            case ApiAvailability::ClientOnly: return !authority;
        }
        return false;
    };

    // Globals and library tables.
    for (const char* group :
         {"Game", "World", "Input", "Camera", "Layers", "ScreenEffects", "Players", "Teams", "Data", "Groups",
          "Leaderboard", "Store", "Sound", "Events", "Chat", "RichText", "Tween", "Physics"}) {
        lua_createtable(L, 0, 8);
        for (const Binding& b : kBindings) {
            if (b.info.group != group || b.function == nullptr || !available(b)) continue;
            const std::string name(b.info.name);
            const std::string debugName = std::string(group) + "." + name;
            lua_pushcfunction(L, b.function, debugName.c_str());
            lua_setfield(L, -2, name.c_str());
        }
        lua_setglobal(L, group);
    }
    for (const Binding& b : kBindings) {
        if (b.info.kind != ApiKind::Global || !available(b)) continue;
        const std::string name(b.info.name);
        lua_pushcfunction(L, b.function, name.c_str());
        lua_setglobal(L, name.c_str());
    }

    // Entity methods table (read-only, referenced by __index).
    lua_createtable(L, 0, 8);
    for (const Binding& b : kBindings) {
        if (b.info.group != "Entity" || b.info.kind != ApiKind::Method || !available(b)) continue;
        const std::string name(b.info.name);
        lua_pushcfunction(L, b.function, name.c_str());
        lua_setfield(L, -2, name.c_str());
    }
    lua_setreadonly(L, -1, true);
    s.m_entityMethodsRef = lua_ref(L, -1);
    lua_pop(L, 1);

    // Entity metatable: dispatches properties and methods, locked against scripts.
    lua_createtable(L, 0, 6);
    lua_pushcfunction(L, &Bindings::entityIndex, "Entity.__index");
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, &Bindings::entityNewIndex, "Entity.__newindex");
    lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, &Bindings::entityEq, "Entity.__eq");
    lua_setfield(L, -2, "__eq");
    lua_pushcfunction(L, &Bindings::entityToString, "Entity.__tostring");
    lua_setfield(L, -2, "__tostring");
    lua_pushstring(L, "Entity");
    lua_setfield(L, -2, "__type");
    lua_pushstring(L, "Entity"); // getmetatable() returns this string; setmetatable() is refused
    lua_setfield(L, -2, "__metatable");
    lua_setreadonly(L, -1, true);
    lua_setuserdatametatable(L, kEntityTag);
}

void ScriptSystem::pushEntity(lua_State* L, scene::Entity entity, bool service) {
    // Services (World, Shared, Server Scripts, ...) are not entities to scripts
    // (but the Atmosphere through World.atmosphere): so `entity.parent` is nil at
    // the top of a service, and none can be moved or destroyed.
    if (!service && m_scene.tryGet<scene::Service>(entity) != nullptr) {
        lua_pushnil(L);
        return;
    }
    // Each side sees only its part of the game tree (docs/client-scripts.md):
    // server scripts never get a player's own items, client scripts never get
    // what only the server has.
    if (!service && m_scene.isAlive(entity) && !canSee(entity)) {
        lua_pushnil(L);
        return;
    }
    auto it = m_entityHandles.find(entity.index);
    if (it != m_entityHandles.end()) {
        if (it->second.generation == entity.generation) {
            lua_getref(L, it->second.ref);
            return;
        }
        lua_unref(L, it->second.ref);
        m_entityHandles.erase(it);
    }
    auto* ref = static_cast<EntityRef*>(lua_newuserdatataggedwithmetatable(L, sizeof(EntityRef), kEntityTag));
    ref->index = entity.index;
    ref->generation = entity.generation;
    const int handle = lua_ref(L, -1);
    m_entityHandles[entity.index] = EntityHandle{entity.generation, handle};
}

void ScriptSystem::pushEventValue(lua_State* L, const EventValue& value) {
    std::visit(
        [this, L](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::monostate>) {
                lua_pushnil(L);
            } else if constexpr (std::is_same_v<T, double>) {
                lua_pushnumber(L, v);
            } else if constexpr (std::is_same_v<T, bool>) {
                lua_pushboolean(L, v);
            } else if constexpr (std::is_same_v<T, std::string>) {
                lua_pushlstring(L, v.data(), v.size());
            } else if constexpr (std::is_same_v<T, Vec2>) {
                lua_pushvector(L, v.x, v.y, 0.0f);
            } else {
                if (m_scene.isAlive(v)) {
                    pushEntity(L, v);
                } else {
                    lua_pushnil(L); // the entity was destroyed before delivery
                }
            }
        },
        value);
}

void registerScriptApi(lua_State* L, ScriptSystem& system) { Bindings::registerApi(L, system); }

// --- Reference -------------------------------------------------------------------------

const char* apiKindName(ApiKind kind) noexcept {
    switch (kind) {
        case ApiKind::Function: return "function";
        case ApiKind::Method: return "method";
        case ApiKind::Property: return "property";
        case ApiKind::Event: return "event";
        case ApiKind::Global: return "global";
    }
    return "?";
}

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ')) s.remove_suffix(1);
    return s;
}

ApiParam parseTyped(std::string_view text, bool named) {
    ApiParam p;
    text = trim(text);
    if (named) {
        const std::size_t colon = text.find(':');
        p.name = std::string(trim(text.substr(0, colon)));
        text = colon == std::string_view::npos ? std::string_view() : trim(text.substr(colon + 1));
    }
    if (!text.empty() && text.back() == '?') {
        p.optional = true;
        text.remove_suffix(1);
    }
    p.type = std::string(trim(text));
    return p;
}

} // namespace

ApiSignature parseApiSignature(const ApiMember& member) {
    ApiSignature sig;
    std::string_view text = member.signature;
    if (member.kind == ApiKind::Property) {
        const std::size_t colon = text.rfind(": ");
        if (colon != std::string_view::npos) sig.result = parseTyped(text.substr(colon + 2), false);
        return sig;
    }
    const std::size_t open = text.find('(');
    if (open == std::string_view::npos) return sig;
    // The matching ')' (parameters may contain function types with parentheses).
    int depth = 0;
    std::size_t close = std::string_view::npos;
    for (std::size_t i = open; i < text.size(); ++i) {
        if (text[i] == '(' || text[i] == '{') ++depth;
        if (text[i] == ')' || text[i] == '}') {
            --depth;
            if (depth == 0) {
                close = i;
                break;
            }
        }
    }
    if (close == std::string_view::npos) return sig;
    const std::string_view params = text.substr(open + 1, close - open - 1);
    depth = 0;
    std::size_t start = 0;
    const auto addParam = [&](std::string_view p) {
        p = trim(p);
        if (p.empty()) return;
        if (p.starts_with("...")) {
            sig.variadic = true;
            return;
        }
        ApiParam param = parseTyped(p, true);
        if (param.type.find("->") != std::string::npos) sig.takesFunction = true;
        sig.params.push_back(std::move(param));
    };
    for (std::size_t i = 0; i < params.size(); ++i) {
        const char c = params[i];
        if (c == '(' || c == '{') ++depth;
        if (c == ')' || c == '}') --depth;
        if (c == ',' && depth == 0) {
            addParam(params.substr(start, i - start));
            start = i + 1;
        }
    }
    addParam(params.substr(start));
    const std::string_view rest = trim(text.substr(close + 1));
    if (rest.starts_with(":")) sig.result = parseTyped(rest.substr(1), false);
    return sig;
}

std::span<const ApiMember> apiReference() {
    static const std::vector<ApiMember> members = [] {
        std::vector<ApiMember> out;
        for (const Binding& b : kBindings) out.push_back(b.info);
        return out;
    }();
    return members;
}

namespace {
const char* availabilityText(ApiAvailability availability) {
    switch (availability) {
        case ApiAvailability::Everywhere: return "all";
        case ApiAvailability::AuthorityOnly: return "authority";
        case ApiAvailability::ClientOnly: return "client";
        case ApiAvailability::OwnOnClient: return "all (client: own items)";
    }
    return "?";
}
} // namespace

std::string generateApiReferenceMarkdown() {
    std::string md;
    md += "# Scripting API reference (version 1)\n\n";
    md += "<!-- Generated from engine/scripting/src/Api.cpp by `px-headless --print-api-reference`.\n"
          "     Do not edit by hand: the test \"API reference document is up to date\" fails if this\n"
          "     file differs from the generated text. -->\n\n";
    md += "Guide and examples: [scripting.md](scripting.md). *Available in*: **all** means authority and "
          "client scripts; **authority** means only where game state is decided (single-player session, "
          "server: the scripts of the World and Server Scripts); **client** means only client scripts (Loads "
          "First, Player Setup, Player Screen: [client-scripts.md](client-scripts.md)); **all (client: own "
          "items)** means client scripts may use it only on their own items. *Pure* members have no side "
          "effects (data nodes in visual scripting).\n";
    const char* groups[] = {"Lifecycle",     "Globals", "Game",  "World",    "Input",   "Camera",      "Layers",
                            "ScreenEffects", "Players", "Teams", "Data",     "Groups",  "Leaderboard", "Store",
                            "Sound",         "Events",  "Chat",  "RichText", "Physics", "Tween",       "Entity"};
    const char* intro[] = {
        "Functions a behaviour table may define. The engine calls them; see the lifecycle rules in scripting.md.",
        "Global functions.",
        "Game state. Changes are authoritative and, in multiplayer, will be replicated to clients.",
        "Finding entities in the running scene.",
        "Input actions defined in the project's `input.actions`.",
        "The views of the game: the main camera, all of them, shakes (docs/cameras.md). A camera's settings (zoom, "
        "rotation, area, follow settings) are its Camera component's fields: `entity:set(\"Camera\", \"zoom\", 2)`.",
        "Drawing layers (docs/layers.md): the Layer items in the Layers service, by name or number. A layer's "
        "settings (parallax, drifting, repeating, tint, hidden) are its Layer component's fields: "
        "`Layers.get(\"Hills\"):set(\"Layer\", \"parallax\", Vec2(0.3, 0.3))`.",
        "Screen effects (docs/screen-effects.md): the glow, colour grading, blur, distortion, old screen and "
        "shader effects in the Screen Effects service, by name. An effect's settings are its component's fields: "
        "`ScreenEffects.get(\"Night\"):set(\"ColorGrade\", \"enabled\", true)`.",
        "The people playing. Each has a character: a copy of the scene's Player entity in multiplayer, the "
        "scene's Player entity when playing alone.",
        "Teams of players: the teams in the Teams service, by name (docs/teams.md). A character's team is "
        "`entity.team`.",
        "Saved player data: values kept for each player between visits (docs/platform.md#saved-player-data). "
        "Loaded before PlayerJoined, saved while they play and when they leave.",
        "The groups a player is in and their role in each (docs/scripting.md#groups): on the platform their real "
        "groups, loaded with their saved data before PlayerJoined; elsewhere the project's test groups.",
        "Leaderboards declared in project.json (`leaderboards`): each player's best score, shared between "
        "everyone who plays the game on the platform (docs/leaderboards.md).",
        "Things the game sells for Pixels, declared in project.json (`products`): passes (bought once, kept) and "
        "consumables (bought again and again). The engine asks the player; the platform charges the published "
        "price. In Studio and when playing alone, purchases are tests: nothing is charged (docs/store.md).",
        "Sound effects and music (docs/audio.md). Sounds are named by their asset name, as Studio shows it (e.g. "
        "\"Coin\"). "
        "Volume 1 (the default) plays a sound as recorded, up to 4; pitch is 0.25..4 (2 is an octave up and twice as "
        "fast). "
        "At most 32 sounds start per tick; more are an error. In multiplayer every player hears them "
        "unless they are played for one player.",
        "Custom events between scripts, and messages between the server and the players' computers "
        "(docs/client-scripts.md). Values must be serializable; a message to or from a player's computer carries "
        "one nil, number, boolean, string (up to 1000 bytes) or vector, and its name is 1 to 64 characters. A "
        "player's computer sends at most 30 a second; the server each player at most 60.",
        "Text chat (docs/chat.md): lines from the game, and the messages players send, for chat commands. "
        "Everything said goes through the word list.",
        "Texts with tags (docs/text.md#rich-text): a Text whose richText is on reads `[b]`, `[i]`, `[u]`, `[s]`, "
        "`[color=gold]` and `[icon=coin]` in its words. These help scripts write such texts.",
        "Questions about the world: what a line hits, what is in an area (docs/physics.md). PhysicsBody "
        "components fall, slide, bounce and are pushed by the engine itself.",
        "Tweens change values smoothly over time: doors that slide, coins that bob, text that fades. They advance "
        "with the simulation (deterministic) before Tick, so what they change replicates like any other change.",
        "An `Entity` is a handle to a scene entity. Properties need the named component; accessing a "
        "destroyed entity is an error except `isValid()`. Authority scripts assign writable properties of "
        "anything they see; client scripts only those of their own items (Player Screen, Player Setup, Loads "
        "First).",
    };
    for (std::size_t g = 0; g < std::size(groups); ++g) {
        md += std::format("\n## {}\n\n{}\n\n", groups[g], intro[g]);
        md += "| Member | Kind | Available in | Description |\n|---|---|---|---|\n";
        for (const Binding& b : kBindings) {
            if (b.info.group != groups[g]) continue;
            std::string kind = apiKindName(b.info.kind);
            if (b.info.kind == ApiKind::Property) kind += b.info.writable ? " (read/write)" : " (read-only)";
            if (b.info.pure) kind += ", pure";
            md += std::format("| `{}` | {} | {} | {} |\n", b.info.signature, kind,
                              availabilityText(b.info.availability),
                              b.info.description);
        }
    }
    return md;
}

} // namespace px::scripting
