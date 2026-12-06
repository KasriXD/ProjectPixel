#include "px/runtime/TouchControls.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace px::runtime {

namespace {
std::uint32_t bit(const ActionSet& actions, std::string_view name) {
    const ActionId id = actions.find(name);
    return id == kInvalidAction ? 0u : (1u << id);
}

std::string labelFor(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if (out.size() >= 5) break;
        out += c == '_' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

bool inside(const Rect& r, Vec2 p, float slack) {
    return p.x >= r.x - slack && p.y >= r.y - slack && p.x <= r.x + r.w + slack && p.y <= r.y + r.h + slack;
}

float lengthOf(Vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

// Physical sizes (millimetres) at the medium size: a fingertip is about 10 mm
// wide, so buttons a little bigger than that are hit without looking.
constexpr float kButtonMm = 12.0f;
constexpr float kPrimaryMm = 15.0f;
constexpr float kStickRadiusMm = 12.0f;
constexpr float kMarginMm = 5.0f;
// The joystick: no movement in the middle, full speed before the edge.
constexpr float kStickDead = 0.15f;
constexpr float kStickFull = 0.8f;
constexpr float kTan22 = 0.4142f;
} // namespace

TouchControls::TouchControls(const ActionSet& actions, Vec2 screen, const TouchLayout& layout)
    : m_style(layout.style), m_screen(screen) {
    const float scale = std::clamp(layout.scale, 0.5f, 2.0f);
    // Sizes in millimetres when the screen's density is known; otherwise from
    // its height (a phone held sideways is about 65 mm tall). Either way kept
    // within a range of the screen's height, so a tiny or a huge resolution
    // still gets controls that fit.
    // Limits go by the screen's short side, so a game held upright (portrait)
    // gets controls of the same size as one held sideways.
    const float side = std::min(screen.x, screen.y);
    const float perMm = layout.pixelsPerMm > 0.0f ? layout.pixelsPerMm : side / 65.0f;
    m_perMm = perMm * scale;
    // The player's size choice applies after that, so Large is always larger.
    const auto sized = [&](float mm, float minPart, float maxPart) {
        const float base = std::clamp(mm * perMm, side * minPart, side * maxPart);
        return std::round(std::min(base * scale, side * maxPart * 1.2f));
    };
    const float s = sized(kButtonMm, 0.11f, 0.24f);
    const float primary = std::max(s, sized(kPrimaryMm, 0.13f, 0.28f));
    const float margin = std::round(std::clamp(kMarginMm * perMm, side * 0.03f, side * 0.08f));
    const float gap = std::round(s * 0.15f);
    m_slack = s * 0.25f;
    m_left = bit(actions, actions::kMoveLeft);
    m_right = bit(actions, actions::kMoveRight);
    m_up = bit(actions, actions::kMoveUp);
    m_down = bit(actions, actions::kMoveDown);
    const bool vertical = m_up != 0 || m_down != 0;
    const bool moves = (m_left | m_right | m_up | m_down) != 0;

    // The creator's layout, then the player's own changes on top
    // (docs/input-devices.md#your-layout).
    static const project::TouchSettings kNone;
    const project::TouchSettings& game = layout.game != nullptr ? *layout.game : kNone;
    const project::TouchSettings& player = layout.player != nullptr ? *layout.player : kNone;
    // The pause button (the menu) is always there; the rest only if the game
    // has not turned them off (it draws its own).
    const float p = std::round(std::max(s * 0.6f, side * 0.1f));
    m_pause = {screen.x - margin * 0.6f - p, margin * 0.6f, p, p};
    if (!game.show) return;
    const auto chosen = [](Vec2 mine, Vec2 theirs) -> std::optional<Vec2> {
        if (mine.x >= 0.0f) return mine;
        if (theirs.x >= 0.0f) return theirs;
        return std::nullopt;
    };
    const auto chosenMm = [](float mine, float theirs) { return mine > 0.0f ? mine : theirs; };
    // A centre (a share of the screen) in pixels, kept so the control stays on it.
    const auto place = [&](Vec2 share, float halfW, float halfH) {
        return Vec2{std::round(std::clamp(share.x * screen.x, halfW, std::max(halfW, screen.x - halfW))),
                    std::round(std::clamp(share.y * screen.y, halfH, std::max(halfH, screen.y - halfH)))};
    };

    // The joystick (or the direction pad), bottom left unless placed.
    const float stickMm = chosenMm(player.stickMm, game.stickMm);
    m_stickRadius = stickMm > 0.0f ? std::round(std::min(std::clamp(stickMm * perMm, side * 0.16f, side * 0.5f) *
                                                             scale,
                                                         side * 0.6f) *
                                                0.5f)
                                   : sized(kStickRadiusMm, 0.12f, 0.22f);
    const std::optional<Vec2> stickAt = chosen(player.stickAt, game.stickAt);
    if (m_style == TouchStyle::DPad) {
        // A cross when the game moves in four directions, two arrows for
        // side-view games; its size follows the joystick's.
        const float a = std::round(stickMm > 0.0f ? m_stickRadius * 2.0f / 3.0f : s);
        const float padW = vertical ? 3.0f * a : 2.2f * a;
        const float padH = vertical ? 3.0f * a : a;
        m_padCenter = stickAt ? place(*stickAt, padW * 0.5f, padH * 0.5f)
                              : Vec2{margin + padW * 0.5f, screen.y - margin - padH * 0.5f};
        m_padRadius = vertical ? padW * 0.75f : padW * 0.6f;
        m_padHalf = {padW * 0.5f, padH * 0.5f};
        const auto arrow = [&](const char* label, std::uint32_t mask, Vec2 center) {
            if (mask == 0) return;
            m_buttons.push_back({label, "", mask, {center.x - a * 0.5f, center.y - a * 0.5f, a, a}, false, true, false});
        };
        if (vertical) {
            arrow("<", m_left, {m_padCenter.x - a, m_padCenter.y});
            arrow(">", m_right, {m_padCenter.x + a, m_padCenter.y});
            arrow("^", m_up, {m_padCenter.x, m_padCenter.y - a});
            arrow("v", m_down, {m_padCenter.x, m_padCenter.y + a});
        } else {
            arrow("<", m_left, {m_padCenter.x - a * 0.6f, m_padCenter.y});
            arrow(">", m_right, {m_padCenter.x + a * 0.6f, m_padCenter.y});
        }
        m_hasMoves = moves;
    } else if (moves) {
        m_padCenter = stickAt ? place(*stickAt, m_stickRadius, m_stickRadius)
                              : Vec2{margin + m_stickRadius, screen.y - margin - m_stickRadius};
        m_padHalf = {m_stickRadius, m_stickRadius};
        // Floating, it starts wherever the thumb lands on the joystick's half
        // of the screen (the left unless it was moved to the right: players
        // who steer with their right thumb). The zone reaches past the game's
        // edges: on a phone wider than the game the thumb often rests on the
        // border beside it.
        m_stickZone = m_padCenter.x < screen.x * 0.5f
                          ? Rect{-screen.x, screen.y * 0.3f, screen.x * 1.5f, screen.y * 1.7f}
                          : Rect{screen.x * 0.5f, screen.y * 0.3f, screen.x * 1.5f, screen.y * 1.7f};
        m_hasMoves = true;
    }

    // The buttons: those the creator chose, or one for each of the first four
    // actions that are not move_. Placed ones where they were put; the others
    // bottom right, the first (usually jump) largest, the next around it.
    std::vector<project::TouchButtonDef> defs;
    const auto isMove = [](std::string_view name) {
        return name == actions::kMoveLeft || name == actions::kMoveRight || name == actions::kMoveUp ||
               name == actions::kMoveDown;
    };
    if (!game.buttons.empty()) {
        for (const auto& def : game.buttons) {
            if (defs.size() < project::kMaxTouchButtons && !isMove(def.action) &&
                actions.find(def.action) != kInvalidAction) {
                defs.push_back(def);
            }
        }
    } else {
        for (std::size_t i = 0; i < actions.size() && defs.size() < 4; ++i) {
            const auto name = actions.name(static_cast<ActionId>(i));
            if (!isMove(name)) defs.push_back({std::string(name), "", {-1.0f, -1.0f}, 0.0f});
        }
    }
    const Vec2 c0{screen.x - margin - primary * 0.5f, screen.y - margin - primary * 0.5f};
    const float away = primary * 0.5f + gap + s * 0.5f; // centre to centre, primary to another
    const float drop = (primary - s) * 0.3f;
    const std::array<Vec2, project::kMaxTouchButtons> slots{
        Vec2{0.0f, 0.0f},           Vec2{-away, drop},         Vec2{drop, -away},          Vec2{-away * 0.95f, -away * 0.95f},
        Vec2{-away * 2.0f, drop},   Vec2{-away * 1.95f, -away * 0.95f}, Vec2{drop, -away * 2.0f},
        Vec2{-away * 0.95f, -away * 1.9f}};
    for (std::size_t i = 0; i < defs.size(); ++i) {
        const project::TouchButtonDef& def = defs[i];
        const project::TouchButtonDef* mine = player.find(def.action);
        const float mm = chosenMm(mine != nullptr ? mine->sizeMm : 0.0f, def.sizeMm);
        const float size = mm > 0.0f ? std::round(std::min(std::clamp(mm * perMm, side * 0.07f, side * 0.35f) *
                                                               scale,
                                                           side * 0.42f))
                                     : (i == 0 ? primary : s);
        const std::optional<Vec2> at = chosen(mine != nullptr ? mine->at : Vec2{-1.0f, -1.0f}, def.at);
        const Vec2 c = at ? place(*at, size * 0.5f, size * 0.5f)
                          : place({(c0.x + slots[i].x) / screen.x, (c0.y + slots[i].y) / screen.y}, size * 0.5f,
                                  size * 0.5f);
        const std::uint32_t mask = 1u << actions.find(def.action);
        m_buttons.push_back({def.label.empty() ? labelFor(def.action) : def.label, def.action, mask,
                             {c.x - size * 0.5f, c.y - size * 0.5f, size, size}, true, false, i == 0});
        m_buttonMask |= mask;
    }
    m_stickBase = m_padCenter;
    m_stickKnob = m_padCenter;
}

std::optional<std::string> TouchControls::controlAt(Vec2 p) const {
    // Buttons first (they are smaller and may sit over the joystick's place).
    for (auto it = m_buttons.rbegin(); it != m_buttons.rend(); ++it) {
        if (it->arrow) continue;
        const Vec2 c{it->area.x + it->area.w * 0.5f, it->area.y + it->area.h * 0.5f};
        if (lengthOf({p.x - c.x, p.y - c.y}) <= it->area.w * 0.5f + m_slack) return it->action;
    }
    if (m_hasMoves && std::fabs(p.x - m_padCenter.x) <= m_padHalf.x + m_slack &&
        std::fabs(p.y - m_padCenter.y) <= m_padHalf.y + m_slack) {
        return std::string(kStickControl);
    }
    return std::nullopt;
}

std::optional<TouchControls::Control> TouchControls::control(std::string_view id) const {
    if (id == kStickControl) {
        if (!m_hasMoves) return std::nullopt;
        return Control{std::string(id), m_padCenter, m_padHalf.x * 2.0f, m_padHalf.y * 2.0f};
    }
    for (const TouchButton& b : m_buttons) {
        if (!b.arrow && b.action == id) {
            return Control{b.action, {b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f}, b.area.w, b.area.h};
        }
    }
    return std::nullopt;
}

bool TouchControls::hitsPause(Vec2 p) const { return m_pause.w > 0.0f && inside(m_pause, p, m_slack * 0.5f); }

std::uint32_t TouchControls::buttonsAt(Vec2 p) const {
    std::uint32_t held = 0;
    for (const TouchButton& b : m_buttons) {
        if (b.arrow) continue;
        // A round button is hit within its circle (and the slack around it).
        const Vec2 c{b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f};
        if (lengthOf({p.x - c.x, p.y - c.y}) <= b.area.w * 0.5f + m_slack) held |= b.actions;
    }
    return held;
}

std::uint32_t TouchControls::directionBits(Vec2 v, float threshold) const {
    std::uint32_t held = 0;
    const float l = lengthOf(v);
    if (l < threshold || l <= 0.0f) return 0;
    // Eight 45-degree sectors: right with the thumb a little high does not
    // also press up (which jumps in many games).
    if (std::fabs(v.x) > kTan22 * std::fabs(v.y)) held |= v.x < 0 ? m_left : m_right;
    if (std::fabs(v.y) > kTan22 * std::fabs(v.x)) held |= v.y < 0 ? m_up : m_down;
    return held;
}

std::uint32_t TouchControls::padAt(Vec2 p, bool& onPad) const {
    onPad = false;
    if (m_style != TouchStyle::DPad) return 0;
    // The pad: the direction from its centre, so a thumb resting between
    // two arrows presses both (diagonals).
    const Vec2 d{p.x - m_padCenter.x, p.y - m_padCenter.y};
    const float l = lengthOf(d);
    if (l > m_padRadius || l <= m_padRadius * 0.12f) return 0;
    onPad = true;
    const float x = d.x / l;
    const float y = d.y / l;
    std::uint32_t held = 0;
    if (x < -0.38f) held |= m_left;
    if (x > 0.38f) held |= m_right;
    if (y < -0.38f) held |= m_up;
    if (y > 0.38f) held |= m_down;
    return held;
}

std::uint32_t TouchControls::heldActions(std::span<const Vec2> touches) const {
    std::uint32_t held = 0;
    for (const Vec2 t : touches) {
        bool onPad = false;
        held |= padAt(t, onPad);
        if (!onPad) held |= buttonsAt(t);
    }
    return held;
}

std::uint32_t TouchControls::tappedActions(std::span<const Vec2> taps) const { return heldActions(taps); }

void TouchControls::update(std::span<const TouchFinger> fingers, const std::function<bool(Vec2)>& blocked) {
    m_previousButtons = m_held & m_buttonMask;
    std::uint32_t held = 0;
    const bool stickStyle = m_style != TouchStyle::DPad && m_stickRadius > 0.0f && m_stickZone.w > 0.0f;

    // The thumb on the joystick, if it is still down.
    const TouchFinger* onStick = nullptr;
    if (m_stickFinger) {
        for (const TouchFinger& f : fingers) {
            if (f.id == *m_stickFinger) onStick = &f;
        }
        if (onStick == nullptr) m_stickFinger.reset();
    }
    // A new thumb takes the joystick where it lands: anywhere in the lower
    // left (floating) or on the joystick (fixed); never on a button.
    if (stickStyle && onStick == nullptr) {
        for (const TouchFinger& f : fingers) {
            bool known = false;
            for (const std::uint64_t id : m_seen) known = known || id == f.id;
            if (known) continue; // only a finger as it lands, not one sliding in
            if (buttonsAt(f.position) != 0 || hitsPause(f.position)) continue;
            if (blocked && blocked(f.position)) continue;
            const bool takes = m_style == TouchStyle::FloatingStick
                                   ? inside(m_stickZone, f.position, 0.0f)
                                   : lengthOf({f.position.x - m_padCenter.x, f.position.y - m_padCenter.y}) <=
                                         m_stickRadius * 1.6f;
            if (!takes) continue;
            m_stickFinger = f.id;
            onStick = &f;
            m_stickGrab = {};
            if (m_style == TouchStyle::FloatingStick) {
                // Where the thumb lands, but drawn inside the game (a thumb on the
                // border beside it): the distance between them is not a push.
                const float keep = m_stickRadius * 0.6f;
                m_stickBase = {std::clamp(f.position.x, keep, std::max(keep, m_screen.x - keep)),
                               std::clamp(f.position.y, keep, std::max(keep, m_screen.y - keep))};
                m_stickGrab = {f.position.x - m_stickBase.x, f.position.y - m_stickBase.y};
            } else {
                m_stickBase = m_padCenter;
            }
            break;
        }
    }
    m_seen.clear();
    for (const TouchFinger& f : fingers) m_seen.push_back(f.id);

    m_move.reset();
    if (onStick != nullptr) {
        Vec2 d{onStick->position.x - m_stickGrab.x - m_stickBase.x, onStick->position.y - m_stickGrab.y - m_stickBase.y};
        float l = lengthOf(d);
        if (l > m_stickRadius) {
            if (m_style == TouchStyle::FloatingStick) {
                // The base follows a thumb that goes past the edge, so turning
                // back responds at once.
                const float pull = l - m_stickRadius;
                m_stickBase = {m_stickBase.x + d.x / l * pull, m_stickBase.y + d.y / l * pull};
            }
            d = {d.x / l * m_stickRadius, d.y / l * m_stickRadius};
            l = m_stickRadius;
        }
        m_stickKnob = {m_stickBase.x + d.x, m_stickBase.y + d.y};
        const float push = l / m_stickRadius;
        Vec2 move{};
        if (push > kStickDead && l > 0.0f) {
            const float scaled = std::min(1.0f, (push - kStickDead) / (kStickFull - kStickDead));
            move = {d.x / l * scaled, d.y / l * scaled};
        }
        m_move = move;
        held |= directionBits(move, 0.5f);
    } else {
        m_stickBase = m_padCenter;
        m_stickKnob = m_padCenter;
    }

    for (const TouchFinger& f : fingers) {
        if (onStick != nullptr && f.id == onStick->id) continue;
        bool onPad = false;
        held |= padAt(f.position, onPad);
        if (!onPad) held |= buttonsAt(f.position);
    }
    m_held = held;
}

TouchControls::Stick TouchControls::stick() const {
    Stick s;
    s.shown = m_style != TouchStyle::DPad && m_stickZone.w > 0.0f;
    s.active = m_stickFinger.has_value();
    s.base = m_stickBase;
    s.knob = m_stickKnob;
    s.radius = m_stickRadius;
    s.knobRadius = std::round(m_stickRadius * 0.45f);
    return s;
}

} // namespace px::runtime
