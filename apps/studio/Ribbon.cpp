#include "Ribbon.hpp"

#include "Icons.hpp"
#include "Panels.hpp"
#include "StudioApp.hpp"
#include "Theme.hpp"
#include "UiHelpers.hpp"

#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Components.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <format>
#include <initializer_list>
#include <string>

namespace px::studio {

namespace {


float em() { return ImGui::GetFontSize(); }
float bigHeight() { return em() * 3.4f; }
float smallHeight() { return bigHeight() / 3.0f; }

ImTextureID iconTexture(StudioApp& app) { return ui::textureId(app, app.icons().texture()); }

// A tall button: the icon above its name. `on` marks a setting that is switched on.
bool bigButton(StudioApp& app, const char* icon, const char* label, std::string_view help,
               std::string_view shortcut = {}, bool enabled = true, bool on = false) {
    const float e = em();
    const float w = std::max(e * 3.4f, ImGui::CalcTextSize(label).x + e * 0.9f);
    const float h = bigHeight();
    ImGui::PushID(label);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton("##big", {w, h});
    ImGui::EndDisabled();
    const bool hovered = enabled && ImGui::IsItemHovered();
    ui::explain(label, help, shortcut);
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (on) dl->AddRectFilled(p, {p.x + w, p.y + h}, ui::palette().onFill, e * 0.3f);
    if (hovered) dl->AddRectFilled(p, {p.x + w, p.y + h}, on ? ui::palette().onHoverFill : ui::palette().hoverFill, e * 0.3f);
    const float s = e * 1.6f;
    const float x = p.x + (w - s) * 0.5f;
    app.icons().draw(dl, iconTexture(app), icon, {x, p.y + e * 0.35f}, {x + s, p.y + e * 0.35f + s},
                     enabled ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 70));
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText({p.x + (w - ts.x) * 0.5f, p.y + e * 2.2f}, enabled ? ui::palette().text : ui::palette().labelDisabled, label);
    ImGui::SameLine(0, e * 0.2f);
    return pressed && enabled;
}

// A short button in a column of up to three: a small icon (if any) and its name.
bool smallButton(StudioApp& app, const char* icon, const char* label, std::string_view help, float width,
                 std::string_view shortcut = {}, bool enabled = true, bool on = false) {
    const float e = em();
    const float h = smallHeight();
    ImGui::PushID(label);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton("##small", {width, h});
    ImGui::EndDisabled();
    const bool hovered = enabled && ImGui::IsItemHovered();
    ui::explain(label, help, shortcut);
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (on) dl->AddRectFilled(p, {p.x + width, p.y + h}, ui::palette().onFill, e * 0.25f);
    if (hovered) dl->AddRectFilled(p, {p.x + width, p.y + h}, on ? ui::palette().onHoverFill : ui::palette().hoverFill, e * 0.25f);
    float tx = p.x + e * 0.35f;
    if (icon != nullptr) {
        const float s = e * 0.9f;
        app.icons().draw(dl, iconTexture(app), icon, {tx, p.y + (h - s) * 0.5f}, {tx + s, p.y + (h + s) * 0.5f},
                         enabled ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 70));
        tx += s + e * 0.35f;
    }
    dl->AddText({tx, p.y + (h - e) * 0.5f}, enabled ? ui::palette().text : ui::palette().labelDisabled, label);
    return pressed && enabled;
}

// The width of a column of small buttons with these names.
float columnWidth(std::initializer_list<const char*> labels, bool icons) {
    float w = 0.0f;
    for (const char* l : labels) w = std::max(w, ImGui::CalcTextSize(l).x);
    return w + em() * (icons ? 1.95f : 0.8f);
}

// A group of buttons with its name underneath and a line after it.
struct Group {
    explicit Group(const char* caption) : m_caption(caption) {
        m_top = ImGui::GetCursorScreenPos().y;
        ImGui::BeginGroup();
    }
    ~Group() {
        ImGui::NewLine();
        ImGui::EndGroup();
        const ImVec2 a = ImGui::GetItemRectMin();
        const float right = ImGui::GetItemRectMax().x - ImGui::GetStyle().ItemSpacing.x * 0.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 ts = ImGui::CalcTextSize(m_caption);
        const float y = m_top + bigHeight() + em() * 0.15f;
        dl->AddText({a.x + std::max(0.0f, (right - a.x - ts.x) * 0.5f), y}, ui::palette().textDim, m_caption);
        const float lineX = std::max(right, a.x + ts.x) + em() * 0.5f;
        dl->AddLine({lineX, m_top + em() * 0.2f}, {lineX, y + em() * 0.9f}, ui::palette().cardBorder);
        ImGui::SameLine(0, 0);
        ImGui::SetCursorScreenPos({lineX + em() * 0.6f, m_top});
    }
    Group(const Group&) = delete;
    Group& operator=(const Group&) = delete;

private:
    const char* m_caption;
    float m_top = 0.0f;
};

// A column of small buttons: starts a group placed beside the last button.
struct Column {
    Column() {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0.0f});
        ImGui::BeginGroup();
    }
    ~Column() {
        ImGui::EndGroup();
        ImGui::PopStyleVar();
        ImGui::SameLine(0, em() * 0.3f);
    }
    Column(const Column&) = delete;
    Column& operator=(const Column&) = delete;
};

bool editable(StudioApp& app) { return app.document() != nullptr && !app.playing(); }

} // namespace

void insertComponent(StudioApp& app, std::string_view name) {
    editor::SceneDocument* doc = app.document();
    const scene::ComponentInfo* info = scene::findComponentType(name);
    if (doc == nullptr || app.playing() || info == nullptr) return;
    doc->beginEdit(std::format("Insert {}", name)); // one undo step
    struct EndEdit {
        editor::SceneDocument* doc;
        ~EndEdit() { doc->endEdit(); }
    } end{doc};
    scene::Entity entity = app.primarySelection();
    // The darkness belongs to the Atmosphere service.
    if (const scene::Entity atmosphere = scene::findService(doc->scene(), scene::ServiceKind::Atmosphere);
        name == "Lighting" && !atmosphere.isNull()) {
        if (info->has(doc->scene(), atmosphere)) {
            app.notify("The level is dark already (Atmosphere in the Explorer)");
            app.select(atmosphere);
            return;
        }
        entity = atmosphere;
    } else if (entity != scene::kNullEntity && !doc->canAddComponent(entity, *info)) {
        entity = scene::kNullEntity; // a service or a module script: a new entity instead
    }
    if (entity == scene::kNullEntity || info->has(doc->scene(), entity)) {
        entity = app.createEntity(editor::EntityPreset::Empty);
        if (entity == scene::kNullEntity) return;
        doc->rename(entity, std::string(name == "ParticleEmitter" ? "Particles"
                                        : name == "Lighting"      ? "Darkness"
                                        : name == "ShadowCaster"  ? "Shadow Caster"
                                                                  : name));
    }
    if (!app.addComponent(entity, *info)) return;
    app.select(entity);
    if (name == "Light" || name == "ShadowCaster") {
        const scene::ComponentInfo* lighting = scene::findComponentType("Lighting");
        const scene::Scene& s = doc->scene();
        const bool dark = lighting != nullptr && std::any_of(s.entities().begin(), s.entities().end(), [&](auto e) {
                              return lighting->has(s, e);
                          });
        if (!dark) {
            app.notify(name == "Light" ? "A light shows where it is dark: add Darkness too (Insert > Darkness)"
                                       : "Shadows show where it is dark: add Darkness and a Light too (Insert)");
        }
    }
}

void Ribbon::draw(StudioApp& app) {
    const float e = em();
    auto& settings = app.settings();
    const float tabHeight = ImGui::GetFrameHeight() + e * 0.3f;
    const float height = settings.compactRibbon ? tabHeight + e * 0.2f : tabHeight + bigHeight() + e * 1.75f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {e * 0.5f, e * 0.2f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::palette().sidebar);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing;
    const bool open = ImGui::BeginViewportSideBar("##Ribbon", ImGui::GetMainViewport(), ImGuiDir_Up, height, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (!open) {
        ImGui::End();
        return;
    }
    Tab current = Tab::Home;
    if (ImGui::BeginTabBar("ribbonTabs", ImGuiTabBarFlags_None)) {
        struct TabInfo {
            Tab tab;
            const char* name;
            const char* help;
        };
        constexpr TabInfo kTabs[] = {
            {Tab::Home, "Home", "Tools, play, undo and saving: what you use most"},
            {Tab::Insert, "Insert", "Put things in the scene: objects, lights, particles, game UI and the Toolbox"},
            {Tab::Test, "Test", "Play the game, pause it, and test multiplayer on this computer"},
            {Tab::View, "View", "Panels, what the Scene view shows, and the layout"},
            {Tab::Publish, "Publish", "Put the game on a platform for others to play, and the project's settings"},
        };
        for (const TabInfo& t : kTabs) {
            const ImGuiTabItemFlags tabFlags =
                m_hasSelectTab && m_selectTab == t.tab ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
            const bool selected = ImGui::BeginTabItem(t.name, nullptr, tabFlags);
            ui::explain(t.name, t.help);
            if (ImGui::IsItemClicked() && settings.compactRibbon) settings.compactRibbon = false;
            if (selected) {
                current = t.tab;
                ImGui::EndTabItem();
            }
        }
        if (ImGui::TabItemButton(settings.compactRibbon ? "Show" : "Hide", ImGuiTabItemFlags_Trailing)) {
            settings.compactRibbon = !settings.compactRibbon;
            app.saveSettings();
        }
        ui::explain(settings.compactRibbon ? "Show the toolbar" : "Hide the toolbar",
                    "Show only the tabs, to leave more room for the scene (clicking a tab shows the toolbar again)");
        ImGui::EndTabBar();
    }
    m_hasSelectTab = false;
    if (!settings.compactRibbon) {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + e * 0.15f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + e * 0.2f);
        switch (current) {
            case Tab::Home: drawHome(app); break;
            case Tab::Insert: drawInsert(app); break;
            case Tab::Test: drawTest(app); break;
            case Tab::View: drawView(app); break;
            case Tab::Publish: drawPublish(app); break;
        }
        ImGui::Dummy({0, 0}); // the groups move the cursor; this item ends the row
    }
    ImGui::End();
}

void Ribbon::drawHome(StudioApp& app) {
    editor::SceneDocument* doc = app.document();
    const bool canEdit = editable(app);
    const bool hasSelection = canEdit && !doc->selection().empty();
    {
        Group g("Edit");
        const std::string undoHelp = canEdit && doc->canUndo() ? "Undo: " + doc->undoLabel() : "Nothing to undo";
        if (bigButton(app, "undo", "Undo", undoHelp, "Ctrl+Z", canEdit && doc->canUndo())) doc->undo();
        const std::string redoHelp = canEdit && doc->canRedo() ? "Redo: " + doc->redoLabel() : "Nothing to redo";
        if (bigButton(app, "redo", "Redo", redoHelp, "Ctrl+Y", canEdit && doc->canRedo())) doc->redo();
        Column c;
        const float w = columnWidth({"Duplicate", "Delete", "Group"}, false);
        if (smallButton(app, nullptr, "Duplicate", "Copy the selected entities, next to them", w, "Ctrl+D",
                        hasSelection)) {
            doc->duplicateSelection();
        }
        if (smallButton(app, nullptr, "Delete", "Remove the selected entities (Undo brings them back)", w, "Del",
                        hasSelection)) {
            doc->deleteSelection();
        }
        if (smallButton(app, nullptr, "Group", "Put the selected entities into a new group (a folder in the "
                                               "Explorer); they stay where they are",
                        w, "Ctrl+G", hasSelection)) {
            doc->groupSelection();
        }
    }
    {
        Group g("Tools");
        const bool tools = doc != nullptr && !(app.playing() && app.gameCameraInPlay);
        if (bigButton(app, "select", "Select", "Click entities to select them, drag to move them. Drag empty space to "
                                               "select an area.",
                      "1", tools, app.tool == Tool::Select)) {
            app.tool = Tool::Select;
        }
        if (bigButton(app, "pan", "Move View", "Drag to move the view. WASD (Shift: faster), the right and middle mouse "
                                               "buttons move it too; the mouse wheel zooms.",
                      "2", tools, app.tool == Tool::Pan)) {
            app.tool = Tool::Pan;
        }
        const float w = columnWidth({"Paint", "Erase", "Rectangle", "Fill"}, true);
        {
            Column c;
            if (smallButton(app, "tilemap", "Paint", "Paint tiles into the selected tilemap. Pick the tile in its "
                                                     "Properties.",
                            w, "3", tools, app.tool == Tool::Paint)) {
                app.tool = Tool::Paint;
            }
            if (smallButton(app, "block", "Erase", "Erase tiles of the selected tilemap", w, "4", tools,
                            app.tool == Tool::Erase)) {
                app.tool = Tool::Erase;
            }
        }
        {
            Column c;
            if (smallButton(app, "frame", "Rectangle", "Fill a rectangle of tiles: drag over it. Right-drag erases.", w,
                            "5", tools, app.tool == Tool::Rectangle)) {
                app.tool = Tool::Rectangle;
            }
            if (smallButton(app, "grid", "Fill", "Bucket fill: replace a tile and the same tiles touching it. "
                                                 "Right-click erases them.",
                            w, "6", tools, app.tool == Tool::Fill)) {
                app.tool = Tool::Fill;
            }
        }
    }
    {
        Group g("Test");
        if (app.playing()) {
            if (bigButton(app, "stop", "Stop", "Stop the game and go back to editing. Changes made while playing are "
                                               "thrown away.",
                          "F5")) {
                app.requestStopPlay();
            }
        } else if (bigButton(app, "play", "Play", "Play the scene as it is now, unsaved changes included", "F5",
                             doc != nullptr)) {
            app.requestStartPlay();
        }
        Column c;
        const float w = columnWidth({"Pause", "Step"}, true);
        const bool paused = app.playing() && app.play()->paused();
        if (smallButton(app, "pause", paused ? "Resume" : "Pause", "Stop the game's clock, to look at it", w, "F6",
                        app.playing(), paused)) {
            app.togglePause();
        }
        if (smallButton(app, "step", "Step", "Move the paused game on by one tick (1/60 s)", w, "F7", app.playing())) {
            app.stepOnce();
        }
    }
    {
        Group g("Project");
        if (bigButton(app, "save", "Save", "Save the scene, the scripts and the project's settings", "Ctrl+S",
                      app.project() != nullptr && !app.playing())) {
            (void)app.saveAll();
        }
        if (bigButton(app, "settings", "Settings", "The project's name, the screen size, the controls and more",
                      {}, app.project() != nullptr)) {
            app.showProjectSettings = true;
        }
        if (bigButton(app, "button", "Touch", "Where the joystick and the buttons go on phones and tablets", {},
                      app.project() != nullptr)) {
            app.showTouchControls = true;
        }
    }
    {
        Group g("Learn");
        if (bigButton(app, "tutorial", "Tutorial", "Make a first level step by step, with a guide beside you")) {
            app.startTutorial();
        }
        if (bigButton(app, "help", "Help", "Show the Help panel: it explains whatever the mouse is over", "F1", true,
                      app.settings().showHelp)) {
            app.settings().showHelp = !app.settings().showHelp;
            app.saveSettings();
        }
    }
}

void Ribbon::drawInsert(StudioApp& app) {
    const bool canEdit = editable(app);
    using P = editor::EntityPreset;
    const auto preset = [&](P p) {
        if (const scene::Entity e = app.createEntity(p); e != scene::kNullEntity) app.select(e);
    };
    {
        Group g("Objects");
        const bool topDown = app.gameType() == project::GameType::TopDown;
        if (bigButton(app, "player", "Player", "A ready-to-play character: arrow keys or WASD move it", {}, canEdit)) {
            const int object = app.libraryPlayerObject();
            if (object >= 0) {
                app.insertLibraryObject(static_cast<std::size_t>(object));
            } else {
                preset(topDown ? P::TopDownPlayer : P::Player);
            }
        }
        if (bigButton(app, "sprite", "Sprite", "A picture. Choose its image in Properties, or drag one from Assets.", {},
                      canEdit)) {
            preset(P::Sprite);
        }
        if (bigButton(app, "tilemap", "Tilemap", "A grid of tiles to paint the level with (Home > Paint)", {},
                      canEdit)) {
            preset(P::Tilemap);
        }
        if (bigButton(app, "block", "Block", "A solid block: things stand on it and bump into it", {}, canEdit)) {
            preset(P::SolidBlock);
        }
        const float w = columnWidth({"Trigger", "Camera", "Text", "Sound", "Empty", "Group"}, true);
        {
            Column c;
            if (smallButton(app, "trigger", "Trigger", "An invisible area that notices what enters it (for scripts)",
                            w, {}, canEdit)) {
                preset(P::Trigger);
            }
            if (smallButton(app, "camera", "Camera", "What the player sees; it follows the player", w, {}, canEdit)) {
                preset(P::Camera);
            }
            if (smallButton(app, "text", "Text", "Words in the world", w, {}, canEdit)) preset(P::Text);
        }
        {
            Column c;
            if (smallButton(app, "sound", "Sound", "Plays a sound, near it or everywhere", w, {}, canEdit)) {
                preset(P::SoundSource);
            }
            if (smallButton(app, "frame", "Empty", "An entity with only a position, to add components to", w, {},
                            canEdit)) {
                preset(P::Empty);
            }
            if (smallButton(app, "explorer", "Group", "A folder for entities: drag others onto it in the Explorer", w,
                            {}, canEdit)) {
                preset(P::Group);
            }
        }
    }
    {
        Group g("Effects");
        const char* target = app.primarySelection() != scene::kNullEntity ? " Adds it to the selected entity." : "";
        if (bigButton(app, "light", "Light", std::format("Light around a point, seen where it is dark.{}", target), {},
                      canEdit)) {
            insertComponent(app, "Light");
        }
        if (bigButton(app, "particles", "Particles", std::format("Sparks, dust, smoke or rain.{}", target), {},
                      canEdit)) {
            insertComponent(app, "ParticleEmitter");
        }
        if (bigButton(app, "physics", "Physics",
                      std::format("Makes it fall, roll, tip over, bounce and get pushed around.{}", target), {},
                      canEdit)) {
            insertComponent(app, "PhysicsBody");
        }
        Column c;
        const float w = columnWidth({"Darkness", "Shadows"}, false);
        if (smallButton(app, nullptr, "Darkness", "Darkens the whole scene, so lights show (one is enough)", w, {},
                        canEdit)) {
            insertComponent(app, "Lighting");
        }
        // docs/lighting.md#shadow-casters
        if (smallButton(app, nullptr, "Shadows",
                        std::format("Stops light: lights behind it cast its shadow (a box, a circle, its picture's "
                                    "outline or a tilemap's solid tiles).{}",
                                    target),
                        w, {}, canEdit)) {
            insertComponent(app, "ShadowCaster");
        }
    }
    {
        Group g("Game UI");
        Column c;
        const float w = columnWidth({"Panel", "Bar", "Button"}, true);
        if (smallButton(app, "panel", "Panel", "A box on the screen, for text and buttons", w, {}, canEdit)) {
            insertComponent(app, "Panel");
        }
        if (smallButton(app, "bar", "Bar", "A health or progress bar on the screen", w, {}, canEdit)) {
            insertComponent(app, "Bar");
        }
        if (smallButton(app, "button", "Button", "A button on the screen that players click or tap", w, {}, canEdit)) {
            insertComponent(app, "Button");
        }
    }
    {
        Group g("Toolbox");
        if (bigButton(app, "toolbox", "Toolbox", "Ready-made things to drag into the scene: heroes, ground, coins, "
                                                 "enemies and more")) {
            app.showToolboxCategory({});
        }
        // (Long names together: the whole tab still fits a small window.)
        constexpr const char* kCategories[4][3] = {{"Characters", "Platforms", "Decoration"},
                                                   {"Enemies", "Hazards", "Physics"},
                                                   {"Ground", "Effects", "Goals"},
                                                   {"Items", "", ""}};
        for (const auto& column : kCategories) {
            Column c;
            const float w = columnWidth({column[0], column[1], column[2]}, false);
            for (const char* category : column) {
                if (*category == '\0') continue;
                if (smallButton(app, nullptr, category, std::format("Show the Toolbox's {}", category), w)) {
                    app.showToolboxCategory(category);
                }
            }
        }
    }
    {
        Group g("Assets");
        if (bigButton(app, "assets", "Import", "Bring pictures, sounds and fonts into the project", {},
                      app.project() != nullptr)) {
            app.dialogs().pickImportFiles(app.window());
        }
    }
}

void Ribbon::drawTest(StudioApp& app) {
    const bool haveDoc = app.document() != nullptr;
    {
        Group g("Play");
        if (app.playing()) {
            if (bigButton(app, "stop", "Stop", "Stop the game and go back to editing", "F5")) app.requestStopPlay();
        } else if (bigButton(app, "play", "Play", "Play the scene as it is now, unsaved changes included", "F5",
                             haveDoc)) {
            app.requestStartPlay();
        }
        const bool paused = app.playing() && app.play()->paused();
        if (bigButton(app, "pause", paused ? "Resume" : "Pause", "Stop the game's clock, to look at it", "F6",
                      app.playing(), paused)) {
            app.togglePause();
        }
        if (bigButton(app, "step", "Step", "Move the paused game on by one tick (1/60 s)", "F7", app.playing())) {
            app.stepOnce();
        }
    }
    {
        Group g("Renderers");
        if (bigButton(app, "screen", "Compare",
                      "Compare Renderers: plays the start of your game with the GPU renderer (computers, newer "
                      "phones) and the classic renderer (browsers, older phones) on a phone's screen and shows "
                      "any pixels that differ. Saves first.",
                      {}, haveDoc && !app.playing() && !app.rendererCompare().running())) {
            app.startRendererComparison("iphone-14-pro");
        }
    }
    {
        Group g("Multiplayer");
        const bool canStart = haveDoc && !app.playing();
        if (bigButton(app, "multiplayer", "2 Players", "Saves, then starts a server and two player windows on this "
                                                       "computer. Each window is one player.",
                      {}, canStart)) {
            app.startMultiplayerTest(2);
        }
        const float w = columnWidth({"1 Player", "3 Players", "4 Players", "Stop Test"}, false);
        {
            Column c;
            for (const int n : {1, 3, 4}) {
                const std::string label = std::format("{} Player{}", n, n == 1 ? "" : "s");
                if (smallButton(app, nullptr, label.c_str(),
                                std::format("A server and {} player window{}", n, n == 1 ? "" : "s"), w, {},
                                canStart)) {
                    app.startMultiplayerTest(n);
                }
            }
        }
        Column c;
        if (smallButton(app, "stop", "Stop Test", "Close the test server and its player windows", w + em(), {},
                        app.multiplayerActive())) {
            app.stopMultiplayerTest();
        }
        if (smallButton(app, nullptr, "Phones Join",
                        "On: phones and computers on this Wi-Fi find the test server in the Pixel Player app (On "
                        "your network) and get the game from it, so you can try it on your phone. Off: only the "
                        "windows on this computer. Takes effect when a test starts.",
                        w + em(), {}, true, app.settings().phonesJoinTests)) {
            app.settings().phonesJoinTests = !app.settings().phonesJoinTests;
        }
        if (smallButton(app, nullptr, "Touch",
                        "On: the player windows show the touch controls of phones and tablets (the joystick and "
                        "buttons), and the mouse acts as a finger: try how the game plays on a phone. Takes effect "
                        "when a test starts.",
                        w + em(), {}, true, app.settings().touchTests)) {
            app.settings().touchTests = !app.settings().touchTests;
        }
    }
    {
        Group g("While playing");
        Column c;
        const float w = columnWidth({"Game Camera", "Clear Output"}, false);
        if (smallButton(app, nullptr, "Game Camera", "On: the Scene view shows what the player sees. Off: a free "
                                                     "camera to look around the running game.",
                        w, {}, true, app.gameCameraInPlay)) {
            app.gameCameraInPlay = !app.gameCameraInPlay;
        }
        if (smallButton(app, nullptr, "Clear Output", "Empty the Output panel each time the game starts", w, {}, true,
                        app.settings().clearConsoleOnPlay)) {
            app.settings().clearConsoleOnPlay = !app.settings().clearConsoleOnPlay;
        }
    }
    {
        Group g("Messages");
        if (bigButton(app, "output", "Output", "What scripts print, and warnings and errors")) {
            app.settings().showOutput = true;
            ImGui::SetWindowFocus(kOutputWindow);
        }
    }
}

void Ribbon::drawView(StudioApp& app) {
    auto& s = app.settings();
    {
        Group g("Panels");
        struct PanelButton {
            const char* icon;
            const char* label;
            bool* shown;
            const char* help;
        };
        const PanelButton panels[] = {
            {"explorer", "Explorer", &s.showExplorer, "Everything in the scene, as a list. Drag to put one under another."},
            {"properties", "Properties", &s.showProperties, "What the selected entity is made of, and its settings"},
            {"toolbox", "Toolbox", &s.showToolbox, "Ready-made things to drag into the scene"},
            {"assets", "Assets", &s.showAssets, "The project's pictures, sounds, scripts and scenes"},
            {"output", "Output", &s.showOutput, "Messages from scripts, warnings and errors"},
        };
        for (const PanelButton& p : panels) {
            if (bigButton(app, p.icon, p.label, std::format("{} Click to show or hide it.", p.help), {}, true,
                          *p.shown)) {
                *p.shown = !*p.shown;
            }
        }
        if (bigButton(app, "help", "Help", "Explains whatever the mouse is over", "F1", true, s.showHelp)) {
            s.showHelp = !s.showHelp;
            app.saveSettings();
        }
    }
    {
        Group g("Scene view");
        if (bigButton(app, "grid", "Grid", "Show the grid in the Scene view", {}, true, s.showGrid)) {
            s.showGrid = !s.showGrid;
        }
        if (bigButton(app, "snap", "Snap", "Snap moved entities to the grid (hold Alt while dragging to move freely)",
                      {}, true, s.snapToGrid)) {
            s.snapToGrid = !s.snapToGrid;
        }
        if (bigButton(app, "colliders", "Colliders", "Show the outlines that things collide with", {}, true,
                      s.showColliders)) {
            s.showColliders = !s.showColliders;
        }
        if (bigButton(app, "light", "Lighting", "Show darkness and lights while editing (games always show them)", {},
                      true, s.showLighting)) {
            s.showLighting = !s.showLighting;
        }
        if (bigButton(app, "layers", "Parallax",
                      "Show each layer moved by its parallax as the view moves, as the "
                      "game does (docs/layers.md)",
                      {}, true, s.showParallax)) {
            s.showParallax = !s.showParallax;
        }
        if (bigButton(app, "effects", "Effects",
                      "Show the screen effects (glow, colours, blur, distortion, old screen) while editing, as the "
                      "game does (docs/screen-effects.md)",
                      {}, true, s.showEffects)) {
            s.showEffects = !s.showEffects;
        }
        if (bigButton(app, "layers", "Layers", "The layers the scene draws on: show, hide, lock and name them", {},
                      true, app.showLayers)) {
            app.showLayers = !app.showLayers;
        }
        if (bigButton(app, "frame", "Frame", "Move the view to show the selected entities", "F",
                      app.document() != nullptr)) {
            app.frameSelection();
        }
    }
    {
        Group g("Layout");
        const float w = columnWidth({"Standard", "Classic", "Reset"}, false);
        {
            Column c;
            if (smallButton(app, nullptr, "Standard", "Explorer and Properties on the right, Toolbox and Assets on "
                                                      "the left, Output below the scene",
                            w, {}, true, s.layout != "classic")) {
                app.chooseLayout("standard");
            }
            if (smallButton(app, nullptr, "Classic", "Explorer on the left, Properties on the right, Assets and Output "
                                                     "below the scene",
                            w, {}, true, s.layout == "classic")) {
                app.chooseLayout("classic");
            }
            if (smallButton(app, nullptr, "Reset", "Put every panel back where the layout has it", w)) {
                app.chooseLayout(s.layout);
            }
        }
        Column c;
        const float w2 = columnWidth({"Explain Properties", "Compact Toolbar"}, false);
        if (smallButton(app, nullptr, "Explain Properties", "Show what each property does under its name in "
                                                            "Properties",
                        w2, {}, true, s.fieldDescriptions)) {
            s.fieldDescriptions = !s.fieldDescriptions;
            app.saveSettings();
        }
        if (smallButton(app, nullptr, "Compact Toolbar", "Show only the tabs of this toolbar", w2, {}, true,
                        s.compactRibbon)) {
            s.compactRibbon = !s.compactRibbon;
            app.saveSettings();
        }
    }
}

void Ribbon::drawPublish(StudioApp& app) {
    const bool haveProject = app.project() != nullptr;
    {
        Group g("Platform");
        if (bigButton(app, "publish", "Publish", "Put this game on a platform, so others can play it. Log in first.",
                      {}, haveProject && !app.playing())) {
            app.openPlatformPanel();
        }
        if (bigButton(app, "login", "Log In", "Log in to a platform, see your games and play others'")) {
            app.openPlatformPanel();
        }
    }
    {
        Group g("Project");
        if (bigButton(app, "settings", "Settings", "The game's name, screen size, controls and more", {},
                      haveProject)) {
            app.showProjectSettings = true;
        }
        if (bigButton(app, "button", "Touch", "Where the joystick and the buttons go on phones and tablets", {},
                      haveProject)) {
            app.showTouchControls = true;
        }
        if (bigButton(app, "folder", "Folder", "Show the project's folder on this computer", {}, haveProject)) {
            app.openPath(app.project()->root());
        }
        if (bigButton(app, "save", "Save", "Save everything", "Ctrl+S", haveProject && !app.playing())) {
            (void)app.saveAll();
        }
    }
    {
        Group g("Learn");
        if (bigButton(app, "learn", "Guide", "How publishing works: the website, players' data and updates")) {
            app.openGuide("platform");
        }
    }
}

// --- Help -----------------------------------------------------------------------------------------------

void drawHelpLine(StudioApp& app) {
    (void)app;
    const float e = em();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoInputs;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {e * 0.6f, e * 0.15f});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::palette().helpLine);
    const bool open = ImGui::BeginViewportSideBar("##HelpLine", ImGui::GetMainViewport(), ImGuiDir_Down,
                                                  ImGui::GetTextLineHeight() + e * 0.3f, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (open) {
        const ui::Explanation& x = ui::hoveredExplanation();
        if (ui::explanationIsFresh() && (!x.title.empty() || !x.text.empty())) {
            if (!x.title.empty()) {
                ImGui::TextColored(ui::kAccentColor, "%s", x.title.c_str());
                ImGui::SameLine();
            }
            if (!x.shortcut.empty()) {
                ImGui::TextColored(ui::kDimColor, "(%s)", x.shortcut.c_str());
                ImGui::SameLine();
            }
            // The first line of the text, shortened to fit.
            const std::string first = x.text.substr(0, x.text.find('\n'));
            ImGui::TextUnformatted(ui::fitText(first, ImGui::GetContentRegionAvail().x).c_str());
        } else {
            ImGui::TextColored(ui::kDimColor, "Hold the mouse over anything to see what it does. F1 shows the Help "
                                              "panel.");
        }
    }
    ImGui::End();
}

void HelpPanel::draw(StudioApp& app) {
    bool& open = app.settings().showHelp;
    if (!open) return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize({em() * 24.0f, em() * 20.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({viewport->WorkPos.x + viewport->WorkSize.x - em(), viewport->WorkPos.y +
                             viewport->WorkSize.y - em()}, ImGuiCond_FirstUseEver, {1.0f, 1.0f});
    if (!ImGui::Begin(kHelpWindow, &open)) {
        ImGui::End();
        return;
    }
    const float e = em();
    const ui::Explanation& x = ui::hoveredExplanation();
    ImGui::PushTextWrapPos(0.0f);
    if (x.title.empty() && x.text.empty()) {
        ImGui::TextColored(ui::kAccentColor, "Help");
        ImGui::TextUnformatted("Hold the mouse over a button, a panel's tab or a property: what it does appears here.");
    } else {
        if (!x.title.empty()) {
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
            ImGui::TextColored(ui::kAccentColor, "%s", x.title.c_str());
            ImGui::PopFont();
        }
        if (!x.shortcut.empty()) ImGui::TextColored(ui::kDimColor, "Shortcut: %s", x.shortcut.c_str());
        ImGui::TextUnformatted(x.text.c_str());
    }
    ImGui::Dummy({0, e * 0.5f});

    // What the selected entity is made of.
    scene::Scene* scene = app.activeScene();
    const scene::Entity entity = app.primarySelection();
    if (scene != nullptr && entity != scene::kNullEntity) {
        ImGui::SeparatorText("The selected entity");
        ImGui::TextUnformatted(scene->get<scene::EntityInfo>(entity).name.c_str());
        for (const scene::ComponentInfo& c : scene::componentTypes()) {
            if (c.name == "Transform" || !c.has(*scene, entity)) continue;
            ImGui::Bullet();
            ImGui::TextColored(ui::kAccentColor, "%s", std::string(c.name).c_str());
            ImGui::SameLine();
            ImGui::TextColored(ui::kDimColor, "%s", std::string(c.description).c_str());
        }
    } else if (scene != nullptr) {
        ImGui::SeparatorText("Getting started");
        ImGui::BulletText("Drag things from the Toolbox into the Scene view.");
        ImGui::BulletText("Click one to select it; Properties shows its settings.");
        ImGui::BulletText("Press F5 (Play) to try the game; F5 again stops it.");
        ImGui::BulletText("Ctrl+S saves. Ctrl+Z undoes.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0, e * 0.5f});
    if (ImGui::SmallButton("Open the Studio guide")) app.openGuide("studio");
    ImGui::SameLine();
    if (ImGui::SmallButton("Component reference")) app.openGuide("components");
    ImGui::End();
}

} // namespace px::studio
