#include "px/runtime/GameSession.hpp"

#include "px/physics/Pathfinding.hpp"

#include "px/avatar/Avatar.hpp"

#include "px/core/Log.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/runtime/TextTyping.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Services.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace px::runtime {

using namespace px::scene;

namespace {

bool pairLess(const Entity& a1, const Entity& b1, const Entity& a2, const Entity& b2) {
    if (a1.index != a2.index) return a1.index < a2.index;
    if (a1.generation != a2.generation) return a1.generation < a2.generation;
    if (b1.index != b2.index) return b1.index < b2.index;
    return b1.generation < b2.generation;
}

// Solid owners in the collision world are entity index + 1 (0 = tiles).
physics::SolidOwner ownerOf(Entity e) { return e.index + 1; }

// Ids of a player's character (and its children): derived from the
// template's ids and the player id, so they are the same on every run.
std::uint64_t mix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

Guid characterId(const Guid& templateId, PlayerId player) {
    return Guid(mix64(templateId.high() ^ (static_cast<std::uint64_t>(player) << 48)),
                mix64(templateId.low() + player));
}

// Root ids of spawned prefab instances: the same on every run of a session.
Guid spawnedRootId(std::uint64_t seed, std::uint64_t count) {
    return Guid(mix64(0x7370617765640000ULL ^ seed ^ (count << 1)), mix64(count * 0x9e3779b97f4a7c15ULL + seed));
}

const InputFrame kNoInput{};

const assets::AssetId& firstSet(std::initializer_list<const assets::AssetId*> clips) {
    for (const assets::AssetId* c : clips) {
        if (!c->isNil()) return *c;
    }
    return **clips.begin();
}

// The clip an Animator's movement calls for (nil if none applies).
assets::AssetId movementClip(const Registry& reg, Entity e, const Animator& a) {
    const auto* body = reg.tryGet<KinematicBody>(e);
    if (body == nullptr) return {};
    constexpr float kMoving = 1.0f; // units per second
    if (reg.tryGet<PlatformerController>(e) != nullptr) {
        if (!body->onGround) {
            return body->velocity.y < 0.0f ? firstSet({&a.jump, &a.fall, &a.idle}) : firstSet({&a.fall, &a.jump, &a.idle});
        }
        return std::abs(body->velocity.x) > kMoving ? firstSet({&a.run, &a.idle}) : a.idle;
    }
    if (reg.tryGet<TopDownController>(e) != nullptr) {
        const bool moving = std::abs(body->velocity.x) > kMoving || std::abs(body->velocity.y) > kMoving;
        return moving ? firstSet({&a.run, &a.idle}) : a.idle;
    }
    return {};
}

// Moves an entity by a world-space offset. Root entities (the common case)
// are moved exactly; children are moved through their parent's transform.
void moveWorld(Scene& scene, Entity e, Transform& t, Vec2 delta) {
    if (scene.parent(e).isNull()) {
        t.position += delta;
    } else {
        scene.setWorldPosition(e, scene.worldPosition(e) + delta);
    }
}

} // namespace

Entity PlaceStorage::find(std::string_view name) const {
    for (const Entity e : objects) {
        if (scene.get<EntityInfo>(e).name == name) return e;
    }
    return kNullEntity;
}

std::vector<std::string> PlaceStorage::names() const {
    std::vector<std::string> out;
    for (const Entity e : objects) out.push_back(scene.get<EntityInfo>(e).name);
    return out;
}

PlaceStorage takeStorage(Scene& scene) {
    PlaceStorage storage;
    for (const scene::ServiceKind kind : {scene::ServiceKind::Shared, scene::ServiceKind::ServerVault}) {
        const Entity service = scene::findService(scene, kind);
        if (service.isNull()) continue;
        for (const Entity child : scene.children(service)) {
            const Entity copy = storage.scene.copySubtree(scene, child, [](const Guid& id) { return id; });
            if (!copy.isNull()) storage.objects.push_back(copy);
            scene.destroyEntity(child);
        }
    }
    // The World's entities first (their scripts start first), then the services in order.
    for (const scene::ServiceInfo& info : scene::services()) {
        const Entity service = scene::findService(scene, info.kind);
        if (!service.isNull()) (void)scene.setParent(service, kNullEntity);
    }
    return storage;
}

PlayerTemplates extractPlayerTemplates(Scene& scene) {
    PlayerTemplates out;
    std::vector<Entity> roots;
    for (const Entity e : scene.entities()) {
        if (scene.tryGet<Player>(e) == nullptr) continue;
        const bool nested = std::any_of(roots.begin(), roots.end(), [&](Entity r) { return scene.isAncestor(r, e); });
        if (!nested) roots.push_back(e);
    }
    for (const Entity root : roots) {
        const Vec2 spawn = scene.worldPosition(root);
        // Templates keep their ids; each player's copy derives its ids from them.
        const Entity copy = out.scene.copySubtree(scene, root, [](const Guid& id) { return id; });
        if (!copy.isNull()) out.entries.push_back({copy, spawn});
    }
    for (const Entity root : roots) scene.destroyEntity(root);
    return out;
}

GameSession::GameSession(const project::ProjectManifest& project, Scene scene)
    : m_scene(std::move(scene)),
      m_actions(project.input),
      m_characterActions(CharacterActions::from(m_actions)),
      m_viewSize(static_cast<float>(project.settings.display.virtualResolution.x),
                 static_cast<float>(project.settings.display.virtualResolution.y)),
      m_dt(1.0f / static_cast<float>(std::max(1, project.settings.tickRate))) {
    for (const auto& entry : project.assets.entries()) {
        if (entry.type == assets::AssetType::Sound) m_soundAssets.emplace_back(entry.name, entry.id);
        m_namedAssets.push_back({entry.type, entry.name, entry.id});
    }
}

// What the player's client scripts see of a session played alone.
struct LocalClient final : ClientContext {
    explicit LocalClient(GameSession& s) : session(s) {}
    [[nodiscard]] Entity localPlayer() const override { return session.player(); }
    [[nodiscard]] bool loaded() const override { return true; }
    [[nodiscard]] int score() const override { return session.state().score; }
    void clientScriptError(const scripting::ScriptError& error) override { errors.push_back(error); }
    GameSession& session;
    std::vector<scripting::ScriptError> errors; // reported by the session as its own
};

GameSession::~GameSession() {
    // Scripts reference the scene; release them first.
    m_client.reset();
    m_scripts.reset();
}

Result<std::unique_ptr<GameSession>> GameSession::create(const project::ProjectManifest& project, Scene scene,
                                                         std::shared_ptr<const scripting::ScriptLibrary> scripts,
                                                         const SessionOptions& options) {
    std::unique_ptr<GameSession> session(new GameSession(project, std::move(scene)));
    auto& reg = session->m_scene.registry();
    const CharacterActions& a = session->m_characterActions;
    if (reg.count<PlatformerController>() > 0 &&
        (a.left == kInvalidAction || a.right == kInvalidAction || a.jump == kInvalidAction)) {
        log::warn("Scene uses PlatformerController but the project does not define all of the "
                  "'move_left', 'move_right' and 'jump' input actions");
    }
    if (reg.count<TopDownController>() > 0 && (a.left == kInvalidAction || a.right == kInvalidAction ||
                                               a.up == kInvalidAction || a.down == kInvalidAction)) {
        log::warn("Scene uses TopDownController but the project does not define all of the "
                  "'move_left', 'move_right', 'move_up' and 'move_down' input actions");
    }
    Scene& sc = session->m_scene;
    // Chat (docs/chat.md): the creator's settings and the word list.
    session->m_chatSettings = project.settings.chat;
    session->m_chatFilter = builtInTextFilter();
    session->m_chatFilter.add(options.blockedWords);
    session->m_localName = options.localName;
    // Module scripts are found wherever they are, before Shared and Server Vault leave the world.
    auto modules = scene::moduleScripts(sc, scene::ModuleScope::Server);
    if (!modules) return modules.error();
    auto clientModules = scene::moduleScripts(sc, scene::ModuleScope::Client);
    if (!clientModules) return clientModules.error();
    session->m_storage = takeStorage(sc);
    if (options.multiplayer) {
        // A server has no player's own items: each player's computer has them (docs/client-scripts.md).
        for (const auto kind : {scene::ServiceKind::LoadsFirst, scene::ServiceKind::PlayerSetup,
                                scene::ServiceKind::PlayerScreen}) {
            const Entity service = scene::findService(sc, kind);
            if (service.isNull()) continue;
            for (const Entity child : sc.children(service)) sc.destroyEntity(child);
        }
    }
    if (!sc.settings().music.isNil()) {
        session->m_state.music = MusicState{sc.settings().music, sc.settings().musicVolume, 0.0f};
    }
    if (options.multiplayer) {
        session->m_multiplayer = true;
        session->m_templates = extractPlayerTemplates(sc);
    }
    reg.each<Player, Transform>([&sc](Entity e, Player& player, Transform&) { player.spawnPoint = sc.worldPosition(e); });
    if (!options.multiplayer) {
        // Playing alone, PlayerJoined runs once for each character at the start;
        // characters without a team join the auto-assign team with the fewest (docs/teams.md).
        const auto teamList = scene::teams(sc);
        std::vector<int> counts(teamList.size(), 0);
        for (const Entity e : sc.entities()) {
            if (const auto* p = sc.tryGet<Player>(e)) {
                for (std::size_t i = 0; i < teamList.size(); ++i) counts[i] += teamList[i].name == p->team ? 1 : 0;
            }
        }
        for (const Entity e : sc.entities()) {
            if (auto* p = sc.tryGet<Player>(e)) {
                if (p->team.empty() && !teamList.empty()) {
                    p->team = scene::pickTeam(teamList, counts);
                    for (std::size_t i = 0; i < teamList.size(); ++i) counts[i] += teamList[i].name == p->team ? 1 : 0;
                }
                session->m_pendingJoins.push_back(e);
                session->setCharacterAvatar(e, options.localAvatar);
            }
        }
    }

    session->m_prefabs = options.prefabs;
    session->m_localData = options.localData ? options.localData : std::make_shared<PlayerData>();
    session->m_boards = project.leaderboards;
    for (const auto& g : project.testGroups)
        session->m_testGroups.push_back({g.id, g.name, g.role, g.rank});
    session->m_leaderboards = options.leaderboards ? options.leaderboards : std::make_shared<MemoryLeaderboardStore>();
    session->m_products = project.products;
    session->m_store = options.store ? options.store : std::make_shared<MemoryStore>();
    session->m_localPlayerName = options.localPlayerName;
    session->m_animations = options.animations;
    session->m_tilesets = options.tilesets;
    session->m_spawnCount = options.seed;

    scripting::ScriptSystemOptions scriptOptions;
    scriptOptions.realm = scripting::Realm::Authority;
    scriptOptions.limits = options.scriptLimits;
    scriptOptions.seed = options.seed;
    scriptOptions.modules = std::move(modules.value());
    auto system = scripting::ScriptSystem::create(session->m_scene, scripts, *session, scriptOptions);
    if (!system) return system.error();
    session->m_scripts = std::move(system.value());
    if (!options.multiplayer && ClientScripts::present(session->m_scene)) {
        if (auto started = session->startClientScripts(project, scripts, options, std::move(clientModules.value()));
            !started) {
            return started.error();
        }
    }

    session->buildStaticCollision();
    session->updateMovingSolids();
    session->updateCameras(0.0f); // placed where they start
    return session;
}

Entity GameSession::player() const {
    for (const Entity e : m_scene.entities()) {
        if (m_scene.tryGet<Player>(e)) return e;
    }
    return kNullEntity;
}

void GameSession::buildStaticCollision() {
    m_collision.clear();
    addTilemapCollision(m_scene, m_collision, m_tilesets.get());
    m_worldBounds = tilemapBounds(m_scene);
}

// --- players -------------------------------------------------------------------------------

const PlayerSlot* GameSession::findPlayer(PlayerId id) const {
    for (const PlayerSlot& p : m_players) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

Entity GameSession::characterOf(PlayerId id) const {
    const PlayerSlot* slot = findPlayer(id);
    return slot != nullptr && m_scene.isAlive(slot->character) ? slot->character : kNullEntity;
}

void GameSession::setCharacterAvatar(Entity character, std::string_view look) {
    if (look.empty() || !m_scene.isAlive(character)) return;
    const std::string normalized = avatar::normalizeLook(look);
    for (const Entity e : m_scene.subtree(character)) {
        if (auto* a = m_scene.tryGet<scene::Avatar>(e); a != nullptr && a->playerLook) a->look = normalized;
    }
}

Status GameSession::startClientScripts(const project::ProjectManifest& project,
                                       std::shared_ptr<const scripting::ScriptLibrary> scripts,
                                       const SessionOptions& options, scene::ModuleTable modules) {
    m_localClient = std::make_unique<LocalClient>(*this);
    ClientScriptsOptions clientOptions;
    clientOptions.limits = options.scriptLimits;
    clientOptions.seed = options.seed ^ 0x5eedc11e47ull;
    clientOptions.modules = std::move(modules);
    auto client = ClientScripts::create(m_scene, project, std::move(scripts), *m_localClient, clientOptions);
    if (!client) return client.error();
    m_client = std::move(client.value());
    return {};
}

std::string GameSession::teamForNewPlayer() const {
    const auto teamList = scene::teams(m_scene);
    if (teamList.empty()) return {};
    std::vector<int> counts(teamList.size(), 0);
    for (const PlayerSlot& p : m_players) {
        const auto* player = m_scene.isAlive(p.character) ? m_scene.tryGet<Player>(p.character) : nullptr;
        if (player == nullptr) continue;
        for (std::size_t i = 0; i < teamList.size(); ++i) counts[i] += teamList[i].name == player->team ? 1 : 0;
    }
    return scene::pickTeam(teamList, counts);
}

void GameSession::receiveFromPlayer(PlayerId id, scripting::RemoteMessage message) {
    const Entity character = characterOf(id);
    if (character.isNull()) return;
    if (const std::string problem = scripting::checkRemoteMessage(message); !problem.empty()) {
        log::warn("Player {} sent a message the game cannot take: {}", id, problem);
        return;
    }
    m_fromPlayers.emplace_back(character, std::move(message));
}

std::vector<PlayerMessage> GameSession::takeMessagesToPlayers() { return std::exchange(m_toPlayers, {}); }

Status GameSession::sendToPlayers(Entity player, scripting::RemoteMessage message) {
    if (!m_multiplayer) {
        // Playing alone every character is this computer's.
        if (m_client) m_client->receive(std::move(message));
        return {};
    }
    PlayerId to = kNoPlayer;
    if (!player.isNull()) {
        const auto* p = m_scene.tryGet<Player>(player);
        if (p == nullptr || p->owner == kNoPlayer) {
            return makeError(ErrorCode::InvalidArgument, "that character has no player");
        }
        to = p->owner;
    }
    m_toPlayers.push_back({to, std::move(message)});
    return {};
}

// --- Chat (docs/chat.md) --------------------------------------------------------------------------

Status GameSession::say(PlayerId from, std::string_view text) {
    PlayerSlot* slot = nullptr;
    for (PlayerSlot& p : m_players) {
        if (from != kNoPlayer && p.id == from) slot = &p;
    }
    if (from != kNoPlayer && slot == nullptr) return makeError(ErrorCode::NotFound, "Unknown player");
    if (const std::string why = chatRefusal(m_chatSettings, text); !why.empty()) {
        return makeError(ErrorCode::InvalidArgument, "{}", why);
    }
    std::string clean = cleanChat(m_chatFilter, text);
    if (clean.empty()) return makeError(ErrorCode::InvalidArgument, "Type something to say");
    ChatRateLimit& limit = slot != nullptr ? slot->chatLimit : m_localChatLimit;
    if (!limit.allow(timeSeconds())) {
        return makeError(ErrorCode::InvalidArgument, "Wait a moment before you say more");
    }
    const Entity character = slot != nullptr ? slot->character : player();
    ChatLine line;
    line.kind = ChatKind::Player;
    line.from = from;
    line.name = slot != nullptr ? slot->name : m_localName;
    line.text = clean;
    if (const auto* p = m_scene.isAlive(character) ? m_scene.tryGet<Player>(character) : nullptr) {
        for (const auto& team : scene::teams(m_scene)) {
            if (team.name == p->team) line.color = team.color;
        }
    }
    std::deque<std::string>& said = slot != nullptr ? slot->said : m_localSaid;
    said.push_back(clean);
    while (said.size() > kChatTranscriptLines) said.pop_front();
    m_chat.push_back({kNoPlayer, std::move(line)});
    if (m_scene.isAlive(character)) m_scripts->deliverChat(character, std::move(clean));
    return {};
}

std::vector<ChatDelivery> GameSession::takeChat() { return std::exchange(m_chat, {}); }

std::vector<std::string> GameSession::recentChat(PlayerId id) const {
    if (id == kNoPlayer) return {m_localSaid.begin(), m_localSaid.end()};
    for (const PlayerSlot& slot : m_players) {
        if (slot.id == id) return {slot.said.begin(), slot.said.end()};
    }
    return {};
}

Status GameSession::chatSend(Entity player, std::string_view text) {
    std::string clean = cleanChat(m_chatFilter, text);
    if (clean.empty()) return makeError(ErrorCode::InvalidArgument, "say something");
    PlayerId to = kNoPlayer;
    if (!player.isNull() && m_multiplayer) {
        const auto* p = m_scene.tryGet<Player>(player);
        if (p == nullptr || p->owner == kNoPlayer) return makeError(ErrorCode::InvalidArgument, "that character has no player");
        to = p->owner;
    }
    ChatLine line;
    line.kind = ChatKind::Game;
    line.text = std::move(clean);
    line.color = Color{255, 214, 102, 255};
    m_chat.push_back({to, std::move(line)});
    return {};
}

Vec2 GameSession::moveInput() const { return moveVector(m_input, m_actions); }
Vec2 GameSession::moveInputBy(Entity character) const { return moveVector(inputFor(character), m_actions); }

Status GameSession::vibrate(Entity player, float strength, float seconds) {
    if (!(strength >= 0.0f && strength <= 1.0f)) return makeError(ErrorCode::InvalidArgument, "strength is 0 to 1");
    if (!(seconds > 0.0f && seconds <= kMaxVibrationSeconds)) {
        return makeError(ErrorCode::InvalidArgument, "seconds: more than 0, at most {}", kMaxVibrationSeconds);
    }
    PlayerId to = kNoPlayer;
    if (!player.isNull() && m_multiplayer) {
        const auto* p = m_scene.tryGet<Player>(player);
        if (p == nullptr || p->owner == kNoPlayer) return makeError(ErrorCode::InvalidArgument, "that character has no player");
        to = p->owner;
    }
    if (m_vibrations.size() < 64) m_vibrations.push_back({to, strength, seconds});
    return {};
}

void GameSession::deliverPlayerMessages() {
    if (m_fromPlayers.empty()) return;
    auto messages = std::exchange(m_fromPlayers, {});
    for (auto& [character, message] : messages) {
        if (m_scene.isAlive(character)) m_scripts->deliverFromPlayer(character, std::move(message));
    }
}

Result<Entity> GameSession::addPlayer(PlayerId id, std::string name, PlayerData data, std::string account,
                                      std::string avatarLook) {
    if (!m_multiplayer) return makeError(ErrorCode::InvalidArgument, "Players can only be added in multiplayer");
    if (id == kNoPlayer || findPlayer(id) != nullptr) {
        return makeError(ErrorCode::InvalidArgument, "Player id {} is not free", id);
    }
    if (m_players.size() >= kMaxPlayers) return makeError(ErrorCode::LimitExceeded, "The game is full");
    PlayerSlot slot;
    slot.id = id;
    slot.name = std::move(name);
    slot.data = std::move(data);
    slot.groups = m_testGroups;
    slot.account = account.empty() ? slot.name : std::move(account);
    slot.avatar = avatarLook.empty() ? std::string() : avatar::normalizeLook(avatarLook);
    m_leaderboards->playerJoined(slot.account);
    m_store->playerJoined(slot.account);
    if (!m_templates.entries.empty()) {
        // Players take turns over the templates, so several Player entities
        // in a scene are several spawn points; a team's players over that
        // team's templates, else those for anyone (docs/teams.md).
        const std::string team = teamForNewPlayer();
        std::vector<std::size_t> choices;
        for (const bool exact : {true, false}) {
            for (std::size_t i = 0; i < m_templates.entries.size(); ++i) {
                const std::string& own = m_templates.scene.get<Player>(m_templates.entries[i].root).team;
                if (exact ? (!team.empty() && own == team) : own.empty()) choices.push_back(i);
            }
            if (!choices.empty()) break;
        }
        if (choices.empty()) {
            for (std::size_t i = 0; i < m_templates.entries.size(); ++i) choices.push_back(i);
        }
        const auto& entry = m_templates.entries[choices[static_cast<std::size_t>(id - 1) % choices.size()]];
        const Entity c =
            m_scene.copySubtree(m_templates.scene, entry.root, [id](const Guid& g) { return characterId(g, id); });
        if (c.isNull()) return makeError(ErrorCode::InvalidData, "Could not create a character for player {}", id);
        // References inside the character (a child following another) point to the copies.
        std::vector<std::pair<Guid, Guid>> remap;
        const std::vector<Entity> original = m_templates.scene.subtree(entry.root);
        const std::vector<Entity> copies = m_scene.subtree(c);
        for (std::size_t i = 0; i < original.size() && i < copies.size(); ++i) {
            remap.emplace_back(m_templates.scene.get<EntityInfo>(original[i]).id, m_scene.get<EntityInfo>(copies[i]).id);
        }
        remapEntityReferences(m_scene, copies, remap);
        const Vec2 spawn = freeSpawnPoint(c, entry.spawn);
        m_scene.setWorldPosition(c, spawn);
        Player& player = m_scene.get<Player>(c);
        player.owner = id;
        player.name = slot.name;
        player.spawnPoint = spawn;
        player.team = team;
        slot.spawnTeam = team;
        setCharacterAvatar(c, avatarLook);
        m_scripts->entityCreated(c);
        m_pendingJoins.push_back(c);
        slot.character = c;
    }
    m_players.push_back(std::move(slot));
    return m_players.back().character;
}

Vec2 GameSession::freeSpawnPoint(Entity character, Vec2 wanted) const {
    // Players sharing a spawn point stand side by side instead of on top of
    // each other: the nearest spot, a tile at a time, that is free of walls
    // and of other characters.
    const auto* box = m_scene.tryGet<BoxCollider>(character);
    const float step = box != nullptr ? std::max(20.0f, box->size.x + 6.0f) : 20.0f;
    for (int i = 0; i < 9; ++i) {
        const float offset = static_cast<float>((i + 1) / 2) * step * (i % 2 == 1 ? 1.0f : -1.0f);
        const Vec2 p{wanted.x + offset, wanted.y};
        if (box != nullptr && m_collision.overlapsSolid(box->worldRect(p))) continue;
        bool crowded = false;
        for (const PlayerSlot& other : m_players) {
            if (!m_scene.isAlive(other.character)) continue;
            const Vec2 q = m_scene.worldPosition(other.character);
            if (std::abs(q.x - p.x) < step * 0.5f && std::abs(q.y - p.y) < step * 0.5f) crowded = true;
        }
        if (!crowded) return p;
    }
    return wanted;
}

void GameSession::removePlayer(PlayerId id) {
    const auto it = std::find_if(m_players.begin(), m_players.end(), [id](const PlayerSlot& p) { return p.id == id; });
    if (it == m_players.end()) return;
    if (m_scene.isAlive(it->character)) m_pendingLeaves.push_back(it->character);
    m_leaderboards->playerLeft(it->account);
    m_store->playerLeft(it->account);
    // Questions they did not answer go; purchases in progress finish (the platform keeps passes).
    std::erase_if(m_purchases, [id](const OpenPurchase& o) { return o.player == id && !o.buying; });
    m_players.erase(it);
}

void GameSession::setPlayerInput(PlayerId id, const InputFrame& input) {
    for (PlayerSlot& p : m_players) {
        if (p.id == id) p.input = p.away ? InputFrame{} : input;
    }
}

void GameSession::setPlayerAway(PlayerId id, bool away) {
    for (PlayerSlot& p : m_players) {
        if (p.id != id || p.away == away) continue;
        p.away = away;
        if (away) p.input = {};
        if (m_scene.isAlive(p.character)) {
            if (auto* player = m_scene.tryGet<scene::Player>(p.character)) player->away = away;
            m_pendingAway.emplace_back(p.character, away);
        }
    }
}

void GameSession::deliverPlayerChanges() {
    const std::vector<Entity> leaves = std::move(m_pendingLeaves);
    const std::vector<Entity> joins = std::move(m_pendingJoins);
    const auto aways = std::move(m_pendingAway);
    m_pendingLeaves.clear();
    m_pendingJoins.clear();
    m_pendingAway.clear();
    for (const Entity c : leaves) {
        if (!m_scene.isAlive(c)) continue;
        m_scripts->playerLeft(c);
        requestDestroy(c);
    }
    for (const Entity c : joins) {
        if (!m_scene.isAlive(c) || std::find(leaves.begin(), leaves.end(), c) != leaves.end()) continue;
        m_scripts->playerJoined(c);
    }
    for (const auto& [c, away] : aways) {
        if (!m_scene.isAlive(c) || std::find(leaves.begin(), leaves.end(), c) != leaves.end()) continue;
        if (away) {
            m_scripts->playerAway(c);
        } else {
            m_scripts->playerBack(c);
        }
    }
}

const InputFrame& GameSession::inputFor(Entity entity) const {
    if (!m_multiplayer) return m_input;
    const auto* player = m_scene.tryGet<Player>(entity);
    if (player == nullptr) return m_input; // other controllers follow any player's input
    const PlayerSlot* slot = findPlayer(static_cast<PlayerId>(player->owner));
    return slot != nullptr ? slot->input : kNoInput;
}

// --- tick --------------------------------------------------------------------------------

void GameSession::tick(const InputFrame& input) {
    m_events.clear();
    m_sounds.clear();
    if (m_multiplayer) {
        // Without a player argument, input means "any player".
        m_input = {};
        for (const PlayerSlot& p : m_players) {
            m_input.held |= p.input.held;
            m_input.pressed |= p.input.pressed;
            // The first player (in joining order) who moves with a stick.
            if (!m_input.hasMove() && p.input.hasMove()) {
                m_input.moveX = p.input.moveX;
                m_input.moveY = p.input.moveY;
            }
        }
    } else {
        m_input = input;
    }
    m_spawnedThisTick = 0;
    m_scripts->beginTick();

    m_scripts->start();
    flushPhase();
    if (!m_pendingJoins.empty() || !m_pendingLeaves.empty() || !m_pendingAway.empty()) {
        deliverPlayerChanges();
        flushPhase();
    }
    deliverPurchases();
    deliverPlayerMessages();
    m_promptsThisTick = 0;
    m_scripts->tick(m_dt);
    flushPhase();

    updateMovingSolids();
    updatePhysicsBodies();
    updatePlatformers();
    updateTopDown();
    moveKinematicBodies();
    updateTriggers();
    updateKillPlane();
    updateAnimations();
    updateCameras(m_dt);
    if (m_client) {
        // The player's client scripts see the world as it is after this tick;
        // what they send the server arrives in the next.
        m_client->tick(input, m_dt);
        for (auto& message : m_client->takeOutgoing()) m_fromPlayers.emplace_back(player(), std::move(message));
        for (const Vibration& v : m_client->takeVibrations()) {
            if (m_vibrations.size() < 64) m_vibrations.push_back(v);
        }
        for (const auto& error : std::exchange(m_localClient->errors, {})) scriptError(error);
    }
    // Texts new this tick start typing out now (docs/text.md#typing-out).
    startTyping(m_scene, elapsedSeconds());
    ++m_tick;
}

void GameSession::flushPhase() {
    // Destroying entities can run Destroy handlers that emit events, and
    // event handlers can destroy and spawn entities: repeat until all
    // settle. Bounded by the per-tick event delivery and spawn limits.
    for (int round = 0; round < 64; ++round) {
        flushCreated();
        flushDestroyed();
        if (!m_scripts->deliverEvents() && m_pendingDestroy.empty() && m_pendingCreated.empty()) return;
    }
}

void GameSession::flushCreated() {
    // Script instances of spawned entities are made here, outside the
    // script that spawned them; they start at the next tick.
    const std::vector<Entity> created = std::move(m_pendingCreated);
    m_pendingCreated.clear();
    for (const Entity root : created) m_scripts->entityCreated(root);
}

Result<Entity> GameSession::spawnPrefab(std::string_view name, Vec2 position, Entity parent) {
    // An object in Shared or Server Vault first, then a prefab.
    const Entity stored = m_storage.find(name);
    const project::Prefab* prefab = m_prefabs != nullptr ? m_prefabs->findByName(name) : nullptr;
    if (stored.isNull() && prefab == nullptr) {
        const std::vector<std::string> names = prefabNames();
        if (names.empty()) return makeError(ErrorCode::NotFound, "no prefab named '{}' (this game has no prefabs)", name);
        const std::string_view where = m_storage.objects.empty() ? "" : " and nothing in Shared or Server Vault is called that";
        return makeError(ErrorCode::NotFound, "no prefab named '{}'{}{}", name, where, scripting::suggestName(name, names));
    }
    if (!parent.isNull() && !m_scene.isAlive(parent)) {
        return makeError(ErrorCode::InvalidArgument, "the parent entity has been destroyed");
    }
    const std::size_t count = !stored.isNull() ? m_storage.scene.subtree(stored).size() : prefab->scene.entityCount();
    if (m_spawnedThisTick + count > kMaxSpawnedEntitiesPerTick) {
        return makeError(ErrorCode::LimitExceeded, "too many entities spawned in one tick (the limit is {})",
                         kMaxSpawnedEntitiesPerTick);
    }
    if (m_scene.entityCount() + count > project::kMaxEntitiesPerScene) {
        return makeError(ErrorCode::LimitExceeded, "the scene is full (the limit is {} entities)",
                         project::kMaxEntitiesPerScene);
    }
    Result<Entity> created = makeError(ErrorCode::Unknown, "no free id");
    for (int attempt = 0; attempt < 8; ++attempt) {
        const Guid rootId = spawnedRootId(0, ++m_spawnCount);
        if (!stored.isNull()) {
            // A copy with ids derived from the spawn (the same every run), referring to itself inside.
            const auto makeId = [&rootId](const Guid& g) {
                return Guid(mix64(rootId.high() ^ g.high()), mix64(rootId.low() + g.low()));
            };
            const Entity copy = m_scene.copySubtree(m_storage.scene, stored, makeId, parent);
            if (copy.isNull()) continue;
            std::vector<std::pair<Guid, Guid>> remap;
            for (const Entity e : m_storage.scene.subtree(stored)) {
                const Guid id = m_storage.scene.get<EntityInfo>(e).id;
                remap.emplace_back(id, makeId(id));
            }
            const std::vector<Entity> copies = m_scene.subtree(copy);
            remapEntityReferences(m_scene, copies, remap);
            created = copy;
        } else {
            created = project::instantiatePrefab(m_scene, prefab->scene, prefab->id, rootId, parent);
        }
        if (created) break;
    }
    if (!created) return created.error();
    const Entity root = created.value();
    m_scene.setWorldPosition(root, position);
    m_spawnedThisTick += count;
    for (const Entity e : m_scene.subtree(root)) {
        if (m_scene.tryGet<Tilemap>(e) != nullptr) m_staticCollisionDirty = true;
        if (auto* player = m_scene.tryGet<Player>(e)) player->spawnPoint = m_scene.worldPosition(e);
    }
    m_pendingCreated.push_back(root);
    return root;
}

std::vector<std::string> GameSession::prefabNames() const {
    std::vector<std::string> names = m_storage.names();
    if (m_prefabs != nullptr) {
        const auto prefabs = m_prefabs->names();
        names.insert(names.end(), prefabs.begin(), prefabs.end());
    }
    return names;
}

void GameSession::requestDestroy(Entity entity) {
    if (!m_scene.isAlive(entity)) return;
    if (std::find(m_pendingDestroy.begin(), m_pendingDestroy.end(), entity) != m_pendingDestroy.end()) return;
    m_pendingDestroy.push_back(entity);
}

void GameSession::flushDestroyed() {
    for (std::size_t i = 0; i < m_pendingDestroy.size(); ++i) {
        const Entity root = m_pendingDestroy[i];
        if (!m_scene.isAlive(root)) continue;
        // Destroying an entity destroys its descendants too. Each is told in
        // hierarchy order (parents first) while all of them are still readable.
        const std::vector<Entity> doomed = m_scene.subtree(root);
        for (const Entity e : doomed) {
            if (!m_scene.isAlive(e)) continue;
            // Partners of active trigger overlaps are told the overlap ended.
            std::vector<TriggerPair> ended;
            std::erase_if(m_triggerPairs, [&](const TriggerPair& p) {
                if (p.trigger != e && p.other != e) return false;
                ended.push_back(p);
                return true;
            });
            for (const TriggerPair& p : ended) {
                const Entity partner = p.trigger == e ? p.other : p.trigger;
                if (std::find(doomed.begin(), doomed.end(), partner) == doomed.end()) m_scripts->triggerExit(partner, e);
            }
            m_scripts->entityDestroyed(e); // runs Destroy(); the entity is still readable
            if (m_scene.tryGet<Tilemap>(e) != nullptr) m_staticCollisionDirty = true;
        }
        m_scene.destroyEntity(root);
    }
    m_pendingDestroy.clear();
}

void GameSession::updateMovingSolids() {
    if (m_staticCollisionDirty) {
        m_staticCollisionDirty = false;
        buildStaticCollision();
    }
    // Solid colliders without a KinematicBody are level geometry. They are
    // rebuilt every tick because scripts may move them (moving platforms).
    std::vector<SolidState> previous = std::move(m_solids);
    m_solids.clear();
    m_solidOwners.clear();
    m_collision.clearBoxes();
    for (const Entity e : m_scene.entities()) {
        const auto* c = m_scene.tryGet<BoxCollider>(e);
        const auto* t = m_scene.tryGet<Transform>(e);
        if (c == nullptr || t == nullptr || c->isTrigger || m_scene.tryGet<KinematicBody>(e) != nullptr) continue;
        // Physics bodies are solid boxes for everything else (they move themselves below).
        const Vec2 position = m_scene.worldPosition(e);
        m_collision.addBox(c->worldRect(position), ownerOf(e), colliderShape(*c));
        m_solids.push_back({e, position});
        m_solidOwners.emplace(ownerOf(e), e);
    }

    // Carry bodies that stood on a solid that moved since the last tick.
    std::unordered_map<std::uint32_t, const SolidState*> before;
    before.reserve(previous.size());
    for (const SolidState& s : previous) before.emplace(s.entity.index, &s);
    for (const SolidState& now : m_solids) {
        const auto it = before.find(now.entity.index);
        if (it == before.end() || it->second->entity != now.entity) continue;
        const Vec2 delta = now.position - it->second->position;
        if (delta.x == 0.0f && delta.y == 0.0f) continue;
        m_scene.registry().each<KinematicBody, BoxCollider, Transform>(
            [&](Entity e, KinematicBody& body, BoxCollider& c, Transform& t) {
                if (!body.onGround || body.ground != now.entity) return;
                const physics::MoveResult r = m_collision.moveBox(c.worldRect(m_scene.worldPosition(e)), delta);
                moveWorld(m_scene, e, t, r.moved);
            });
    }
}

void GameSession::updatePlatformers() {
    auto& reg = m_scene.registry();
    reg.each<PlatformerController, KinematicBody>([&](Entity e, PlatformerController& c, KinematicBody& body) {
        stepPlatformerControl(c, body, reg.tryGet<Sprite>(e), inputFor(e), m_characterActions, m_dt);
    });
}

void GameSession::updateTopDown() {
    auto& reg = m_scene.registry();
    reg.each<TopDownController, KinematicBody>([&](Entity e, TopDownController& c, KinematicBody& body) {
        stepTopDownControl(c, body, reg.tryGet<Sprite>(e), inputFor(e), m_characterActions, m_dt);
    });
}

Entity GameSession::solidEntity(physics::SolidOwner owner) const {
    if (owner == physics::kNoOwner) return kNullEntity;
    const auto it = m_solidOwners.find(owner);
    return it == m_solidOwners.end() ? kNullEntity : it->second;
}

void GameSession::updatePhysicsBodies() {
    auto& reg = m_scene.registry();
    std::vector<Entity> bodies;
    reg.each<PhysicsBody, BoxCollider, Transform>([&](Entity e, PhysicsBody&, BoxCollider& c, Transform&) {
        if (!c.isTrigger && reg.tryGet<KinematicBody>(e) == nullptr) bodies.push_back(e);
    });
    for (const Entity e : bodies) {
        auto& p = reg.get<PhysicsBody>(e);
        const auto& c = reg.get<BoxCollider>(e);
        auto& t = reg.get<Transform>(e);
        Vec2& v = p.velocity;
        v.y += p.gravity * m_dt;
        if (p.drag > 0.0f && !p.onGround) v = v * (1.0f / (1.0f + p.drag * m_dt));
        // Sliding slows it down: on the ground, or always without gravity (seen from above).
        const float slow = p.friction * m_dt;
        if (p.onGround || p.gravity == 0.0f) {
            v.x = v.x > 0.0f ? std::max(0.0f, v.x - slow) : std::min(0.0f, v.x + slow);
        }
        if (p.gravity == 0.0f) v.y = v.y > 0.0f ? std::max(0.0f, v.y - slow) : std::min(0.0f, v.y + slow);
        v.x = std::clamp(v.x, -p.maxSpeed, p.maxSpeed);
        v.y = std::clamp(v.y, -p.maxSpeed, p.maxSpeed);
        const Rect box = c.worldRect(m_scene.worldPosition(e));
        const physics::MoveResult r = m_collision.moveBox(box, v * m_dt, 0.0f, ownerOf(e));
        moveWorld(m_scene, e, t, r.moved);
        m_collision.setBox(ownerOf(e), r.box);
        p.onGround = r.hitBottom;
        // Bounces: slow ones stop (no endless jitter).
        constexpr float kRest = 20.0f;
        if ((r.hitBottom && v.y > 0.0f) || (r.hitTop && v.y < 0.0f)) v.y = std::abs(v.y) * p.bounce > kRest ? -v.y * p.bounce : 0.0f;
        if ((r.hitLeft && v.x < 0.0f) || (r.hitRight && v.x > 0.0f)) v.x = std::abs(v.x) * p.bounce > kRest ? -v.x * p.bounce : 0.0f;
    }
}

float GameSession::shove(Entity target, float dx, int depth) {
    if (target.isNull() || dx == 0.0f) return 0.0f;
    auto* p = m_scene.tryGet<PhysicsBody>(target);
    const auto* c = m_scene.tryGet<BoxCollider>(target);
    auto* t = m_scene.tryGet<Transform>(target);
    if (p == nullptr || c == nullptr || t == nullptr || !p->pushable || m_scene.tryGet<KinematicBody>(target) != nullptr) {
        return 0.0f;
    }
    dx *= std::clamp(1.0f / p->mass, 0.05f, 1.0f);
    const physics::SolidOwner self = ownerOf(target);
    const Rect box = c->worldRect(m_scene.worldPosition(target));
    physics::MoveResult r = m_collision.moveBox(box, {dx, 0.0f}, 0.0f, self);
    float moved = r.moved.x;
    // A row of crates: push the next one, then follow it.
    if ((r.hitLeft || r.hitRight) && r.wallOwner != physics::kNoOwner && depth < 4) {
        const float next = shove(solidEntity(r.wallOwner), dx - moved, depth + 1);
        if (next != 0.0f) {
            const physics::MoveResult again = m_collision.moveBox(r.box, {next, 0.0f}, 0.0f, self);
            moved += again.moved.x;
            r.box = again.box;
        }
    }
    if (moved == 0.0f) return 0.0f;
    moveWorld(m_scene, target, *t, {moved, 0.0f});
    m_collision.setBox(self, r.box);
    p->velocity.x = moved / m_dt;
    return moved;
}

void GameSession::pushBody(Entity pusher, KinematicBody& body, Vec2 wanted, const physics::MoveResult& first) {
    const float remaining = wanted.x - first.moved.x;
    if (remaining == 0.0f || (remaining > 0.0f) != first.hitRight) return;
    const float moved = shove(solidEntity(first.wallOwner), remaining, 0);
    if (moved == 0.0f) return;
    // The character follows.
    auto& pc = m_scene.get<BoxCollider>(pusher);
    auto& pt = m_scene.get<Transform>(pusher);
    const physics::MoveResult follow =
        m_collision.moveBox(pc.worldRect(m_scene.worldPosition(pusher)), {moved, 0.0f});
    moveWorld(m_scene, pusher, pt, follow.moved);
    if (follow.moved.x != 0.0f) {
        // Still walking (into the crate): keep the speed it wanted.
        body.hitWall = false;
        body.velocity.x = wanted.x / m_dt;
    }
}

std::optional<scripting::IScriptHost::RayResult> GameSession::raycast(Vec2 from, Vec2 to, Entity ignore,
                                                                      bool solidsOnly) const {
    const physics::SolidOwner skip = ignore.isNull() ? physics::kNoOwner : ownerOf(ignore);
    std::optional<RayResult> best;
    if (const auto hit = m_collision.raycast(from, to, skip)) {
        best = RayResult{hit->point, hit->normal, hit->distance, solidEntity(hit->owner)};
    }
    if (!solidsOnly) {
        // Moving bodies are not in the collision world: test their boxes too.
        const Vec2 d = to - from;
        const float total = length(d);
        for (const Entity e : m_scene.entities()) {
            if (e == ignore || m_scene.tryGet<KinematicBody>(e) == nullptr) continue;
            const auto* c = m_scene.tryGet<BoxCollider>(e);
            if (c == nullptr || c->isTrigger || m_scene.tryGet<Transform>(e) == nullptr) continue;
            physics::CollisionWorld one;
            one.addBox(c->worldRect(m_scene.worldPosition(e)), 1);
            if (const auto hit = one.raycast(from, to); hit && (!best || hit->distance < best->distance)) {
                best = RayResult{hit->point, hit->normal, hit->distance, e};
            }
        }
        (void)total;
    }
    return best;
}

std::optional<std::vector<Vec2>> GameSession::findPath(Vec2 from, Vec2 to, Vec2 size, int maxNodes,
                                                      bool diagonal) const {
    physics::PathOptions options;
    options.bodySize = size;
    options.maxNodes = maxNodes;
    options.diagonal = diagonal;
    auto path = physics::findPath(m_collision, from, to, options);
    if (!path) return std::nullopt;
    return std::move(path->points);
}

void GameSession::moveKinematicBodies() {
    m_scene.registry().each<KinematicBody, BoxCollider, Transform>(
        [&](Entity e, KinematicBody& body, BoxCollider& c, Transform& t) {
            const Vec2 wanted = body.velocity * m_dt;
            const physics::MoveResult r = moveBody(m_collision, body, c.worldRect(m_scene.worldPosition(e)), m_dt);
            moveWorld(m_scene, e, t, r.moved);
            if ((r.hitLeft || r.hitRight) && r.wallOwner != physics::kNoOwner) pushBody(e, body, wanted, r);
            body.ground = kNullEntity;
            if (r.hitBottom && r.groundOwner != physics::kNoOwner) body.ground = solidEntity(r.groundOwner);
        });
}

void GameSession::updateTriggers() {
    // Trigger colliders against moving bodies. O(triggers x bodies), which is
    // fine for the scene sizes of this milestone; a broadphase comes later.
    struct Box {
        Entity entity;
        Rect rect;
    };
    std::vector<Box> triggers;
    std::vector<Box> bodies;
    for (const Entity e : m_scene.entities()) {
        const auto* c = m_scene.tryGet<BoxCollider>(e);
        if (c == nullptr || m_scene.tryGet<Transform>(e) == nullptr) continue;
        if (c->isTrigger) {
            triggers.push_back({e, c->worldRect(m_scene.worldPosition(e))});
        } else if (m_scene.tryGet<KinematicBody>(e) != nullptr || m_scene.tryGet<PhysicsBody>(e) != nullptr) {
            bodies.push_back({e, c->worldRect(m_scene.worldPosition(e))});
        }
    }
    // Bodies filed in buckets: each trigger looks only at the bodies near it.
    constexpr float kBucket = 64.0f;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> buckets;
    const auto bucket = [](int x, int y) {
        return (static_cast<std::int64_t>(x) << 32) ^ static_cast<std::int64_t>(static_cast<std::uint32_t>(y));
    };
    const auto cells = [&](const Rect& r, auto&& fn) {
        const int x0 = static_cast<int>(std::floor(r.left() / kBucket));
        const int y0 = static_cast<int>(std::floor(r.top() / kBucket));
        const int x1 = std::min(x0 + 64, static_cast<int>(std::floor(r.right() / kBucket)));
        const int y1 = std::min(y0 + 64, static_cast<int>(std::floor(r.bottom() / kBucket)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) fn(bucket(x, y));
        }
    };
    for (std::uint32_t i = 0; i < bodies.size(); ++i) {
        cells(bodies[i].rect, [&](std::int64_t k) { buckets[k].push_back(i); });
    }
    std::vector<TriggerPair> current;
    std::vector<std::uint32_t> near;
    for (const Box& trig : triggers) {
        near.clear();
        cells(trig.rect, [&](std::int64_t k) {
            if (const auto it = buckets.find(k); it != buckets.end()) near.insert(near.end(), it->second.begin(), it->second.end());
        });
        std::sort(near.begin(), near.end());
        near.erase(std::unique(near.begin(), near.end()), near.end());
        for (const std::uint32_t i : near) {
            const Box& body = bodies[i];
            if (trig.entity != body.entity && trig.rect.intersects(body.rect)) current.push_back({trig.entity, body.entity});
        }
    }
    const auto less = [](const TriggerPair& a, const TriggerPair& b) {
        return pairLess(a.trigger, a.other, b.trigger, b.other);
    };
    std::sort(current.begin(), current.end(), less);

    std::vector<TriggerPair> entered;
    std::vector<TriggerPair> exited;
    std::set_difference(current.begin(), current.end(), m_triggerPairs.begin(), m_triggerPairs.end(),
                        std::back_inserter(entered), less);
    std::set_difference(m_triggerPairs.begin(), m_triggerPairs.end(), current.begin(), current.end(),
                        std::back_inserter(exited), less);
    m_triggerPairs = std::move(current);

    for (const TriggerPair& p : exited) {
        if (m_scene.isAlive(p.trigger) && m_scene.isAlive(p.other)) {
            m_scripts->triggerExit(p.trigger, p.other);
            m_scripts->triggerExit(p.other, p.trigger);
        }
    }
    for (const TriggerPair& p : entered) {
        // An earlier handler in this phase may have destroyed one of them.
        if (!m_scene.isAlive(p.trigger) || !m_scene.isAlive(p.other)) continue;
        if (std::find(m_pendingDestroy.begin(), m_pendingDestroy.end(), p.trigger) != m_pendingDestroy.end()) continue;
        if (std::find(m_pendingDestroy.begin(), m_pendingDestroy.end(), p.other) != m_pendingDestroy.end()) continue;
        m_scripts->triggerEnter(p.trigger, p.other);
        m_scripts->triggerEnter(p.other, p.trigger);
    }
    flushPhase();
}

void GameSession::updateKillPlane() {
    const auto& killPlane = m_scene.settings().killPlaneY;
    if (!killPlane) return;
    auto& reg = m_scene.registry();
    std::vector<Entity> fallen;
    reg.each<Player, Transform>([&](Entity e, Player&, Transform&) {
        if (m_scene.worldPosition(e).y > *killPlane) fallen.push_back(e);
    });
    for (const Entity e : fallen) (void)respawnPlayer(e);
}

bool GameSession::respawnPlayer(Entity e) {
    auto& reg = m_scene.registry();
    auto* player = reg.tryGet<Player>(e);
    if (player == nullptr || reg.tryGet<Transform>(e) == nullptr) return false;
    // A player who changed teams starts at their new team's start (docs/teams.md).
    for (PlayerSlot& slot : m_players) {
        if (slot.character != e || slot.spawnTeam == player->team) continue;
        slot.spawnTeam = player->team;
        for (const auto& entry : m_templates.entries) {
            if (!player->team.empty() && m_templates.scene.get<Player>(entry.root).team == player->team) {
                player->spawnPoint = freeSpawnPoint(e, entry.spawn);
                break;
            }
        }
    }
    m_scene.setWorldPosition(e, player->spawnPoint);
    resetMotion(reg.tryGet<KinematicBody>(e), reg.tryGet<PlatformerController>(e));
    ++m_state.respawns;
    const auto* info = reg.tryGet<EntityInfo>(e);
    m_events.push_back({GameEvent::Type::PlayerRespawned, info ? info->id : Guid{}, {}, 0});
    return true;
}

void GameSession::updateAnimations() {
    updateAvatars();
    const float dt = m_dt;
    m_scene.registry().each<SpriteAnimation, Sprite>([dt](Entity, SpriteAnimation& anim, Sprite& sprite) {
        if (anim.frames.empty()) return;
        if (anim.playing) anim.time += dt;
        const auto count = static_cast<long long>(anim.frames.size());
        auto frame = static_cast<long long>(std::floor(anim.time * anim.framesPerSecond));
        if (anim.loop) {
            frame %= count;
        } else if (frame >= count) {
            frame = count - 1;
            anim.playing = false;
        }
        sprite.source = anim.frames[static_cast<std::size_t>(frame)];
    });

    // Animators: a script's clip, else the one the movement calls for, else the default.
    if (m_animations == nullptr) return;
    auto& reg = m_scene.registry();
    reg.each<Animator, Sprite>([&](Entity e, Animator& a, Sprite& sprite) {
        assets::AssetId wanted = a.scripted;
        if (wanted.isNil()) wanted = movementClip(reg, e, a);
        if (wanted.isNil()) wanted = a.clip;
        if (wanted != a.current) {
            a.current = wanted;
            a.time = 0.0f;
        }
        const auto* entry = m_animations->find(a.current);
        if (entry == nullptr || entry->clip.frames.empty()) return;
        const project::AnimationClip& clip = entry->clip;
        if (a.playing) a.time += dt * a.speed;
        sprite.texture = clip.texture;
        sprite.source = clip.frames[clip.frameAt(a.time)];
        // A clip that does not loop, played by a script, hands back to the automatic choice when done.
        if (!a.scripted.isNil() && clip.finishedAt(a.time)) a.scripted = {};
    });
}

void GameSession::updateCameras(float dt) {
    CameraStep step;
    step.bounds = m_worldBounds;
    step.viewSize = m_viewSize;
    step.viewZoom = m_viewZoom;
    step.dt = dt;
    step.time = static_cast<float>(elapsedSeconds());
    runtime::updateCameras(m_scene, step);
}

// Avatars: the pose and the way they face follow the movement (docs/avatars.md).
void GameSession::updateAvatars() {
    auto& reg = m_scene.registry();
    reg.each<scene::Avatar>([&](Entity e, scene::Avatar& a) {
        animateAvatar(a, reg.tryGet<KinematicBody>(e), reg.tryGet<PlatformerController>(e) != nullptr, m_dt);
    });
}

// --- IScriptHost -----------------------------------------------------------------------------

assets::AssetId GameSession::findAnimation(std::string_view name) const {
    const auto* entry = m_animations != nullptr ? m_animations->findByName(name) : nullptr;
    return entry != nullptr ? entry->id : assets::AssetId{};
}

std::string GameSession::animationName(assets::AssetId clip) const {
    const auto* entry = m_animations != nullptr ? m_animations->find(clip) : nullptr;
    return entry != nullptr ? entry->name : std::string();
}

// --- sounds and music ----------------------------------------------------------------------

assets::AssetId GameSession::findSound(std::string_view name) const {
    for (const auto& [n, id] : m_soundAssets) {
        if (n == name) return id;
    }
    return {};
}

assets::AssetId GameSession::findAsset(assets::AssetType type, std::string_view name) const {
    for (const NamedAsset& a : m_namedAssets) {
        if (a.type == type && a.name == name) return a.id;
    }
    return {};
}

std::string GameSession::assetName(assets::AssetId id) const {
    for (const NamedAsset& a : m_namedAssets) {
        if (a.id == id) return a.name;
    }
    return {};
}

std::vector<std::string> GameSession::assetNames(assets::AssetType type) const {
    std::vector<std::string> out;
    for (const NamedAsset& a : m_namedAssets) {
        if (a.type == type) out.push_back(a.name);
    }
    return out;
}

std::string GameSession::soundName(assets::AssetId sound) const {
    for (const auto& [n, id] : m_soundAssets) {
        if (id == sound) return n;
    }
    return {};
}

std::vector<std::string> GameSession::soundNames() const {
    std::vector<std::string> names;
    for (const auto& entry : m_soundAssets) names.push_back(entry.first);
    return names;
}

Status GameSession::playSound(const scripting::SoundRequest& request) {
    if (m_sounds.size() >= kMaxSoundsPerTick) {
        return makeError(ErrorCode::LimitExceeded, "too many sounds this tick (at most {})", kMaxSoundsPerTick);
    }
    SoundEvent event;
    event.sound = request.sound;
    event.volume = request.volume;
    event.pitch = request.pitch;
    event.position = request.position;
    if (!request.at.isNull()) {
        const auto* info = m_scene.tryGet<EntityInfo>(request.at);
        if (info != nullptr) event.entity = info->id;
        if (m_scene.tryGet<Transform>(request.at) != nullptr) event.position = m_scene.worldPosition(request.at);
    }
    if (!request.listener.isNull()) {
        const auto* player = m_scene.tryGet<Player>(request.listener);
        if (player == nullptr) return makeError(ErrorCode::InvalidArgument, "the listener is not a player's character");
        event.player = static_cast<PlayerId>(player->owner);
    }
    m_sounds.push_back(event);
    return {};
}

Status GameSession::playMusic(Entity player, assets::AssetId sound, float volume, float fadeSeconds) {
    MusicState music{sound, volume, fadeSeconds};
    if (player.isNull()) {
        if (sound.isNil() && m_state.music.sound.isNil()) return {};
        if (sound == m_state.music.sound) music.fadeSeconds = m_state.music.fadeSeconds; // only the volume changes
        m_state.music = music;
        return {};
    }
    const auto* character = m_scene.tryGet<Player>(player);
    if (character == nullptr) return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
    std::optional<MusicState> own;
    if (!sound.isNil()) own = music;
    if (!m_multiplayer) {
        m_localMusic = own;
        return {};
    }
    for (PlayerSlot& slot : m_players) {
        if (slot.id == character->owner) slot.music = own;
    }
    return {};
}

const MusicState& GameSession::musicFor(PlayerId player) const {
    if (!m_multiplayer) return m_localMusic ? *m_localMusic : m_state.music;
    const PlayerSlot* slot = findPlayer(player);
    return slot != nullptr && slot->music ? *slot->music : m_state.music;
}

// --- saved player data ---------------------------------------------------------------------

std::vector<PlayerId> GameSession::takeChangedPlayerData() {
    std::vector<PlayerId> out;
    for (PlayerSlot& p : m_players) {
        if (!p.dataChanged) continue;
        p.dataChanged = false;
        out.push_back(p.id);
    }
    return out;
}

const PlayerData* GameSession::dataOf(Entity player) const {
    if (!m_scene.isAlive(player) || m_scene.tryGet<Player>(player) == nullptr) return nullptr;
    if (!m_multiplayer) return m_localData.get();
    for (const PlayerSlot& p : m_players) {
        if (p.character == player) return &p.data;
    }
    return nullptr;
}

Result<std::optional<scene::ScriptValue>> GameSession::playerDataGet(Entity player, std::string_view key) const {
    const PlayerData* data = dataOf(player);
    if (data == nullptr) return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
    if (!isValidDataKey(key)) {
        return makeError(ErrorCode::InvalidArgument, "'{}' cannot be a data key: use 1 to {} letters, digits, '_', "
                         "'-' or '.'", key, kMaxPlayerDataKeyLength);
    }
    if (const auto* v = data->get(key)) return std::optional<scene::ScriptValue>(*v);
    return std::optional<scene::ScriptValue>();
}

Status GameSession::playerDataSet(Entity player, std::string_view key, std::optional<scene::ScriptValue> value) {
    if (dataOf(player) == nullptr) return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
    if (!m_multiplayer) return m_localData->set(key, std::move(value));
    for (PlayerSlot& p : m_players) {
        if (p.character != player) continue;
        if (auto s = p.data.set(key, std::move(value)); !s) return s;
        p.dataChanged = true;
        return {};
    }
    return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
}

void GameSession::setPlayerGroups(PlayerId id, std::vector<scripting::PlayerGroup> groups) {
    if (groups.size() > scripting::kMaxPlayerGroups) groups.resize(scripting::kMaxPlayerGroups);
    for (PlayerSlot& p : m_players) {
        if (p.id == id) p.groups = std::move(groups);
    }
}

Result<std::vector<scripting::PlayerGroup>> GameSession::playerGroups(Entity player) const {
    if (dataOf(player) == nullptr)
        return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
    if (!m_multiplayer) return m_testGroups;
    for (const PlayerSlot& p : m_players) {
        if (p.character == player) return p.groups;
    }
    return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
}

Result<const project::LeaderboardDef*> GameSession::findBoard(std::string_view board) const {
    for (const auto& b : m_boards) {
        if (b.id == board) return &b;
    }
    return makeError(ErrorCode::InvalidArgument,
                     "there is no leaderboard '{}'; declare it in project.json under \"leaderboards\"", board);
}

Result<GameSession::Scorer> GameSession::scorer(Entity player, std::string_view board) const {
    auto def = findBoard(board);
    if (!def) return def.error();
    if (!m_scene.isAlive(player) || m_scene.tryGet<Player>(player) == nullptr) {
        return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
    }
    if (!m_multiplayer) return Scorer{def.value(), "local", m_localPlayerName};
    for (const PlayerSlot& p : m_players) {
        if (p.character == player) return Scorer{def.value(), p.account, p.name};
    }
    return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
}

Result<bool> GameSession::leaderboardSubmit(Entity player, std::string_view board, double score) {
    auto who = scorer(player, board);
    if (!who) return who.error();
    if (!std::isfinite(score) || std::abs(score) > 1e15) {
        return makeError(ErrorCode::InvalidArgument, "scores must be finite numbers up to 1e15");
    }
    // A script submitting in a loop must not flood the platform.
    if (m_submitTick != m_tick) {
        m_submitTick = m_tick;
        m_submitsThisTick = 0;
    }
    if (++m_submitsThisTick > 100) return makeError(ErrorCode::LimitExceeded, "at most 100 scores per tick");
    return m_leaderboards->submit(*who->board, who->account, who->name, score);
}

Result<std::optional<scripting::LeaderboardRow>> GameSession::leaderboardEntry(Entity player,
                                                                               std::string_view board) const {
    auto who = scorer(player, board);
    if (!who) return who.error();
    return m_leaderboards->entry(*who->board, who->account);
}

Result<std::vector<scripting::LeaderboardRow>> GameSession::leaderboardTop(std::string_view board,
                                                                           std::size_t count) const {
    auto def = findBoard(board);
    if (!def) return def.error();
    return m_leaderboards->top(*def.value(), count);
}

// --- The store ------------------------------------------------------------------------------

Result<const project::ProductDef*> GameSession::findProduct(std::string_view product) const {
    for (const auto& p : m_products) {
        if (p.id == product) return &p;
    }
    return makeError(ErrorCode::InvalidArgument, "there is no product '{}'; declare it in project.json under \"products\"",
                     product);
}

Result<GameSession::Buyer> GameSession::buyerOf(Entity player) const {
    if (!m_scene.isAlive(player) || m_scene.tryGet<Player>(player) == nullptr) {
        return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
    }
    if (!m_multiplayer) return Buyer{kNoPlayer, "local"};
    for (const PlayerSlot& p : m_players) {
        if (p.character == player) return Buyer{p.id, p.account};
    }
    return makeError(ErrorCode::InvalidArgument, "the entity is not a player's character");
}

Result<bool> GameSession::storeOwns(Entity player, std::string_view product) const {
    auto def = findProduct(product);
    if (!def) return def.error();
    auto who = buyerOf(player);
    if (!who) return who.error();
    if (def.value()->kind != project::ProductKind::Pass) return false;
    return m_store->owns(who->account, def.value()->id);
}

Result<std::int64_t> GameSession::storePrice(std::string_view product) const {
    auto def = findProduct(product);
    if (!def) return def.error();
    return def.value()->price;
}

Result<bool> GameSession::storePrompt(Entity player, std::string_view product) {
    auto def = findProduct(product);
    if (!def) return def.error();
    auto who = buyerOf(player);
    if (!who) return who.error();
    if (++m_promptsThisTick > 16) return makeError(ErrorCode::LimitExceeded, "at most 16 questions per tick");
    const project::ProductDef& p = *def.value();
    if (p.kind == project::ProductKind::Pass && m_store->owns(who->account, p.id)) return false;
    // One question at a time per player (an answered one still buying does not count).
    for (const OpenPurchase& o : m_purchases) {
        if (o.player == who->id && !o.buying) return false;
    }
    PurchasePrompt prompt;
    prompt.id = m_nextPrompt++;
    if (m_nextPrompt == 0) m_nextPrompt = 1;
    prompt.player = who->id;
    prompt.product = p.id;
    prompt.name = p.name;
    prompt.description = p.description;
    prompt.price = p.price;
    prompt.kind = p.kind;
    prompt.test = m_store->test();
    m_purchases.push_back({prompt.id, who->id, who->account, p.id, false});
    m_newPrompts.push_back(std::move(prompt));
    return true;
}

std::vector<PurchasePrompt> GameSession::takePurchasePrompts() { return std::exchange(m_newPrompts, {}); }

std::vector<PurchaseNotice> GameSession::takePurchaseNotices() { return std::exchange(m_notices, {}); }

bool GameSession::answerPurchase(PlayerId player, std::uint32_t prompt, bool yes) {
    const auto it = std::find_if(m_purchases.begin(), m_purchases.end(),
                                 [&](const OpenPurchase& o) { return o.id == prompt && o.player == player && !o.buying; });
    if (it == m_purchases.end()) return false;
    if (!yes) {
        m_purchases.erase(it);
        return true;
    }
    auto def = findProduct(it->product);
    if (!def) {
        m_purchases.erase(it);
        return false;
    }
    it->buying = true;
    m_store->buy(it->id, it->account, *def.value());
    return true;
}

// Purchases the store finished: Purchased for scripts, a notice for the player.
void GameSession::deliverPurchases() {
    for (PurchaseOutcome& outcome : m_store->takeOutcomes()) {
        const auto it = std::find_if(m_purchases.begin(), m_purchases.end(),
                                     [&](const OpenPurchase& o) { return o.id == outcome.prompt; });
        if (it == m_purchases.end()) continue;
        const OpenPurchase open = *it;
        m_purchases.erase(it);
        auto def = findProduct(open.product);
        const std::string name = def ? def.value()->name : open.product;
        Entity character = kNullEntity;
        if (!m_multiplayer) {
            character = player();
        } else {
            character = characterOf(open.player);
        }
        PurchaseNotice notice;
        notice.prompt = open.id;
        notice.player = open.player;
        notice.ok = outcome.ok;
        if (outcome.ok) {
            notice.text = m_store->test() ? std::format("Test purchase: {} (nothing was charged).", name)
                                          : std::format("You bought {}.", name);
            if (!character.isNull()) {
                m_scripts->purchased(character, open.product);
                flushPhase();
            } else {
                log::warn("{} bought {} but has left the game", open.account, open.product);
            }
        } else {
            notice.text = outcome.message.empty() ? std::format("{} could not be bought.", name) : outcome.message;
        }
        m_notices.push_back(std::move(notice));
    }
}

const std::vector<std::string>* GameSession::tileTags(assets::AssetId tileset, Vec2 tileSize, int tile) const {
    const project::Tileset* t = m_tilesets != nullptr ? m_tilesets->forTexture(tileset, tileSize) : nullptr;
    return t != nullptr ? &t->info(tile).tags : nullptr;
}

std::vector<std::string> GameSession::animationNames() const {
    return m_animations != nullptr ? m_animations->names() : std::vector<std::string>{};
}

int GameSession::findAction(std::string_view name) const {
    const ActionId id = m_actions.find(name);
    return id == kInvalidAction ? -1 : static_cast<int>(id);
}

std::vector<std::string> GameSession::actionNames() const {
    std::vector<std::string> names;
    for (std::size_t i = 0; i < m_actions.size(); ++i) names.emplace_back(m_actions.name(static_cast<ActionId>(i)));
    return names;
}

bool GameSession::actionHeld(int action) const { return m_input.isHeld(static_cast<ActionId>(action)); }
bool GameSession::actionPressed(int action) const { return m_input.wasPressed(static_cast<ActionId>(action)); }
bool GameSession::actionHeldBy(Entity character, int action) const {
    return inputFor(character).isHeld(static_cast<ActionId>(action));
}
bool GameSession::actionPressedBy(Entity character, int action) const {
    return inputFor(character).wasPressed(static_cast<ActionId>(action));
}

void GameSession::addScore(int amount) {
    if (amount == 0) return;
    m_state.score += amount;
    m_events.push_back({GameEvent::Type::ScoreChanged, Guid{}, {}, m_state.score});
}

void GameSession::setObjective(std::string text) {
    if (text == m_state.objective) return;
    m_state.objective = std::move(text);
    m_events.push_back({GameEvent::Type::ObjectiveChanged, Guid{}, m_state.objective, 0});
}

void GameSession::completeLevel(std::string message) {
    if (m_state.levelComplete) return;
    m_state.levelComplete = true;
    m_state.completionMessage = std::move(message);
    m_events.push_back({GameEvent::Type::LevelCompleted, Guid{}, m_state.completionMessage, m_state.score});
}

void GameSession::scriptLog(log::Level level, std::string_view script, std::string_view message) {
    log::write(level, std::format("[{}] {}", script, message));
}

void GameSession::scriptError(const scripting::ScriptError& error) {
    ++m_state.scriptErrors;
    m_state.lastScriptError = error.describe();
    log::error("{}", m_state.lastScriptError);
    if (!error.traceback.empty()) log::debug("Traceback:\n{}", error.traceback);
    m_events.push_back({GameEvent::Type::ScriptError, Guid{}, m_state.lastScriptError, 0});
}

void GameSession::scriptEvent(std::string_view name, std::string_view valueText) {
    m_events.push_back({GameEvent::Type::ScriptEvent, Guid{}, std::format("{}: {}", name, valueText), 0});
}

} // namespace px::runtime
