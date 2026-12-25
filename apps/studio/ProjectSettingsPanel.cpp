#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/core/Keys.hpp"
#include "px/project/Budgets.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/project/Package.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <sstream>

namespace px::studio {

namespace {

std::string keysToText(const std::vector<Key>& keys) {
    std::string out;
    for (const Key k : keys) out += (out.empty() ? "" : ", ") + std::string(keyName(k));
    return out;
}

// "Left, A" -> keys; returns the first unknown name in `bad`.
std::vector<Key> textToKeys(const std::string& text, std::string& bad) {
    std::vector<Key> keys;
    std::stringstream in(text);
    std::string token;
    while (std::getline(in, token, ',')) {
        token.erase(0, token.find_first_not_of(" \t"));
        token.erase(token.find_last_not_of(" \t") + 1);
        if (token.empty()) continue;
        const Key k = keyFromName(token);
        if (k == Key::Unknown) {
            if (bad.empty()) bad = token;
            continue;
        }
        if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
    }
    return keys;
}

} // namespace

bool ProjectSettingsPanel::checkBudgets(const std::filesystem::path& projectDir) {
    m_budgets.reset();
    m_budgetError.clear();
    auto package = project::collectPackage(projectDir);
    if (!package) {
        m_budgetError = package.error().message;
        return false;
    }
    auto report = project::checkBudgets(package.value());
    if (!report) {
        m_budgetError = report.error().message;
        return false;
    }
    m_budgets = std::move(report.value());
    return true;
}

// Groups When Testing (ADR 0078, docs/scripting.md#groups): the groups every
// player is in when the game runs without the platform, for scripts that
// read groups (Groups.of, Groups.rankIn).
void ProjectSettingsPanel::drawTestGroups(float em) {
    ImGui::SeparatorText("Groups When Testing");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Scripts can ask which groups a player is in (Groups.of, Groups.rankIn, Groups.roleIn). On the "
                        "platform they get each player's real groups. In Studio, played on this computer or on a "
                        "server you start yourself, every player is in the groups listed here.");
    ImGui::PopTextWrapPos();
    int remove = -1;
    if (!m_edit.testGroups.empty() &&
        ImGui::BeginTable("testGroups", 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Number", ImGuiTableColumnFlags_WidthStretch, 0.18f);
        ImGui::TableSetupColumn("Group", ImGuiTableColumnFlags_WidthStretch, 0.35f);
        ImGui::TableSetupColumn("Role", ImGuiTableColumnFlags_WidthStretch, 0.27f);
        ImGui::TableSetupColumn("Rank", ImGuiTableColumnFlags_WidthStretch, 0.14f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < m_edit.testGroups.size(); ++i) {
            auto& group = m_edit.testGroups[i];
            ImGui::PushID(static_cast<int>(i) + 2000);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputScalar("##id", ImGuiDataType_S64, &group.id);
            ui::tooltip("The group's number on the platform: its page's address ends in #group=NUMBER");
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##name", &group.name);
            ImGui::TableSetColumnIndex(2);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##role", &group.role);
            ImGui::TableSetColumnIndex(3);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputInt("##rank", &group.rank, 0);
            ui::tooltip("The role's rank: 1 to 255 (255 is the owner)");
            ImGui::TableSetColumnIndex(4);
            if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (remove >= 0) m_edit.testGroups.erase(m_edit.testGroups.begin() + remove);
    if (m_edit.testGroups.size() < project::kMaxTestGroups && ImGui::SmallButton("+ group")) {
        std::int64_t id = 1;
        for (const auto& g : m_edit.testGroups)
            id = std::max(id, g.id + 1);
        m_edit.testGroups.push_back({id, std::format("Test Group {}", m_edit.testGroups.size() + 1), "Member", 1});
    }
}

void ProjectSettingsPanel::draw(StudioApp& app, bool& open) {
    auto* project = app.project();
    if (project == nullptr) {
        open = false;
        return;
    }
    if (!m_loaded) {
        m_edit = project->manifest();
        m_keyTexts.clear();
        for (const auto& a : m_edit.input.actions) m_keyTexts.push_back(keysToText(a.keys));
        m_error.clear();
        m_loaded = true;
    }
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 36.0f, ImGui::GetFontSize() * 34.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Project Settings", &open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        if (!open) m_loaded = false;
        return;
    }
    const float em = ImGui::GetFontSize();
    ImGui::SeparatorText("Project");
    ImGui::SetNextItemWidth(em * 18.0f);
    ImGui::InputText("Name", &m_edit.name);
    ImGui::InputTextMultiline("Description", &m_edit.description, {em * 18.0f, em * 3.6f});
    ui::helpMarker("A few sentences about the game. Publishing a new game puts it on the game's page on the website.");
    if (m_edit.description.size() > project::kMaxProjectDescriptionBytes) {
        ImGui::TextColored(ui::kErrorColor, "Too long: at most %zu letters", project::kMaxProjectDescriptionBytes);
    }
    const auto* start = m_edit.assets.find(m_edit.startScene);
    ImGui::SetNextItemWidth(em * 18.0f);
    if (ImGui::BeginCombo("Start scene", start != nullptr ? start->name.c_str() : "(none)")) {
        for (const auto& entry : m_edit.assets.entries()) {
            if (entry.type != assets::AssetType::Scene) continue;
            if (ImGui::Selectable(entry.name.c_str(), entry.id == m_edit.startScene)) m_edit.startScene = entry.id;
        }
        ImGui::EndCombo();
    }
    ui::helpMarker("The scene px-player opens first.");

    ImGui::SeparatorText("Display");
    // The game's look (docs/high-resolution.md).
    int look = m_edit.settings.display.look == project::Look::Smooth ? 1 : 0;
    ImGui::SetNextItemWidth(em * 12.0f);
    if (ImGui::Combo("Look", &look, "Pixel art (pixel-perfect)\0Smooth (high resolution)\0")) {
        m_edit.settings.display.look = look == 1 ? project::Look::Smooth : project::Look::Pixel;
        // The scaling that goes with it (it can still be changed below).
        m_edit.settings.display.scaling = look == 1 ? project::ScalingMode::Letterbox : project::ScalingMode::Integer;
    }
    ui::helpMarker("Pixel art: the game is scaled by whole numbers, crisp. Smooth: high-resolution art. The game "
                   "scales to any size and smooth pictures shrink cleanly through their smaller copies. Pictures "
                   "and fonts made or imported later follow the look. Movement follows it too, unless chosen below.");
    {
        const assets::TextureFilter wanted = look == 1 ? assets::TextureFilter::Linear : assets::TextureFilter::Nearest;
        int others = 0;
        for (const auto& entry : project->assets().entries()) {
            if (entry.type == assets::AssetType::Texture && entry.filter != wanted) ++others;
        }
        if (others > 0) {
            ImGui::TextDisabled("%d picture%s %s.", others, others == 1 ? " is" : "s are",
                                look == 1 ? "pixel art (sharp)" : "smooth");
            ImGui::SameLine();
            if (ImGui::SmallButton(look == 1 ? "Make all pictures smooth" : "Make all pictures pixel art")) {
                if (auto changed = project->setAllPicturesFilter(wanted); !changed) {
                    m_error = changed.error().message;
                } else {
                    app.assetsChanged();
                    app.notify(std::format("{} picture{} changed", *changed, *changed == 1 ? "" : "s"));
                }
            }
            ui::tooltip("Changes every picture of the project now (one picture at a time: right-click it in "
                        "Assets). Pixel-art pictures that should stay sharp can be changed back there.");
        }
    }
    // How things move on the screen (docs/smooth-movement.md): by default as the look says.
    {
        auto& display = m_edit.settings.display;
        int movement = display.movementOrLook() == project::Movement::Smooth ? 1 : 0;
        ImGui::SetNextItemWidth(em * 12.0f);
        if (ImGui::Combo("Movement", &movement, "Pixel (by whole game pixels)\0Smooth (between pixels)\0")) {
            const project::Movement chosen = movement == 1 ? project::Movement::Smooth : project::Movement::Pixel;
            // The look's own movement is not written down (project.json stays as it was).
            display.movement.reset();
            if (display.movementOrLook() != chosen) display.movement = chosen;
        }
        ui::helpMarker("Pixel: everything moves and turns by whole game pixels, the classic pixel-art way. "
                       "Smooth: things move by the screen's own pixels, between the game's ticks too (on a 120 Hz "
                       "phone every picture shows them a little further), and pixel-art sprites keep sharp "
                       "squares when they turn or grow. Pixel art games can use it; the game itself is the "
                       "same either way.");
    }
    int res[2] = {m_edit.settings.display.virtualResolution.x, m_edit.settings.display.virtualResolution.y};
    ImGui::SetNextItemWidth(em * 12.0f);
    if (ImGui::InputInt2("Resolution", res)) {
        m_edit.settings.display.virtualResolution = {std::clamp(res[0], 16, 7680), std::clamp(res[1], 16, 4320)};
    }
    ui::helpMarker("The game's own screen size in pixels. It is scaled up to fill the window.");
    int scaling = m_edit.settings.display.scaling == project::ScalingMode::Integer ? 0 : 1;
    ImGui::SetNextItemWidth(em * 12.0f);
    if (ImGui::Combo("Scaling", &scaling, "Whole numbers (crisp pixels)\0Fit window (letterbox)\0")) {
        m_edit.settings.display.scaling = scaling == 0 ? project::ScalingMode::Integer : project::ScalingMode::Letterbox;
    }
    ImGui::SetNextItemWidth(em * 12.0f);
    ImGui::SliderInt("Window scale", &m_edit.settings.display.windowScale, 1, 16, "%d", ImGuiSliderFlags_AlwaysClamp);
    ui::helpMarker("Initial desktop window size = resolution x window scale.");
    int orientation = static_cast<int>(m_edit.settings.display.orientation);
    ImGui::SetNextItemWidth(em * 12.0f);
    if (ImGui::Combo("Phones held", &orientation, "As the resolution is shaped\0Sideways (landscape)\0Upright (portrait)\0Either way\0")) {
        m_edit.settings.display.orientation = static_cast<project::Orientation>(orientation);
    }
    ui::helpMarker("How phones and tablets are held for this game. 'As the resolution is shaped': sideways when it is "
                   "wider than tall, upright when taller. 'Either way' turns with the phone.");
    int fit = m_edit.settings.display.fit == project::ScreenFit::Expand ? 1 : 0;
    ImGui::SetNextItemWidth(em * 12.0f);
    if (ImGui::Combo("Other screen shapes", &fit, "Borders around the game\0Show more of the world\0")) {
        m_edit.settings.display.fit = fit == 1 ? project::ScreenFit::Expand : project::ScreenFit::Bars;
    }
    ui::helpMarker("Phones and tablets come in many shapes. Borders: the game keeps its exact size, with black borders "
                   "where the screen is longer. Show more: the game's screen grows on the longer side (up to twice as "
                   "long), so a wide phone sees more of the level; place screen items from their corners (anchors).");
    // Screen items larger on small screens (docs/game-ui.md#phones-and-tablets).
    const auto percent = [&](const char* label, float& value) {
        int p = static_cast<int>(std::lround(value * 100.0f));
        ImGui::SetNextItemWidth(em * 12.0f);
        if (ImGui::SliderInt(label, &p, 100, 300, "%d%%")) value = static_cast<float>(std::clamp(p / 5 * 5, 100, 300)) / 100.0f;
    };
    percent("Screen items on phones", m_edit.settings.display.phoneScreenScale);
    ui::helpMarker("How large the game's screen items (texts, panels, bars and buttons on the screen) are on phones, "
                   "whose screens are small. 100% is as designed. Pixel games stay crisp: the size is rounded to whole "
                   "screen pixels. See it with the phone previews in the Scene view while testing.");
    percent("Screen items on tablets", m_edit.settings.display.tabletScreenScale);
    ui::helpMarker("The same for tablets. Computers always show screen items as designed.");
    // The world closer on small screens (docs/cameras.md#phones).
    const auto zoomSlider = [&](const char* label, float& value) {
        int p = static_cast<int>(std::lround(value * 100.0f));
        ImGui::SetNextItemWidth(em * 12.0f);
        if (ImGui::SliderInt(label, &p, 50, 400, "%d%%"))
            value = static_cast<float>(std::clamp(p / 5 * 5, 50, 400)) / 100.0f;
    };
    zoomSlider("World zoom on phones", m_edit.settings.display.phoneWorldZoom);
    ui::helpMarker("How close every camera shows the world on phones. 100% shows as much as on a computer; 150% shows "
                   "things 1.5 times larger, so less of the level fits (a large game stays readable on a small "
                   "screen). It multiplies each camera's own zoom. See it with the phone previews while testing.");
    zoomSlider("World zoom on tablets", m_edit.settings.display.tabletWorldZoom);
    ui::helpMarker("The same for tablets. Computers always show the world at the cameras' own zoom.");
    // The engine's own words on the screen (docs/text.md#the-engines-own-words).
    {
        auto& uiFont = m_edit.settings.display.uiFont;
        const auto* chosen = uiFont ? m_edit.assets.find(*uiFont) : nullptr;
        ImGui::SetNextItemWidth(em * 18.0f);
        if (ImGui::BeginCombo("Font of the engine's words",
                              chosen != nullptr ? chosen->name.c_str() : "The small pixel font")) {
            if (ImGui::Selectable("The small pixel font", !uiFont)) uiFont.reset();
            for (const auto& entry : m_edit.assets.entries()) {
                if (entry.type != assets::AssetType::Font) continue;
                if (ImGui::Selectable(entry.name.c_str(), uiFont == entry.id)) uiFont = entry.id;
            }
            ImGui::EndCombo();
        }
        ui::helpMarker("The objective line, the control hints, LEVEL COMPLETE! and the number of players are the "
                       "engine's own words. They use the small pixel font unless you choose one of the game's fonts "
                       "here: an outline font is drawn sharp at the size of those words on every screen.");
    }
    // Fonts that stand in for letters a text's font lacks (docs/text.md#fallback-fonts).
    {
        auto& fallbacks = m_edit.settings.display.fallbackFonts;
        ImGui::TextUnformatted("Fonts for other writing systems");
        ui::helpMarker("When a text's own font lacks a letter (a Chinese, Japanese or Korean character in a Latin "
                       "font, say), the engine draws it from the first font in this list that has it, on the text's "
                       "own line and at its size. Only outline fonts (.pxfont) can stand in. Without one, missing "
                       "letters show as \"?\". At most 8 fonts; the order is the order they are tried in.");
        std::optional<std::size_t> remove;
        std::optional<std::size_t> up;
        for (std::size_t i = 0; i < fallbacks.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const auto* entry = m_edit.assets.find(fallbacks[i]);
            ImGui::BulletText("%zu. %s", i + 1, entry != nullptr ? entry->name.c_str() : "(a font that is gone)");
            ImGui::SameLine();
            ImGui::BeginDisabled(i == 0);
            if (ImGui::SmallButton("Up")) up = i;
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) remove = i;
            ImGui::PopID();
        }
        if (up) std::swap(fallbacks[*up], fallbacks[*up - 1]);
        if (remove) fallbacks.erase(fallbacks.begin() + static_cast<std::ptrdiff_t>(*remove));
        ImGui::BeginDisabled(fallbacks.size() >= 8);
        ImGui::SetNextItemWidth(em * 18.0f);
        if (ImGui::BeginCombo("##addFallback", "Add a font...")) {
            bool any = false;
            for (const auto& entry : m_edit.assets.entries()) {
                if (entry.type != assets::AssetType::Font || !project::isOutlineFontPath(entry.path)) continue;
                if (std::find(fallbacks.begin(), fallbacks.end(), entry.id) != fallbacks.end()) continue;
                any = true;
                if (ImGui::Selectable(entry.name.c_str())) fallbacks.push_back(entry.id);
            }
            if (!any) ImGui::TextDisabled("No other outline fonts: import one with Assets > Import Font.");
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
    }

    ImGui::SeparatorText("Budgets for cheap phones");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Most players are on phones, many of them cheap ones with mobile data. Check how much players "
                        "download and how much memory the game's pictures take (as saved).");
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Check budgets")) checkBudgets(project->root());
    ui::helpMarker("The same check as px-headless --budgets. See docs/performance.md#budgets for what to do when a "
                   "budget is over.");
    if (!m_budgetError.empty()) ImGui::TextColored(ui::kErrorColor, "%s", m_budgetError.c_str());
    if (m_budgets) {
        for (const auto& line : m_budgets->lines) {
            const bool bytes = line.unit == "bytes";
            const std::string value = bytes ? project::formatBytes(line.value) : std::format("{} {}", line.value, line.unit);
            const std::string budget = bytes ? project::formatBytes(line.budget) : std::format("{} {}", line.budget, line.unit);
            const ImVec4 color = line.ok() ? ImVec4{0.35f, 0.75f, 0.4f, 1.0f} : ui::kErrorColor;
            ImGui::TextColored(color, "%s", line.ok() ? "OK" : "OVER");
            ImGui::SameLine();
            ImGui::Text("%s: %s of %s", line.name.c_str(), value.c_str(), budget.c_str());
        }
        if (!m_budgets->largest.empty()) {
            std::string files;
            for (const auto& [path, size] : m_budgets->largest) {
                files += std::format("{}{} ({})", files.empty() ? "" : ", ", path, project::formatBytes(size));
            }
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextDisabled("Largest files: %s", files.c_str());
            ImGui::PopTextWrapPos();
        }
    }

    ImGui::SeparatorText("Simulation");
    ImGui::SetNextItemWidth(em * 12.0f);
    ImGui::SliderInt("Ticks per second", &m_edit.settings.tickRate, 1, 240, "%d", ImGuiSliderFlags_AlwaysClamp);
    ui::helpMarker("Fixed simulation steps per second. 60 is a good default.");
    ImGui::TextDisabled("Scripting API version %d", m_edit.settings.scripting.apiVersion);

    ImGui::SeparatorText("Input actions");
    ImGui::TextDisabled("Scripts use action names (Input.isDown(\"jump\")); players can rebind keys later.");
    int removeIndex = -1;
    if (ImGui::BeginTable("actions", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 0.35f);
        ImGui::TableSetupColumn("Keys", ImGuiTableColumnFlags_WidthStretch, 0.55f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < m_edit.input.actions.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##name", &m_edit.input.actions[i].name, ImGuiInputTextFlags_CharsNoBlank);
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##keys", "e.g. Left, A", &m_keyTexts[i]);
            ImGui::TableSetColumnIndex(2);
            if (ImGui::SmallButton("x")) removeIndex = static_cast<int>(i);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (removeIndex >= 0) {
        m_edit.input.actions.erase(m_edit.input.actions.begin() + removeIndex);
        m_keyTexts.erase(m_keyTexts.begin() + removeIndex);
    }
    if (m_edit.input.actions.size() < project::kMaxInputActions && ImGui::SmallButton("+ action")) {
        m_edit.input.actions.push_back({std::format("action_{}", m_edit.input.actions.size() + 1), {}});
        m_keyTexts.emplace_back();
    }
    ImGui::TextDisabled("Keys: A-Z, 0-9, Space, Enter, Escape, Left, Right, Up, Down, LeftShift, F1-F12, ...");

    ImGui::SeparatorText("Store");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("What the game sells for Pixels. Scripts offer them with Store.prompt(player, \"id\"); the "
                        "game hears Purchased(player, id). A pass is bought once and kept (also on the game's page); "
                        "other things are bought again and again in the game. In Studio, purchases are tests.");
    ImGui::PopTextWrapPos();
    int removeProduct = -1;
    if (!m_edit.products.empty() &&
        ImGui::BeginTable("products", 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Id", ImGuiTableColumnFlags_WidthStretch, 0.22f);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.3f);
        ImGui::TableSetupColumn("Pixels", ImGuiTableColumnFlags_WidthStretch, 0.18f);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthStretch, 0.25f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em * 1.6f);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < m_edit.products.size(); ++i) {
            auto& product = m_edit.products[i];
            ImGui::PushID(static_cast<int>(i) + 1000);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##id", &product.id, ImGuiInputTextFlags_CharsNoBlank);
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##name", &product.name);
            ImGui::TableSetColumnIndex(2);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputScalar("##price", ImGuiDataType_S64, &product.price);
            ImGui::TableSetColumnIndex(3);
            int kind = product.kind == project::ProductKind::Pass ? 0 : 1;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##kind", &kind, "Pass (kept)\0Consumable (again)\0")) {
                product.kind = kind == 0 ? project::ProductKind::Pass : project::ProductKind::Consumable;
            }
            ImGui::TableSetColumnIndex(4);
            if (ImGui::SmallButton("x")) removeProduct = static_cast<int>(i);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##description", "What it does (shown when people are asked)", &product.description);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (removeProduct >= 0) m_edit.products.erase(m_edit.products.begin() + removeProduct);
    if (m_edit.products.size() < project::kMaxProducts && ImGui::SmallButton("+ product")) {
        const std::size_t n = m_edit.products.size() + 1;
        m_edit.products.push_back({std::format("item_{}", n), std::format("Item {}", n), "", 100,
                                   project::ProductKind::Pass});
    }

    drawTestGroups(em);

    ImGui::Separator();
    if (!m_error.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ui::kErrorColor, "%s", m_error.c_str());
        ImGui::PopTextWrapPos();
    }
    if (ImGui::Button("Apply and Save")) {
        m_error.clear();
        for (std::size_t i = 0; i < m_edit.input.actions.size(); ++i) {
            std::string bad;
            m_edit.input.actions[i].keys = textToKeys(m_keyTexts[i], bad);
            if (!bad.empty()) m_error = std::format("Unknown key '{}' for action '{}'", bad, m_edit.input.actions[i].name);
        }
        for (std::size_t i = 0; i < m_edit.products.size() && m_error.empty(); ++i) {
            const auto& product = m_edit.products[i];
            if (!project::isValidLeaderboardId(product.id)) {
                m_error = std::format("Product id '{}': use 1-32 of a-z, 0-9 and '_'", product.id);
            } else if (product.name.empty() || product.name.size() > project::kMaxProductName) {
                m_error = std::format("Product '{}': its name is 1 to {} letters", product.id, project::kMaxProductName);
            } else if (product.description.size() > project::kMaxProductDescription) {
                m_error = std::format("Product '{}': its description is at most {} letters", product.id,
                                      project::kMaxProductDescription);
            } else if (product.price < 1 || product.price > project::kMaxProductPrice) {
                m_error = std::format("Product '{}': the price is 1 to {} Pixels", product.id, project::kMaxProductPrice);
            }
            for (std::size_t j = 0; j < i && m_error.empty(); ++j) {
                if (m_edit.products[j].id == product.id) m_error = std::format("Product id '{}' is used twice", product.id);
            }
        }
        for (std::size_t i = 0; i < m_edit.testGroups.size() && m_error.empty(); ++i) {
            if (auto problem = project::testGroupProblem(m_edit.testGroups[i]); !problem.empty()) {
                m_error = std::format("Test group {}: {}", i + 1, problem);
            }
            for (std::size_t j = 0; j < i && m_error.empty(); ++j) {
                if (m_edit.testGroups[j].id == m_edit.testGroups[i].id) {
                    m_error =
                        std::format("Group {} is listed twice under Groups When Testing", m_edit.testGroups[i].id);
                }
            }
        }
        if (m_error.empty()) {
            project::ProjectManifest previous = project->manifest();
            // Edited in their own windows (Touch Controls, the chat's settings, Assets).
            m_edit.settings.touch = previous.settings.touch;
            m_edit.settings.chat = previous.settings.chat;
            m_edit.assets = previous.assets;
            project->manifestForEdit() = m_edit;
            project->markManifestDirty();
            if (auto saved = project->saveManifest(); !saved) {
                m_error = saved.error().message;
                project->manifestForEdit() = std::move(previous);
            } else {
                app.notify("Project settings saved");
                m_loaded = false;
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard Changes")) m_loaded = false;
    ImGui::SameLine();
    ImGui::TextDisabled("Settings apply to px-player and the next Play.");
    ImGui::End();
    if (!open) m_loaded = false;
}

} // namespace px::studio
