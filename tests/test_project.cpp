#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/project/Project.hpp"
#include "px/project/Animation.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/project/Tileset.hpp"
#include "px/scripting/Graph.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Services.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <string>
#include <variant>
#include <vector>

using namespace px;
using namespace px::project;
using namespace px::scene;

namespace {

const std::string kExampleDir = std::string(PX_EXAMPLES_DIR) + "/platformer";

constexpr const char* kTextureId = "aaaaaaaa-0000-4000-8000-000000000001";
constexpr const char* kSceneId = "aaaaaaaa-0000-4000-8000-000000000002";

std::string minimalProject(const std::string& extra = "") {
    return std::string(R"({
  "format": "px.project",
  "formatVersion": 1,
  "id": "aaaaaaaa-0000-4000-8000-0000000000ff",
  "name": "Test",
  "startScene": ")") + kSceneId + R"(",
  "input": { "actions": { "jump": ["Space"] } },
  "assets": [
    { "id": ")" + kTextureId + R"(", "type": "texture", "path": "t.png" },
    { "id": ")" + kSceneId + R"(", "type": "scene", "path": "s.scene.json" }
  ])" + extra + "\n}";
}

std::string sceneWithEntities(const std::string& entities) {
    return R"({ "format": "px.scene", "formatVersion": 1, "name": "T", "entities": [)" + entities + "] }";
}

// Returns the error message of parsing `json` as a scene (empty if it parsed).
std::string sceneError(const std::string& json, const assets::AssetRegistry* assets = nullptr) {
    auto result = parseScene(json, "test.scene.json", assets);
    return result.ok() ? std::string() : result.error().message;
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

} // namespace

TEST_CASE("Example project manifest loads") {
    DirectoryFileSystem fs(kExampleDir);
    auto manifest = loadProjectManifest(fs);
    REQUIRE_MESSAGE(manifest.ok(), (manifest.ok() ? "" : manifest.error().message));
    CHECK(manifest->name == "Example Platformer");
    CHECK(manifest->settings.tickRate == 60);
    CHECK(manifest->settings.display.virtualResolution == Vec2i{320, 180});
    CHECK(manifest->settings.display.scaling == ScalingMode::Integer);
    CHECK(manifest->input.find("jump") != nullptr);
    CHECK(manifest->input.find("jump")->keys.front() == Key::Space);
    CHECK(manifest->assets.size() == 28); // 7 images, 4 sounds, 6 scripts, 1 graph, 4 prefabs, 4 animations,
                                          // 1 tileset, 1 scene
    CHECK(manifest->settings.scripting.apiVersion == 1);
    REQUIRE(manifest->leaderboards.size() == 1);
    CHECK(manifest->leaderboards[0].id == "fastest");
    CHECK(manifest->leaderboards[0].order == LeaderboardOrder::Lowest);
    CHECK(manifest->leaderboards[0].format == ScoreFormat::Time);
}

TEST_CASE("Leaderboards in project.json: parsed, checked, written back") {
    const auto withBoards = [](const std::string& boards) {
        return std::string(R"({"format": "px.project", "formatVersion": 2, "id": "aaaaaaaa-0000-4000-8000-000000000001",
            "name": "T", "startScene": "aaaaaaaa-0000-4000-8000-000000000002",
            "assets": [{"id": "aaaaaaaa-0000-4000-8000-000000000002", "type": "scene", "path": "s.scene.json"}],
            "leaderboards": )") + boards + "}";
    };
    auto ok = parseProjectManifest(withBoards(R"([{"id": "coins", "title": "Most coins"},
        {"id": "run_time", "order": "lowest", "format": "time"}])"), "test");
    REQUIRE_MESSAGE(ok.ok(), (ok.ok() ? "" : ok.error().message));
    REQUIRE(ok->leaderboards.size() == 2);
    CHECK(ok->leaderboards[0].order == LeaderboardOrder::Highest);
    CHECK(ok->leaderboards[0].better(5, 3));
    CHECK(ok->leaderboards[1].title == "run_time");
    CHECK(ok->leaderboards[1].better(3, 5));
    CHECK(ok->findLeaderboard("coins") != nullptr);
    CHECK(ok->findLeaderboard("nope") == nullptr);
    auto again = parseProjectManifest(serializeProjectManifest(*ok), "again");
    REQUIRE(again.ok());
    CHECK(again->leaderboards.size() == 2);
    CHECK(again->leaderboards[1].format == ScoreFormat::Time);
    CHECK(again->description.empty());
    CHECK(serializeProjectManifest(*ok).find("\"description\"") == std::string::npos); // only when there is one

    // The description for a platform's game page.
    auto described = *ok;
    described.description = "Jump!\nRun!";
    auto withDescription = parseProjectManifest(serializeProjectManifest(described), "described");
    REQUIRE(withDescription.ok());
    CHECK(withDescription->description == "Jump!\nRun!");
    described.description = std::string(kMaxProjectDescriptionBytes + 1, 'x');
    CHECK_FALSE(parseProjectManifest(serializeProjectManifest(described), "long").ok());

    CHECK_FALSE(parseProjectManifest(withBoards(R"([{"id": "Coins"}])"), "t").ok());
    CHECK_FALSE(parseProjectManifest(withBoards(R"([{"id": "a"}, {"id": "a"}])"), "t").ok());
    CHECK_FALSE(parseProjectManifest(withBoards(R"([{"id": "a", "order": "up"}])"), "t").ok());
    CHECK_FALSE(parseProjectManifest(withBoards(R"([{"id": "a", "format": "money"}])"), "t").ok());
    CHECK_FALSE(parseProjectManifest(withBoards(R"([{"id": "a", "title": ""}])"), "t").ok());
    CHECK_FALSE(parseProjectManifest(withBoards(R"([{"id": "a", "colour": "red"}])"), "t").ok());
    std::string many = "[";
    for (int i = 0; i < 9; ++i) many += std::format("{}{{\"id\": \"b{}\"}}", i ? "," : "", i);
    CHECK_FALSE(parseProjectManifest(withBoards(many + "]"), "t").ok());

    CHECK(formatScore(14, ScoreFormat::Number) == "14");
    CHECK(formatScore(2.5, ScoreFormat::Number) == "2.50");
    CHECK(formatScore(62.25, ScoreFormat::Time) == "1:02.25");
    CHECK(formatScore(59.999, ScoreFormat::Time) == "1:00.00");
    CHECK(formatScore(9.5, ScoreFormat::Time) == "0:09.50");
}

TEST_CASE("Test groups in project.json: parsed, checked, written back only when there are some") {
    const auto withGroups = [](const std::string& groups) {
        return std::string(R"({"format": "px.project", "formatVersion": 2, "id": "aaaaaaaa-0000-4000-8000-000000000001",
            "name": "T", "startScene": "aaaaaaaa-0000-4000-8000-000000000002",
            "assets": [{"id": "aaaaaaaa-0000-4000-8000-000000000002", "type": "scene", "path": "s.scene.json"}])") +
               (groups.empty() ? std::string() : ", \"testGroups\": " + groups) + "}";
    };
    auto none = parseProjectManifest(withGroups(""), "none");
    REQUIRE(none.ok());
    CHECK(none->testGroups.empty());
    CHECK(serializeProjectManifest(*none).find("testGroups") == std::string::npos);

    auto ok = parseProjectManifest(withGroups(R"([{"id": 4, "name": "Makers", "role": "Tester", "rank": 50},
        {"id": 9, "name": "Fans"}])"),
                                   "test");
    REQUIRE_MESSAGE(ok.ok(), (ok.ok() ? "" : ok.error().message));
    REQUIRE(ok->testGroups.size() == 2);
    CHECK(ok->testGroups[0] == TestGroup{4, "Makers", "Tester", 50});
    CHECK(ok->testGroups[1] == TestGroup{9, "Fans", "Member", 1}); // a new member's role
    auto again = parseProjectManifest(serializeProjectManifest(*ok), "again");
    REQUIRE(again.ok());
    CHECK(again->testGroups == ok->testGroups);
    CHECK(testGroupProblem(ok->testGroups[0]).empty());

    const auto refused = [&](const std::string& groups, std::string_view says) {
        auto r = parseProjectManifest(withGroups(groups), "t");
        REQUIRE_FALSE(r.ok());
        CHECK_MESSAGE(r.error().message.find(says) != std::string::npos, r.error().message);
    };
    refused(R"({"id": 1})", "expected an array");
    refused(R"([{"id": 0, "name": "A"}])", "whole number, 1 or more");
    refused(R"([{"id": 1.5, "name": "A"}])", "whole number, 1 or more");
    refused(R"([{"id": 1, "name": "A"}, {"id": 1, "name": "B"}])", "listed twice");
    refused(R"([{"id": 1, "name": ""}])", "1 to 40 characters");
    refused(R"([{"id": 1, "name": "A", "role": ""}])", "1 to 30 characters");
    refused(R"([{"id": 1, "name": "A", "rank": 256}])", "rank");
    refused(R"([{"id": 1, "name": "A", "rank": 0}])", "rank");
    refused(R"([{"id": 1, "name": "A\nB"}])", "one line");
    refused(R"([{"id": 1, "name": "A", "colour": "red"}])", "colour");
    std::string many = "[";
    for (int i = 1; i <= 11; ++i)
        many += std::format("{}{{\"id\": {}, \"name\": \"G\"}}", i > 1 ? "," : "", i);
    refused(many + "]", "too many groups");

    CHECK(testGroupProblem({1, "", "Member", 1}) == "the group's name is 1 to 40 characters");
    CHECK(testGroupProblem({1, "A", "Member", 300}) == "the rank is 1 to 255 (255: the owner)");
    CHECK(testGroupProblem({0, "A", "Member", 1}) == "a group's number is 1 or more");
}

TEST_CASE("Example scene loads with all expected content") {
    DirectoryFileSystem fs(kExampleDir);
    auto manifest = loadProjectManifest(fs);
    REQUIRE(manifest.ok());
    auto scene = loadScene(fs, manifest.value(), manifest->startScene);
    REQUIRE_MESSAGE(scene.ok(), (scene.ok() ? "" : scene.error().message));

    CHECK(scene->name() == "Level 1");
    CHECK(scene->settings().killPlaneY.has_value());
    const Entity player = scene->findByName("Player");
    REQUIRE_FALSE(player.isNull());
    CHECK(scene->tryGet<PlatformerController>(player) != nullptr);
    CHECK(scene->registry().count<Tags>() == 14);
    CHECK(scene->registry().count<Scripts>() == 25); // 14 coins, the moving platform, the level rules, 8 clouds,
                                                     // the player (its sounds)
    CHECK(scene->registry().count<Text>() == 2);     // the score (HUD) and a hint
    CHECK(scene->registry().count<Tilemap>() == 1);
    const Entity level = scene->findByName("Level");
    const auto* map = scene->tryGet<Tilemap>(level);
    REQUIRE(map != nullptr);
    CHECK(map->width == 84);
    CHECK(map->height == 14);
    CHECK(map->tileAt(0, 0) == 2); // stone wall
}

TEST_CASE("Scene serialization round-trips") {
    DirectoryFileSystem fs(kExampleDir);
    auto manifest = loadProjectManifest(fs);
    REQUIRE(manifest.ok());
    auto original = loadScene(fs, manifest.value(), manifest->startScene);
    REQUIRE(original.ok());

    const std::string first = serializeScene(original.value());
    auto reparsed = parseScene(first, "roundtrip", &manifest->assets);
    REQUIRE_MESSAGE(reparsed.ok(), (reparsed.ok() ? "" : reparsed.error().message));
    const std::string second = serializeScene(reparsed.value());
    CHECK(first == second); // serialization is deterministic and lossless

    CHECK(reparsed->entityCount() == original->entityCount());
    const Entity p1 = original->findByName("Player");
    const Entity p2 = reparsed->findByName("Player");
    CHECK(original->get<EntityInfo>(p1).id == reparsed->get<EntityInfo>(p2).id);
    CHECK(original->get<Transform>(p1).position == reparsed->get<Transform>(p2).position);
    CHECK(original->get<PlatformerController>(p1).jumpCutMultiplier ==
          reparsed->get<PlatformerController>(p2).jumpCutMultiplier);
    // Floats are written in their shortest form.
    CHECK(contains(first, "\"jumpCutMultiplier\": 0.45"));
    CHECK(contains(first, "\"position\": ["));
}

TEST_CASE("Project manifest round-trips") {
    DirectoryFileSystem fs(kExampleDir);
    auto manifest = loadProjectManifest(fs);
    REQUIRE(manifest.ok());
    const std::string text = serializeProjectManifest(manifest.value());
    auto again = parseProjectManifest(text, "roundtrip");
    REQUIRE_MESSAGE(again.ok(), (again.ok() ? "" : again.error().message));
    CHECK(again->id == manifest->id);
    CHECK(again->startScene == manifest->startScene);
    CHECK(again->input.actions.size() == manifest->input.actions.size());
    CHECK(serializeProjectManifest(again.value()) == text);
}

TEST_CASE("Manifest validation errors are specific") {
    CHECK(parseProjectManifest(minimalProject(), "p.json").ok());

    auto syntax = parseProjectManifest("{ \"format\": ", "p.json");
    REQUIRE_FALSE(syntax.ok());
    CHECK(contains(syntax.error().message, "p.json: invalid JSON"));

    // Numbers no computer holds are mistakes like any other, not the end of the program.
    auto huge = parseProjectManifest(minimalProject(R"(, "input2": 1e999)"), "p.json");
    REQUIRE_FALSE(huge.ok());
    CHECK(contains(huge.error().message, "p.json: invalid JSON: number overflow parsing '1e999'"));
    // A whole number that is too large for its field is said to be, not cut to another one.
    for (const char* scale : {"18446744073709551615", "4294967297", "-9000000000"}) {
        auto wide = parseProjectManifest(
            minimalProject(std::format(R"(, "settings": {{ "display": {{ "windowScale": {} }} }})", scale)), "p.json");
        CAPTURE(scale);
        REQUIRE_FALSE(wide.ok());
        CHECK(contains(wide.error().message, "settings.display.windowScale: number is out of range"));
    }

    auto wrongKind = parseProjectManifest(R"({"format": "px.scene", "formatVersion": 1})", "p.json");
    CHECK(contains(wrongKind.error().message, "expected \"format\": \"px.project\""));

    auto future = parseProjectManifest(R"({"format": "px.project", "formatVersion": 99})", "p.json");
    CHECK(contains(future.error().message, "format version 99"));
    CHECK(contains(future.error().message, "update the engine"));

    auto badKey = parseProjectManifest(minimalProject(R"(, "input2": {})"), "p.json");
    CHECK(contains(badKey.error().message, "unknown field 'input2' (did you mean 'input'?)"));

    std::string badAction = minimalProject();
    badAction.replace(badAction.find("\"Space\""), 7, "\"Spcae\"");
    CHECK(contains(parseProjectManifest(badAction, "p.json").error().message, "unknown key 'Spcae'"));

    std::string missingStart = minimalProject();
    missingStart.replace(missingStart.find(kSceneId), 36, "bbbbbbbb-0000-4000-8000-000000000000");
    CHECK(contains(parseProjectManifest(missingStart, "p.json").error().message, "not listed in \"assets\""));

    std::string escape = minimalProject();
    escape.replace(escape.find("t.png"), 5, "../t.png");
    CHECK(contains(parseProjectManifest(escape, "p.json").error().message, "may not contain '..'"));
}

TEST_CASE("Project format 1 becomes 2: every old project is a platformer") {
    // minimalProject() is a format 1 file without a game type.
    auto old = parseProjectManifest(minimalProject(), "p.json");
    REQUIRE(old.ok());
    CHECK(old->settings.gameType == GameType::Platformer);
    const std::string saved = serializeProjectManifest(old.value());
    CHECK(contains(saved, "\"formatVersion\": 2"));
    CHECK(contains(saved, "\"gameType\": \"platformer\""));

    std::string topDown = minimalProject(R"(, "settings": { "gameType": "topdown" })");
    topDown.replace(topDown.find("\"formatVersion\": 1"), 18, "\"formatVersion\": 2");
    auto parsed = parseProjectManifest(topDown, "p.json");
    REQUIRE_MESSAGE(parsed.ok(), (parsed.ok() ? "" : parsed.error().message));
    CHECK(parsed->settings.gameType == GameType::TopDown);

    std::string unknown = topDown;
    unknown.replace(unknown.find("topdown"), 7, "racing!");
    auto bad = parseProjectManifest(unknown, "p.json");
    REQUIRE_FALSE(bad.ok());
    CHECK(contains(bad.error().message, "settings.gameType: unknown game type 'racing!'"));
}

TEST_CASE("Scene validation errors point at the problem") {
    const std::string goodEntity = R"({"id": "cccccccc-0000-4000-8000-000000000001", "name": "Box",
        "components": {"Transform": {"position": [1, 2]}}})";
    CHECK(sceneError(sceneWithEntities(goodEntity)).empty());

    // Misspelled component, with a suggestion.
    const std::string typo = R"({"id": "cccccccc-0000-4000-8000-000000000001", "name": "Box",
        "components": {"Transfrom": {}}})";
    const std::string typoError = sceneError(sceneWithEntities(typo));
    CHECK(contains(typoError, "entities[0] ('Box').components: unknown component 'Transfrom' (did you mean 'Transform'?)"));

    // Misspelled field.
    const std::string field = R"({"id": "cccccccc-0000-4000-8000-000000000001", "name": "P",
        "components": {"PlatformerController": {"jumpspeed": 3}}})";
    CHECK(contains(sceneError(sceneWithEntities(field)), "unknown field 'jumpspeed' (did you mean 'jumpSpeed'?)"));

    // Wrong value type.
    const std::string type = R"({"id": "cccccccc-0000-4000-8000-000000000001",
        "components": {"Transform": {"position": [1]}}})";
    CHECK(contains(sceneError(sceneWithEntities(type)), "entities[0].components.Transform.position: expected [x, y]"));

    // Duplicate ids.
    const std::string dup = goodEntity + "," + goodEntity;
    CHECK(contains(sceneError(sceneWithEntities(dup)), "is used by both"));

    // Missing texture asset.
    assets::AssetRegistry registry;
    REQUIRE(registry.add({assets::AssetId{*Guid::parse(kTextureId)}, assets::AssetType::Texture, "t", "t.png",
                          assets::TextureFilter::Nearest}).ok());
    const std::string sprite = R"({"id": "cccccccc-0000-4000-8000-000000000001",
        "components": {"Sprite": {"texture": "dddddddd-0000-4000-8000-000000000000"}}})";
    CHECK(contains(sceneError(sceneWithEntities(sprite), &registry), "Sprite.texture: refers to asset"));

    // Camera following a missing entity.
    const std::string camera = R"({"id": "cccccccc-0000-4000-8000-000000000001",
        "components": {"Camera": {"follow": "eeeeeeee-0000-4000-8000-000000000000"}}})";
    CHECK(contains(sceneError(sceneWithEntities(camera)), "no entity with id"));

    // Controller without its required components.
    const std::string controller = R"({"id": "cccccccc-0000-4000-8000-000000000001",
        "components": {"PlatformerController": {}}})";
    CHECK(contains(sceneError(sceneWithEntities(controller)),
                   "requires Transform, KinematicBody and a collider (BoxCollider, CircleCollider, CapsuleCollider "
                   "or PolygonCollider) on the same entity"));
    // Any collider will do.
    for (const char* collider : {"BoxCollider", "CircleCollider", "CapsuleCollider", "PolygonCollider"}) {
        const std::string round = std::string(R"({"id": "cccccccc-0000-4000-8000-000000000001",
            "components": {"PlatformerController": {}, "Transform": {}, "KinematicBody": {}, ")") +
                                  collider + R"(": {}}})";
        CHECK(sceneError(sceneWithEntities(round)).empty());
    }
}

TEST_CASE("Tilemap rows are validated") {
    const auto tilemapScene = [](const std::string& rows) {
        return sceneWithEntities(std::string(R"({"id": "cccccccc-0000-4000-8000-000000000001",
            "components": {"Tilemap": {"tileset": ")") + kTextureId + R"(", "rows": )" + rows + "}}}");
    };
    auto ok = parseScene(tilemapScene(R"(["0 1 .", ". . 3"])"), "t");
    REQUIRE(ok.ok());
    const auto* map = ok->tryGet<Tilemap>(ok->entities().front());
    CHECK(map->width == 3);
    CHECK(map->height == 2);
    CHECK(map->tiles == std::vector<int>{0, 1, -1, -1, -1, 3});

    CHECK(contains(sceneError(tilemapScene(R"(["0 1 .", "0 1"])")), "rows[1]: has 2 tiles, but row 0 has 3"));
    CHECK(contains(sceneError(tilemapScene(R"(["0 x"])")), "'x' is not a tile index"));
    CHECK(contains(sceneError(tilemapScene(R"(["0 -1"])")), "'-1' is not a tile index"));
}

TEST_CASE("Scene hierarchy is saved and loaded, in any file order") {
    // Child listed before its parent; loading restores hierarchy order.
    const std::string json = sceneWithEntities(R"(
        {"id": "cccccccc-0000-4000-8000-000000000002", "name": "Child", "parent": "cccccccc-0000-4000-8000-000000000001",
         "components": {"Transform": {"position": [5, 0]}}},
        {"id": "cccccccc-0000-4000-8000-000000000001", "name": "Parent",
         "components": {"Transform": {"position": [100, 10]}}})");
    auto scene = parseScene(json, "h.scene.json");
    REQUIRE_MESSAGE(scene.ok(), (scene.ok() ? "" : scene.error().message));
    const Entity parent = scene->findByName("Parent");
    const Entity child = scene->findByName("Child");
    CHECK(scene->parent(child) == parent);
    CHECK(scene->entities().front() == parent);
    CHECK(scene->worldPosition(child) == Vec2{105, 10});

    const std::string saved = serializeScene(scene.value());
    CHECK(contains(saved, "\"parent\": \"cccccccc-0000-4000-8000-000000000001\""));
    auto again = parseScene(saved, "again");
    REQUIRE(again.ok());
    CHECK(serializeScene(again.value()) == saved);

    // A parent that does not exist, and a loop.
    const std::string missing = sceneWithEntities(R"(
        {"id": "cccccccc-0000-4000-8000-000000000002", "name": "Child", "parent": "cccccccc-0000-4000-8000-000000000009"})");
    CHECK(contains(sceneError(missing), "entities[0] ('Child').parent: no entity with id"));
    const std::string loop = sceneWithEntities(R"(
        {"id": "cccccccc-0000-4000-8000-000000000001", "name": "A", "parent": "cccccccc-0000-4000-8000-000000000002"},
        {"id": "cccccccc-0000-4000-8000-000000000002", "name": "B", "parent": "cccccccc-0000-4000-8000-000000000001"})");
    CHECK(contains(sceneError(loop), "form a loop"));
}

TEST_CASE("Scene format 2 Script components become Scripts lists") {
    const std::string v2 = std::string(R"({ "format": "px.scene", "formatVersion": 2, "name": "T", "entities": [
        {"id": "cccccccc-0000-4000-8000-000000000001", "name": "S",
         "components": {"Script": {"script": "dddddddd-0000-4000-8000-000000000001", "properties": {"speed": 2}}}}]})");
    auto scene = parseScene(v2, "v2.scene.json");
    REQUIRE_MESSAGE(scene.ok(), (scene.ok() ? "" : scene.error().message));
    const auto* scripts = scene->tryGet<Scripts>(scene->findByName("S"));
    REQUIRE(scripts != nullptr);
    REQUIRE(scripts->items.size() == 1);
    CHECK(scripts->items[0].script.toString() == "dddddddd-0000-4000-8000-000000000001");
    const auto* speed = scripts->items[0].findProperty("speed");
    REQUIRE(speed != nullptr);
    const double* speedValue = std::get_if<double>(&speed->value);
    REQUIRE(speedValue != nullptr);
    CHECK(*speedValue == 2.0);
    const std::string saved = serializeScene(scene.value());
    CHECK(contains(saved, "\"Scripts\": ["));
    CHECK_FALSE(contains(saved, "\"Script\":"));
}

TEST_CASE("Scene format 5 becomes 6: what never turned stays upright") {
    const std::string body = R"({"id": "cccccccc-0000-4000-8000-000000000001", "name": "Crate",
        "components": {"Transform": {"rotation": 30}, "BoxCollider": {"size": [16, 16]}, "PhysicsBody": {"mass": 2}}})";
    const auto file = [&](int version) {
        return std::string(R"({ "format": "px.scene", "formatVersion": )") + std::to_string(version) +
               R"(, "name": "T", "entities": [)" + body + "] }";
    };
    auto old = parseScene(file(5), "old.scene.json");
    REQUIRE_MESSAGE(old.ok(), (old.ok() ? "" : old.error().message));
    Entity crate = old->findByName("Crate");
    CHECK(old->get<BoxCollider>(crate).upright);
    CHECK_FALSE(old->get<PhysicsBody>(crate).turns);
    CHECK(old->get<PhysicsBody>(crate).mass == 2.0f);
    // Saving writes that down, and it stays.
    const std::string saved = serializeScene(old.value());
    CHECK(contains(saved, "\"formatVersion\": 6"));
    CHECK(contains(saved, "\"upright\": true"));
    CHECK(contains(saved, "\"turns\": false"));
    auto again = parseScene(saved, "saved.scene.json");
    REQUIRE(again.ok());
    CHECK(again->get<BoxCollider>(again->findByName("Crate")).upright);

    // New files: it turns, with its collider.
    auto fresh = parseScene(file(6), "new.scene.json");
    REQUIRE(fresh.ok());
    crate = fresh->findByName("Crate");
    CHECK_FALSE(fresh->get<BoxCollider>(crate).upright);
    CHECK(fresh->get<PhysicsBody>(crate).turns);
}

TEST_CASE("Polygon colliders: points are saved, loaded and checked") {
    const auto polygon = [](const std::string& points) {
        return R"({ "format": "px.scene", "formatVersion": 6, "name": "T", "entities": [
            {"id": "cccccccc-0000-4000-8000-000000000001", "name": "Rock",
             "components": {"Transform": {}, "PolygonCollider": {"points": )" +
               points + "}}}] }";
    };
    auto scene = parseScene(polygon("[[0, -8], [10.5, 8], [-8, 8]]"), "rock.scene.json");
    REQUIRE_MESSAGE(scene.ok(), (scene.ok() ? "" : scene.error().message));
    const std::vector<Vec2> want{{0, -8}, {10.5f, 8}, {-8, 8}};
    CHECK(scene->get<PolygonCollider>(scene->findByName("Rock")).points == want);
    auto again = parseScene(serializeScene(scene.value()), "again.scene.json");
    REQUIRE(again.ok());
    CHECK(again->get<PolygonCollider>(again->findByName("Rock")).points == want);

    const std::string where = "entities[0] ('Rock').components.PolygonCollider.points";
    CHECK(contains(sceneError(polygon("[[0, 0], [1, 1]]")), where + ": needs at least 3 points"));
    CHECK(contains(sceneError(polygon("[[0, 0], [1, 1], [2, 2]]")), where + ": all its points are on one line"));
    CHECK(contains(sceneError(polygon("[[0, 0], [8, 8], [8, 0], [0, 8]]")), where + ": two of its sides cross"));
    CHECK(contains(sceneError(polygon("[[0, 0], [1], [2, 2]]")), "points[1]: expected [x, y]"));
    CHECK(contains(sceneError(polygon("7")), "expected an array of points"));
    std::string many = "[";
    for (int i = 0; i < 65; ++i)
        many += (i > 0 ? ", [" : "[") + std::to_string(i) + ", " + std::to_string(i * i) + "]";
    CHECK(contains(sceneError(polygon(many + "]")), "too many points; the limit is 64"));
}

TEST_CASE("Value ranges come from the component descriptors") {
    const auto withComponent = [](const std::string& components) {
        return sceneWithEntities(R"({"id": "cccccccc-0000-4000-8000-000000000001", "name": "E", "components": )" +
                                 components + "}");
    };
    CHECK(contains(sceneError(withComponent(R"({"Transform": {}, "BoxCollider": {"size": [0, 4]}, "KinematicBody": {},
        "PlatformerController": {}})")),
                   "entities[0] ('E').components.BoxCollider.size: must be positive"));
    CHECK(contains(sceneError(withComponent(R"({"Transform": {}, "BoxCollider": {}, "KinematicBody": {},
        "PlatformerController": {"jumpCutMultiplier": 2}})")),
                   "PlatformerController.jumpCutMultiplier: must be between 0 and 1"));
    CHECK(contains(sceneError(withComponent(R"({"Transform": {}, "BoxCollider": {}, "KinematicBody": {},
        "PlatformerController": {"gravity": -1}})")),
                   "PlatformerController.gravity: may not be negative"));
    CHECK(contains(sceneError(withComponent(R"({"Camera": {"zoom": 100}})")),
                   "Camera.zoom: must be greater than 0 and at most 64"));
    CHECK(contains(sceneError(withComponent(R"({"SpriteAnimation": {"frames": [[0, 0, 8, 8]], "framesPerSecond": 0}})")),
                   "SpriteAnimation.framesPerSecond: must be greater than 0 and at most 240"));
    CHECK(contains(sceneError(withComponent(R"({"Tags": ["ok", ""]})")), "entries must be 1 to 64 characters"));
    // Runtime fields are not part of files.
    CHECK(contains(sceneError(withComponent(R"({"KinematicBody": {"velocity": [1, 2]}})")), "unknown field 'velocity'"));
}

TEST_CASE("Every component survives a save and load with its descriptor") {
    // Build an entity with every component type, using non-default values
    // where the descriptors allow, and check the file round-trips exactly.
    assets::AssetRegistry registry;
    const assets::AssetId texture{*Guid::parse(kTextureId)};
    const assets::AssetId script{*Guid::parse("aaaaaaaa-0000-4000-8000-000000000003")};
    REQUIRE(registry.add({texture, assets::AssetType::Texture, "t", "t.png", assets::TextureFilter::Nearest}).ok());
    REQUIRE(registry.add({script, assets::AssetType::Script, "s", "s.luau", assets::TextureFilter::Nearest}).ok());
    const assets::AssetId prefab{*Guid::parse("aaaaaaaa-0000-4000-8000-000000000004")};
    REQUIRE(registry.add({prefab, assets::AssetType::Prefab, "p", "p.prefab.json", assets::TextureFilter::Nearest}).ok());

    Scene scene;
    const Entity e = scene.createEntity("Everything");
    // Services, module scripts, teams, layers and screen effects stand alone (tested in test_services.cpp,
    // test_layers.cpp and test_screen_effects.cpp).
    const auto alone = [](const ComponentInfo& c) {
        return c.name == "Service" || c.name == "ModuleScript" || c.name == "Team" || c.name == "Layer" ||
               c.category == "Effects";
    };
    for (const ComponentInfo& c : componentTypes()) {
        if (!alone(c)) c.add(scene, e);
    }
    scene.get<Sprite>(e).texture = texture;
    scene.get<SpriteAnimation>(e).frames = {Rect{0, 0, 8, 8}, Rect{8, 0, 8, 8}};
    auto& map = scene.get<Tilemap>(e);
    map.tileset = texture;
    map.width = 2;
    map.height = 1;
    map.tiles = {3, -1};
    scene.get<Tags>(e).values = {"a", "b"};
    scene.get<Scripts>(e).items = {AttachedScript{script, {{"n", 1.5}, {"v", Vec2{1, 2}}}}, AttachedScript{script, {}}};
    scene.get<Camera>(e).follow = scene.get<EntityInfo>(e).id;
    scene.get<PrefabInstance>(e).prefab = prefab;
    CHECK(validateEntity(scene, e, &registry).empty());

    scene::ensureServices(scene); // as a scene file gets when it is read
    const std::string first = serializeScene(scene);
    auto loaded = parseScene(first, "all", &registry);
    REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
    CHECK(serializeScene(loaded.value()) == first);
    for (const ComponentInfo& c : componentTypes()) {
        if (!alone(c)) CHECK_MESSAGE(c.has(loaded.value(), loaded->entities().front()), c.name);
    }
    CHECK(loaded->get<Scripts>(loaded->entities().front()).items.size() == 2);

    // Validation catches what the loader would reject.
    scene.get<Sprite>(e).texture = assets::AssetId{*Guid::parse(kSceneId)};
    REQUIRE(registry.add({assets::AssetId{*Guid::parse(kSceneId)}, assets::AssetType::Scene, "sc", "s.scene.json",
                          assets::TextureFilter::Nearest}).ok());
    const auto problems = validateEntity(scene, e, &registry);
    REQUIRE(problems.size() == 1);
    CHECK(problems[0].component == "Sprite");
    CHECK(problems[0].field == "texture");
    CHECK(contains(problems[0].message, "is a scene, not a texture"));
    scene.registry().remove<KinematicBody>(e);
    CHECK(contains(validateEntity(scene, e, &registry).back().message,
                   "requires Transform, KinematicBody and a collider"));
}

TEST_CASE("Descriptors: names, labels and requirements") {
    std::vector<std::string> seen;
    for (const ComponentInfo& c : componentTypes()) {
        CHECK(std::find(seen.begin(), seen.end(), std::string(c.name)) == seen.end());
        seen.emplace_back(c.name);
        CHECK_FALSE(c.description.empty());
        for (const FieldInfo& f : c.fields) {
            CHECK_MESSAGE(!f.description.empty(), c.name, ".", f.name);
            CHECK(f.access != nullptr);
            // What Studio lets a number field hold, a file may hold too: a level can always be saved.
            if (!f.range.bounded()) continue;
            CAPTURE(c.name);
            CAPTURE(f.name);
            if (f.kind == FieldKind::Int) {
                CHECK(f.range.contains(f.range.leastInt()));
                CHECK(f.range.contains(f.range.mostInt()));
                CHECK(f.range.leastInt() < f.range.mostInt());
            } else {
                CHECK(f.range.contains(f.range.least(f.step)));
                CHECK(f.range.contains(f.range.most()));
                CHECK(f.range.least(f.step) < f.range.most());
            }
        }
    }
    const NumberRange positive{0.0, kUnbounded, true};
    CHECK(positive.least(1.0f) == 0.01f);
    CHECK(positive.least(0.05f) == 0.001f);
    CHECK(positive.leastInt() == 1);
    CHECK(positive.most() == std::numeric_limits<float>::max());
    CHECK(positive.mostInt() == std::numeric_limits<int>::max());
    const NumberRange atMostTen{-kUnbounded, 10.0};
    CHECK(atMostTen.least(1.0f) == std::numeric_limits<float>::lowest());
    CHECK(atMostTen.leastInt() == std::numeric_limits<int>::min());
    CHECK(atMostTen.most() == 10.0f);
    // A limit that no float is exactly (0.99 becomes a hair more) can be reached and saved.
    const NumberRange threshold{0.01, 0.99};
    CHECK(threshold.contains(0.99f));
    CHECK(threshold.contains(0.01f));
    CHECK_FALSE(threshold.contains(0.9901));
    CHECK_FALSE(threshold.contains(0.0099));
    CHECK_FALSE(threshold.contains(std::numeric_limits<double>::quiet_NaN()));
    CHECK_FALSE(NumberRange{0.0, 1.0, true}.contains(0.0));
    CHECK(findComponentType("PlatformerController")->findField("jumpCutMultiplier")->displayLabel() ==
          "Jump Cut Multiplier");
    CHECK(findComponentType("Sprite")->findField("flipX")->displayLabel() == "Flip X");
    CHECK(findComponentType("BoxCollider")->findField("isTrigger")->displayLabel() == "Trigger");

    Scene scene;
    const Entity e = scene.createEntity("E");
    const ComponentInfo& controller = *findComponentType("PlatformerController");
    const auto missing = missingRequirements(scene, e, controller);
    REQUIRE(missing.size() == 3);
    CHECK(missing[0]->name == "Transform");
    CHECK(missing[1]->name == "BoxCollider");
    CHECK(missing[2]->name == "KinematicBody");
    for (const auto* m : missing) m->add(scene, e);
    controller.add(scene, e);
    REQUIRE(dependents(scene, e, *findComponentType("BoxCollider")).size() == 1);
    CHECK(dependents(scene, e, *findComponentType("Sprite")).empty());

    // With another collider beside it, the box is not needed any more...
    scene.set(e, CircleCollider{});
    CHECK(dependents(scene, e, *findComponentType("BoxCollider")).empty());
    scene.registry().remove<BoxCollider>(e);
    // ...and then the circle is: nothing is missing.
    CHECK(missingRequirements(scene, e, controller).empty());
    CHECK(dependents(scene, e, *findComponentType("CircleCollider")).size() == 1);
}

TEST_CASE("Copy and paste of entities keeps internal references") {
    Scene scene;
    const Entity group = scene.createEntity("Group");
    const Entity hero = scene.createEntity("Hero", group);
    scene.set(hero, Transform{{3, 4}});
    const Entity cam = scene.createEntity("Cam", group);
    scene.set(cam, Camera{scene.get<EntityInfo>(hero).id});
    const Entity outside = scene.createEntity("Outside");
    const Entity follower = scene.createEntity("Follower");
    scene.set(follower, Camera{scene.get<EntityInfo>(outside).id});

    const Entity roots[] = {group, follower, hero}; // hero is inside group: copied once
    const std::string clip = serializeEntities(scene, roots);
    CHECK(contains(clip, "\"format\": \"px.entities\""));

    auto pasted = pasteEntities(scene, clip, nullptr);
    REQUIRE_MESSAGE(pasted.ok(), (pasted.ok() ? "" : pasted.error().message));
    REQUIRE(pasted->size() == 2);
    const Entity groupCopy = (*pasted)[0];
    CHECK(scene.get<EntityInfo>(groupCopy).name == "Group");
    const auto kids = scene.children(groupCopy);
    REQUIRE(kids.size() == 2);
    // The copied camera follows the copied hero, not the original.
    CHECK(scene.get<Camera>(kids[1]).follow == scene.get<EntityInfo>(kids[0]).id);
    // A reference to an entity outside the copied set is kept (it exists in this scene).
    CHECK(scene.get<Camera>((*pasted)[1]).follow == scene.get<EntityInfo>(outside).id);

    // Pasting into another scene drops references that do not exist there.
    Scene other;
    auto intoOther = pasteEntities(other, clip, nullptr);
    REQUIRE(intoOther.ok());
    CHECK(other.get<Camera>((*intoOther)[1]).follow.isNil());

    CHECK_FALSE(pasteEntities(scene, "{\"format\": \"px.scene\"}", nullptr).ok());
}

TEST_CASE("Component reference document is up to date") {
    // Regenerate with: px-headless --print-component-reference > docs/components.md
    DirectoryFileSystem docs(PX_DOCS_DIR);
    auto text = docs.readText("components.md");
    REQUIRE_MESSAGE(text.ok(), "docs/components.md is missing");
    std::string onDisk = text.value();
    std::erase(onDisk, '\r'); // git may check text files out with CRLF line endings (Windows)
    const bool upToDate = onDisk == generateComponentReferenceMarkdown();
    CHECK_MESSAGE(upToDate, "docs/components.md is out of date; regenerate it with px-headless --print-component-reference");
}

TEST_CASE("The example projects are stored exactly as Studio saves them") {
    // So opening and saving them in Studio produces no changes. Regenerate with
    // tools/generate_example_project.py and tools/generate_topdown_example.py
    // (which run px-headless --resave).
    for (const char* example : {"platformer", "topdown"}) {
        CAPTURE(example);
        DirectoryFileSystem fs(std::string(PX_EXAMPLES_DIR) + "/" + example);
        auto manifestText = fs.readText("project.json");
        REQUIRE(manifestText.ok());
        std::string manifestOnDisk = manifestText.value();
        std::erase(manifestOnDisk, '\r');
        auto manifest = parseProjectManifest(manifestOnDisk, "project.json");
        REQUIRE(manifest.ok());
        CHECK(serializeProjectManifest(manifest.value()) == manifestOnDisk);
        for (const auto& entry : manifest->assets.entries()) {
            if (entry.type != assets::AssetType::Scene && entry.type != assets::AssetType::Prefab &&
                entry.type != assets::AssetType::Animation && entry.type != assets::AssetType::Tileset &&
                entry.type != assets::AssetType::Graph) {
                continue;
            }
            auto text = fs.readText(entry.path);
            REQUIRE(text.ok());
            std::string onDisk = text.value();
            std::erase(onDisk, '\r');
            if (entry.type == assets::AssetType::Graph) {
                auto graph = scripting::parseGraph(onDisk, entry.path);
                REQUIRE_MESSAGE(graph.ok(), (graph.ok() ? "" : graph.error().message));
                CHECK_MESSAGE(scripting::serializeGraph(graph.value()) == onDisk, entry.path,
                              " is not in canonical form; run px-headless examples/<name> --resave");
                continue;
            }
            if (entry.type == assets::AssetType::Tileset) {
                auto tileset = parseTileset(onDisk, entry.path, &manifest->assets);
                REQUIRE_MESSAGE(tileset.ok(), (tileset.ok() ? "" : tileset.error().message));
                CHECK_MESSAGE(serializeTileset(tileset.value()) == onDisk, entry.path,
                              " is not in canonical form; run px-headless examples/<name> --resave");
                continue;
            }
            if (entry.type == assets::AssetType::Animation) {
                auto clip = parseAnimation(onDisk, entry.path, &manifest->assets);
                REQUIRE_MESSAGE(clip.ok(), (clip.ok() ? "" : clip.error().message));
                CHECK_MESSAGE(serializeAnimation(clip.value()) == onDisk, entry.path,
                              " is not in canonical form; run px-headless examples/<name> --resave");
                continue;
            }
            if (entry.type == assets::AssetType::Prefab) {
                auto prefab = parsePrefab(onDisk, entry.path, &manifest->assets);
                REQUIRE_MESSAGE(prefab.ok(), (prefab.ok() ? "" : prefab.error().message));
                CHECK_MESSAGE(serializePrefab(prefab.value()) == onDisk, entry.path,
                              " is not in canonical form; run px-headless examples/<name> --resave");
                continue;
            }
            auto scene = parseScene(onDisk, entry.path, &manifest->assets);
            REQUIRE(scene.ok());
            CHECK_MESSAGE(serializeScene(scene.value()) == onDisk, entry.path, " is not in canonical form; run "
                                                                               "px-headless examples/<name> --resave");
        }
    }
}

TEST_CASE("Products in project.json: passes and consumables, parsed, checked, written back") {
    const auto withProducts = [](const std::string& products) {
        return std::string(R"({"format": "px.project", "formatVersion": 2, "id": "aaaaaaaa-0000-4000-8000-000000000001",
            "name": "T", "startScene": "aaaaaaaa-0000-4000-8000-000000000002",
            "assets": [{"id": "aaaaaaaa-0000-4000-8000-000000000002", "type": "scene", "path": "s.scene.json"}],
            "products": )") + products + "}";
    };
    auto ok = parseProjectManifest(withProducts(R"([{"id": "vip", "name": "VIP", "description": "A golden name", "price": 100},
        {"id": "coins_50", "name": "50 coins", "price": 5, "kind": "consumable"}])"), "test");
    REQUIRE_MESSAGE(ok.ok(), (ok.ok() ? "" : ok.error().message));
    REQUIRE(ok->products.size() == 2);
    CHECK(ok->products[0].kind == ProductKind::Pass); // the default
    CHECK(ok->products[0].price == 100);
    CHECK(ok->products[1].kind == ProductKind::Consumable);
    CHECK(ok->findProduct("coins_50") != nullptr);
    CHECK(ok->findProduct("nope") == nullptr);
    auto again = parseProjectManifest(serializeProjectManifest(*ok), "again");
    REQUIRE(again.ok());
    REQUIRE(again->products.size() == 2);
    CHECK(again->products[0].description == "A golden name");
    CHECK(again->products[1].kind == ProductKind::Consumable);
    CHECK(again->products[1].description.empty());

    const auto error = [&](const std::string& products) {
        auto r = parseProjectManifest(withProducts(products), "t");
        return r.ok() ? std::string() : r.error().message;
    };
    CHECK(contains(error(R"([{"id": "VIP", "price": 1}])"), "a-z, 0-9"));
    CHECK(contains(error(R"([{"id": "vip", "price": 0}])"), "1 to 1000000 Pixels"));
    CHECK(contains(error(R"([{"id": "vip"}])"), "price"));
    CHECK(contains(error(R"([{"id": "vip", "price": 5, "kind": "subscription"}])"), "consumable"));
    CHECK(contains(error(R"([{"id": "vip", "price": 5}, {"id": "vip", "price": 6}])"), "used twice"));
    CHECK(contains(error(R"([{"id": "vip", "price": 5, "name": "Two\nlines"}])"), "one line"));
    CHECK(contains(error(R"([{"id": "vip", "price": 5, "colour": "gold"}])"), "colour"));
}
