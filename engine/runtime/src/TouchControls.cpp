#include "px/runtime/TouchControls.hpp"

#include <algorithm>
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
    const float perMm = layout.pixelsPerMm > 0.0f ? layout.pixelsPerMm : screen.y / 65.0f;
    // The player's size choice applies after that, so Large is always larger.
    const auto sized = [&](float mm, float minPart, float maxPart) {
        const float base = std::clamp(mm * perMm, screen.y * minPart, screen.y * maxPart);
        return std::round(std::min(base * scale, screen.y * maxPart * 1.2f));
    };
    const float s = sized(kButtonMm, 0.11f, 0.24f);
    const float primary = std::max(s, sized(kPrimaryMm, 0.13f, 0.28f));
    m_stickRadius = sized(kStickRadiusMm, 0.12f, 0.22f);
    const float margin = std::round(std::clamp(kMarginMm * perMm, screen.y * 0.03f, screen.y * 0.08f));
    const float gap = std::round(s * 0.15f);
    m_slack = s * 0.25f;
    m_left = bit(actions, actions::kMoveLeft);
    m_right = bit(actions, actions::kMoveRight);
    m_up = bit(actions, actions::kMoveUp);
    m_down = bit(actions, actions::kMoveDown);
    const bool vertical = m_up != 0 || m_down != 0;
    const bool moves = (m_left | m_right | m_up | m_down) != 0;

    if (m_style == TouchStyle::DPad) {
        // Direction pad, bottom left: a cross when the game moves in four
        // directions, two arrows for side-view games.
        const float padSize = vertical ? 3.0f * s : 2.2f * s;
        m_padCenter = {margin + padSize * 0.5f, screen.y - margin - (vertical ? padSize * 0.5f : s * 0.5f)};
        m_padRadius = vertical ? padSize * 0.75f : padSize * 0.6f;
        const auto arrow = [&](const char* label, std::uint32_t mask, Vec2 center) {
            if (mask == 0) return;
            m_buttons.push_back({label, mask, {center.x - s * 0.5f, center.y - s * 0.5f, s, s}, false, true, false});
        };
        if (vertical) {
            arrow("<", m_left, {m_padCenter.x - s, m_padCenter.y});
            arrow(">", m_right, {m_padCenter.x + s, m_padCenter.y});
            arrow("^", m_up, {m_padCenter.x, m_padCenter.y - s});
            arrow("v", m_down, {m_padCenter.x, m_padCenter.y + s});
        } else {
            arrow("<", m_left, {m_padCenter.x - s * 0.6f, m_padCenter.y});
            arrow(">", m_right, {m_padCenter.x + s * 0.6f, m_padCenter.y});
        }
    } else if (moves) {
        // The joystick rests bottom left; floating, it starts wherever the
        // left thumb lands in the lower left of the screen.
        m_padCenter = {margin + m_stickRadius, screen.y - margin - m_stickRadius};
        // The zone reaches past the game's edges: on a phone wider than the
        // game the thumb often rests on the border beside it.
        m_stickZone = {-screen.x, screen.y * 0.3f, screen.x * 1.5f, screen.y * 1.7f};
    }

    // The other actions, bottom right: the first (usually jump) largest, the
    // others around it.
    std::vector<std::pair<std::string, std::uint32_t>> others;
    for (std::size_t i = 0; i < actions.size() && others.size() < 4; ++i) {
        const auto name = actions.name(static_cast<ActionId>(i));
        if (name == actions::kMoveLeft || name == actions::kMoveRight || name == actions::kMoveUp ||
            name == actions::kMoveDown) {
            continue;
        }
        others.emplace_back(labelFor(name), 1u << i);
    }
    const Vec2 c0{screen.x - margin - primary * 0.5f, screen.y - margin - primary * 0.5f};
    const float away = primary * 0.5f + gap + s * 0.5f; // centre to centre, primary to another
    const float drop = (primary - s) * 0.3f;
    for (std::size_t i = 0; i < others.size(); ++i) {
        const float size = i == 0 ? primary : s;
        Vec2 c = c0;
        if (i == 1) c = {c0.x - away, c0.y + drop};
        if (i == 2) c = {c0.x + drop, c0.y - away};
        if (i == 3) c = {c0.x - away * 0.95f, c0.y - away * 0.95f};
        m_buttons.push_back({others[i].first, others[i].second,
                             {std::round(c.x - size * 0.5f), std::round(c.y - size * 0.5f), size, size}, true, false,
                             i == 0});
        m_buttonMask |= others[i].second;
    }
    const float p = std::round(std::max(s * 0.6f, screen.y * 0.1f));
    m_pause = {screen.x - margin * 0.6f - p, margin * 0.6f, p, p};
    m_stickBase = m_padCenter;
    m_stickKnob = m_padCenter;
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
