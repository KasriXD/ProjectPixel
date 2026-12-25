// Touch Controls (Project > Touch Controls...): where the joystick and the
// buttons go on phones and tablets, which buttons there are, their labels
// and sizes (docs/input-devices.md#your-layout). The preview lays them out
// with the player's own code (runtime::TouchControls), so what it shows is
// what phones show; players can still move them for themselves.
#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/runtime/TouchControls.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace px::studio {

namespace {

bool isMove(std::string_view name) {
    return name == runtime::actions::kMoveLeft || name == runtime::actions::kMoveRight ||
           name == runtime::actions::kMoveUp || name == runtime::actions::kMoveDown;
}

// Screens the preview stands for, by their height held sideways.
constexpr float kPhoneMm = 65.0f;
constexpr float kTabletMm = 140.0f;

runtime::TouchControls layoutFor(const project::ProjectManifest& manifest, const project::TouchSettings& touch,
                                 int device, int style) {
    const Vec2i res = manifest.settings.display.virtualResolution;
    runtime::TouchLayout layout;
    layout.style = style == 1 ? runtime::TouchStyle::FixedStick
                   : style == 2 ? runtime::TouchStyle::DPad
                                : runtime::TouchStyle::FloatingStick;
    layout.pixelsPerMm = static_cast<float>(res.y) / (device == 1 ? kTabletMm : kPhoneMm);
    layout.game = &touch;
    return runtime::TouchControls(runtime::ActionSet(manifest.input), {static_cast<float>(res.x), static_cast<float>(res.y)},
                                  layout);
}

ImU32 rgba(int r, int g, int b, int a) { return IM_COL32(r, g, b, a); }

} // namespace

void TouchControlsPanel::chooseButtons(const project::ProjectManifest& manifest) {
    if (!m_edit.buttons.empty()) return;
    // The automatic buttons become a list to change, as they are now.
    for (const auto& action : manifest.input.actions) {
        if (m_edit.buttons.size() >= 4) break;
        if (!isMove(action.name)) m_edit.buttons.push_back({action.name, "", {-1.0f, -1.0f}, 0.0f});
    }
}

void TouchControlsPanel::moveControl(const project::ProjectManifest& manifest, const std::string& id, Vec2 centre) {
    const Vec2i res = manifest.settings.display.virtualResolution;
    const Vec2 share{std::clamp(centre.x / static_cast<float>(res.x), 0.0f, 1.0f),
                     std::clamp(centre.y / static_cast<float>(res.y), 0.0f, 1.0f)};
    if (id == runtime::kStickControl) {
        m_edit.stickAt = share;
    } else {
        chooseButtons(manifest);
        for (auto& b : m_edit.buttons) {
            if (b.action == id) b.at = share;
        }
    }
    // Keep where it really is (controls stay on the screen).
    const runtime::TouchControls t = layoutFor(manifest, m_edit, m_device, m_style);
    if (const auto c = t.control(id)) {
        const Vec2 kept{c->centre.x / static_cast<float>(res.x), c->centre.y / static_cast<float>(res.y)};
        if (id == runtime::kStickControl) {
            m_edit.stickAt = kept;
        } else {
            for (auto& b : m_edit.buttons) {
                if (b.action == id) b.at = kept;
            }
        }
    }
}

bool TouchControlsPanel::save(StudioApp& app) {
    auto* project = app.project();
    if (project == nullptr) return false;
    m_error.clear();
    for (const auto& b : m_edit.buttons) {
        if (b.label.size() > project::kMaxTouchLabel) {
            m_error = std::format("The label of '{}' is at most {} letters", b.action, project::kMaxTouchLabel);
            return false;
        }
    }
    const project::TouchSettings previous = project->manifest().settings.touch;
    project->manifestForEdit().settings.touch = m_edit;
    project->markManifestDirty();
    if (auto saved = project->saveManifest(); !saved) {
        m_error = saved.error().message;
        project->manifestForEdit().settings.touch = previous;
        return false;
    }
    app.notify("Touch controls saved");
    return true;
}

void TouchControlsPanel::draw(StudioApp& app, bool& open) {
    auto* project = app.project();
    if (project == nullptr) {
        open = false;
        return;
    }
    const project::ProjectManifest& manifest = project->manifest();
    if (!m_loaded) {
        m_edit = manifest.settings.touch;
        m_selected.clear();
        m_error.clear();
        m_loaded = true;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowSize({em * 34.0f, em * 38.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Touch Controls", &open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        if (!open) m_loaded = false;
        return;
    }
    ImGui::Checkbox("Show touch controls on phones and tablets", &m_edit.show);
    ui::helpMarker("Off: the game draws its own on-screen buttons (UI buttons that press actions) and phones show "
                   "only the pause button.");
    ImGui::BeginDisabled(!m_edit.show);
    ImGui::SetNextItemWidth(em * 8.0f);
    ImGui::Combo("Preview on", &m_device, "Phone\0Tablet\0");
    ui::helpMarker("Buttons have the same size in millimetres on every screen, so they look bigger on a phone's "
                   "small screen than on a tablet's.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 8.0f);
    ImGui::Combo("Joystick", &m_style, "Floating\0Fixed\0D-pad\0");
    ui::helpMarker("Players choose how they steer (in the game's menu): this only changes the preview.");

    // The preview: the game's screen with the controls, laid out by the
    // player's own code. Drag a control to move it.
    const Vec2i res = manifest.settings.display.virtualResolution;
    const runtime::TouchControls touch = layoutFor(manifest, m_edit, m_device, m_style);
    const float width = std::min(ImGui::GetContentRegionAvail().x, em * 40.0f);
    const float scale = width / static_cast<float>(res.x);
    const ImVec2 size{width, std::round(static_cast<float>(res.y) * scale)};
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##preview", size);
    const auto toGame = [&](ImVec2 p) { return Vec2{(p.x - origin.x) / scale, (p.y - origin.y) / scale}; };
    const auto toScreen = [&](Vec2 p) { return ImVec2{origin.x + p.x * scale, origin.y + p.y * scale}; };
    if (m_edit.show && ImGui::IsItemActivated()) {
        const Vec2 p = toGame(ImGui::GetMousePos());
        if (const auto id = touch.controlAt(p)) {
            m_selected = *id;
            const auto c = touch.control(*id);
            m_grab = {c->centre.x - p.x, c->centre.y - p.y};
        } else {
            m_selected.clear();
        }
    }
    if (m_edit.show && ImGui::IsItemActive() && !m_selected.empty() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        const Vec2 p = toGame(ImGui::GetMousePos());
        moveControl(manifest, m_selected, {p.x + m_grab.x, p.y + m_grab.y});
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, rgba(70, 110, 150, 255));
    dl->AddRect(origin, {origin.x + size.x, origin.y + size.y}, rgba(255, 255, 255, 90));
    const ImU32 fill = rgba(16, 16, 28, 140);
    const ImU32 line = rgba(255, 255, 255, 200);
    const ImU32 chosen = rgba(255, 214, 102, 255);
    const auto label = [&](Vec2 centre, const std::string& text) {
        const ImVec2 t = ImGui::CalcTextSize(text.c_str());
        dl->AddText({origin.x + centre.x * scale - t.x * 0.5f, origin.y + centre.y * scale - t.y * 0.5f},
                    rgba(255, 255, 255, 255), text.c_str());
    };
    if (m_edit.show) {
        const auto stick = touch.stick();
        if (stick.shown) {
            dl->AddCircleFilled(toScreen(stick.base), stick.radius * scale, fill);
            dl->AddCircle(toScreen(stick.base), stick.radius * scale, line, 0, 1.5f);
            dl->AddCircleFilled(toScreen(stick.knob), stick.knobRadius * scale, rgba(255, 255, 255, 150));
        }
        for (const auto& b : touch.buttons()) {
            const Vec2 c{b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f};
            if (b.round) {
                dl->AddCircleFilled(toScreen(c), b.area.w * 0.5f * scale, fill);
                dl->AddCircle(toScreen(c), b.area.w * 0.5f * scale, b.action == m_selected ? chosen : line, 0,
                              b.action == m_selected ? 3.0f : 1.5f);
            } else {
                dl->AddRectFilled(toScreen({b.area.x, b.area.y}), toScreen({b.area.x + b.area.w, b.area.y + b.area.h}),
                                  fill);
                dl->AddRect(toScreen({b.area.x, b.area.y}), toScreen({b.area.x + b.area.w, b.area.y + b.area.h}), line);
            }
            label(c, b.label);
        }
        if (m_selected == runtime::kStickControl) {
            if (const auto c = touch.control(m_selected)) {
                if (m_style == 2) {
                    dl->AddRect(toScreen({c->centre.x - c->width * 0.5f, c->centre.y - c->height * 0.5f}),
                                toScreen({c->centre.x + c->width * 0.5f, c->centre.y + c->height * 0.5f}), chosen, 0.0f, 3.0f);
                } else {
                    dl->AddCircle(toScreen(c->centre), touch.stick().radius * scale + 2.0f, chosen, 0, 3.0f);
                }
            }
        }
    }
    const Rect& pause = touch.pauseButton();
    dl->AddCircleFilled(toScreen({pause.x + pause.w * 0.5f, pause.y + pause.h * 0.5f}), pause.w * 0.5f * scale, fill);
    label({pause.x + pause.w * 0.5f, pause.y + pause.h * 0.5f}, "II");
    ImGui::TextDisabled("Drag the joystick and the buttons to place them. %d x %d pixels, as on a %s.", res.x, res.y,
                        m_device == 1 ? "tablet" : "phone held sideways");

    // The chosen control: its size, or back to automatic.
    if (!m_selected.empty() && m_edit.show) {
        const bool isStick = m_selected == runtime::kStickControl;
        ImGui::SeparatorText(isStick ? "Joystick" : std::format("Button: {}", m_selected).c_str());
        float* mm = &m_edit.stickMm;
        project::TouchButtonDef* def = nullptr;
        if (!isStick) {
            for (auto& b : m_edit.buttons) {
                if (b.action == m_selected) def = &b;
            }
            mm = def != nullptr ? &def->sizeMm : nullptr;
        }
        if (mm != nullptr) {
            bool automatic = *mm <= 0.0f;
            if (ImGui::Checkbox("Automatic size", &automatic)) {
                *mm = automatic ? 0.0f : (isStick ? 24.0f : (def == &m_edit.buttons.front() ? 15.0f : 12.0f));
            }
            if (!automatic) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(em * 10.0f);
                if (isStick) {
                    ImGui::SliderFloat("Width (mm)", mm, project::kMinTouchStickMm, project::kMaxTouchStickMm,
                                       "%.0f mm", ImGuiSliderFlags_AlwaysClamp);
                } else {
                    ImGui::SliderFloat("Width (mm)", mm, project::kMinTouchButtonMm, project::kMaxTouchButtonMm,
                                       "%.0f mm", ImGuiSliderFlags_AlwaysClamp);
                }
            }
            ui::helpMarker("A fingertip is about 10 mm wide. The same size on every phone and tablet; players can "
                           "make all controls smaller or larger.");
        } else {
            ImGui::TextDisabled("Automatic buttons: drag it, or choose the buttons below, to change its size.");
        }
        if (ImGui::Button("Place automatically")) {
            if (isStick) {
                m_edit.stickAt = {-1.0f, -1.0f};
            } else if (def != nullptr) {
                def->at = {-1.0f, -1.0f};
            }
        }
    }

    ImGui::SeparatorText("Buttons");
    if (m_edit.buttons.empty()) {
        std::string names;
        for (const auto& b : touch.buttons()) {
            if (!b.action.empty()) names += (names.empty() ? "" : ", ") + b.action;
        }
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Automatic: one for each of the first four actions that are not move_ (%s). The "
                            "joystick does the move_ actions.",
                            names.empty() ? "none" : names.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Choose the buttons")) chooseButtons(manifest);
    } else {
        int remove = -1;
        if (ImGui::BeginTable("touchButtons", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < m_edit.buttons.size(); ++i) {
                auto& b = m_edit.buttons[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##action", b.action.c_str())) {
                    for (const auto& action : manifest.input.actions) {
                        if (isMove(action.name)) continue;
                        const bool used = m_edit.find(action.name) != nullptr && action.name != b.action;
                        if (ImGui::Selectable(action.name.c_str(), action.name == b.action,
                                              used ? ImGuiSelectableFlags_Disabled : 0)) {
                            if (m_selected == b.action) m_selected = action.name;
                            b.action = action.name;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##label", "from the action", &b.label);
                if (b.label.size() > project::kMaxTouchLabel) b.label.resize(project::kMaxTouchLabel);
                ImGui::TableSetColumnIndex(2);
                if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (remove >= 0) {
            if (m_selected == m_edit.buttons[static_cast<std::size_t>(remove)].action) m_selected.clear();
            m_edit.buttons.erase(m_edit.buttons.begin() + remove);
        }
        const project::InputAction* free = nullptr;
        for (const auto& action : manifest.input.actions) {
            if (free == nullptr && !isMove(action.name) && m_edit.find(action.name) == nullptr) free = &action;
        }
        ImGui::BeginDisabled(free == nullptr || m_edit.buttons.size() >= project::kMaxTouchButtons);
        if (ImGui::SmallButton("+ button") && free != nullptr) m_edit.buttons.push_back({free->name, "", {-1, -1}, 0});
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::SmallButton("Automatic buttons")) {
            m_edit.buttons.clear();
            if (!isMove(m_selected) && m_selected != runtime::kStickControl) m_selected.clear();
        }
        ui::helpMarker("Up to 8 buttons, each for an action (Project Settings lists them); labels up to 8 letters. "
                       "The first is the largest.");
    }
    ImGui::EndDisabled();

    ImGui::Separator();
    if (!m_error.empty()) ImGui::TextColored(ui::kErrorColor, "%s", m_error.c_str());
    if (ImGui::Button("Apply and Save")) (void)save(app);
    ImGui::SameLine();
    if (ImGui::Button("Discard Changes")) m_loaded = false;
    ImGui::SameLine();
    if (ImGui::Button("Back to Automatic")) {
        m_edit = {};
        m_selected.clear();
    }
    ImGui::TextDisabled("Try it: Test Multiplayer with Touch on, or on a phone (Phones Join).");
    ImGui::End();
    if (!open) m_loaded = false;
}

} // namespace px::studio
