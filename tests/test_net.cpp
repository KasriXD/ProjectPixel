// Networking building blocks: byte encoding, the protocol messages, the
// loopback transport and snapshot replication.

#include <doctest.h>

#include "px/net/Bytes.hpp"
#include "px/net/Loopback.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Replication.hpp"

#include <cmath>
#include <limits>
#include <random>

using namespace px;
using namespace px::net;
using namespace px::scene;

namespace {

std::vector<NetEvent> pollAll(INetEndpoint& endpoint) {
    std::vector<NetEvent> events;
    endpoint.poll(events);
    return events;
}

std::vector<std::uint8_t> bytesOf(std::string_view text) { return {text.begin(), text.end()}; }

// A small level: ground, a player-like body, a coin with tags, a group with a child.
Scene replicationScene() {
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 4;
    map.height = 2;
    map.tiles = {0, 1, -1, 2, 3, 3, 3, 3};
    scene.set(level, map);
    const Entity body = scene.createEntity("Body");
    scene.set(body, Transform{{10, 20}});
    // A shader, its settings and a blend mode replicate too (protocol 14).
    Sprite bodySprite;
    bodySprite.shader = assets::AssetId{Guid(7, 7)};
    bodySprite.shaderParams = {"flash=0.5", "edge=#ffcc00"};
    bodySprite.blend = "add";
    scene.set(body, bodySprite);
    scene.set(body, BoxCollider{{10, 14}, {0, 1}, false});
    scene.set(body, KinematicBody{});
    scene.set(body, PlatformerController{});
    const Entity coin = scene.createEntity("Coin");
    scene.set(coin, Transform{{50, 20}});
    scene.set(coin, Tags{{"coin"}});
    SpriteAnimation anim;
    anim.frames = {{0, 0, 16, 16}, {16, 0, 16, 16}};
    scene.set(coin, anim);
    const Entity group = scene.createEntity("Group");
    const Entity child = scene.createEntity("Child", group);
    scene.set(child, Transform{{1, 2}});
    const Entity cam = scene.createEntity("Camera");
    scene.set(cam, Camera{});
    const Entity label = scene.createEntity("Label");
    scene.set(label, Transform{{8, 8}});
    Text text;
    text.text = "Score: 0";
    text.anchor = "top";
    text.screen = true;
    text.size = 24.0f;      // an outline font's size (protocol 18)
    text.direction = "rtl"; // its direction (protocol 19)
    text.richText = true;   // tags read (protocol 20)
    text.typingSpeed = 30.0f; // typing out (protocol 21)
    text.typingSound = assets::AssetId{Guid(6, 6)};
    text.typingStart = 1.5f;
    scene.set(label, text);
    scene.set(label, AudioSource{assets::AssetId{Guid(5, 5)}});
    // A layer's settings replicate too (protocol 13), so the fuzzing reaches them.
    const Entity clouds = scene.createEntity("Clouds");
    Layer layer;
    layer.number = -10;
    layer.parallax = {0.5f, 0.25f};
    layer.scroll = {-12.0f, 0.0f};
    layer.repeat = {640.0f, 0.0f};
    layer.tint = {200, 210, 255, 255};
    layer.sortByY = true;
    scene.set(clouds, layer);
    // Screen effects replicate too (protocol 15).
    const Entity night = scene.createEntity("Night");
    ColorGrade grade;
    grade.saturation = 0.4f;
    grade.warmth = -0.5f;
    grade.lookup = assets::AssetId{Guid(9, 9)};
    grade.enabled = false;
    scene.set(night, grade);
    const Entity heat = scene.createEntity("Heat");
    Distortion bend;
    bend.kind = "heat";
    bend.centre = {0.25f, 0.75f};
    scene.set(heat, bend);
    const Entity custom = scene.createEntity("Custom");
    ScreenShader shader;
    shader.shader = assets::AssetId{Guid(8, 8)};
    shader.shaderParams = {"amount=0.25"};
    shader.coversScreen = true;
    scene.set(custom, shader);
    scene.set(scene.createEntity("Glow"), Glow{});
    scene.set(scene.createEntity("Blur"), Blur{});
    scene.set(scene.createEntity("Old Screen"), RetroScreen{});
    // Lights' shapes, shadow casters and unlit layers replicate too (protocol 16).
    const Entity torch = scene.createEntity("Torch");
    scene.set(torch, Transform{{40, 40}});
    Light lamp;
    lamp.cone = 60.0f;
    lamp.angle = 30.0f;
    lamp.softness = 0.5f;
    lamp.steps = 4;
    lamp.size = 8.0f;
    lamp.shadowLength = 2.0f;
    lamp.height = 48.0f; // and normal maps, light detail and coloured shadows (protocol 17)
    lamp.elevation = 30.0f;
    scene.set(torch, lamp);
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{{60, 40}});
    ShadowCaster stops;
    stops.shape = "circle";
    stops.size = {12.0f, 12.0f};
    stops.opacity = 0.5f;
    stops.selfShadow = true;
    stops.color = Color{40, 60, 200, 255};
    scene.set(crate, stops);
    Sprite bumpy;
    bumpy.texture = assets::AssetId{Guid(9, 1)};
    bumpy.normalMap = assets::AssetId{Guid(9, 2)};
    scene.set(crate, bumpy);
    Layer sky;
    sky.number = -20;
    sky.lit = false;
    scene.set(scene.createEntity("Sky"), sky);
    // Colliders of every shape, bodies that do not turn and floating ones (protocol 22).
    const Entity rock = scene.createEntity("Rock");
    scene.set(rock, Transform{{90, 40}, 15.0f});
    scene.set(rock, PolygonCollider{{{0, -8}, {8, 8}, {0, 4}, {-8, 8}}, {1, 2}, false, false, true});
    PhysicsBody tumbles;
    tumbles.rollingFriction = 12.0f;
    tumbles.turns = false;
    scene.set(rock, tumbles);
    const Entity pill = scene.createEntity("Pill");
    scene.set(pill, Transform{{120, 40}});
    scene.set(pill, CapsuleCollider{{8, 20}, {}, false, true});
    scene.set(pill, CircleCollider{12.0f, {0, 4}, true});
    KinematicBody drifts;
    drifts.floating = true;
    scene.set(pill, drifts);
    return scene;
}

void checkSameWorld(const WorldState& a, const WorldState& b) {
    REQUIRE(a.entities.size() == b.entities.size());
    for (const EntityState& ea : a.entities) {
        const EntityState* eb = b.find(ea.id);
        REQUIRE(eb != nullptr);
        CHECK(eb->guid == ea.guid);
        CHECK(eb->name == ea.name);
        CHECK(eb->parent == ea.parent);
        CHECK(eb->components == ea.components);
        CHECK(eb->data == ea.data);
        CHECK(eb->fieldStarts == ea.fieldStarts);
    }
    CHECK(a.game == b.game);
}

WorldState roundTrip(const WorldState& baseline, const WorldState& current) {
    ByteWriter w;
    writeWorldDelta(w, baseline, current);
    ByteReader r(w.data());
    auto decoded = readWorldDelta(r, baseline);
    REQUIRE(decoded);
    return decoded.value();
}

} // namespace

TEST_CASE("Net: bytes round-trip and reject bad input") {
    ByteWriter w;
    w.u8(7);
    w.u16(0xBEEF);
    w.u32(0xDEADBEEF);
    w.u64(0x0123456789ABCDEFULL);
    w.varint(0);
    w.varint(300);
    w.varint(std::numeric_limits<std::uint64_t>::max());
    w.svarint(-1);
    w.svarint(std::numeric_limits<std::int64_t>::min());
    w.f32(-2.5f);
    w.boolean(true);
    w.string("hello");
    w.guid(Guid(1, 2));
    ByteReader r(w.data());
    CHECK(r.u8() == 7);
    CHECK(r.u16() == 0xBEEF);
    CHECK(r.u32() == 0xDEADBEEF);
    CHECK(r.u64() == 0x0123456789ABCDEFULL);
    CHECK(r.varint() == 0);
    CHECK(r.varint() == 300);
    CHECK(r.varint() == std::numeric_limits<std::uint64_t>::max());
    CHECK(r.svarint() == -1);
    CHECK(r.svarint() == std::numeric_limits<std::int64_t>::min());
    CHECK(r.f32() == -2.5f);
    CHECK(r.boolean());
    CHECK(r.string(5) == "hello");
    CHECK(r.guid() == Guid(1, 2));
    CHECK(r.ok());
    CHECK(r.atEnd());
    CHECK(r.u8() == 0); // reading past the end fails, for good
    CHECK_FALSE(r.ok());

    SUBCASE("limits") {
        ByteWriter s;
        s.string("too long");
        ByteReader sr(s.data());
        (void)sr.string(3);
        CHECK_FALSE(sr.ok());

        ByteWriter nan;
        nan.f32(std::numeric_limits<float>::quiet_NaN());
        ByteReader nr(nan.data());
        (void)nr.f32();
        CHECK_FALSE(nr.ok());

        const std::vector<std::uint8_t> endless(11, 0xFF); // varint that never ends
        ByteReader vr(endless);
        (void)vr.varint();
        CHECK_FALSE(vr.ok());

        ByteWriter c;
        c.varint(1000);
        ByteReader cr(c.data());
        (void)cr.count(10'000, 1); // 1000 items cannot fit in 0 remaining bytes
        CHECK_FALSE(cr.ok());

        const std::vector<std::uint8_t> two{2};
        ByteReader br(two);
        (void)br.boolean();
        CHECK_FALSE(br.ok());
    }
}

TEST_CASE("Net: protocol messages round-trip; malformed ones are rejected") {
    HelloMessage hello;
    hello.engineVersion = "0.4.0";
    hello.contentHash = 0x1234;
    hello.playerName = "Ada";
    auto h = decodeHello(encode(hello));
    REQUIRE(h);
    CHECK(h->engineVersion == "0.4.0");
    CHECK(h->contentHash == 0x1234);
    CHECK(h->playerName == "Ada");
    CHECK(messageType(encode(hello)) == MessageType::Hello);

    InputMessage input;
    input.ackEpoch = 2;
    input.ackTick = 99;
    input.lastSequence = 10;
    input.frames = {{1, 1}, {3, 2}, {0, 0}};
    auto in = decodeInput(encode(input));
    REQUIRE(in);
    CHECK(in->ackTick == 99);
    CHECK(in->lastSequence == 10);
    REQUIRE(in->frames.size() == 3);
    CHECK(in->frames[1].held == 3);
    CHECK(in->frames[1].pressed == 2);
    CHECK_FALSE(in->frames[1].hasMove());
    // Analog movement (protocol 11): kept, and never longer than 1 even if a
    // client sends both at the maximum.
    input.frames[0].setMove({0.5f, -0.25f});
    input.frames[2].moveX = 127;
    input.frames[2].moveY = 127;
    in = decodeInput(encode(input));
    REQUIRE(in);
    CHECK(in->frames[0].moveX == 64);
    CHECK(in->frames[0].moveY == -32);
    CHECK(int(in->frames[2].moveX) * in->frames[2].moveX + int(in->frames[2].moveY) * in->frames[2].moveY <= 127 * 127);
    CHECK(in->frames[2].moveX > 80);

    WelcomeMessage welcome;
    welcome.player = 3;
    welcome.serverName = "Test";
    auto wm = decodeWelcome(encode(welcome));
    REQUIRE(wm);
    CHECK(wm->player == 3);
    CHECK(wm->serverName == "Test");

    RejectMessage reject{DisconnectReason::ServerFull, "full"};
    auto rm = decodeReject(encode(reject));
    REQUIRE(rm);
    CHECK(rm->reason == DisconnectReason::ServerFull);

    SoundsMessage sounds;
    sounds.tick = 1234;
    sounds.sounds = {{assets::AssetId{Guid(1, 2)}, 0.5f, 2.0f, 7, Vec2{3, 4}},
                     {assets::AssetId{Guid(3, 4)}, 1.0f, 1.0f, kNoNetId, std::nullopt}};
    auto sm = decodeSounds(encode(sounds));
    REQUIRE(sm);
    CHECK(messageType(encode(sounds)) == MessageType::Sounds);
    CHECK(sm->tick == 1234);
    REQUIRE(sm->sounds.size() == 2);
    CHECK(sm->sounds[0].sound == assets::AssetId{Guid(1, 2)});
    CHECK(sm->sounds[0].volume == 0.5f);
    CHECK(sm->sounds[0].pitch == 2.0f);
    CHECK(sm->sounds[0].entity == 7);
    CHECK(sm->sounds[0].position == std::optional<Vec2>(Vec2{3, 4}));
    CHECK_FALSE(sm->sounds[1].position);
    // Levels out of range are clamped; at most kMaxSoundsPerMessage are sent.
    SoundsMessage loud;
    loud.sounds = {{assets::AssetId{Guid(1, 2)}, 100.0f, 0.0f, 0, std::nullopt}};
    auto lm = decodeSounds(encode(loud));
    REQUIRE(lm);
    CHECK(lm->sounds[0].volume == 4.0f);
    CHECK(lm->sounds[0].pitch == 0.25f);
    SoundsMessage many;
    many.sounds.resize(kMaxSoundsPerMessage + 10);
    auto mm = decodeSounds(encode(many));
    REQUIRE(mm);
    CHECK(mm->sounds.size() == kMaxSoundsPerMessage);
    ByteWriter tooMany;
    tooMany.u8(static_cast<std::uint8_t>(MessageType::Sounds));
    tooMany.varint(1);
    tooMany.varint(kMaxSoundsPerMessage + 1);
    for (std::size_t i = 0; i < (kMaxSoundsPerMessage + 1) * 26; ++i) tooMany.u8(0);
    CHECK_FALSE(decodeSounds(tooMany.data()));

    // Wrong type, truncation, trailing bytes, too many frames.
    CHECK_FALSE(decodeHello(encode(input)));
    auto truncated = encode(hello);
    truncated.pop_back();
    CHECK_FALSE(decodeHello(truncated));
    auto trailing = encode(welcome);
    trailing.push_back(0);
    CHECK_FALSE(decodeWelcome(trailing));
    InputMessage flood;
    flood.lastSequence = 100;
    flood.frames.resize(kMaxInputFramesPerMessage + 1);
    CHECK_FALSE(decodeInput(encode(flood)));
    InputMessage beforeStart;
    beforeStart.lastSequence = 1;
    beforeStart.frames.resize(2); // sequence 0 does not exist
    CHECK_FALSE(decodeInput(encode(beforeStart)));
    CHECK_FALSE(messageType({}));
    CHECK_FALSE(messageType(bytesOf("\x63")));

    CHECK(sanitizePlayerName("  Ada \n Lovelace  ") == "Ada  Lovelace");
    CHECK(sanitizePlayerName("\x01\x02") == "");
    CHECK(sanitizePlayerName(std::string(100, 'x')).size() == runtime::kMaxPlayerNameLength);
    CHECK(describeDisconnect(static_cast<std::uint32_t>(DisconnectReason::ServerFull)) == "the server is full");
}

TEST_CASE("Net: decoders survive random and mutated input") {
    std::mt19937 rng(1234);
    HelloMessage hello;
    hello.engineVersion = "0.4.0";
    hello.playerName = "Ada";
    InputMessage input;
    input.lastSequence = 5;
    input.frames = {{1, 0}, {1, 1}};
    SoundsMessage sounds;
    sounds.tick = 9;
    sounds.sounds = {{assets::AssetId{Guid(1, 2)}, 0.5f, 2.0f, 7, Vec2{3, 4}}, {}};
    const std::vector<std::vector<std::uint8_t>> valid = {encode(hello), encode(input), encode(WelcomeMessage{1, 60, 2, "s"}),
                                                          encode(RejectMessage{DisconnectReason::Kicked, "x"}),
                                                          encode(sounds),
                                                          encode(StorePromptMessage{3, "vip", "VIP", "Gold", 100, false, true}),
                                                          encode(StoreAnswerMessage{3, true}),
                                                          encode(StoreResultMessage{3, true, "You bought VIP."})};
    const Scene scene = replicationScene();
    NetIdMap ids;
    ids.assignInitial(scene);
    const WorldState world = captureWorld(scene, ids, 1);
    ByteWriter full;
    writeWorldDelta(full, WorldState{}, world);

    int decodedOk = 0;
    for (int i = 0; i < 4000; ++i) {
        std::vector<std::uint8_t> data;
        if (i % 2 == 0) {
            data.resize(rng() % 64);
            for (auto& b : data) b = static_cast<std::uint8_t>(rng());
            if (!data.empty()) data[0] = static_cast<std::uint8_t>(1 + rng() % 21);
        } else {
            data = i % 4 == 1 ? valid[rng() % valid.size()] : full.data();
            const int flips = 1 + static_cast<int>(rng() % 4);
            for (int f = 0; f < flips && !data.empty(); ++f) data[rng() % data.size()] ^= static_cast<std::uint8_t>(1u << (rng() % 8));
            if (rng() % 3 == 0 && !data.empty()) data.resize(rng() % data.size());
        }
        decodedOk += decodeHello(data) ? 1 : 0;
        decodedOk += decodeInput(data) ? 1 : 0;
        decodedOk += decodeWelcome(data) ? 1 : 0;
        decodedOk += decodeReject(data) ? 1 : 0;
        decodedOk += decodeVibrate(data) ? 1 : 0;
        if (auto s = decodeSounds(data)) {
            ++decodedOk;
            for (const NetSound& n : s->sounds) {
                CHECK((n.volume >= 0.0f && n.volume <= 4.0f && n.pitch >= 0.25f && n.pitch <= 4.0f));
            }
        }
        if (auto prompt = decodeStorePrompt(data)) {
            ++decodedOk;
            CHECK((prompt->prompt != 0 && prompt->price >= 1 && prompt->price <= project::kMaxProductPrice));
        }
        decodedOk += decodeStoreAnswer(data) ? 1 : 0;
        decodedOk += decodeStoreResult(data) ? 1 : 0;
        ByteReader r(data);
        decodedOk += readWorldDelta(r, WorldState{}) ? 1 : 0;
        ByteReader r2(data);
        decodedOk += readWorldDelta(r2, world) ? 1 : 0;
    }
    MESSAGE("random/mutated messages that still decoded: " << decodedOk);
    CHECK(true); // the point is: no crash, no sanitizer report
}

TEST_CASE("Net: world deltas reproduce the current state from any baseline") {
    Scene scene = replicationScene();
    NetIdMap ids;
    ids.assignInitial(scene);
    const WorldState initial = captureWorld(scene, ids, 0);
    CHECK(initial.entities.size() == scene.entityCount());
    CHECK(initial.find(1) != nullptr);

    // Nothing changed: the delta is tiny.
    ByteWriter same;
    writeWorldDelta(same, initial, initial);
    CHECK(same.size() <= 4);
    checkSameWorld(roundTrip(initial, initial), initial);

    // Changes of every kind.
    const Entity body = scene.findByName("Body");
    scene.get<Transform>(body).position = {12.5f, 19.0f};
    scene.get<KinematicBody>(body).velocity = {30, -4};
    scene.get<Sprite>(body).flipX = true;
    scene.get<Sprite>(body).shaderParams[0] = "flash=1";
    scene.registry().remove<PlatformerController>(body);
    scene.set(body, TopDownController{});
    scene.get<Tags>(scene.findByName("Coin")).values.push_back("shiny");
    scene.get<Tilemap>(scene.findByName("Level")).tiles[2] = 5;
    scene.destroyEntity(scene.findByName("Group")); // with its child
    const Entity fresh = scene.createEntity("Fresh");
    scene.set(fresh, Transform{{5, 5}});
    scene.set(fresh, Player{{5, 5}, 2, "Bo", ""});
    const Entity freshChild = scene.createEntity("FreshChild", fresh);
    scene.set(freshChild, Sprite{});
    (void)scene.setParent(scene.findByName("Coin"), fresh);
    WorldState changed = captureWorld(scene, ids, 5);
    Text& label = scene.get<Text>(scene.findByName("Label"));
    label.text = "Score: 7";
    label.color = Color{255, 0, 0, 255};
    scene.get<AudioSource>(scene.findByName("Label")).playing = false;
    changed = captureWorld(scene, ids, 5);
    changed.game.score = 7;
    changed.game.players = {{1, "Ada"}, {2, "Bo", runtime::MusicState{assets::AssetId{Guid(6, 6)}, 0.5f, 0.0f}}};
    changed.game.objective = "GO";
    changed.game.music = runtime::MusicState{assets::AssetId{Guid(7, 7)}, 0.75f, 2.0f};

    const WorldState fromInitial = roundTrip(initial, changed);
    checkSameWorld(fromInitial, changed);
    const WorldState fromEmpty = roundTrip(WorldState{}, changed);
    checkSameWorld(fromEmpty, changed);

    // And back.
    checkSameWorld(roundTrip(changed, initial), initial);

    // A delta against the wrong baseline is detected (unknown entity).
    ByteWriter w;
    writeWorldDelta(w, changed, initial);
    ByteReader r(w.data());
    CHECK_FALSE(readWorldDelta(r, WorldState{}));

    // An outline that is none is refused, and so is one of too many points or of no numbers.
    const std::vector<Vec2> good = scene.get<PolygonCollider>(scene.findByName("Rock")).points;
    std::vector<Vec2> many;
    for (int i = 0; i < 65; ++i)
        many.push_back({static_cast<float>(i), static_cast<float>(i * i)});
    for (const std::vector<Vec2>& points :
         {std::vector<Vec2>{{0, 0}, {8, 8}, {8, 0}, {0, 8}}, std::vector<Vec2>{{0, 0}, {8, 8}}, many,
          std::vector<Vec2>{{0, 0}, {8, 8}, {std::numeric_limits<float>::infinity(), 0}}}) {
        scene.get<PolygonCollider>(scene.findByName("Rock")).points = points;
        ByteWriter badShape;
        writeWorldDelta(badShape, changed, captureWorld(scene, ids, 3));
        ByteReader badShapeReader(badShape.data());
        CHECK_FALSE(readWorldDelta(badShapeReader, changed));
    }
    scene.get<PolygonCollider>(scene.findByName("Rock")).points = good;

    // A shader setting that is not one (from a broken or hostile server) is refused.
    scene.get<Sprite>(body).shaderParams = {"flash"};
    ByteWriter bad;
    writeWorldDelta(bad, changed, captureWorld(scene, ids, 3));
    ByteReader badReader(bad.data());
    CHECK_FALSE(readWorldDelta(badReader, changed));
    scene.get<Sprite>(body).shaderParams = {"flash=1"};

    // So is a distortion of a kind there is none of, or a screen shader's broken setting.
    scene.get<Distortion>(scene.findByName("Heat")).kind = "swirl";
    ByteWriter badKind;
    writeWorldDelta(badKind, changed, captureWorld(scene, ids, 3));
    ByteReader badKindReader(badKind.data());
    CHECK_FALSE(readWorldDelta(badKindReader, changed));
    scene.get<Distortion>(scene.findByName("Heat")).kind = "heat";
    scene.get<ScreenShader>(scene.findByName("Custom")).shaderParams = {"amount"};
    ByteWriter badShader;
    writeWorldDelta(badShader, changed, captureWorld(scene, ids, 3));
    ByteReader badShaderReader(badShader.data());
    CHECK_FALSE(readWorldDelta(badShaderReader, changed));
}

TEST_CASE("Net: a client's scene replica follows the world states") {
    const Scene original = replicationScene();
    Scene server = original;
    Scene client = original;
    NetIdMap ids;
    ids.assignInitial(server);
    const WorldState initial = captureWorld(server, ids, 0);

    // The server moves things, removes the group, adds a character.
    scene::Scene& s = server;
    s.get<Transform>(s.findByName("Body")).position = {40, 20};
    s.destroyEntity(s.findByName("Group"));
    const Entity fresh = s.createEntity("Hero");
    s.set(fresh, Transform{{70, 20}});
    s.set(fresh, Player{{70, 20}, 1, "Ada", ""});
    const Entity hat = s.createEntity("Hat", fresh);
    s.set(hat, Transform{{0, -8}});
    s.get<Text>(s.findByName("Label")).text = "Score: 1";
    s.get<AudioSource>(s.findByName("Label")).playing = false;
    s.get<PolygonCollider>(s.findByName("Rock")).points[0] = {1, -8};
    s.get<KinematicBody>(s.findByName("Pill")).floating = false;
    // A server script turns a screen effect on and changes another.
    s.get<ColorGrade>(s.findByName("Night")).enabled = true;
    s.get<Distortion>(s.findByName("Heat")).amount = 5.0f;
    const WorldState state = roundTrip(initial, captureWorld(s, ids, 2));

    SceneReplica replica(client);
    replica.apply(state);
    CHECK(client.findByName("Group").isNull());
    CHECK(client.findByName("Child").isNull());
    const Entity hero = client.findByName("Hero");
    REQUIRE_FALSE(hero.isNull());
    CHECK(client.get<EntityInfo>(hero).id == s.get<EntityInfo>(fresh).id);
    CHECK(client.get<Player>(hero).name == "Ada");
    CHECK(client.worldPosition(client.findByName("Hat")) == Vec2{70, 12});
    CHECK(client.get<Transform>(client.findByName("Body")).position == Vec2{40, 20});
    CHECK(client.get<Text>(client.findByName("Label")).text == "Score: 1");
    CHECK(client.get<Text>(client.findByName("Label")).anchor == "top");
    CHECK_FALSE(client.get<AudioSource>(client.findByName("Label")).playing);
    CHECK(client.get<ColorGrade>(client.findByName("Night")).enabled);
    CHECK(client.get<ColorGrade>(client.findByName("Night")).saturation == 0.4f);
    CHECK(client.get<Distortion>(client.findByName("Heat")).amount == 5.0f);
    CHECK(client.get<Distortion>(client.findByName("Heat")).kind == "heat");
    CHECK(client.get<ScreenShader>(client.findByName("Custom")).shaderParams ==
          std::vector<std::string>{"amount=0.25"});
    CHECK(client.get<PolygonCollider>(client.findByName("Rock")).points ==
          std::vector<Vec2>{{1, -8}, {8, 8}, {0, 4}, {-8, 8}});
    CHECK(client.get<PolygonCollider>(client.findByName("Rock")).upright);
    CHECK_FALSE(client.get<PhysicsBody>(client.findByName("Rock")).turns);
    CHECK(client.get<CapsuleCollider>(client.findByName("Pill")).size == Vec2{8, 20});
    CHECK(client.get<CircleCollider>(client.findByName("Pill")).isTrigger);
    CHECK_FALSE(client.get<KinematicBody>(client.findByName("Pill")).floating);
    // Client-only components are left alone.
    CHECK(client.tryGet<Camera>(client.findByName("Camera")) != nullptr);
    CHECK(client.tryGet<SpriteAnimation>(client.findByName("Coin")) != nullptr);

    // The replicated part of the client scene now equals the server's.
    NetIdMap clientIds;
    clientIds.assignInitial(original);
    const WorldState mirrored = captureWorld(client, clientIds, 2);
    for (const EntityState& e : state.entities) {
        const EntityState* m = mirrored.find(clientIds.find(e.guid));
        REQUIRE(m != nullptr);
        CHECK(m->data == e.data);
        CHECK(m->components == e.components);
    }

    // Interpolation: halfway between two positions; a jump is not blended.
    s.get<Transform>(s.findByName("Body")).position = {50, 20};
    s.get<Transform>(fresh).position = {500, 20};
    const WorldState later = roundTrip(state, captureWorld(s, ids, 4));
    replica.apply(state, &later, 0.5f);
    CHECK(client.get<Transform>(client.findByName("Body")).position.x == doctest::Approx(45.0f));
    CHECK(client.get<Transform>(hero).position.x == doctest::Approx(70.0f));
    replica.apply(later);
    CHECK(client.get<Transform>(hero).position.x == doctest::Approx(500.0f));

    // Turning blends the short way round (350 to 10 degrees passes 0, not 180)
    // and a scale that flips sign switches halfway instead of squashing to nothing.
    s.get<Transform>(s.findByName("Body")).rotation = 350.0f;
    const WorldState turnedFrom = roundTrip(later, captureWorld(s, ids, 6));
    s.get<Transform>(s.findByName("Body")).rotation = 10.0f;
    s.get<Transform>(s.findByName("Body")).scale = {-1.0f, 3.0f};
    const WorldState turnedTo = roundTrip(turnedFrom, captureWorld(s, ids, 8));
    replica.apply(turnedFrom, &turnedTo, 0.25f);
    const Transform& body = client.get<Transform>(client.findByName("Body"));
    CHECK(body.rotation == doctest::Approx(355.0f));
    CHECK(body.scale.x == doctest::Approx(1.0f));
    CHECK(body.scale.y == doctest::Approx(1.5f));
    replica.apply(turnedFrom, &turnedTo, 0.75f);
    CHECK(std::fmod(client.get<Transform>(client.findByName("Body")).rotation + 360.0f, 360.0f) ==
          doctest::Approx(5.0f));
    CHECK(client.get<Transform>(client.findByName("Body")).scale.x == doctest::Approx(-1.0f));
}

TEST_CASE("Net: loopback transport connects, orders reliable messages, drops and delays unreliable ones") {
    LoopbackNetwork net(42);
    auto server = net.listen(7000, 2);
    REQUIRE(server);
    LinkConditions lag;
    lag.latencyMs = 50;
    lag.jitterMs = 20;
    auto client = net.connect(7000, lag);

    CHECK(pollAll(*client).empty());
    net.setTime(0.049);
    CHECK(pollAll(*server.value()).empty());
    net.setTime(0.050);
    auto events = pollAll(*server.value());
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == NetEvent::Type::Connected);
    const PeerId peer = events[0].peer;
    net.setTime(0.200); // a round trip, give or take the jitter
    events = pollAll(*client);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == NetEvent::Type::Connected);

    // Reliable: all arrive, in order, despite jitter.
    for (int i = 0; i < 50; ++i) {
        const std::uint8_t b = static_cast<std::uint8_t>(i);
        CHECK(client->send(1, Delivery::Reliable, std::span(&b, 1)));
    }
    net.setTime(1.0);
    events = pollAll(*server.value());
    REQUIRE(events.size() == 50);
    for (int i = 0; i < 50; ++i) CHECK(events[static_cast<std::size_t>(i)].data[0] == i);

    // Unreliable with loss: some are lost.
    LinkConditions lossy;
    lossy.lossPercent = 30;
    auto client2 = net.connect(7000, lossy);
    pollAll(*server.value());
    pollAll(*client2);
    for (int i = 0; i < 200; ++i) {
        const std::uint8_t b = 1;
        (void)client2->send(1, Delivery::Unreliable, std::span(&b, 1));
    }
    events = pollAll(*server.value());
    CHECK(events.size() > 100);
    CHECK(events.size() < 180);

    // Full server refuses a third client; nobody on another port refuses too.
    auto client3 = net.connect(7000);
    pollAll(*server.value());
    events = pollAll(*client3);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == NetEvent::Type::Disconnected);
    CHECK(events[0].reason == kReasonRefused);
    auto nowhere = net.connect(9999);
    events = pollAll(*nowhere);
    REQUIRE(events.size() == 1);
    CHECK(events[0].reason == kReasonRefused);

    // Disconnect with a reason reaches the other side; a vanished client is noticed.
    server.value()->disconnect(peer, 5);
    net.setTime(2.0);
    events = pollAll(*client);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == NetEvent::Type::Disconnected);
    CHECK(events[0].reason == 5);
    client2.reset();
    events = pollAll(*server.value());
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == NetEvent::Type::Disconnected);
}

TEST_CASE("Net: store messages round-trip and refuse nonsense") {
    const StorePromptMessage prompt{42, "coins_50", "50 coins", "Spend them in the shop", 5, true, false};
    auto p = decodeStorePrompt(encode(prompt));
    REQUIRE(p.ok());
    CHECK(p->prompt == 42);
    CHECK(p->product == "coins_50");
    CHECK(p->description == "Spend them in the shop");
    CHECK(p->price == 5);
    CHECK(p->consumable);
    CHECK_FALSE(p->test);
    auto a = decodeStoreAnswer(encode(StoreAnswerMessage{42, true}));
    REQUIRE(a.ok());
    CHECK(a->yes);
    auto r = decodeStoreResult(encode(StoreResultMessage{42, false, "You need 30 more Pixels"}));
    REQUIRE(r.ok());
    CHECK(r->text == "You need 30 more Pixels");
    CHECK_FALSE(decodeStorePrompt(encode(StorePromptMessage{0, "x", "X", "", 5, false, false})).ok()); // no id 0
    CHECK_FALSE(decodeStorePrompt(encode(StorePromptMessage{1, "x", "X", "", 0, false, false})).ok()); // free
    CHECK_FALSE(decodeStoreAnswer(encode(StoreResultMessage{1, true, ""})).ok()); // the wrong type
}

TEST_CASE("Net: vibrations round-trip within their limits") {
    auto v = decodeVibrate(encode(VibrateMessage{0.6f, 0.25f}));
    REQUIRE(v.ok());
    CHECK(v->strength == doctest::Approx(0.6f).epsilon(0.01));
    CHECK(v->seconds == doctest::Approx(0.25f));
    CHECK(messageType(encode(VibrateMessage{})) == MessageType::Vibrate);
    // Sent values are clamped; hand-made ones out of range are refused.
    auto big = decodeVibrate(encode(VibrateMessage{5.0f, 60.0f}));
    REQUIRE(big.ok());
    CHECK(big->strength == doctest::Approx(1.0f));
    CHECK(big->seconds == doctest::Approx(2.0f));
    std::vector<std::uint8_t> tooLong = encode(VibrateMessage{});
    tooLong[2] = 0xFF; // 65 seconds and more
    tooLong[3] = 0xFF;
    CHECK_FALSE(decodeVibrate(tooLong).ok());
    std::vector<std::uint8_t> extra = encode(VibrateMessage{});
    extra.push_back(0);
    CHECK_FALSE(decodeVibrate(extra).ok());
    CHECK_FALSE(decodeVibrate(encode(StoreAnswerMessage{1, true})).ok());
}
