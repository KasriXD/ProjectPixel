// Avatars (docs/avatars.md): the built-in catalog, looks, drawing a look,
// frames, poses in a game and join tickets that carry the look.
#include <doctest.h>

#include "px/avatar/Avatar.hpp"
#include "px/core/FileSystem.hpp"
#include "px/net/ConnectToken.hpp"
#include "px/net/Protocol.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/scene/ComponentInfo.hpp"

#include <set>

using namespace px;
using namespace px::avatar;

TEST_CASE("Avatar catalog: skins, slots and items, all drawable") {
    const Catalog& c = Catalog::builtIn();
    CHECK(c.skins().size() == 10);
    CHECK(c.slots().size() == 9);
    CHECK(c.items().size() >= 80);
    std::set<std::string> ids;
    int starters = 0;
    for (const Item& item : c.items()) {
        CHECK(ids.insert(item.id).second); // unique
        CHECK(item.price >= 0);
        CHECK_FALSE(item.name.empty());
        if (item.starter) {
            ++starters;
            CHECK(item.price == 0);
        }
    }
    CHECK(starters >= 5);
    // The default look uses only starter items.
    const Look def = parseLook("");
    CHECK(def.toString() == c.defaultLook());
    for (const auto& [slot, id] : def.items) {
        REQUIRE(c.find(id) != nullptr);
        CHECK(c.find(id)->starter);
    }
    CHECK(c.find("hat_crown")->price > 100);
    CHECK(c.find("nope") == nullptr);
}

TEST_CASE("Avatar looks: read, cleaned up and written one way") {
    CHECK(normalizeLook("s4;shirt_suit;hat_crown") == "s4;hat_crown;shirt_suit"); // slot order
    CHECK(normalizeLook("s4;hat_crown;hat_tophat") == "s4;hat_tophat");         // later wins in a slot
    CHECK(normalizeLook("s99;hat_crown") == "s0;hat_crown");                    // unknown skin
    CHECK(normalizeLook("s2;made_up;; ;hat_crown") == "s2;hat_crown");          // unknown items go
    CHECK(normalizeLook("hat_crown") == "s0;hat_crown");                        // no skin: the first
    CHECK(normalizeLook("") == Catalog::builtIn().defaultLook());
    CHECK(normalizeLook(std::string(2000, 'x')).size() < 10); // nonsense is cut and dropped
    const Look look = parseLook("s5;face_grin;pants_shorts_red");
    CHECK(look.skin == 5);
    CHECK(look.items.at("face") == "face_grin");
    CHECK(look.items.at("pants") == "pants_shorts_red");
}

TEST_CASE("Avatar sheets: layers in order, an outline, every frame filled") {
    const assets::Image plain = composeSheet(parseLook("s0"));
    const assets::Image dressed = composeSheet(parseLook("s0;hat_tophat;shirt_suit;glasses_sunglasses"));
    REQUIRE(plain.width == kSheetWidth);
    REQUIRE(plain.height == kSheetHeight);
    CHECK(plain.pixels != dressed.pixels);
    CHECK(composeSheet(parseLook("s0;hat_tophat;shirt_suit;glasses_sunglasses")).pixels == dressed.pixels);
    const Color outline = Catalog::builtIn().outline();
    const auto at = [&](const assets::Image& img, int x, int y) {
        const std::uint8_t* p = &img.pixels[(static_cast<std::size_t>(y) * img.width + x) * 4];
        return Color{p[0], p[1], p[2], p[3]};
    };
    // Every used frame has a figure with an outline around it; nothing spills into the next cell.
    const struct {
        Pose pose;
        Direction direction;
    } frames[] = {{Pose::Idle, Direction::Right}, {Pose::Walk, Direction::Right}, {Pose::Jump, Direction::Right},
                  {Pose::Fall, Direction::Right}, {Pose::Idle, Direction::Down}, {Pose::Walk, Direction::Down},
                  {Pose::Idle, Direction::Up},    {Pose::Walk, Direction::Up}};
    for (const auto& f : frames) {
        for (int i = 0; i < frameCount(f.pose, f.direction); ++i) {
            const Rect r = frameRect(f.pose, f.direction, i);
            int opaque = 0;
            int outlined = 0;
            for (int y = static_cast<int>(r.y); y < static_cast<int>(r.y + r.h); ++y) {
                for (int x = static_cast<int>(r.x); x < static_cast<int>(r.x + r.w); ++x) {
                    const Color c = at(dressed, x, y);
                    if (c.a != 0) ++opaque;
                    if (c == outline) ++outlined;
                }
            }
            CHECK(opaque > 200);
            CHECK(outlined > 40);
        }
    }
    // Feet stand on the bottom of the cell (the outline below them on its last row).
    const Rect idle = frameRect(Pose::Idle, Direction::Down, 0);
    bool feet = false;
    for (int x = 0; x < kCellWidth; ++x) feet = feet || at(plain, static_cast<int>(idle.x) + x, static_cast<int>(idle.y) + 30).a != 0;
    CHECK(feet);
}

TEST_CASE("Avatar frames: where each pose is in a sheet") {
    CHECK(frameCount(Pose::Walk, Direction::Right) == 4);
    CHECK(frameCount(Pose::Idle, Direction::Left) == 2);
    CHECK(frameCount(Pose::Jump, Direction::Right) == 1);
    CHECK(frameRect(Pose::Walk, Direction::Right, 5).x == 24.0f); // wraps
    CHECK(frameRect(Pose::Walk, Direction::Right, 0).y == 32.0f);
    CHECK(frameRect(Pose::Fall, Direction::Left, 0).x == 24.0f);
    CHECK(frameRect(Pose::Jump, Direction::Left, 0).y == 64.0f);
    CHECK(frameRect(Pose::Walk, Direction::Down, 1).y == 128.0f);
    CHECK(frameRect(Pose::Idle, Direction::Up, 1).y == 160.0f);
    CHECK(frameRect(Pose::Jump, Direction::Up, 0).y == 160.0f); // no jumping from behind: standing
}

TEST_CASE("Avatar component: in scenes, worn by the player, posed by the movement") {
    const auto* info = scene::findComponentType("Avatar");
    REQUIRE(info != nullptr);
    CHECK(info->findField("look") != nullptr);
    CHECK(info->findField("facing") != nullptr);

    DirectoryFileSystem files(std::string(PX_EXAMPLES_DIR) + "/topdown");
    auto game = runtime::loadGame(files);
    REQUIRE(game.ok());
    scene::Entity hero;
    for (const scene::Entity e : game->startScene.entities()) {
        if (game->startScene.tryGet<scene::Player>(e) != nullptr) hero = e;
    }
    REQUIRE_FALSE(hero.isNull());
    game->startScene.set<scene::Avatar>(hero).look = "s1";
    runtime::SessionOptions options;
    options.localAvatar = "s6;hat_cowboy;made_up";
    auto session = runtime::startSession(game.value(), options);
    REQUIRE(session.ok());
    auto& s = **session;
    const scene::Entity player = s.player();
    CHECK(s.scene().get<scene::Avatar>(player).look == "s6;hat_cowboy");
    const auto action = [&](std::string_view name) { return 1u << s.actions().find(name); };
    std::set<int> seen;
    for (int i = 0; i < 12; ++i) {
        s.tick({action("move_up"), 0});
        seen.insert(s.scene().get<scene::Avatar>(player).frame);
    }
    CHECK(s.scene().get<scene::Avatar>(player).pose == 1);
    CHECK(s.scene().get<scene::Avatar>(player).facing == "up");
    CHECK(seen.size() >= 2); // walking goes through its frames (8 a second)
    for (int i = 0; i < 6; ++i) s.tick({action("move_left"), 0});
    CHECK(s.scene().get<scene::Avatar>(player).facing == "left");
    for (int i = 0; i < 30; ++i) s.tick({});
    CHECK(s.scene().get<scene::Avatar>(player).pose == 0);
    CHECK(s.scene().get<scene::Avatar>(player).facing == "left"); // keeps the way it last went

    // A look that does not wear the player's keeps its own.
    game->startScene.get<scene::Avatar>(hero).playerLook = false;
    auto own = runtime::startSession(game.value(), options);
    REQUIRE(own.ok());
    CHECK((*own)->scene().get<scene::Avatar>((*own)->player()).look == "s1");
}

TEST_CASE("Avatar looks travel in join tickets and Hello messages") {
    auto key = crypto::SigningKey::generate();
    REQUIRE(key.ok());
    net::ConnectToken t{"s1", "7", "Ada", net::unixTimeNow() + 60, "nonce-abcdefgh", "s2;hat_crown;shirt_suit"};
    auto back = net::verifyConnectToken(net::signConnectToken(t, key.value()), key->publicKey, net::unixTimeNow());
    REQUIRE(back.ok());
    CHECK(back->avatar == "s2;hat_crown;shirt_suit");
    t.avatar = "s2;<script>";
    CHECK_FALSE(net::verifyConnectToken(net::signConnectToken(t, key.value()), key->publicKey, net::unixTimeNow()).ok());

    net::HelloMessage hello;
    hello.engineVersion = "x";
    hello.playerName = "Ada";
    hello.avatar = "s3;hat_crown";
    auto decoded = net::decodeHello(net::encode(hello));
    REQUIRE(decoded.ok());
    CHECK(decoded->avatar == "s3;hat_crown");
    hello.protocol = 4; // older clients send no look
    auto older = net::decodeHello(net::encode(hello));
    REQUIRE(older.ok());
    CHECK(older->avatar.empty());
}
