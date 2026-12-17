#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Guid.hpp"
#include "px/core/Keys.hpp"
#include "px/core/Math.hpp"
#include "px/core/Result.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Project manifest: the root file of a game project ("project.json").
// Format reference: docs/project-format.md.
namespace px::project {

inline constexpr int kProjectFormatVersion = 2;
inline constexpr std::string_view kProjectFileName = "project.json";
// The optional "description" (shown on a platform's game page).
inline constexpr std::size_t kMaxProjectDescriptionBytes = 1000; // as a platform game's description

// Hard limits that keep untrusted projects from exhausting resources.
inline constexpr std::size_t kMaxInputActions = 32;
inline constexpr std::size_t kMaxAssets = 10000;

enum class ScalingMode {
    Integer,   // largest whole-number scale that fits; best for pixel art
    Letterbox, // fractional scale preserving aspect ratio
};

// How phones and tablets are held for the game (docs/project-format.md,
// docs/input-devices.md#screen-shapes). Auto: as the resolution is shaped.
enum class Orientation { Auto, Landscape, Portrait, Any };
// Screens shaped unlike the game: Bars keeps the game's exact size with
// borders; Expand shows more of the world on the longer side instead.
enum class ScreenFit { Bars, Expand };
[[nodiscard]] std::string_view orientationName(Orientation o) noexcept; // "auto", "landscape", ...
[[nodiscard]] std::optional<Orientation> parseOrientation(std::string_view name) noexcept;
// How the game looks (docs/high-resolution.md): Pixel is pixel-perfect pixel
// art; Smooth is high-resolution art that scales smoothly and moves by the
// screen's own pixels.
enum class Look { Pixel, Smooth };
[[nodiscard]] std::string_view lookName(Look look) noexcept; // "pixel", "smooth"
[[nodiscard]] std::optional<Look> parseLook(std::string_view name) noexcept;
// How things move on the screen (docs/smooth-movement.md): Pixel puts them on
// whole game pixels at each tick (pixel-perfect); Smooth draws them on the
// screen's own pixels and between ticks, and pixel art that turns or grows
// with soft edges between its pixels. Drawing only: the game is the same.
enum class Movement { Pixel, Smooth };
[[nodiscard]] std::string_view movementName(Movement movement) noexcept; // "pixel", "smooth"
[[nodiscard]] std::optional<Movement> parseMovement(std::string_view name) noexcept;

struct DisplaySettings {
    Vec2i virtualResolution{320, 180}; // game's logical screen size in pixels
    ScalingMode scaling = ScalingMode::Integer;
    int windowScale = 3; // initial desktop window size = virtualResolution * windowScale
    Orientation orientation = Orientation::Auto;
    ScreenFit fit = ScreenFit::Bars;
    Look look = Look::Pixel;
    // Unset: as the look (Smooth for the smooth look). Written only when set.
    std::optional<Movement> movement;
    [[nodiscard]] Movement movementOrLook() const {
        return movement.value_or(look == Look::Smooth ? Movement::Smooth : Movement::Pixel);
    }
    // How much larger the game's screen items (Text with `screen`, panels,
    // bars, buttons) are drawn on phones and on tablets (docs/game-ui.md#phones-and-tablets):
    // 1 = as designed, up to 3. Computers always draw them as designed.
    float phoneScreenScale = 1.0f;
    float tabletScreenScale = 1.0f;
    // How much closer the cameras show the world on phones and on tablets
    // (docs/cameras.md#phones): 1 = as on a computer, 1.5 = everything half
    // as large again and less of the world; 0.5 to 4. Computers: 1.
    float phoneWorldZoom = 1.0f;
    float tabletWorldZoom = 1.0f;
    // The font of the engine's own words on the game's screen (the objective
    // line, the control hints, "LEVEL COMPLETE!"; docs/text.md#the-engines-own-words).
    // Unset: the small pixel font. Written only when set.
    std::optional<assets::AssetId> uiFont;
    // Fonts for the letters a text's font lacks (docs/text.md#fallback-fonts):
    // outline fonts, tried in order (a Chinese font, then a Korean one...).
    // At most 8. Written only when there are some.
    std::vector<assets::AssetId> fallbackFonts;
    // Landscape or Portrait for Auto (by the resolution's shape); Any stays Any.
    [[nodiscard]] Orientation heldAs() const {
        if (orientation != Orientation::Auto) return orientation;
        return virtualResolution.x >= virtualResolution.y ? Orientation::Landscape : Orientation::Portrait;
    }
};

// Version of the gameplay scripting API this engine provides. Projects state
// the version they were written for; see docs/scripting.md#api-versioning.
inline constexpr int kScriptApiVersion = 1;

struct ScriptingSettings {
    int apiVersion = kScriptApiVersion;
};

// The kind of game, chosen when the project is created. It decides what
// Studio offers (the player preset, input actions, starter objects), not
// what the engine can run: any component works in any project.
enum class GameType {
    Platformer, // side view with gravity and jumping
    TopDown,    // seen from above, moving in all directions
};
[[nodiscard]] std::string_view gameTypeName(GameType type) noexcept; // "platformer", "topdown"
[[nodiscard]] std::optional<GameType> parseGameType(std::string_view name) noexcept;

// The creator's chat settings (docs/chat.md): what players may say in the game.
enum class ChatMode {
    Free,    // anything (the word list and contact details are hidden), and the quick phrases
    Phrases, // only the quick phrases
    Off,     // no chat
};
[[nodiscard]] std::string_view chatModeName(ChatMode mode) noexcept; // "free", "phrases", "off"
inline constexpr std::size_t kMaxChatPhrases = 24;
inline constexpr std::size_t kMaxChatPhraseLength = 40;
struct ChatSettings {
    ChatMode mode = ChatMode::Free;
    std::vector<std::string> phrases; // empty: defaultChatPhrases()
    bool operator==(const ChatSettings&) const = default;
};
// "Hi!", "Good game!" ...: the quick phrases of a game that has none of its own.
[[nodiscard]] const std::vector<std::string>& defaultChatPhrases();
// The phrases a game offers: its own, or the default ones.
[[nodiscard]] const std::vector<std::string>& chatPhrases(const ChatSettings& chat);

// The touch controls' layout (docs/input-devices.md#your-layout): where the
// creator puts the joystick and the buttons, and which buttons there are.
// Players change it for themselves (kept per game) in the same shape.
inline constexpr std::size_t kMaxTouchButtons = 8;
inline constexpr std::size_t kMaxTouchLabel = 8;   // letters on a button
inline constexpr float kMinTouchButtonMm = 6.0f;   // a button's width, millimetres
inline constexpr float kMaxTouchButtonMm = 30.0f;
inline constexpr float kMinTouchStickMm = 14.0f;   // the joystick's width
inline constexpr float kMaxTouchStickMm = 40.0f;
struct TouchButtonDef {
    std::string action;   // the action it presses (not a move_ action)
    std::string label;    // what it says; empty: from the action's name
    Vec2 at{-1.0f, -1.0f}; // its centre as a share of the screen (0..1); negative: placed automatically
    float sizeMm = 0.0f;  // its width in millimetres; 0: automatic (12, the first 15)
    bool operator==(const TouchButtonDef&) const = default;
};
struct TouchSettings {
    bool show = true;           // false: no built-in touch controls (the game draws its own)
    Vec2 stickAt{-1.0f, -1.0f}; // the joystick's (or direction pad's) resting centre; negative: bottom left
    float stickMm = 0.0f;       // the joystick's width; 0: automatic (24)
    // Empty: one button for each of the first four actions that are not move_.
    std::vector<TouchButtonDef> buttons;
    bool operator==(const TouchSettings&) const = default;
    [[nodiscard]] const TouchButtonDef* find(std::string_view action) const {
        for (const auto& b : buttons) {
            if (b.action == action) return &b;
        }
        return nullptr;
    }
};
// A player's own layout for one game (kept by the player app), as JSON.
[[nodiscard]] Result<TouchSettings> parseTouchLayout(std::string_view json, std::string_view sourceName);
[[nodiscard]] std::string serializeTouchLayout(const TouchSettings& layout);

struct ProjectSettings {
    GameType gameType = GameType::Platformer;
    int tickRate = 60; // fixed simulation steps per second
    DisplaySettings display;
    ScriptingSettings scripting;
    ChatSettings chat;
    TouchSettings touch;
};

struct InputAction {
    std::string name;      // e.g. "jump"; [a-z0-9_], used by gameplay code
    std::vector<Key> keys; // default keyboard bindings
};

struct InputConfig {
    std::vector<InputAction> actions; // order defines action ids

    [[nodiscard]] const InputAction* find(std::string_view name) const {
        for (const auto& a : actions) {
            if (a.name == name) return &a;
        }
        return nullptr;
    }
};

// Leaderboards the game's scripts submit scores to (Leaderboard.submit);
// the platform keeps each player's best (docs/leaderboards.md).
inline constexpr std::size_t kMaxLeaderboards = 8;
inline constexpr std::size_t kMaxLeaderboardTitle = 40;
enum class LeaderboardOrder { Highest, Lowest }; // which score is best
enum class ScoreFormat { Number, Time };        // Time: seconds, shown as m:ss.cc
[[nodiscard]] std::string_view leaderboardOrderName(LeaderboardOrder order) noexcept; // "highest", "lowest"
[[nodiscard]] std::string_view scoreFormatName(ScoreFormat format) noexcept;          // "number", "time"
[[nodiscard]] std::optional<LeaderboardOrder> parseLeaderboardOrder(std::string_view name) noexcept;
[[nodiscard]] std::optional<ScoreFormat> parseScoreFormat(std::string_view name) noexcept;
// [a-z0-9_], 1-32 characters.
[[nodiscard]] bool isValidLeaderboardId(std::string_view id) noexcept;
// "1234", "12.5", or "1:02.34" for times.
[[nodiscard]] std::string formatScore(double value, ScoreFormat format);

struct LeaderboardDef {
    std::string id;    // used by scripts
    std::string title; // shown to players
    LeaderboardOrder order = LeaderboardOrder::Highest;
    ScoreFormat format = ScoreFormat::Number;
    [[nodiscard]] bool better(double a, double b) const { return order == LeaderboardOrder::Highest ? a > b : a < b; }
};

// Things a game sells for Pixels (docs/store.md): its scripts offer them with
// Store.prompt, the engine asks the player, the platform charges at the price
// published here. A pass is bought once and kept (Store.owns); a consumable
// can be bought again and again (the game decides what it gives).
inline constexpr std::size_t kMaxProducts = 50;
inline constexpr std::size_t kMaxProductName = 40;
inline constexpr std::size_t kMaxProductDescription = 200;
inline constexpr std::int64_t kMaxProductPrice = 1'000'000;
enum class ProductKind { Pass, Consumable };
[[nodiscard]] std::string_view productKindName(ProductKind kind) noexcept; // "pass", "consumable"
[[nodiscard]] std::optional<ProductKind> parseProductKind(std::string_view name) noexcept;

struct ProductDef {
    std::string id;          // used by scripts: [a-z0-9_], 1-32 characters
    std::string name;        // shown to players
    std::string description; // optional, one or two sentences
    std::int64_t price = 0;  // Pixels, 1 to kMaxProductPrice
    ProductKind kind = ProductKind::Pass;
};

// Groups every player is in when the game runs without the platform (in
// Studio, played on this computer, or on a server you start yourself), so
// scripts that read groups (Groups.of, docs/scripting.md#groups) can be
// tried before publishing. On the platform a player's real groups are used.
inline constexpr std::size_t kMaxTestGroups = 10;
inline constexpr std::size_t kMaxTestGroupName = 40; // characters, as a real group's name
inline constexpr std::size_t kMaxTestRoleName = 30;
struct TestGroup {
    std::int64_t id = 1; // the group's number on the platform (its page: #group=ID)
    std::string name;    // 1-40 characters
    std::string role = "Member";
    int rank = 1; // 1-255 (255: the owner)
    bool operator==(const TestGroup&) const = default;
};

// What is wrong with a test group ("" when nothing), in words for the creator.
[[nodiscard]] std::string testGroupProblem(const TestGroup& group);

struct ProjectManifest {
    int formatVersion = kProjectFormatVersion;
    Guid id;
    std::string name;
    std::string description;   // a few sentences for the game's page on a platform (optional)
    std::string engineVersion; // engine version that last wrote the file (informational)
    assets::AssetId startScene;
    ProjectSettings settings;
    InputConfig input;
    assets::AssetRegistry assets;
    std::vector<LeaderboardDef> leaderboards;
    std::vector<ProductDef> products;
    std::vector<TestGroup> testGroups; // written only when there are some

    [[nodiscard]] const ProductDef* findProduct(std::string_view productId) const {
        for (const auto& p : products) {
            if (p.id == productId) return &p;
        }
        return nullptr;
    }

    [[nodiscard]] const LeaderboardDef* findLeaderboard(std::string_view boardId) const {
        for (const auto& b : leaderboards) {
            if (b.id == boardId) return &b;
        }
        return nullptr;
    }
};

[[nodiscard]] Result<ProjectManifest> parseProjectManifest(std::string_view json, std::string_view sourceName);
[[nodiscard]] Result<ProjectManifest> loadProjectManifest(const IFileSystem& fs);
[[nodiscard]] std::string serializeProjectManifest(const ProjectManifest& manifest);

} // namespace px::project
