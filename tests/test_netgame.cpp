// A dedicated server and clients over the loopback network: joining,
// movement, prediction, scripted gameplay through the network, leaving,
// refusal and level restarts.

#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/net/GameClient.hpp"
#include "px/net/ConnectToken.hpp"
#include "px/net/GameServer.hpp"
#include "px/net/Loopback.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/InputScript.hpp"
#include "px/project/Package.hpp"
#include "px/project/SceneFormat.hpp"
#include <filesystem>
#include "px/scene/Services.hpp"

#include <cmath>
#include <fstream>
#include <optional>
#include <stdexcept>

using namespace px;
using namespace px::net;
using namespace px::scene;

namespace {

runtime::LoadedGame loadExample(const std::string& name) {
    DirectoryFileSystem files(std::string(PX_EXAMPLES_DIR) + "/" + name);
    auto game = runtime::loadGame(files);
    if (!game) throw std::runtime_error(game.error().message);
    return std::move(game.value());
}

constexpr std::uint16_t kPort = 7777;

// Runs a server and clients in lockstep over a loopback network.
struct Harness {
    LoopbackNetwork net{7};
    runtime::LoadedGame game;
    std::unique_ptr<GameServer> server;
    std::vector<std::unique_ptr<GameClient>> clients;
    std::vector<std::optional<runtime::InputScriptPlayer>> scripts;
    std::vector<runtime::InputFrame> held; // per client, when no script
    double time = 0.0;

    explicit Harness(runtime::LoadedGame g, ServerOptions options = {}) : game(std::move(g)) {
        auto endpoint = net.listen(kPort);
        if (!endpoint) throw std::runtime_error(endpoint.error().message);
        auto s = GameServer::create(game, std::move(endpoint.value()), options);
        if (!s) throw std::runtime_error(s.error().message);
        server = std::move(s.value());
    }

    GameClient& addClient(const std::string& name, const LinkConditions& link = {},
                          const runtime::LoadedGame* clientGame = nullptr, const std::string& token = {},
                          const std::string& avatar = {}) {
        ClientOptions options;
        options.playerName = name;
        options.token = token;
        options.avatar = avatar;
        auto c = GameClient::create(clientGame != nullptr ? *clientGame : game, net.connect(kPort, link), options);
        if (!c) throw std::runtime_error(c.error().message);
        clients.push_back(std::move(c.value()));
        scripts.emplace_back();
        held.emplace_back();
        return *clients.back();
    }

    void play(std::size_t client, const std::string& scriptText) {
        auto parsed = runtime::InputScript::parse(scriptText, server->session().actions());
        if (!parsed) throw std::runtime_error(parsed.error().message);
        scripts[client].emplace(std::move(parsed.value()));
    }

    void hold(std::size_t client, std::initializer_list<std::string_view> actions) {
        std::uint32_t bits = 0;
        for (auto a : actions) bits |= 1u << server->session().actions().find(a);
        held[client] = runtime::InputFrame{bits, bits & ~held[client].held};
    }

    // One tick of everything (1 / tickRate seconds).
    void step() {
        time += 1.0 / server->tickRate();
        net.setTime(time);
        server->tick();
        for (std::size_t i = 0; i < clients.size(); ++i) {
            GameClient& c = *clients[i];
            c.receive(time);
            runtime::InputFrame frame = held[i];
            if (scripts[i] && c.status() == GameClient::Status::Playing) frame = scripts[i]->next();
            c.tick(frame);
            held[i].pressed = 0;
            c.updateView(time);
        }
    }
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) step();
    }
    void runUntilPlaying() {
        for (int i = 0; i < 600; ++i) {
            bool all = true;
            for (const auto& c : clients) all = all && c->status() == GameClient::Status::Playing;
            if (all) return;
            step();
        }
        throw std::runtime_error("clients did not join");
    }

    Vec2 serverPosition(runtime::PlayerId id) const {
        const Entity e = server->session().characterOf(id);
        return server->session().scene().worldPosition(e);
    }
    // Where client `viewer` shows the character of player `id`.
    std::optional<Vec2> viewPosition(std::size_t viewer, runtime::PlayerId id) {
        Scene& view = clients[viewer]->view();
        for (const Entity e : view.entities()) {
            const auto* p = view.tryGet<Player>(e);
            if (p != nullptr && p->owner == id) return view.worldPosition(e);
        }
        return std::nullopt;
    }
};

bool near(Vec2 a, Vec2 b, float tolerance) { return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance; }

} // namespace

TEST_CASE("Netgame: two players join, move independently and see each other") {
    Harness h(loadExample("platformer"));
    LinkConditions link;
    link.latencyMs = 40;
    GameClient& ada = h.addClient("Ada", link);
    GameClient& bo = h.addClient("Bo", link);
    CHECK(ada.status() == GameClient::Status::Connecting);
    h.runUntilPlaying();
    CHECK(ada.player() != bo.player());
    CHECK(h.server->playerCount() == 2);
    h.run(60); // land and settle
    CHECK(ada.game().players.size() == 2);
    CHECK(ada.game().players[1].name == "Bo");

    const Vec2 adaStart = h.serverPosition(ada.player());
    h.hold(0, {"move_right"});
    h.hold(1, {"jump"});
    h.run(45);
    h.hold(0, {});
    h.hold(1, {});
    h.run(90); // everything arrives and settles

    const Vec2 adaNow = h.serverPosition(ada.player());
    CHECK(adaNow.x > adaStart.x + 40.0f);
    // Ada's own (predicted) view and Bo's (interpolated) view agree with the server.
    const auto adaSeenByAda = h.viewPosition(0, ada.player());
    const auto adaSeenByBo = h.viewPosition(1, ada.player());
    const auto boSeenByAda = h.viewPosition(0, bo.player());
    REQUIRE(adaSeenByAda);
    REQUIRE(adaSeenByBo);
    REQUIRE(boSeenByAda);
    CHECK(near(*adaSeenByAda, adaNow, 0.05f));
    CHECK(near(*adaSeenByBo, adaNow, 0.05f));
    CHECK(near(*boSeenByAda, h.serverPosition(bo.player()), 0.05f));
    // Prediction runs the server's own code: on a steady link it never needs correcting.
    CHECK(ada.stats().corrections == 0);
    CHECK(ada.stats().snapshots > 50);
    CHECK(ada.character() != kNullEntity);
    // The camera follows the own character.
    const Entity cam = ada.view().findByName("Main Camera");
    REQUIRE_FALSE(cam.isNull());
    CHECK(ada.view().get<Camera>(cam).follow == ada.view().get<EntityInfo>(ada.character()).id);
    // Idle snapshots are small: only the animated coins and the 8 drifting clouds change.
    CHECK(h.server->lastSnapshotBytes() < 520);
}

TEST_CASE("Netgame: a networked player completes the top-down level over a lossy link") {
    Harness h(loadExample("topdown"));
    LinkConditions link;
    link.latencyMs = 50;
    link.jitterMs = 10;
    link.lossPercent = 3;
    link.duplicatePercent = 1;
    GameClient& hero = h.addClient("Hero", link);
    h.runUntilPlaying(); // the hero takes the spawn point the route starts from
    GameClient& watcher = h.addClient("Watcher");
    h.runUntilPlaying();
    DirectoryFileSystem files(std::string(PX_EXAMPLES_DIR) + "/topdown/tests");
    auto route = files.readText("full_run.input");
    REQUIRE(route);
    h.play(0, route.value());
    bool complete = false;
    int sparklesSeen = 0; // collected gems spawn a Sparkle prefab on the server (World.spawn)
    bool sparkleVisible = false;
    for (int i = 0; i < 1200 && !complete; ++i) {
        h.step();
        complete = h.server->session().state().levelComplete;
        const bool visible = !watcher.view().findByName("Sparkle").isNull();
        if (visible && !sparkleVisible) ++sparklesSeen;
        sparkleVisible = visible;
    }
    CHECK(complete);
    CHECK(sparklesSeen >= 3); // spawned entities reach the other client, and go away again
    CHECK(h.server->session().state().scriptErrors == 0);
    h.run(30);
    // Both clients were told; gems the hero took are gone from the watcher's view too.
    CHECK(watcher.game().levelComplete);
    CHECK(hero.game().score == h.server->session().state().score);
    CHECK(watcher.view().findByName("Gold Key").isNull());
    CHECK(watcher.view().findByName("Gate").isNull());
    MESSAGE("hero corrections: " << hero.stats().corrections << ", snapshots dropped: "
                                 << hero.stats().snapshotsDropped);
}

TEST_CASE("Netgame: leaving, refusing and restarting") {
    ServerOptions options;
    options.maxPlayers = 2;
    options.restartDelaySeconds = 0.5;
    Harness h(loadExample("topdown"), options);
    GameClient& a = h.addClient("A");
    GameClient& b = h.addClient("B");
    h.runUntilPlaying();
    h.run(10);

    SUBCASE("the server is full") {
        GameClient& c = h.addClient("C");
        h.run(10);
        CHECK(c.status() == GameClient::Status::Disconnected);
        CHECK(c.statusText().find("full") != std::string::npos);
        CHECK(h.server->playerCount() == 2);
    }

    SUBCASE("a different copy of the game is refused") {
        runtime::LoadedGame modified = h.game;
        modified.startScene.get<Transform>(modified.startScene.findByName("Gold Key")).position.x += 1.0f;
        GameClient& c = h.addClient("C", {}, &modified);
        h.run(10);
        CHECK(c.status() == GameClient::Status::Disconnected);
        CHECK(c.statusText().find("different version") != std::string::npos);
    }

    SUBCASE("a player who leaves disappears for the others") {
        CHECK(h.viewPosition(0, b.player()).has_value());
        b.disconnect();
        h.run(20);
        CHECK(h.server->playerCount() == 1);
        CHECK_FALSE(h.viewPosition(0, b.player()).has_value());
        CHECK(a.game().players.size() == 1);
    }

    SUBCASE("the level restarts after it is complete") {
        const std::uint32_t epoch = h.server->epoch();
        h.server->session().scene().get<Transform>(h.server->session().characterOf(a.player())).position =
            h.server->session().scene().worldPosition(h.server->session().scene().findByName("Exit Stairs"));
        h.run(5);
        CHECK(h.server->session().state().levelComplete);
        h.run(20);
        CHECK(a.game().restartTicks >= 0);
        h.run(40);
        CHECK(h.server->epoch() == epoch + 1);
        CHECK_FALSE(h.server->session().state().levelComplete);
        CHECK(h.server->playerCount() == 2);
        h.run(20);
        CHECK_FALSE(a.game().levelComplete);
        CHECK(a.character() != kNullEntity);
        CHECK(b.character() != kNullEntity);
    }

    SUBCASE("garbage from a client gets it disconnected") {
        // A raw endpoint that speaks nonsense after connecting.
        auto rogue = h.net.connect(kPort);
        h.run(2);
        std::vector<NetEvent> events;
        rogue->poll(events);
        const std::vector<std::uint8_t> junk{99, 1, 2, 3};
        CHECK(rogue->send(1, Delivery::Reliable, junk));
        h.run(2);
        events.clear();
        rogue->poll(events);
        bool refused = false;
        for (const auto& e : events) refused = refused || e.type == NetEvent::Type::Disconnected;
        CHECK(refused);
        CHECK(h.server->playerCount() == 2);
    }

    SUBCASE("a silent connection times out") {
        auto silent = h.net.connect(kPort);
        h.run(static_cast<int>(6 * h.server->tickRate()));
        std::vector<NetEvent> events;
        silent->poll(events);
        bool closed = false;
        for (const auto& e : events) closed = closed || (e.type == NetEvent::Type::Disconnected &&
                                                         e.reason == static_cast<std::uint32_t>(DisconnectReason::Timeout));
        CHECK(closed);
    }
}

TEST_CASE("Netgame: platform servers take only valid connect tokens and keep saved data") {
    auto key = crypto::SigningKey::generate();
    auto otherKey = crypto::SigningKey::generate();
    REQUIRE(key.ok());
    REQUIRE(otherKey.ok());
    auto store = std::make_shared<MemoryPlayerStore>();
    runtime::PlayerData saved;
    REQUIRE(saved.set("coins", 5.0).ok());
    store->m_saved["42"] = saved;
    ServerOptions options;
    options.platformKey = key->publicKey;
    options.sessionId = "session1";
    options.playerStore = store;
    options.saveIntervalSeconds = 1.0;
    Harness h(loadExample("platformer"), options);
    int nonce = 0;
    const auto token = [&](const std::string& user, const std::string& name, const std::string& session = "session1",
                           std::int64_t expiresIn = 60, const crypto::SigningKey* signer = nullptr) {
        ConnectToken t{session, user, name, unixTimeNow() + expiresIn, "nonce-" + std::to_string(++nonce) + "-abcdefgh"};
        return signConnectToken(t, signer != nullptr ? *signer : key.value());
    };
    const std::string adaToken = token("42", "Ada");
    GameClient& ada = h.addClient("Somebody Else", {}, nullptr, adaToken);
    GameClient& none = h.addClient("Mallory");
    GameClient& elsewhere = h.addClient("x", {}, nullptr, token("43", "Bob", "session2"));
    GameClient& expired = h.addClient("x", {}, nullptr, token("44", "Cy", "session1", -5));
    GameClient& forged = h.addClient("x", {}, nullptr, token("45", "Dee", "session1", 60, &otherKey.value()));
    GameClient& replay = h.addClient("x", {}, nullptr, adaToken);
    h.run(90);
    REQUIRE(ada.status() == GameClient::Status::Playing);
    CHECK(h.server->clients().size() == 1);
    CHECK(h.server->clients().front().userId == "42");
    CHECK(ada.game().players.front().name == "Ada"); // the token's name, not the one sent
    for (GameClient* refused : {&none, &elsewhere, &expired, &forged, &replay}) {
        CHECK(refused->status() == GameClient::Status::Disconnected);
    }
    CHECK(none.statusText().find("join ticket") != std::string::npos);
    CHECK(elsewhere.statusText().find("another game server") != std::string::npos);
    CHECK(expired.statusText().find("expired") != std::string::npos);
    CHECK(forged.statusText().find("not signed") != std::string::npos);
    const bool replayRefused = replay.statusText().find("already") != std::string::npos;
    CHECK(replayRefused);

    // Ada's saved data was loaded before she joined; collecting coins adds to it.
    const auto* slot = h.server->session().findPlayer(ada.player());
    REQUIRE(slot != nullptr);
    REQUIRE(slot->data.get("coins") != nullptr);
    CHECK(std::get<double>(*slot->data.get("coins")) == 5.0);
    const auto route = readLocalFile(std::string(PX_EXAMPLES_DIR) + "/platformer/tests/full_run.input");
    REQUIRE(route.ok());
    const std::string text(route->begin(), route->end());
    h.play(0, text);
    h.run(1100);
    const int collected = h.server->session().state().score; // each coin is worth 1
    CHECK(collected >= 5);
    CHECK(store->saves >= 1); // saved while playing
    CHECK(std::get<double>(*store->m_saved["42"].get("coins")) == 5.0 + collected);

    // Leaving saves one last time.
    ada.disconnect();
    h.run(20);
    CHECK(store->finalSaves == 1);
    CHECK(h.server->playerCount() == 0);
}

TEST_CASE("Netgame: saved data that cannot be loaded keeps the player out") {
    struct FailingStore final : IPlayerStore {
        void beginLoad(const std::string&) override {}
        std::optional<Result<runtime::PlayerData>> takeLoaded(const std::string&) override {
            return Result<runtime::PlayerData>(makeError(ErrorCode::IoError, "platform down"));
        }
        void save(const std::string&, const runtime::PlayerData&, bool) override { ++saves; }
        void release(const std::string&) override { ++releases; }
        void flush(double) override {}
        int saves = 0;
        int releases = 0;
    };
    auto key = crypto::SigningKey::generate();
    REQUIRE(key.ok());
    auto store = std::make_shared<FailingStore>();
    ServerOptions options;
    options.platformKey = key->publicKey;
    options.sessionId = "s";
    options.playerStore = store;
    Harness h(loadExample("topdown"), options);
    ConnectToken t{"s", "7", "Eve", unixTimeNow() + 60, "abcdefghijk"};
    GameClient& eve = h.addClient("Eve", {}, nullptr, signConnectToken(t, key.value()));
    h.run(60);
    CHECK(eve.status() == GameClient::Status::Disconnected);
    CHECK(eve.statusText().find("nothing was lost") != std::string::npos);
    CHECK(store->saves == 0); // never overwrite data that was not loaded
    CHECK(store->releases == 1);
}

TEST_CASE("Netgame: sounds and music reach the players they are for, in step with the view") {
    runtime::LoadedGame game = loadExample("platformer");
    const assets::AssetId beep{Guid(0x50000000u, 1)};
    const assets::AssetId song{Guid(0x50000000u, 2)};
    REQUIRE(game.manifest.assets.add({beep, assets::AssetType::Sound, "Beep", "sounds/beep.wav"}));
    REQUIRE(game.manifest.assets.add({song, assets::AssetType::Sound, "Song", "sounds/song.ogg"}));
    auto scripts = std::make_shared<scripting::ScriptLibrary>(*game.scripts);
    const assets::AssetId jukebox{Guid(0x5c000000u, 99)};
    REQUIRE(scripts->add(jukebox, "scripts/jukebox.luau", R"lua(
        local S = {}
        local done = false
        function S:Tick()
            if done or Players.count() < 2 then return end
            done = true
            local players = Players.getAll()
            Sound.play("Beep")                           -- everyone
            Sound.playFor(players[1], "Beep", 0.5)       -- only the first player
            players[1]:playSound("Beep", 1, 2)           -- from the first player's character
            Sound.playAt("Beep", Vec2(100, 50), 0.25)    -- at a place in the world
            Sound.playMusic("Song", 0.6, 1)
            Sound.playMusicFor(players[2], "Beep", 1, 0) -- the second player hears their own
        end
        return S
    )lua"));
    game.scripts = scripts;
    const Entity box = game.startScene.createEntity("Jukebox");
    game.startScene.set(box, Transform{});
    game.startScene.set(box, Scripts{{AttachedScript{jukebox, {}}}});

    Harness h(std::move(game));
    LinkConditions link;
    link.latencyMs = 30;
    GameClient& ada = h.addClient("Ada", link);
    GameClient& bo = h.addClient("Bo", link);
    h.runUntilPlaying();
    std::vector<runtime::SoundEvent> heardByAda;
    std::vector<runtime::SoundEvent> heardByBo;
    for (int i = 0; i < 120; ++i) {
        h.step();
        for (auto& s : ada.takeSounds()) heardByAda.push_back(s);
        for (auto& s : bo.takeSounds()) heardByBo.push_back(s);
    }
    CHECK(h.server->session().state().scriptErrors == 0);

    REQUIRE(heardByAda.size() == 4);
    REQUIRE(heardByBo.size() == 3);
    const Guid adaCharacter = ada.view().get<EntityInfo>(ada.character()).id;
    // Ada hears her own character's sound first: it is not held back for the view.
    CHECK(heardByAda[0].entity == adaCharacter);
    CHECK(heardByAda[0].pitch == 2.0f);
    REQUIRE(heardByAda[0].position);
    int forAdaOnly = 0;
    for (const auto& s : heardByAda) forAdaOnly += s.volume == 0.5f ? 1 : 0;
    CHECK(forAdaOnly == 1);
    for (const auto& s : heardByBo) CHECK(s.volume != 0.5f);
    // Bo hears Ada's character's sound from where Ada's character is in his view.
    bool fromAda = false;
    for (const auto& s : heardByBo) {
        if (s.entity.isNil()) continue;
        fromAda = true;
        bool known = false;
        for (const Entity e : bo.view().entities()) known = known || bo.view().get<EntityInfo>(e).id == s.entity;
        CHECK(known);
    }
    CHECK(fromAda);
    bool placed = false;
    for (const auto& s : heardByBo) placed = placed || (s.position && *s.position == Vec2{100, 50} && s.volume == 0.25f);
    CHECK(placed);

    // Music: everyone's for Ada, Bo's own for Bo.
    CHECK(ada.music().sound == song);
    CHECK(ada.music().volume == doctest::Approx(0.6f));
    CHECK(bo.music().sound == beep);
    CHECK(bo.music().fadeSeconds == 0.0f);
}

TEST_CASE("Netgame: the own avatar walks, turns and stops at once, not when the server's snapshot comes") {
    runtime::LoadedGame game = loadExample("platformer");
    for (const Entity e : game.startScene.entities()) {
        if (game.startScene.tryGet<Player>(e) != nullptr) game.startScene.set<Avatar>(e);
    }
    Harness h(game);
    LinkConditions slow;
    slow.latencyMs = 80; // 160 ms there and back, plus the view's delay
    GameClient& ada = h.addClient("Ada", slow);
    h.runUntilPlaying();
    h.run(30); // lands
    const auto own = [&]() -> const Avatar& { return ada.view().get<Avatar>(ada.character()); };
    REQUIRE(own().pose == 0);
    h.hold(0, {"move_right"});
    h.run(2);
    CHECK(own().pose == 1); // walking the moment it moves
    CHECK(own().facing == "right");
    // The walk goes through its four frames in order, without starting over.
    std::vector<int> frames;
    for (int i = 0; i < 40; ++i) {
        h.step();
        CHECK(own().pose == 1);
        if (frames.empty() || frames.back() != own().frame) frames.push_back(own().frame);
    }
    REQUIRE(frames.size() >= 4);
    for (std::size_t i = 1; i < frames.size(); ++i) CHECK(frames[i] == (frames[i - 1] + 1) % 4);
    h.hold(0, {"move_left"});
    h.run(8);
    CHECK(own().facing == "left");
    h.hold(0, {});
    h.run(12);
    CHECK(own().pose == 0); // stopped (it slows down for a few ticks)
}

TEST_CASE("Netgame: players wear their avatars, from their Hello or their platform ticket") {
    // The platformer with an Avatar on its player (docs/avatars.md).
    runtime::LoadedGame game = loadExample("platformer");
    for (const Entity e : game.startScene.entities()) {
        if (game.startScene.tryGet<Player>(e) != nullptr) game.startScene.set<Avatar>(e);
    }
    auto key = crypto::SigningKey::generate();
    REQUIRE(key.ok());
    ServerOptions options;
    options.platformKey = key->publicKey;
    options.sessionId = "s1";
    {
        // Without a platform: the look from the Hello (unknown items dropped).
        Harness h(game);
        GameClient& ada = h.addClient("Ada", {}, nullptr, {}, "s3;hair_spiky_black;hat_crown;not_an_item");
        GameClient& bo = h.addClient("Bo");
        h.runUntilPlaying();
        h.hold(0, {"move_right"});
        h.run(40);
        const auto lookOf = [&](std::size_t viewer, runtime::PlayerId id) -> const Avatar* {
            Scene& view = h.clients[viewer]->view();
            for (const Entity e : view.entities()) {
                const auto* p = view.tryGet<Player>(e);
                if (p != nullptr && p->owner == id) return view.tryGet<Avatar>(e);
            }
            return nullptr;
        };
        const Avatar* adaSeenByBo = lookOf(1, ada.player());
        REQUIRE(adaSeenByBo != nullptr);
        CHECK(adaSeenByBo->look == "s3;hair_spiky_black;hat_crown");
        CHECK(adaSeenByBo->pose == 1); // walking, seen by the other player
        CHECK(adaSeenByBo->facing == "right");
        const Avatar* boSeenByAda = lookOf(0, bo.player());
        REQUIRE(boSeenByAda != nullptr);
        CHECK(boSeenByAda->look.empty()); // no look given: the game's (the default)
    }
    // On a platform server the ticket's look counts, not the Hello's.
    Harness h(game, options);
    ConnectToken t{"s1", "42", "Ada", unixTimeNow() + 60, "nonce-avatar-abcdefgh", "s1;face_grin;shirt_suit"};
    GameClient& ada = h.addClient("Ada", {}, nullptr, signConnectToken(t, key.value()), "s9;hat_crown");
    h.runUntilPlaying();
    h.run(10);
    const Entity character = h.server->session().characterOf(ada.player());
    REQUIRE_FALSE(character.isNull());
    CHECK(h.server->session().scene().get<Avatar>(character).look == "s1;face_grin;shirt_suit");
}

TEST_CASE("Netgame: the store asks the player over the network; their yes runs Purchased on the server") {
    runtime::LoadedGame game = loadExample("topdown");
    game.manifest.products = {{"vip", "VIP", "A golden name", 100, project::ProductKind::Pass}};
    auto scripts = std::make_shared<scripting::ScriptLibrary>(*game.scripts);
    const assets::AssetId shopId{Guid(0x5701, 1)};
    REQUIRE(scripts->add(shopId, "scripts/shop.luau", R"lua(
        local Shop = {}
        function Shop:PlayerJoined(player) Store.prompt(player, "vip") end
        function Shop:Purchased(player, product)
            Game.setObjective("bought " .. product .. " " .. tostring(Store.owns(player, product)))
        end
        return Shop
    )lua").ok());
    game.scripts = scripts;
    Scripts attached;
    attached.items.push_back({shopId, {}});
    game.startScene.set(game.startScene.createEntity("Shop"), attached);

    auto store = std::make_shared<runtime::MemoryStore>();
    ServerOptions options;
    options.store = store;
    Harness h(game, options);
    GameClient& ada = h.addClient("Ada");
    GameClient& bob = h.addClient("Bob");
    h.runUntilPlaying();
    h.run(10);
    auto adaPrompts = ada.takeStorePrompts();
    auto bobPrompts = bob.takeStorePrompts();
    REQUIRE(adaPrompts.size() == 1);
    REQUIRE(bobPrompts.size() == 1);
    CHECK(adaPrompts[0].name == "VIP");
    CHECK(adaPrompts[0].price == 100);
    CHECK(adaPrompts[0].test);
    CHECK_FALSE(adaPrompts[0].consumable);
    // Bob says no; Ada says yes. Bob answering Ada's question does nothing.
    bob.answerStore(adaPrompts[0].prompt, true);
    bob.answerStore(bobPrompts[0].prompt, false);
    h.run(5);
    CHECK(store->purchases() == 0);
    ada.answerStore(adaPrompts[0].prompt, true);
    h.run(10);
    CHECK(store->purchases() == 1);
    CHECK(h.server->session().state().objective == "bought vip true");
    auto results = ada.takeStoreResults();
    REQUIRE(results.size() == 1);
    CHECK(results[0].ok);
    CHECK(results[0].text == "Test purchase: VIP (nothing was charged).");
    CHECK(bob.takeStoreResults().empty());
}

TEST_CASE("Netgame: client scripts run on each player's computer; teams; messages both ways; the loading screen") {
    runtime::LoadedGame game = loadExample("topdown");
    auto scripts = std::make_shared<scripting::ScriptLibrary>(*game.scripts);
    const auto add = [&](std::uint64_t n, const std::string& path, std::string_view source) {
        const assets::AssetId id{Guid(0x5c11, n)};
        if (auto ok = scripts->add(id, path, source); !ok) throw std::runtime_error(ok.error().message);
        return id;
    };
    const auto rules = add(1, "scripts/rules.luau", R"lua(
        local R = {}
        function R:Start()
            Events.onPlayer("hello", function(player, text)
                Events.toPlayer(player, "welcome", player.team .. " " .. text)
                Events.toAllPlayers("joined", player.playerName)
            end)
        end
        return R
    )lua");
    const auto status = add(2, "scripts/status.luau", R"lua(
        local S = {}
        function S:Start()
            self.joined = 0
            Events.onServer("welcome", function(text) self.entity.text = "Team " .. text end)
            Events.onServer("joined", function(name) self.joined = self.joined + 1 end)
            Events.toServer("hello", Players.localPlayer().playerName)
        end
        function S:Tick() if self.joined >= 2 then self.entity.visible = false end end
        return S
    )lua");
    const auto loader = add(3, "scripts/loader.luau", R"lua(
        local L = {}
        function L:Start() self.entity.text = "Loading... " .. tostring(Game.isLoaded()) end
        return L
    )lua");
    game.scripts = scripts;
    Scene& sc = game.startScene;
    for (const char* name : {"Red", "Blue"}) {
        const Entity team = sc.createEntity(name, findService(sc, ServiceKind::Teams));
        sc.set(team, Team{});
    }
    const Entity rulesItem = sc.createEntity("Rules", findService(sc, ServiceKind::ServerScripts));
    sc.set(rulesItem, Scripts{{AttachedScript{rules, {}}}});
    const auto screenText = [&](const char* name, ServiceKind where, assets::AssetId script) {
        const Entity e = sc.createEntity(name, findService(sc, where));
        sc.set(e, Transform{{8, 8}});
        Text text;
        text.screen = true;
        sc.set(e, text);
        sc.set(e, Scripts{{AttachedScript{script, {}}}});
    };
    screenText("Status", ServiceKind::PlayerScreen, status);
    screenText("Loading", ServiceKind::LoadsFirst, loader);

    Harness h(game);
    GameClient& ada = h.addClient("Ada");
    GameClient& bo = h.addClient("Bo");
    // The server has no player's own items; each player's computer runs them.
    const Scene& server = h.server->session().scene();
    CHECK_FALSE(server.hasChildren(findService(server, ServiceKind::PlayerScreen)));
    CHECK(server.findByName("Status").isNull());
    REQUIRE(ada.clientScripts() != nullptr);
    h.step();
    // While it connects, only the loading screen runs.
    CHECK_FALSE(ada.loaded());
    CHECK(ada.view().get<Text>(ada.view().findByName("Loading")).text == "Loading... false");
    CHECK(ada.view().get<Text>(ada.view().findByName("Status")).text != "Team Red Ada");
    h.runUntilPlaying();
    h.run(20);
    CHECK(ada.loaded());
    const Entity adaStatus = ada.view().findByName("Status");
    const Entity boStatus = bo.view().findByName("Status");
    REQUIRE_FALSE(adaStatus.isNull());
    REQUIRE_FALSE(boStatus.isNull());
    CHECK(ada.view().get<Text>(adaStatus).text == "Team Red Ada");
    CHECK(bo.view().get<Text>(boStatus).text == "Team Blue Bo");
    // Both heard both joins (toAllPlayers) and hid their status.
    CHECK_FALSE(ada.view().get<Text>(adaStatus).visible);
    CHECK_FALSE(bo.view().get<Text>(boStatus).visible);
    // Teams reach the players' views with the characters.
    const Entity adaCharacter = ada.character();
    REQUIRE_FALSE(adaCharacter.isNull());
    CHECK(ada.view().get<Player>(adaCharacter).team == "Red");
    CHECK(h.server->session().state().scriptErrors == 0);
    CHECK(ada.clientScripts()->errorCount() == 0);
}

TEST_CASE("Netgame: a stick's push reaches the server; vibrations reach the player they are for") {
    runtime::LoadedGame game = loadExample("topdown");
    auto scripts = std::make_shared<scripting::ScriptLibrary>(*game.scripts);
    const auto add = [&](std::uint64_t n, const std::string& path, std::string_view source) {
        const assets::AssetId id{Guid(0x5c12, n)};
        if (auto ok = scripts->add(id, path, source); !ok) throw std::runtime_error(ok.error().message);
        return id;
    };
    // The server: a player pushing right more than a little feels it.
    const auto rules = add(1, "scripts/rumble.luau", R"lua(
        local R = {}
        function R:Tick()
            for _, p in Players.getAll() do
                local m = Input.moveVector(p)
                if m.x > 0.3 then Input.vibrate(0.7, 0.2, p) end
                assert(m.x >= 0 and m.x <= 1)
            end
        end
        return R
    )lua");
    // Each player's computer: a buzz at the start, for that player only.
    const auto hello = add(2, "scripts/hello.luau", R"lua(
        local H = {}
        function H:Start() Input.vibrate(0.3, 0.05) end
        return H
    )lua");
    game.scripts = scripts;
    Scene& sc = game.startScene;
    const Entity rulesItem = sc.createEntity("Rumble", findService(sc, ServiceKind::ServerScripts));
    sc.set(rulesItem, Scripts{{AttachedScript{rules, {}}}});
    const Entity helloItem = sc.createEntity("Hello", findService(sc, ServiceKind::PlayerScreen));
    sc.set(helloItem, Scripts{{AttachedScript{hello, {}}}});

    Harness h(game);
    GameClient& ada = h.addClient("Ada");
    GameClient& bo = h.addClient("Bo");
    h.runUntilPlaying();
    h.run(5);
    const auto adaStart = ada.takeVibrations();
    const auto boStart = bo.takeVibrations();
    REQUIRE(adaStart.size() == 1); // the client script's, on her own computer
    CHECK(adaStart[0].strength == doctest::Approx(0.3f));
    CHECK(boStart.size() == 1);

    // Ada pushes her stick most of the way right: her character walks there,
    // and only she feels the server's vibration.
    const Vec2 before = h.serverPosition(ada.player());
    h.held[0].setMove({0.6f, 0.0f});
    h.run(30);
    CHECK(h.serverPosition(ada.player()).x > before.x + 10.0f);
    const auto felt = ada.takeVibrations();
    REQUIRE_FALSE(felt.empty());
    CHECK(felt.size() <= 8); // one a tick at most, and a short queue
    CHECK(felt[0].strength == doctest::Approx(0.7f).epsilon(0.01));
    CHECK(felt[0].seconds == doctest::Approx(0.2f));
    CHECK(bo.takeVibrations().empty());
    // A gentle push (walking slowly) does not.
    h.held[0].setMove({0.2f, 0.0f});
    h.run(10);
    (void)ada.takeVibrations();
    h.run(10);
    CHECK(ada.takeVibrations().empty());
    CHECK(h.server->session().state().scriptErrors == 0);
    CHECK(ada.clientScripts()->errorCount() == 0);
}

TEST_CASE("Netgame: script messages on the wire keep to their limits") {
    scripting::RemoteMessage m{"score", scene::ScriptValue{Vec2{1.5f, -2.0f}}};
    auto back = decodeScriptMessage(encodeScriptMessage(MessageType::ToPlayer, m), MessageType::ToPlayer);
    REQUIRE(back.ok());
    CHECK(back->name == "score");
    CHECK(std::get<Vec2>(*back->value) == Vec2{1.5f, -2.0f});
    for (const scene::ScriptValue& v : {scene::ScriptValue{2.25}, scene::ScriptValue{true}, scene::ScriptValue{std::string("hi")}}) {
        auto again = decodeScriptMessage(encodeScriptMessage(MessageType::ToServer, {"x", v}), MessageType::ToServer);
        REQUIRE(again.ok());
        CHECK(*again->value == v);
    }
    auto empty = decodeScriptMessage(encodeScriptMessage(MessageType::ToServer, {"ping", std::nullopt}), MessageType::ToServer);
    REQUIRE(empty.ok());
    CHECK_FALSE(empty->value.has_value());
    // Too long a text, or the wrong direction, is refused.
    const auto tooLong = encodeScriptMessage(MessageType::ToServer, {"x", scene::ScriptValue{std::string(1001, 'a')}});
    CHECK_FALSE(decodeScriptMessage(tooLong, MessageType::ToServer).ok());
    CHECK_FALSE(decodeScriptMessage(encodeScriptMessage(MessageType::ToServer, m), MessageType::ToPlayer).ok());
    auto nan = encodeScriptMessage(MessageType::ToServer, {"x", scene::ScriptValue{std::nan("")}});
    CHECK_FALSE(decodeScriptMessage(nan, MessageType::ToServer).ok());
}

TEST_CASE("Netgame: the players' download has no server scripts, and its players join a server with the full game") {
    // A game folder: the top-down example plus a server script, a server-only
    // object with a script, and a client script on the player's screen.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "px_player_package";
    std::filesystem::remove_all(dir);
    std::filesystem::copy(std::string(PX_EXAMPLES_DIR) + "/topdown", dir, std::filesystem::copy_options::recursive);
    auto full = project::collectPackage(dir);
    REQUIRE(full.ok());
    runtime::LoadedGame fullGame;
    {
        auto files = full->toFileSystem();
        auto manifest = project::loadProjectManifest(*files);
        REQUIRE(manifest.ok());
        const auto addScript = [&](std::uint64_t n, const std::string& path, std::string_view source) {
            const assets::AssetId id{Guid(0x9a11, n)};
            REQUIRE(manifest->assets.add({id, assets::AssetType::Script, path.substr(8, path.size() - 13), path,
                                          assets::TextureFilter::Nearest}).ok());
            REQUIRE(files->writeText(path, std::string(source)).ok());
            return id;
        };
        const auto secret = addScript(1, "scripts/secret.luau", R"lua(
            local S = {}
            function S:Start() Events.onPlayer("hi", function(p) Events.toPlayer(p, "answer", "the secret is 42") end) end
            return S
        )lua");
        const auto vaultScript = addScript(2, "scripts/vault_thing.luau", "return {}");
        const auto screen = addScript(3, "scripts/screen.luau", R"lua(
            local S = {}
            function S:Start()
                Events.onServer("answer", function(text) self.entity.text = text end)
                Events.toServer("hi")
            end
            return S
        )lua");
        auto scene = project::loadScene(*files, manifest.value(), manifest->startScene);
        REQUIRE(scene.ok());
        Scene& sc = scene.value();
        const Entity rules = sc.createEntity("Secret Rules", findService(sc, ServiceKind::ServerScripts));
        sc.set(rules, Scripts{{AttachedScript{secret, {}}}});
        const Entity thing = sc.createEntity("Vault Thing", findService(sc, ServiceKind::ServerVault));
        sc.set(thing, Scripts{{AttachedScript{vaultScript, {}}}});
        const Entity label = sc.createEntity("Answer", findService(sc, ServiceKind::PlayerScreen));
        sc.set(label, Transform{{8, 8}});
        Text text;
        text.screen = true;
        sc.set(label, text);
        sc.set(label, Scripts{{AttachedScript{screen, {}}}});
        const auto* sceneEntry = manifest->assets.find(manifest->startScene);
        REQUIRE(sceneEntry != nullptr);
        REQUIRE(files->writeText(sceneEntry->path, project::serializeScene(sc)).ok());
        REQUIRE(files->writeText("project.json", project::serializeProjectManifest(manifest.value())).ok());
        full = project::collectPackage(*files);
        REQUIRE(full.ok());
        auto loaded = runtime::loadGame(*files);
        REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
        fullGame = std::move(loaded.value());
    }
    auto player = project::playerPackage(full.value());
    REQUIRE_MESSAGE(player.ok(), (player.ok() ? "" : player.error().message));
    // Server code is gone: its files, and every trace of it in the scene.
    CHECK(full->find("scripts/secret.luau") != nullptr);
    CHECK(player->find("scripts/secret.luau") == nullptr);
    CHECK(player->find("scripts/vault_thing.luau") == nullptr);
    CHECK(player->find("scripts/screen.luau") != nullptr);
    std::size_t serverScriptsBefore = 0;
    for (const auto& f : full->files) serverScriptsBefore += f.path.ends_with(".luau") ? 1 : 0;
    std::size_t scriptsAfter = 0;
    for (const auto& f : player->files) scriptsAfter += f.path.ends_with(".luau") ? 1 : 0;
    CHECK(scriptsAfter == 1); // the example's World scripts run on the server too
    CHECK(serverScriptsBefore > 3);
    std::string allText;
    for (const auto& f : player->files) {
        if (f.path.ends_with(".json")) allText.append(f.data.begin(), f.data.end());
    }
    CHECK(allText.find("Secret Rules") == std::string::npos);
    CHECK(allText.find("Vault Thing") == std::string::npos);
    CHECK(allText.find("secret.luau") == std::string::npos);
    auto playerFiles = player->toFileSystem();
    auto playerGame = runtime::loadGame(*playerFiles);
    REQUIRE_MESSAGE(playerGame.ok(), (playerGame.ok() ? "" : playerGame.error().message));

    // The players' copy shows the same world: it joins a server running the full game.
    Harness h(std::move(fullGame));
    GameClient& ada = h.addClient("Ada", {}, &playerGame.value());
    h.runUntilPlaying();
    h.run(20);
    const Entity answer = ada.view().findByName("Answer");
    REQUIRE_FALSE(answer.isNull());
    CHECK(ada.view().get<Text>(answer).text == "the secret is 42");
    CHECK(ada.view().findByName("Secret Rules").isNull());
    std::filesystem::remove_all(dir);
}

namespace {
struct RecordedReports final : runtime::IChatReports {
    void report(runtime::ChatReport r) override { reports.push_back(std::move(r)); }
    std::vector<runtime::ChatReport> reports;
};
} // namespace

TEST_CASE("Netgame: chat reaches everyone but those who blocked each other; refusals and reports come back") {
    auto key = crypto::SigningKey::generate();
    REQUIRE(key.ok());
    auto reports = std::make_shared<RecordedReports>();
    ServerOptions options;
    options.platformKey = key->publicKey;
    options.sessionId = "chat";
    options.chatReports = reports;
    options.blockedWords = "sneaky\n";
    Harness h(loadExample("topdown"), options);
    int nonce = 0;
    const auto token = [&](const std::string& user, const std::string& name, std::vector<std::string> blocked = {}) {
        ConnectToken t{"chat", user, name, unixTimeNow() + 60, "nonce-" + std::to_string(++nonce) + "-abcdefgh"};
        t.blocked = std::move(blocked);
        return signConnectToken(t, key.value());
    };
    GameClient& ada = h.addClient("x", {}, nullptr, token("1", "Ada", {"3"})); // Ada blocked Cy
    GameClient& bo = h.addClient("x", {}, nullptr, token("2", "Bo"));
    GameClient& cy = h.addClient("x", {}, nullptr, token("3", "Cy"));
    h.runUntilPlaying();
    h.run(10);
    const auto texts = [](GameClient& c) {
        std::vector<std::string> out;
        for (const auto& line : c.takeChat()) out.push_back(line.name + ": " + line.text);
        return out;
    };
    (void)texts(ada);
    (void)texts(bo);
    (void)texts(cy);

    bo.say("hi all, a sneaky hello");
    cy.say("hello from Cy");
    h.run(10);
    CHECK(texts(ada) == std::vector<std::string>{"Bo: hi all, a ###### hello"}); // nothing from Cy
    CHECK(texts(bo) == std::vector<std::string>{"Bo: hi all, a ###### hello", "Cy: hello from Cy"});
    CHECK(texts(cy) == std::vector<std::string>{"Bo: hi all, a ###### hello", "Cy: hello from Cy"}); // nor Ada's to Cy

    // Too fast: past three in five seconds (his "hi all" counts), a note comes back only to the speaker.
    for (int i = 0; i < 4; ++i) bo.say("spam " + std::to_string(i));
    h.run(10);
    int notes = 0;
    std::vector<std::string> said;
    for (const auto& line : bo.takeChat()) {
        if (line.kind == runtime::ChatKind::Notice) {
            ++notes;
            CHECK(line.text == "Wait a moment before you say more");
        } else {
            said.push_back(line.text);
        }
    }
    CHECK(notes == 2);
    CHECK(said == std::vector<std::string>{"spam 0", "spam 1"});
    CHECK(texts(ada) == std::vector<std::string>{"Bo: spam 0", "Bo: spam 1"});

    // Ada reports Bo: the server adds what Bo really said.
    ada.reportChat(bo.player(), "rude");
    h.run(10);
    REQUIRE(reports->reports.size() == 1);
    const auto& r = reports->reports.front();
    CHECK(r.reporterAccount == "1");
    CHECK(r.reportedAccount == "2");
    CHECK(r.reportedName == "Bo");
    CHECK(r.reason == "rude");
    CHECK(r.said == std::vector<std::string>{"hi all, a ###### hello", "spam 0", "spam 1"});
    const auto adaLines = ada.takeChat();
    REQUIRE(adaLines.size() == 1);
    CHECK(adaLines[0].text == "Thank you. Your report about Bo went to the moderators.");
}

TEST_CASE("Netgame: join tokens carry the accounts a player blocked") {
    auto key = crypto::SigningKey::generate();
    REQUIRE(key.ok());
    ConnectToken t{"s", "7", "Eve", unixTimeNow() + 60, "abcdefghijk"};
    t.avatar = "skin_2";
    t.blocked = {"12", "345"};
    auto back = verifyConnectToken(signConnectToken(t, key.value()), key->publicKey, unixTimeNow());
    REQUIRE_MESSAGE(back.ok(), (back.ok() ? "" : back.error().message));
    CHECK(back->blocked == std::vector<std::string>{"12", "345"});
    CHECK(back->avatar == "skin_2");
    // At most 40 are written, and a long list still fits in a Hello.
    for (int i = 0; i < 60; ++i) t.blocked.push_back(std::to_string(100000000000 + i));
    const std::string longToken = signConnectToken(t, key.value());
    CHECK(longToken.size() <= kMaxConnectTokenLength);
    auto trimmed = verifyConnectToken(longToken, key->publicKey, unixTimeNow());
    REQUIRE(trimmed.ok());
    CHECK(trimmed->blocked.size() == kMaxTokenBlocks);
}

TEST_CASE("Netgame: a player whose connection is lost keeps their place and comes back to it") {
    Harness h(loadExample("topdown"));
    GameClient& ada = h.addClient("Ada");
    GameClient& bo = h.addClient("Bo");
    h.runUntilPlaying();
    const runtime::PlayerId id = ada.player();
    const std::string key = ada.resumeKey();
    CHECK_FALSE(key.empty());
    h.hold(0, {"move_right"});
    h.run(30);
    h.hold(0, {});
    h.run(10);
    const Vec2 before = h.serverPosition(id);

    // The connection breaks: the server keeps Ada's place, shown as away.
    ada.dropConnection("test: the phone went into a tunnel");
    CHECK(ada.status() == GameClient::Status::Disconnected);
    CHECK(ada.canReconnect());
    h.run(30);
    CHECK(h.server->playerCount() == 2);
    REQUIRE(h.server->session().findPlayer(id) != nullptr);
    CHECK(h.server->session().findPlayer(id)->away);
    const auto clients = h.server->clients();
    CHECK(std::any_of(clients.begin(), clients.end(), [&](const ServerClientInfo& c) { return c.player == id && c.away; }));
    bool boSeesAway = false;
    for (const auto& p : bo.game().players) boSeesAway = boSeesAway || (p.id == id && p.away);
    CHECK(boSeesAway);
    CHECK(bo.game().players.size() == 2);

    // Ada connects again: the same player, where she was.
    ada.reconnect(h.net.connect(kPort));
    for (int i = 0; i < 300 && ada.status() != GameClient::Status::Playing; ++i) h.step();
    REQUIRE(ada.status() == GameClient::Status::Playing);
    CHECK(ada.resumed());
    CHECK(ada.player() == id);
    CHECK(ada.reconnects() == 1);
    CHECK(ada.resumeKey() == key);
    CHECK_FALSE(h.server->session().findPlayer(id)->away);
    CHECK(near(h.serverPosition(id), before, 1.0f));
    h.run(30);
    REQUIRE(ada.predictedPosition().has_value());
    CHECK(near(*ada.predictedPosition(), before, 2.0f));
    // And she moves again.
    h.hold(0, {"move_down"});
    h.run(30);
    CHECK(h.serverPosition(id).y > before.y + 10.0f);
    CHECK(h.server->playerCount() == 2);
}

TEST_CASE("Netgame: a kept place ends after the hold; a new connection takes over an old one; away") {
    ServerOptions options;
    options.holdSeconds = 1.0;
    Harness h(loadExample("topdown"), options);
    GameClient& ada = h.addClient("Ada");
    GameClient& bo = h.addClient("Bo");
    h.runUntilPlaying();
    const runtime::PlayerId adaId = ada.player();

    // Away: the app went to the background.
    ada.setAway(true);
    h.run(10);
    CHECK(h.server->session().findPlayer(adaId)->away);
    bool seen = false;
    for (const Entity e : bo.view().entities()) {
        const auto* p = bo.view().tryGet<Player>(e);
        if (p != nullptr && p->owner == adaId) seen = p->away;
    }
    CHECK(seen); // Player.away reaches the other players
    ada.setAway(false);
    h.run(10);
    CHECK_FALSE(h.server->session().findPlayer(adaId)->away);

    // A second connection with Ada's key (her phone changed networks before
    // the server noticed the old one was gone) takes over her place.
    ClientOptions again;
    again.playerName = "Ada";
    again.resumeKey = ada.resumeKey();
    auto replacement = GameClient::create(h.game, h.net.connect(kPort), again);
    REQUIRE(replacement.ok());
    GameClient& ada2 = *replacement.value();
    for (int i = 0; i < 300 && ada2.status() != GameClient::Status::Playing; ++i) {
        h.step();
        ada2.receive(h.time);
        ada2.tick({});
    }
    REQUIRE(ada2.status() == GameClient::Status::Playing);
    CHECK(ada2.player() == adaId);
    CHECK(ada2.resumed());
    h.run(10);
    CHECK(ada.status() == GameClient::Status::Disconnected);
    CHECK_FALSE(ada.canReconnect()); // the old connection was closed on purpose
    CHECK(h.server->playerCount() == 2);

    // Bo's connection breaks and he does not come back within the hold: his place goes.
    const runtime::PlayerId boId = bo.player();
    bo.dropConnection("test");
    for (int i = 0; i < 30; ++i) {
        h.step();
        ada2.receive(h.time);
        ada2.tick({});
    }
    CHECK(h.server->playerCount() == 2);
    for (int i = 0; i < 60; ++i) {
        h.step();
        ada2.receive(h.time);
        ada2.tick({});
    }
    CHECK(h.server->playerCount() == 1);
    CHECK(h.server->session().findPlayer(boId) == nullptr);
    // Coming back now is joining as someone new.
    bo.reconnect(h.net.connect(kPort));
    for (int i = 0; i < 300 && bo.status() != GameClient::Status::Playing; ++i) {
        h.step();
        ada2.receive(h.time);
        ada2.tick({});
    }
    REQUIRE(bo.status() == GameClient::Status::Playing);
    CHECK_FALSE(bo.resumed());
    CHECK(h.server->playerCount() == 2);

    // A player who leaves (goodbye) keeps no place.
    ada2.disconnect();
    for (int i = 0; i < 10; ++i) h.step();
    CHECK(h.server->playerCount() == 1);
}

TEST_CASE("Netgame: round characters are predicted on turned ground; everyone sees bodies roll") {
    // A place of our own: a hero with a round collider, a hill, a turned plank, a ball.
    runtime::LoadedGame game = loadExample("platformer");
    Scene scene;
    const auto put = [&](const char* name, Vec2 at, float turned) {
        const Entity e = scene.createEntity(name);
        scene.set(e, Transform{at, turned});
        return e;
    };
    const Entity floor = put("Floor", {500, 210}, 0.0f);
    scene.set(floor, BoxCollider{{1200, 20}});
    const Entity hill = put("Hill", {0, 0}, 0.0f);
    scene.set(hill, PolygonCollider{{{200, 200}, {280, 160}, {330, 160}, {400, 200}}});
    const Entity plank = put("Plank", {470, 190}, -25.0f);
    scene.set(plank, BoxCollider{{80, 10}});
    const Entity slope = put("Slope", {0, 0}, 0.0f);
    scene.set(slope, PolygonCollider{{{700, 200}, {700, 120}, {800, 200}}});
    const Entity ball = put("Ball", {704, 100}, 0.0f);
    scene.set(ball, CircleCollider{8.0f});
    scene.set(ball, PhysicsBody{});
    const Entity hero = put("Hero", {120, 190}, 0.0f);
    scene.set(hero, CircleCollider{7.0f, {0, 1}});
    scene.set(hero, KinematicBody{});
    scene.set(hero, PlatformerController{});
    scene.set(hero, Player{});
    // What it holds is not in its way.
    const Entity shield = scene.createEntity("Shield", hero);
    scene.set(shield, Transform{{10, 0}});
    scene.set(shield, BoxCollider{{4, 12}});
    ensureServices(scene);
    game.startScene = std::move(scene);

    Harness h(std::move(game));
    LinkConditions link;
    link.latencyMs = 50;
    GameClient& ada = h.addClient("Ada", link);
    h.runUntilPlaying();
    h.run(30);
    const float startX = h.serverPosition(ada.player()).x;
    CHECK(h.serverPosition(ada.player()).y ==
          doctest::Approx(192.0f).epsilon(0.0001)); // the shield does not hold it up
    float turned = 0.0f;
    float highest = 1000.0f;
    h.hold(0, {"move_right"});
    for (int i = 0; i < 240; ++i) {
        h.step();
        const Entity seen = ada.view().findByName("Ball");
        REQUIRE_FALSE(seen.isNull());
        turned = std::max(turned, std::abs(ada.view().get<Transform>(seen).rotation));
        highest = std::min(highest, h.serverPosition(ada.player()).y);
    }
    h.hold(0, {});
    h.run(60);
    CHECK(h.serverPosition(ada.player()).x > startX + 300.0f); // over the hill and up the plank
    CHECK(highest < 153.0f);
    const auto view = h.viewPosition(0, ada.player());
    REQUIRE(view);
    CHECK(near(*view, h.serverPosition(ada.player()), 0.05f));
    CHECK(ada.stats().corrections == 0);
    CHECK(turned > 90.0f);
}
