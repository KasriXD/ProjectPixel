// Players move and resize the touch controls for themselves
// (docs/input-devices.md#your-layout): "Move touch controls..." in the menu,
// then drag a control to move it, pinch it (or SMALLER, BIGGER) to resize
// it. Kept per game in the preferences folder, on top of the creator's layout.
#include "PlayerApp.hpp"

#include "px/core/Log.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <sstream>

namespace px::player {

namespace {
constexpr Color kSelected{255, 214, 102, 255};
constexpr Color kToolBack{20, 16, 40, 230};
constexpr Color kToolText{255, 236, 140, 255};
constexpr std::uint64_t kMouseFinger = ~std::uint64_t{0};

float distance(Vec2 a, Vec2 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

project::TouchButtonDef& mine(project::TouchSettings& layout, const std::string& action) {
    for (auto& b : layout.buttons) {
        if (b.action == action) return b;
    }
    layout.buttons.push_back({action, "", {-1.0f, -1.0f}, 0.0f});
    return layout.buttons.back();
}
} // namespace

void PlayerApp::loadTouchLayout(const std::filesystem::path& prefs) {
    m_touchLayoutFile = prefs / "touch-layouts" / (m_game.manifest.id.toString() + ".json");
    std::error_code ec;
    if (!std::filesystem::exists(m_touchLayoutFile, ec)) return;
    std::ifstream in(m_touchLayoutFile, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    auto layout = project::parseTouchLayout(text.str(), m_touchLayoutFile.filename().string());
    if (!layout) {
        log::warn("Your touch layout for this game was not read (the game's own is used): {}", layout.error().message);
        return;
    }
    m_touchMine = std::move(layout.value());
    log::info("Touch controls: your layout for this game");
}

void PlayerApp::saveTouchLayout() {
    if (m_touchLayoutFile.empty()) return;
    std::error_code ec;
    if (m_touchMine == project::TouchSettings{}) {
        std::filesystem::remove(m_touchLayoutFile, ec); // the game's own layout again
        return;
    }
    std::filesystem::create_directories(m_touchLayoutFile.parent_path(), ec);
    std::ofstream out(m_touchLayoutFile, std::ios::binary | std::ios::trunc);
    out << project::serializeTouchLayout(m_touchMine);
    if (!out) log::warn("Could not keep your touch layout in {}", m_touchLayoutFile.string());
}

bool PlayerApp::canEditLayout() const {
    return touchVisible() && m_game.manifest.settings.touch.show &&
           (m_touch.control(runtime::kStickControl).has_value() || !m_touch.buttons().empty());
}

void PlayerApp::startLayoutEdit() {
    m_menuOpen = false;
    m_layoutEditing = true;
    m_layoutSelected.clear();
    m_layoutDrag.reset();
    m_layoutPinch.reset();
    // The finger that chose this in the menu may still be down: it moves nothing.
    m_layoutSeen.clear();
    for (const auto& f : m_platform->fingers()) m_layoutSeen.push_back(f.id);
    if (m_platform->mouseDown()) m_layoutSeen.push_back(kMouseFinger);
    m_platform->clearTaps();
    m_platform->clearClicks();
    log::info("Moving touch controls");
}

void PlayerApp::finishLayoutEdit() {
    saveTouchLayout();
    m_layoutEditing = false;
    m_layoutSelected.clear();
    m_layoutDrag.reset();
    m_layoutPinch.reset();
    m_platform->clearTaps();
    m_platform->clearClicks();
    m_platform->clearPressedPad();
    log::info("Touch layout kept for this game ({} changed)",
              m_touchMine.buttons.size() + (m_touchMine.stickAt.x >= 0.0f || m_touchMine.stickMm > 0.0f ? 1 : 0));
    showNotice(m_touchMine == project::TouchSettings{} ? "THE GAME'S LAYOUT" : "LAYOUT KEPT", 2.0);
}

float PlayerApp::controlMm(const std::string& id) const {
    const float perMm = std::max(m_touch.pixelsPerMm(), 0.01f);
    if (id == runtime::kStickControl) return m_touch.stick().radius * 2.0f / perMm;
    const auto c = m_touch.control(id);
    return c ? c->width / perMm : 0.0f;
}

void PlayerApp::moveControl(const std::string& id, Vec2 centre) {
    const Vec2 screen = m_touch.screen();
    const auto share = [&](Vec2 c) {
        return Vec2{std::clamp(c.x / screen.x, 0.0f, 1.0f), std::clamp(c.y / screen.y, 0.0f, 1.0f)};
    };
    Vec2& at = id == runtime::kStickControl ? m_touchMine.stickAt : mine(m_touchMine, id).at;
    at = share(centre);
    layoutTouchControls();
    // Keep where it really is (it stays on the screen), not where the finger went.
    if (const auto c = m_touch.control(id)) {
        Vec2& again = id == runtime::kStickControl ? m_touchMine.stickAt : mine(m_touchMine, id).at;
        again = share(c->centre);
    }
}

void PlayerApp::resizeControl(const std::string& id, float mm) {
    if (id == runtime::kStickControl) {
        m_touchMine.stickMm = std::clamp(mm, project::kMinTouchStickMm, project::kMaxTouchStickMm);
    } else {
        mine(m_touchMine, id).sizeMm = std::clamp(mm, project::kMinTouchButtonMm, project::kMaxTouchButtonMm);
    }
    layoutTouchControls();
}

std::vector<PlayerApp::LayoutTool> PlayerApp::layoutTools() const {
    const Vec2i res = screenSize();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    // Buttons a thumb can hit: about 8 mm tall, within a share of the screen.
    const float h = std::round(std::clamp(8.0f * m_touch.pixelsPerMm(), height * 0.09f, height * 0.14f));
    const bool selected = !m_layoutSelected.empty();
    std::vector<LayoutTool> tools{{"SMALLER", {}, selected},
                                  {"BIGGER", {}, selected},
                                  {"RESET", {}, m_touchMine != project::TouchSettings{}},
                                  {"DONE", {}, true}};
    const float g = render::IRenderer2D::kDebugGlyphSize * uiFactor(); // letters as large as the menu's
    const float gap = std::round(h * 0.25f);
    float total = 0.0f;
    for (auto& t : tools) {
        t.area.w = std::round(std::max(h * 1.4f, g * static_cast<float>(t.label.size()) + 12.0f * uiFactor()));
        t.area.h = h;
        total += t.area.w;
    }
    total += gap * static_cast<float>(tools.size() - 1);
    float x = std::round((width - total) * 0.5f);
    for (auto& t : tools) {
        t.area.x = x;
        t.area.y = std::round(height * 0.03f);
        x += t.area.w + gap;
    }
    return tools;
}

void PlayerApp::handleLayoutEdit() {
    // A gamepad's East, Back or Start: done (the keyboard's Escape and Android's
    // back button come as key events).
    const PadStates& pad = m_platform->padPressed();
    if (pad[static_cast<std::size_t>(PadButton::East)] || pad[static_cast<std::size_t>(PadButton::Back)] ||
        pad[static_cast<std::size_t>(PadButton::Start)]) {
        finishLayoutEdit();
        return;
    }

    // Fingers (and the mouse, without a touch screen) as pointers with ids.
    std::vector<platform::SdlPlatform::Finger> pointers = m_platform->fingers();
    if (const auto mouse = m_platform->mouse(); pointers.empty() && m_platform->mouseDown() && mouse) {
        pointers.push_back({kMouseFinger, *mouse});
    }
    std::vector<Vec2> taps = m_platform->taps();
    for (const Vec2 c : m_platform->clicks()) taps.push_back(c);
    m_platform->clearTaps();
    m_platform->clearClicks();

    const auto tools = layoutTools();
    const auto onTool = [&](Vec2 p) {
        return std::any_of(tools.begin(), tools.end(), [&](const LayoutTool& t) { return t.area.contains(p); });
    };
    for (const Vec2 t : taps) {
        for (std::size_t i = 0; i < tools.size(); ++i) {
            if (!tools[i].enabled || !tools[i].area.contains(t)) continue;
            if (i == 0) resizeControl(m_layoutSelected, controlMm(m_layoutSelected) / 1.15f);
            if (i == 1) resizeControl(m_layoutSelected, controlMm(m_layoutSelected) * 1.15f);
            if (i == 2) {
                m_touchMine = {}; // the game's own layout
                m_layoutSelected.clear();
                m_layoutDrag.reset();
                layoutTouchControls();
            }
            if (i == 3) {
                finishLayoutEdit();
                return;
            }
        }
    }

    const auto find = [&](std::uint64_t id) -> const platform::SdlPlatform::Finger* {
        for (const auto& p : pointers) {
            if (p.id == id) return &p;
        }
        return nullptr;
    };
    // The finger moving a control lifted: it stays where it is.
    if (m_layoutDrag && find(m_layoutDrag->finger) == nullptr) {
        m_layoutDrag.reset();
        m_layoutPinch.reset();
    }
    // A finger landing: on a control it takes it (and selects it); on nothing,
    // nothing is selected.
    for (const auto& p : pointers) {
        if (std::find(m_layoutSeen.begin(), m_layoutSeen.end(), p.id) != m_layoutSeen.end()) continue;
        if (onTool(p.position) || m_layoutDrag) continue;
        if (const auto id = m_touch.controlAt(p.position)) {
            m_layoutSelected = *id;
            const auto c = m_touch.control(*id);
            m_layoutDrag = LayoutDrag{p.id, {c->centre.x - p.position.x, c->centre.y - p.position.y}};
        } else {
            m_layoutSelected.clear();
        }
    }
    m_layoutSeen.clear();
    for (const auto& p : pointers) m_layoutSeen.push_back(p.id);

    if (!m_layoutDrag) return;
    const auto* held = find(m_layoutDrag->finger);
    // A second finger: pinching resizes the control.
    const platform::SdlPlatform::Finger* other = nullptr;
    for (const auto& p : pointers) {
        if (p.id != m_layoutDrag->finger) other = &p;
    }
    if (other != nullptr) {
        const float d = std::max(distance(held->position, other->position), 1.0f);
        if (!m_layoutPinch) m_layoutPinch = std::pair{d, controlMm(m_layoutSelected)};
        resizeControl(m_layoutSelected, m_layoutPinch->second * d / m_layoutPinch->first);
        return;
    }
    m_layoutPinch.reset();
    moveControl(m_layoutSelected, {held->position.x + m_layoutDrag->grab.x, held->position.y + m_layoutDrag->grab.y});
}

void PlayerApp::drawLayoutEdit() {
    auto& r = m_platform->renderer();
    const Vec2i res = screenSize();
    const float width = static_cast<float>(res.x);
    const float height = static_cast<float>(res.y);
    // Game pixels (the controls are); letters as large as the menu's.
    const float u = uiFactor();
    const float g = render::IRenderer2D::kDebugGlyphSize * u;
    r.fillRect({0, 0, width, height}, Color{0, 0, 0, 110});
    drawTouchControls();
    // The chosen control: a ring around it (a box around the direction pad).
    if (!m_layoutSelected.empty()) {
        if (const auto c = m_touch.control(m_layoutSelected)) {
            const bool round = m_layoutSelected != runtime::kStickControl || m_touch.style() != runtime::TouchStyle::DPad;
            if (round && m_shapes) {
                const float radius = m_layoutSelected == runtime::kStickControl ? m_touch.stick().radius : c->width * 0.5f;
                m_shapes->circle(c->centre, radius + 3.0f, Color{0, 0, 0, 0}, kSelected);
                m_shapes->circle(c->centre, radius + 4.0f, Color{0, 0, 0, 0}, kSelected);
            } else {
                r.drawRect({c->centre.x - c->width * 0.5f - 3, c->centre.y - c->height * 0.5f - 3, c->width + 6,
                            c->height + 6},
                           kSelected);
            }
            const std::string size = std::format("{:.0f} MM", controlMm(m_layoutSelected));
            const float below = c->centre.y + c->height * 0.5f + 6.0f;
            const float y = below + g < height ? below : c->centre.y - c->height * 0.5f - 6.0f - g;
            const float x = std::clamp(std::round(c->centre.x - g * static_cast<float>(size.size()) * 0.5f), 2.0f,
                                       width - g * static_cast<float>(size.size()) - 2.0f);
            r.drawDebugTextScaled({x + u, y + u}, size, Color{0, 0, 0, 200}, u);
            r.drawDebugTextScaled({x, y}, size, kSelected, u);
        }
    }
    for (const LayoutTool& t : layoutTools()) {
        r.fillRect(t.area, kToolBack);
        r.drawRect(t.area, t.enabled ? kToolText : Color{120, 120, 140, 255});
        r.drawDebugTextScaled({std::round(t.area.x + (t.area.w - g * static_cast<float>(t.label.size())) * 0.5f),
                         std::round(t.area.y + (t.area.h - g) * 0.5f)},
                        t.label, t.enabled ? colors::white : Color{120, 120, 140, 255}, u);
    }
    const std::string hint = m_layoutSelected.empty() ? "DRAG A CONTROL TO MOVE IT" : "DRAG TO MOVE, PINCH TO RESIZE";
    const float hintY = std::round(height * 0.03f + layoutTools().front().area.h + 6.0f);
    r.drawDebugTextScaled({std::round((width - g * static_cast<float>(hint.size())) * 0.5f) + u, hintY + u}, hint,
                          Color{0, 0, 0, 200}, u);
    r.drawDebugTextScaled({std::round((width - g * static_cast<float>(hint.size())) * 0.5f), hintY}, hint, colors::white,
                          u);
}

} // namespace px::player
