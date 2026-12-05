#pragma once

#include "px/core/Math.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/Input.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

// On-screen controls for touch screens (phones, tablets, touch laptops):
// a joystick (or a direction pad) for the move_* actions and a round button
// for each other action, laid out from the project's actions and sized in
// millimetres so they suit a thumb on any screen. Layout, finger tracking and
// hit testing, in the game's virtual pixels; the player draws them
// (docs/input-devices.md#touch-controls).
namespace px::runtime {

enum class TouchStyle {
    FloatingStick, // the joystick appears where the left thumb lands (the default)
    FixedStick,    // the joystick stays in its place, bottom left
    DPad,          // four (or two) arrows
};

struct TouchButton {
    std::string label;          // "JUMP", or an arrow
    std::string action;         // the action's name (empty for the direction pad's arrows)
    std::uint32_t actions = 0;  // bit mask
    Rect area;                  // what is drawn (a circle in this square when round)
    bool round = false;
    bool arrow = false;         // a direction of the pad
    bool primary = false;       // the first action: the largest button
};

struct TouchLayout {
    TouchStyle style = TouchStyle::FloatingStick;
    // The screen's density in virtual pixels per millimetre (0: unknown, then
    // sizes follow the screen's height).
    float pixelsPerMm = 0.0f;
    float scale = 1.0f; // the player's size choice: 0.8 small, 1 medium, 1.25 large
    // Where the controls go (docs/input-devices.md#your-layout): the creator's
    // layout (project settings) and the player's own changes for this game.
    const project::TouchSettings* game = nullptr;
    const project::TouchSettings* player = nullptr;
};

// The id of the joystick (or direction pad) among the controls; buttons go by
// their action's name.
inline constexpr std::string_view kStickControl = "@stick";

// What a finger is (for the controls' tests and the player's tap feedback).
struct TouchFinger {
    std::uint64_t id = 0;
    Vec2 position;
};

class TouchControls {
public:
    TouchControls() = default;
    TouchControls(const ActionSet& actions, Vec2 screen, const TouchLayout& layout = {});

    // Follows the fingers on the screen (call once per tick with every finger
    // down). `blocked` says where a new finger must not start the joystick
    // (the game's own on-screen buttons).
    void update(std::span<const TouchFinger> fingers, const std::function<bool(Vec2)>& blocked = {});
    // Actions held now: buttons under fingers, and the joystick's direction
    // as the move_* actions (pushed past half way, in eight 45-degree sectors).
    [[nodiscard]] std::uint32_t held() const { return m_held; }
    // The joystick's push: at most 1 long (right and down positive), with a
    // dead zone in the middle and full speed a little before the edge;
    // nothing while no thumb is on it (or with the direction pad).
    [[nodiscard]] std::optional<Vec2> move() const { return m_move; }
    // Actions under these points (taps shorter than a tick); not the joystick.
    [[nodiscard]] std::uint32_t tappedActions(std::span<const Vec2> taps) const;
    // Kept for points without ids: the actions those points hold (buttons and
    // the direction pad; a joystick needs update()).
    [[nodiscard]] std::uint32_t heldActions(std::span<const Vec2> touches) const;

    [[nodiscard]] const std::vector<TouchButton>& buttons() const { return m_buttons; }
    // The pause button (opens the settings menu), top right.
    [[nodiscard]] const Rect& pauseButton() const { return m_pause; }
    [[nodiscard]] bool hitsPause(Vec2 p) const;

    // The joystick, for drawing: where its base is and where the knob is.
    struct Stick {
        bool shown = false;   // false with the direction pad
        bool active = false;  // a thumb is on it
        Vec2 base;            // centre
        Vec2 knob;            // centre
        float radius = 0.0f;  // of the base
        float knobRadius = 0.0f;
    };
    [[nodiscard]] Stick stick() const;
    // Where a thumb landing starts the floating joystick.
    [[nodiscard]] const Rect& stickZone() const { return m_stickZone; }
    [[nodiscard]] TouchStyle style() const { return m_style; }
    // For changing the layout: which control is at a point (kStickControl or
    // a button's action), and where one is and how big (pixels).
    struct Control {
        std::string id;
        Vec2 centre;
        float width = 0.0f;
        float height = 0.0f;
    };
    [[nodiscard]] std::optional<std::string> controlAt(Vec2 p) const;
    [[nodiscard]] std::optional<Control> control(std::string_view id) const;
    // How many pixels make a millimetre of the controls (the size setting included).
    [[nodiscard]] float pixelsPerMm() const { return m_perMm; }
    [[nodiscard]] Vec2 screen() const { return m_screen; }
    // Buttons that a finger pressed since the last update (for a tap of vibration).
    [[nodiscard]] std::uint32_t newlyPressed() const { return m_held & ~m_previousButtons & m_buttonMask; }

private:
    [[nodiscard]] std::uint32_t buttonsAt(Vec2 p) const;
    [[nodiscard]] std::uint32_t padAt(Vec2 p, bool& onPad) const;
    [[nodiscard]] std::uint32_t directionBits(Vec2 v, float threshold) const;

    TouchStyle m_style = TouchStyle::FloatingStick;
    std::vector<TouchButton> m_buttons;
    Rect m_pause;
    Vec2 m_screen;
    Vec2 m_padCenter;    // the direction pad, or the joystick's resting place
    Vec2 m_padHalf;      // half its width and height
    bool m_hasMoves = false;
    float m_perMm = 1.0f;
    float m_padRadius = 0.0f;
    float m_stickRadius = 0.0f;
    Rect m_stickZone;
    std::uint32_t m_left = 0, m_right = 0, m_up = 0, m_down = 0;
    std::uint32_t m_buttonMask = 0;
    float m_slack = 0.0f; // touches this far outside a button still count

    // Joystick state.
    std::optional<std::uint64_t> m_stickFinger;
    std::vector<std::uint64_t> m_seen; // fingers down at the last update
    Vec2 m_stickBase;
    Vec2 m_stickKnob;
    Vec2 m_stickGrab; // where the thumb landed, from the base (a thumb outside the game)
    std::optional<Vec2> m_move;
    std::uint32_t m_held = 0;
    std::uint32_t m_previousButtons = 0;
};

} // namespace px::runtime
