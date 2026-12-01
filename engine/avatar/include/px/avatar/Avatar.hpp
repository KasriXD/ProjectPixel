#pragma once

// Players' avatars (docs/avatars.md): a body in one of the catalog's skin
// tones wearing items (a face, hair, a hat, glasses, something at the neck
// and on the back, a shirt, pants and shoes), drawn into a sheet of 24x32
// frames: standing, walking, jumping and falling seen from the side (facing
// right; mirrored for left), and standing and walking from the front and the
// back (top-down games).
//
// A look is text: "s2;face_smile;hair_short_brown;shirt_tee_blue;..." (the
// skin tone, then item ids). The platform stores each account's look and
// checks the items are theirs; games get it with the player's join ticket.
#include "px/assets/Image.hpp"
#include "px/core/Color.hpp"
#include "px/core/Math.hpp"
#include "px/core/Result.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace px::avatar {

inline constexpr int kCellWidth = 24;
inline constexpr int kCellHeight = 32;
inline constexpr int kSheetColumns = 4;
inline constexpr int kSheetRows = 7;
inline constexpr int kSheetWidth = kCellWidth * kSheetColumns;
inline constexpr int kSheetHeight = kCellHeight * kSheetRows;
inline constexpr std::size_t kMaxLookLength = 400;

enum class Pose { Idle = 0, Walk = 1, Jump = 2, Fall = 3 };
// Right and Left are the side view (Left mirrored), Down the front, Up the back.
enum class Direction { Right = 0, Left = 1, Down = 2, Up = 3 };

struct Skin {
    int id = 0;
    std::string name;
    Color color;
    int sheet = 0; // the body (back pass)
    int front = 0; // the near arms (front pass)
};

struct Item {
    std::string id;
    std::string name;
    std::string slot; // "face", "hair", "hat", "glasses", "neck", "back", "shirt", "pants", "shoes"
    std::string description;
    int price = 0;    // in Pixels (the platform's currency)
    int sheet = 0;    // back pass
    int front = -1;   // front pass (-1: none)
    bool starter = false; // everyone has it
};

class Catalog {
public:
    // The catalog compiled into the engine.
    [[nodiscard]] static const Catalog& builtIn();
    [[nodiscard]] static Result<Catalog> parse(std::string_view json);

    [[nodiscard]] const Item* find(std::string_view id) const;
    [[nodiscard]] const std::vector<Item>& items() const { return m_items; }
    [[nodiscard]] const std::vector<Skin>& skins() const { return m_skins; }
    [[nodiscard]] const std::vector<std::string>& slots() const { return m_slots; }
    // Slots in the order they are drawn, with "body" for the body.
    [[nodiscard]] const std::vector<std::string>& drawOrder() const { return m_drawOrder; }
    [[nodiscard]] const std::string& defaultLook() const { return m_defaultLook; }
    [[nodiscard]] Color outline() const { return m_outline; }
    [[nodiscard]] int atlasColumns() const { return m_atlasColumns; }

private:
    std::vector<Item> m_items;
    std::vector<Skin> m_skins;
    std::vector<std::string> m_slots;
    std::vector<std::string> m_drawOrder;
    std::string m_defaultLook;
    Color m_outline = colors::black;
    int m_atlasColumns = 16;
};

struct Look {
    int skin = 0;
    std::map<std::string, std::string, std::less<>> items; // slot -> item id

    // "s2;face_smile;..." with the items in the catalog's slot order.
    [[nodiscard]] std::string toString(const Catalog& catalog = Catalog::builtIn()) const;
    bool operator==(const Look&) const = default;
};

// Reads a look, keeping what the catalog knows: unknown items and a skin
// out of range are dropped (the default skin), a later item in a slot
// replaces an earlier one. Empty text is the catalog's default look.
[[nodiscard]] Look parseLook(std::string_view text, const Catalog& catalog = Catalog::builtIn());
// parseLook(text).toString(): the same look, written the one way.
[[nodiscard]] std::string normalizeLook(std::string_view text, const Catalog& catalog = Catalog::builtIn());

// The look drawn: every item's back pass in the catalog's draw order, then
// the front passes, then a one-pixel outline around the figure in each frame.
// kSheetWidth x kSheetHeight.
[[nodiscard]] assets::Image composeSheet(const Look& look, const Catalog& catalog = Catalog::builtIn());

// Where a frame is in a sheet, and how many frames a pose has from a direction.
[[nodiscard]] Rect frameRect(Pose pose, Direction direction, int frame);
[[nodiscard]] int frameCount(Pose pose, Direction direction);
// Frames per second of a pose's animation.
[[nodiscard]] float framesPerSecond(Pose pose);

// The compiled-in files (the platform serves them to its website).
[[nodiscard]] std::string_view atlasPng();
[[nodiscard]] std::string_view catalogJson();

} // namespace px::avatar
