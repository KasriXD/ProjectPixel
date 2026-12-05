#pragma once

#include "px/core/Keys.hpp"
#include "px/core/Math.hpp"
#include "px/project/Project.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Gameplay never sees physical keys, only named actions ("jump"). Clients map
// devices to actions; the simulation consumes one InputFrame per tick. The
// same frames will be sent to the authoritative server in multiplayer.
namespace px::runtime {

using ActionId = std::uint8_t;
inline constexpr ActionId kInvalidAction = 0xFF;
inline constexpr std::size_t kMaxActions = 32;

// Standard action names used by built-in components.
namespace actions {
inline constexpr std::string_view kMoveLeft = "move_left";
inline constexpr std::string_view kMoveRight = "move_right";
inline constexpr std::string_view kMoveUp = "move_up";
inline constexpr std::string_view kMoveDown = "move_down";
inline constexpr std::string_view kJump = "jump";
} // namespace actions

// Maps action names to dense ids (bit positions in an InputFrame).
class ActionSet {
public:
    ActionSet() = default;
    explicit ActionSet(const project::InputConfig& config);

    [[nodiscard]] ActionId find(std::string_view name) const;
    [[nodiscard]] std::string_view name(ActionId id) const;
    [[nodiscard]] std::size_t size() const { return m_names.size(); }

private:
    std::vector<std::string> m_names;
};

// Input for a single simulation tick.
struct InputFrame {
    std::uint32_t held = 0;    // bit i set: action i is held
    std::uint32_t pressed = 0; // bit i set: action i went down since the previous tick
    // Analog movement (docs/input-devices.md#analog-movement): a touch
    // joystick or a gamepad stick, -127..127 per axis (right and down
    // positive), inside a circle of radius 127. 0, 0: none; the move_*
    // actions decide. The matching move_* actions are held too, so scripts
    // that ask Input.isDown("move_right") see them.
    std::int8_t moveX = 0;
    std::int8_t moveY = 0;

    [[nodiscard]] bool isHeld(ActionId a) const { return a < kMaxActions && ((held >> a) & 1u) != 0; }
    [[nodiscard]] bool wasPressed(ActionId a) const { return a < kMaxActions && ((pressed >> a) & 1u) != 0; }
    [[nodiscard]] bool hasMove() const { return moveX != 0 || moveY != 0; }
    // The analog move, at most 1 long (0, 0 when there is none).
    [[nodiscard]] Vec2 move() const { return {moveX / 127.0f, moveY / 127.0f}; }
    // Sets the analog move from a vector (cut to length 1); a vector shorter
    // than `deadZone` is none.
    void setMove(Vec2 v, float deadZone = 0.0f);
    // Keeps a received move inside the circle (a frame from the network is
    // not trusted to move faster than a full push).
    void clampMove();

    // Builds a frame from held states, deriving presses from the previous tick.
    [[nodiscard]] static InputFrame fromHeld(std::uint32_t held, std::uint32_t previousHeld) {
        return {held, held & ~previousHeld};
    }
};

// The move a frame asks for, as a vector at most 1 long: the analog move if
// there is one, otherwise from the move_* actions (a diagonal is 1 long).
[[nodiscard]] Vec2 moveVector(const InputFrame& input, const ActionSet& actions);

// A vibration a game asked for (Input.vibrate; docs/input-devices.md#vibration).
struct Vibration {
    std::uint32_t to = 0; // the player (PlayerId); 0: everyone (or this device)
    float strength = 0.5f; // 0..1
    float seconds = 0.1f;
};
inline constexpr float kMaxVibrationSeconds = 2.0f;

// Default keyboard bindings from the project file, resolved to action ids.
// Gamepads need no setup in a project: an action gets the gamepad controls
// of its keys, so any game is playable with a pad (docs/input-devices.md).
// What a key's gamepad equivalent is: arrows and WASD the D-pad; Space, Z
// and J the South button; X and K West; C, E and L East; V, Q and I North;
// Enter Start; Tab and Backspace Back; Shift and Ctrl the shoulders.
[[nodiscard]] std::optional<PadButton> padButtonForKey(Key key) noexcept;

class KeyBindings {
public:
    KeyBindings() = default;
    KeyBindings(const project::InputConfig& config, const ActionSet& actionSet);

    // Bitmask of actions with at least one bound key down.
    [[nodiscard]] std::uint32_t heldActions(const KeyStates& keys) const;
    // The same for gamepad buttons.
    [[nodiscard]] std::uint32_t heldActions(const PadStates& pad) const;
    // Actions bound to `key` (bitmask).
    [[nodiscard]] std::uint32_t actionsForKey(Key key) const;
    [[nodiscard]] std::uint32_t actionsForPad(PadButton button) const;

private:
    std::array<std::uint32_t, kKeyCount> m_keyToActions{};
    std::array<std::uint32_t, kPadButtonCount> m_padToActions{};
};

} // namespace px::runtime
