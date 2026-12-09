#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/editor/Library.hpp"
#include "px/editor/Picking.hpp"
#include "px/editor/Prefabs.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>
#include <optional>
#include <unordered_map>

namespace px::studio {

using namespace px::scene;

namespace {

bool containsNoCase(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != haystack.end();
}

bool isGroup(const Scene& scene, Entity e) {
    bool any = false;
    forEachComponent(scene, e, [&](const ComponentInfo&, const void*) { any = true; });
    return !any;
}

constexpr editor::EntityPreset kPresets[] = {
    editor::EntityPreset::Empty,      editor::EntityPreset::Group,   editor::EntityPreset::Sprite,
    editor::EntityPreset::Tilemap,    editor::EntityPreset::SolidBlock, editor::EntityPreset::Trigger,
    editor::EntityPreset::Player,     editor::EntityPreset::Camera,  editor::EntityPreset::Text,
    editor::EntityPreset::SoundSource,
};

void createUnder(StudioApp& app, editor::EntityPreset preset, Entity parent) { app.createEntity(preset, parent); }

// Spaces as wide as an icon and a gap, put in front of names in the tree.
const char* iconSpace() {
    static std::string spaces;
    static float forSize = 0.0f;
    if (forSize != ImGui::GetFontSize()) {
        forSize = ImGui::GetFontSize();
        spaces.clear();
        const float space = std::max(1.0f, ImGui::CalcTextSize(" ").x);
        while (static_cast<float>(spaces.size()) * space < forSize * 1.35f) spaces += ' ';
    }
    return spaces.c_str();
}

} // namespace

void HierarchyPanel::reveal(const Scene& scene, Entity entity) {
    for (Entity p = scene.parent(entity); !p.isNull(); p = scene.parent(p)) m_reveal.insert(scene.get<EntityInfo>(p).id);
    if (!isService(scene, entity) && scene.parent(entity).isNull()) {
        if (const Entity world = findService(scene, ServiceKind::World); !world.isNull()) {
            m_reveal.insert(scene.get<EntityInfo>(world).id);
        }
    }
}

void HierarchyPanel::collapse(const Scene& scene, Entity entity) { m_collapse.insert(scene.get<EntityInfo>(entity).id); }

void HierarchyPanel::askScriptName(Entity parent, bool module, const Scene& scene) {
    m_openNewScript = true;
    m_newScriptModule = module;
    m_newScriptParent = parent.isNull() ? Guid{} : scene.get<EntityInfo>(parent).id;
    const ServiceKind where = parent.isNull() ? ServiceKind::World : serviceOf(scene, parent);
    m_newScriptName = module                                 ? "Utils"
                      : where == ServiceKind::ServerScripts  ? "Game Rules"
                      : where == ServiceKind::PlayerScreen   ? "Screen Script"
                      : where == ServiceKind::LoadsFirst     ? "Loading Script"
                      : where == ServiceKind::PlayerSetup    ? "Player Script"
                                                             : "Script";
}

// The screen effects that can be added (docs/screen-effects.md); each goes last in Screen Effects.
void HierarchyPanel::drawEffectItems(StudioApp& app) {
    struct Item {
        editor::EntityPreset preset;
        const char* tip;
    };
    static constexpr Item kItems[] = {
        {editor::EntityPreset::Glow, "Bright parts shine softly onto what is around them."},
        {editor::EntityPreset::ColorGrade,
         "Changes the colours: brightness, contrast, saturation, hue, warmth, a tint, or a look-up picture."},
        {editor::EntityPreset::Blur, "Makes the picture soft, as if out of focus."},
        {editor::EntityPreset::Distortion, "Bends the picture: waves, ripples, heat shimmer or a lens."},
        {editor::EntityPreset::RetroScreen,
         "An old TV or monitor: scan lines, a curved glass, dark corners, colour fringes, grain, few colours."},
        {editor::EntityPreset::ScreenShader, "Your own effect, written as a shader (docs/shaders.md)."},
    };
    for (const Item& item : kItems) {
        if (ImGui::MenuItem(std::string(editor::presetName(item.preset)).c_str())) {
            createUnder(app, item.preset, kNullEntity);
        }
        ui::tooltip(item.tip);
    }
}

// What can be made inside `parent` (an entity in, or the root of, the service `where`).
void HierarchyPanel::drawCreateItems(StudioApp& app, Entity parent, ServiceKind where) {
    const Scene& scene = *app.activeScene();
    if (where == ServiceKind::Teams) {
        if (ImGui::MenuItem("Team")) createUnder(app, editor::EntityPreset::Team, parent);
        ui::tooltip("A team players can be on. Its name is the team's name; pick its colour in Properties.");
        return;
    }
    if (where == ServiceKind::Layers) {
        if (ImGui::MenuItem("Layer")) createUnder(app, editor::EntityPreset::Layer, parent);
        ui::tooltip("A name and settings for a layer number: parallax, repeating, drifting, hiding, tint, "
                    "sorting by height. Pick its number and settings in Properties.");
        return;
    }
    if (where == ServiceKind::ScreenEffects) {
        drawEffectItems(app);
        return;
    }
    if (where == ServiceKind::ServerScripts) {
        if (ImGui::MenuItem("Script...")) askScriptName(parent, false, scene);
        ui::tooltip("A script that runs on the server when the game starts. Players never get it.");
    }
    const bool client = isClientService(where);
    if (client) {
        if (ImGui::MenuItem("Client Script...")) askScriptName(parent, false, scene);
        ui::tooltip(where == ServiceKind::LoadsFirst
                        ? "A script that runs first on each player's computer, while the game loads."
                        : "A script that runs on each player's computer. It can change only this player's "
                          "screen and setup items.");
    }
    if (where != ServiceKind::World) {
        if (ImGui::MenuItem("Module Script...")) askScriptName(parent, true, scene);
        ui::tooltip("Code that scripts share: they get what it returns with require(\"Name\").");
        if (ImGui::MenuItem("Folder")) createUnder(app, editor::EntityPreset::Group, parent);
        ui::tooltip("A folder to keep things in order.");
    }
    if (where == ServiceKind::ServerScripts || where == ServiceKind::PlayerSetup) return;
    if (where != ServiceKind::World) ImGui::Separator();
    if (where == ServiceKind::PlayerScreen || where == ServiceKind::LoadsFirst) {
        for (const auto preset : {editor::EntityPreset::Text, editor::EntityPreset::Panel, editor::EntityPreset::Bar,
                                  editor::EntityPreset::Button}) {
            if (ImGui::MenuItem(std::string(editor::presetName(preset)).c_str())) createUnder(app, preset, parent);
        }
        return;
    }
    for (const auto preset : kPresets) {
        if (ImGui::MenuItem(std::string(editor::presetName(preset)).c_str())) createUnder(app, preset, parent);
    }
}

void HierarchyPanel::drawServiceMenu(StudioApp& app, Entity service, ServiceKind kind) {
    auto* doc = app.document();
    const bool editable = !app.playing();
    const ServiceInfo& info = serviceInfo(kind);
    ImGui::TextColored(ui::headingColor(), "%.*s", static_cast<int>(info.label.size()), info.label.data());
    ImGui::Separator();
    switch (kind) {
        case ServiceKind::World:
        case ServiceKind::LoadsFirst:
        case ServiceKind::Shared:
        case ServiceKind::ServerScripts:
        case ServiceKind::ServerVault:
        case ServiceKind::PlayerScreen:
        case ServiceKind::PlayerSetup:
        case ServiceKind::Teams:
        case ServiceKind::Layers:
        case ServiceKind::ScreenEffects:
            if (ImGui::BeginMenu("Create", editable)) {
                drawCreateItems(app, kind == ServiceKind::World ? kNullEntity : service, kind);
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Paste", nullptr, false, editable)) {
                if (const char* text = ImGui::GetClipboardText()) {
                    auto pasted = doc->paste(text, &app.project()->assets(), kind == ServiceKind::World ? kNullEntity : service);
                    if (!pasted) app.notify(pasted.error().message, true);
                }
            }
            break;
        case ServiceKind::Atmosphere: {
            const auto* lighting = findComponentType("Lighting");
            const bool dark = app.activeScene()->tryGet<Lighting>(service) != nullptr;
            if (ImGui::MenuItem("Darkness", nullptr, dark, editable && lighting != nullptr)) {
                const auto done = dark ? doc->removeComponent(service, *lighting) : doc->addComponent(service, *lighting);
                if (!done) app.notify(done.error().message, true);
                app.select(service);
            }
            ui::tooltip("Makes the level dark except where Lights shine. Its colour is in Properties.");
            break;
        }
        case ServiceKind::Audio: ImGui::TextDisabled("Choose the music in Properties."); break;
        case ServiceKind::Chat: ImGui::TextDisabled("Its settings are in Properties."); break;
    }
}

void HierarchyPanel::drawOrderMenus(StudioApp& app, Entity entity) {
    auto* doc = app.document();
    const bool editable = !app.playing();
    const Scene& scene = *app.activeScene();
    const auto* button = scene.tryGet<Button>(entity);
    const auto* text = scene.tryGet<Text>(entity);
    const auto* panel = scene.tryGet<Panel>(entity);
    const auto* bar = scene.tryGet<Bar>(entity);
    using Move = editor::SceneDocument::OrderMove;
    if (!scene::effectOf(scene, entity).empty()) {
        // Screen effects run in the Explorer's order (docs/screen-effects.md#several-at-once).
        if (ImGui::BeginMenu("Order", editable)) {
            if (ImGui::MenuItem("Run First", "Ctrl+Shift+[")) doc->moveInDrawOrder(entity, Move::ToBack);
            if (ImGui::MenuItem("Run Earlier", "Ctrl+[")) doc->moveInDrawOrder(entity, Move::Backward);
            if (ImGui::MenuItem("Run Later", "Ctrl+]")) doc->moveInDrawOrder(entity, Move::Forward);
            if (ImGui::MenuItem("Run Last", "Ctrl+Shift+]")) doc->moveInDrawOrder(entity, Move::ToFront);
            ImGui::EndMenu();
        }
        ui::tooltip("Screen effects run top to bottom, each on the picture the one before made "
                    "(docs/screen-effects.md#several-at-once).");
        return;
    }
    std::optional<int> layer = drawLayerOf(scene, entity);
    if (!layer && button != nullptr) layer = button->layer;
    if (!layer && text != nullptr) layer = text->layer;
    if (!layer && panel != nullptr) layer = panel->layer;
    if (!layer && bar != nullptr) layer = bar->layer;
    if (!layer) return; // draws nothing
    if (ImGui::BeginMenu("Order", editable)) {
        if (ImGui::MenuItem("Bring to Front", "Ctrl+Shift+]")) doc->moveInDrawOrder(entity, Move::ToFront);
        if (ImGui::MenuItem("Bring Forward", "Ctrl+]")) doc->moveInDrawOrder(entity, Move::Forward);
        if (ImGui::MenuItem("Send Backward", "Ctrl+[")) doc->moveInDrawOrder(entity, Move::Backward);
        if (ImGui::MenuItem("Send to Back", "Ctrl+Shift+[")) doc->moveInDrawOrder(entity, Move::ToBack);
        ImGui::EndMenu();
    }
    ui::tooltip("On one layer, things are drawn in the Explorer's order: later ones cover earlier ones. This moves "
                "it among the entities next to it (docs/layers.md#draw-order).");
    if (ImGui::BeginMenu("Move to Layer", editable)) {
        const auto looks = layerLooks(scene);
        for (const int number : layersInUse(scene)) {
            const LayerLook* look = findLayer(looks, number);
            const std::string label = look != nullptr
                                          ? std::format("{}  {}", number, scene.get<EntityInfo>(look->entity).name)
                                          : std::format("{}", number);
            if (ImGui::MenuItem(label.c_str(), nullptr, *layer == number)) doc->setSelectionLayer(number);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("One Layer Up")) doc->setSelectionLayer(*layer + 1);
        ui::tooltip(std::format("Layer {}: drawn over layer {}", *layer + 1, *layer));
        if (ImGui::MenuItem("One Layer Down")) doc->setSelectionLayer(*layer - 1);
        ui::tooltip(std::format("Layer {}: drawn under layer {}", *layer - 1, *layer));
        ImGui::EndMenu();
    }
    ui::tooltip("Higher layers are drawn over lower ones. Named layers (View > Layers) can have parallax, drift, "
                "repeat and a tint (docs/layers.md).");
}

void HierarchyPanel::drawEntityMenu(StudioApp& app, Entity entity) {
    auto* doc = app.document();
    const bool editable = !app.playing();
    const Scene& scene = *app.activeScene();
    if (const auto kind = serviceKindOf(scene, entity)) {
        drawServiceMenu(app, entity, *kind);
        return;
    }
    // Scripts and module scripts open in the script editor.
    const auto* module = scene.tryGet<ModuleScript>(entity);
    const auto* scripts = scene.tryGet<Scripts>(entity);
    if (module != nullptr || (scripts != nullptr && !scripts->items.empty())) {
        if (ImGui::MenuItem("Open Script")) app.openScript(module != nullptr ? module->script : scripts->items.front().script);
        ImGui::Separator();
    }
    if (module == nullptr && ImGui::BeginMenu("Create Child", editable)) {
        drawCreateItems(app, entity, serviceOf(scene, entity));
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Rename", "F2", false, editable)) {
        app.settings().showExplorer = true; // the name is typed there
        m_renaming = scene.get<EntityInfo>(entity).id;
        m_renameText = scene.get<EntityInfo>(entity).name;
        m_focusRename = true;
    }
    if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, editable)) doc->duplicateSelection();
    const std::size_t selected = doc->selection().size();
    if (ImGui::MenuItem(selected > 1 ? "Group Selected" : "Group", "Ctrl+G", false, editable)) doc->groupSelection();
    ui::tooltip("Put the selected entities into a new group (a folder in the Explorer); they stay where they are");
    if (isGroup(scene, entity) && !scene.children(entity).empty()) {
        if (ImGui::MenuItem("Ungroup", "Ctrl+Shift+G", false, editable)) {
            if (auto done = doc->ungroup(entity); !done) app.notify(done.error().message, true);
        }
        ui::tooltip("Take the entities out of this group and remove it");
    }
    if (ImGui::MenuItem("Copy", "Ctrl+C", false, editable)) {
        const std::string text = doc->copySelection();
        if (!text.empty()) ImGui::SetClipboardText(text.c_str());
    }
    if (ImGui::MenuItem("Paste As Child", nullptr, false, editable)) {
        if (const char* text = ImGui::GetClipboardText()) {
            auto pasted = doc->paste(text, &app.project()->assets(), entity);
            if (!pasted) app.notify(pasted.error().message, true);
        }
    }
    if (ImGui::MenuItem("Move To World", nullptr, false, editable && !scene.parent(entity).isNull())) {
        if (auto moved = doc->setParent(entity, kNullEntity); !moved) app.notify(moved.error().message, true);
    }
    ui::tooltip("Puts it in the level, at the top (out of its group or service)");
    drawOrderMenus(app, entity);
    ImGui::Separator();
    if (ImGui::MenuItem("Save As Prefab...", nullptr, false, editable)) app.requestSaveAsPrefab(entity);
    ui::tooltip("Saves this entity and its children as a prefab asset: copies can be placed in any scene and "
                "spawned by scripts (World.spawn).");
    const Entity instance = editor::instanceRootOf(scene, entity);
    if (!instance.isNull()) {
        const auto* entry = app.project()->asset(scene.get<PrefabInstance>(instance).prefab);
        const std::string name = entry != nullptr ? entry->name : std::string("prefab");
        if (ImGui::MenuItem(std::format("Apply To Prefab '{}'", name).c_str(), nullptr, false, editable)) {
            app.applyToPrefab(instance);
        }
        ui::tooltip("Saves this copy as the prefab and updates every other copy (in all scenes). Their own "
                    "changes are kept.");
        if (ImGui::MenuItem("Revert To Prefab", nullptr, false, editable)) app.revertToPrefab(instance);
        ui::tooltip("Throws away this copy's changes; only its position and name stay.");
        if (ImGui::MenuItem("Select All Copies", nullptr, false, editable)) {
            app.selectPrefabInstances(scene.get<PrefabInstance>(instance).prefab);
        }
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Frame In Scene View", "F")) app.frameSelection();
    ImGui::Separator();
    if (ImGui::MenuItem("Delete", "Del", false, editable)) doc->deleteSelection();
}

void HierarchyPanel::drawDialogs(StudioApp& app) {
    if (m_openNewScript) {
        ImGui::OpenPopup("New Script##explorer");
        m_openNewScript = false;
    }
    if (!ImGui::BeginPopupModal("New Script##explorer", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const char* what = "A script; in Server Scripts it runs on the server when the game starts.";
    if (m_newScriptModule) {
        what = "A module script: code other scripts get with require(\"Name\").";
    } else if (const Scene* scene = app.activeScene(); scene != nullptr) {
        const Entity parent = scene->findById(m_newScriptParent);
        if (!parent.isNull() && isClientService(serviceOf(*scene, parent))) {
            what = "A client script: it runs on each player's own computer and changes only their screen and setup "
                   "items.";
        }
    }
    ImGui::TextUnformatted(what);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18.0f);
    const bool enter = ImGui::InputText("Name##newscript", &m_newScriptName, ImGuiInputTextFlags_EnterReturnsTrue);
    if (m_newScriptModule) ImGui::TextDisabled("Scripts will write: require(\"%s\")", m_newScriptName.c_str());
    ImGui::BeginDisabled(m_newScriptName.empty());
    if (ImGui::Button("Create") || (enter && !m_newScriptName.empty())) {
        const Scene* scene = app.activeScene();
        const Entity parent = scene != nullptr && !m_newScriptParent.isNil() ? scene->findById(m_newScriptParent) : kNullEntity;
        (void)app.createScriptItem(parent, m_newScriptName, m_newScriptModule);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void HierarchyPanel::draw(StudioApp& app) {
    drawDialogs(app); // also for menus opened from the Scene view
    if (!app.settings().showExplorer) return;
    const bool visible = ImGui::Begin(kExplorerWindow, &app.settings().showExplorer);
    if (!visible) {
        ImGui::End();
        return;
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) app.entityShortcuts = true;
    Scene* scene = app.activeScene();
    auto* doc = app.document();
    if (scene == nullptr || doc == nullptr) {
        ImGui::TextDisabled("No scene is open.");
        ImGui::End();
        return;
    }
    const bool editable = !app.playing();

    // Toolbar: create, search.
    ImGui::BeginDisabled(!editable);
    if (ImGui::Button("+ Create")) ImGui::OpenPopup("CreateEntity");
    ImGui::EndDisabled();
    ui::tooltip("Create an entity in the middle of the Scene view. To create a child, right-click an entity.");
    if (ImGui::BeginPopup("CreateEntity")) {
        for (const auto preset : kPresets) {
            if (ImGui::MenuItem(std::string(editor::presetName(preset)).c_str())) createUnder(app, preset, kNullEntity);
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", "Search", &m_filter);

    const std::vector<Entity> selected = app.selection();
    const auto isSelected = [&](Entity e) { return std::find(selected.begin(), selected.end(), e) != selected.end(); };
    const auto clickSelect = [&](Entity e) {
        const ImGuiIO& io = ImGui::GetIO();
        app.select(e, io.KeyCtrl ? editor::SelectMode::Toggle
                                 : (io.KeyShift ? editor::SelectMode::Add : editor::SelectMode::Replace));
    };
    std::optional<std::pair<Guid, Entity>> dropRequest; // dragged entity id -> new parent
    std::optional<std::pair<assets::AssetId, Guid>> placeUnder; // prefab dropped on an entity
    bool dropBefore = false;

    ImGui::BeginChild("tree", {0, 0}, ImGuiChildFlags_None);
    if (!m_filter.empty()) {
        for (const Entity e : scene->entities()) {
            const auto& info = scene->get<EntityInfo>(e);
            if (!containsNoCase(info.name, m_filter)) continue;
            ImGui::PushID(static_cast<int>(e.index));
            if (ImGui::Selectable((std::string(iconSpace()) + (info.name.empty() ? "(unnamed)" : info.name)).c_str(),
                                  isSelected(e))) {
                clickSelect(e);
            }
            const ImVec2 min = ImGui::GetItemRectMin();
            const float s = ImGui::GetFontSize();
            app.icons().draw(ImGui::GetWindowDrawList(), ui::textureId(app, app.icons().texture()),
                             ui::entityIcon(*scene, e), {min.x, min.y + (ImGui::GetItemRectSize().y - s) * 0.5f},
                             {min.x + s, min.y + (ImGui::GetItemRectSize().y + s) * 0.5f});
            ImGui::PopID();
        }
    } else {
        // The rows of the tree: the World (its entities are the scene's top level),
        // then each other service with what it holds. Depth from the hierarchy.
        std::vector<Entity> entities;
        std::vector<int> depth;
        entities.reserve(scene->entityCount());
        depth.reserve(scene->entityCount());
        std::unordered_map<std::uint32_t, int> depthOf;
        depthOf.reserve(scene->entityCount());
        for (const Entity e : scene->entities()) {
            const Entity p = scene->parent(e);
            depthOf[e.index] = p.isNull() ? 0 : depthOf[p.index] + 1;
        }
        const auto addSubtree = [&](Entity root, int extra) {
            for (const Entity e : scene->subtree(root)) {
                entities.push_back(e);
                depth.push_back(depthOf[e.index] + extra);
            }
        };
        if (const Entity world = findService(*scene, ServiceKind::World); !world.isNull()) {
            entities.push_back(world);
            depth.push_back(0);
            for (const Entity top : scene->children(kNullEntity)) {
                if (!isService(*scene, top)) addSubtree(top, 1);
            }
            for (const ServiceInfo& service : services()) {
                if (service.kind == ServiceKind::World) continue;
                if (const Entity root = findService(*scene, service.kind); !root.isNull()) addSubtree(root, 0);
            }
        } else {
            for (const Entity top : scene->children(kNullEntity)) addSubtree(top, 0);
        }
        int openDepth = -1; // depth of the deepest open tree node
        std::size_t i = 0;
        while (i < entities.size()) {
            const Entity e = entities[i];
            while (openDepth >= depth[i]) {
                ImGui::TreePop();
                --openDepth;
            }
            const auto* info = scene->tryGet<EntityInfo>(e);
            const bool hasChildren = i + 1 < entities.size() && depth[i + 1] > depth[i];
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                                       ImGuiTreeNodeFlags_FramePadding;
            if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
            if (isSelected(e)) flags |= ImGuiTreeNodeFlags_Selected;
            const auto serviceKind = serviceKindOf(*scene, e);
            if (serviceKind == ServiceKind::World) flags |= ImGuiTreeNodeFlags_DefaultOpen;
            ImGui::PushID(static_cast<int>(e.index));
            if (hasChildren && m_reveal.erase(info->id) > 0) ImGui::SetNextItemOpen(true);
            if (hasChildren && m_collapse.erase(info->id) > 0) ImGui::SetNextItemOpen(false);
            if (serviceKind) {
                // A service: its name in the heading colour, its own menu, a target for drops.
                const ServiceInfo& service = serviceInfo(*serviceKind);
                ImGui::PushStyleColor(ImGuiCol_Text, ui::headingColor());
                if (app.boldFont() != nullptr) ImGui::PushFont(app.boldFont(), 0.0f);
                const bool open = ImGui::TreeNodeEx("##service", flags, "%s%.*s", iconSpace(),
                                                    static_cast<int>(service.label.size()), service.label.data());
                if (app.boldFont() != nullptr) ImGui::PopFont();
                ImGui::PopStyleColor();
                const ImVec2 min = ImGui::GetItemRectMin();
                const float s = ImGui::GetFontSize();
                const float x = min.x + ImGui::GetTreeNodeToLabelSpacing();
                const float y = min.y + (ImGui::GetItemRectSize().y - s) * 0.5f;
                app.icons().draw(ImGui::GetWindowDrawList(), ui::textureId(app, app.icons().texture()),
                                 ui::serviceIcon(*serviceKind), {x, y}, {x + s, y + s});
                ui::explain(std::string(service.label), std::string(service.description));
                if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) app.select(e);
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !isSelected(e)) app.select(e);
                if (ImGui::BeginPopupContextItem("context")) {
                    drawServiceMenu(app, e, *serviceKind);
                    ImGui::EndPopup();
                }
                if (editable && ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kEntityPayload)) {
                        Guid dragged;
                        std::memcpy(&dragged, payload->Data, sizeof(Guid));
                        dropRequest = std::make_pair(dragged, e);
                        dropBefore = false;
                    }
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kAssetPayload)) {
                        assets::AssetId asset;
                        std::memcpy(&asset, payload->Data, sizeof(asset));
                        const auto* entry = app.project()->asset(asset);
                        const bool holdsScripts = *serviceKind == ServiceKind::ServerScripts ||
                                                  *serviceKind == ServiceKind::Shared ||
                                                  *serviceKind == ServiceKind::ServerVault;
                        const bool holdsObjects = *serviceKind == ServiceKind::World ||
                                                  *serviceKind == ServiceKind::Shared ||
                                                  *serviceKind == ServiceKind::ServerVault;
                        if (entry != nullptr && entry->type == assets::AssetType::Prefab && holdsObjects) {
                            placeUnder = std::make_pair(asset, *serviceKind == ServiceKind::World ? Guid{} : info->id);
                        } else if (entry != nullptr && entry->type == assets::AssetType::Script && holdsScripts) {
                            // A script dropped here: a script item in Server Scripts, a module script elsewhere.
                            const bool module = *serviceKind != ServiceKind::ServerScripts;
                            if (doc->createScriptItem(asset, entry->name, e, module).isNull()) {
                                app.notify("Scripts cannot go there", true);
                            }
                        } else if (entry != nullptr) {
                            app.notify(std::format("{} cannot hold that", service.label), true);
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::PopID();
                if (hasChildren && open) {
                    openDepth = depth[i];
                    ++i;
                } else {
                    std::size_t j = i + 1;
                    while (j < entities.size() && depth[j] > depth[i]) ++j;
                    i = j;
                }
                continue;
            }
            const bool group = isGroup(*scene, e);
            const auto* instance = scene->tryGet<PrefabInstance>(e);
            // Entities that would stop the scene from saving are shown in red, prefab copies in purple.
            const bool broken = editable && !validateEntity(*scene, e, &app.project()->assets()).empty();
            const bool colored = broken || group || instance != nullptr;
            if (colored) {
                ImGui::PushStyleColor(ImGuiCol_Text, broken     ? ui::kErrorColor
                                                     : instance ? ui::kPrefabColor
                                                                : ui::kDimColor);
            }
            // Room for the icon of what the entity is, in front of its name.
            const bool open = ImGui::TreeNodeEx("##node", flags, "%s%s", iconSpace(),
                                                info->name.empty() ? "(unnamed)" : info->name.c_str());
            if (colored) ImGui::PopStyleColor();
            {
                const ImVec2 min = ImGui::GetItemRectMin();
                const float s = ImGui::GetFontSize();
                const float x = min.x + ImGui::GetTreeNodeToLabelSpacing();
                const float y = min.y + (ImGui::GetItemRectSize().y - s) * 0.5f;
                app.icons().draw(ImGui::GetWindowDrawList(), ui::textureId(app, app.icons().texture()),
                                 ui::entityIcon(*scene, e), {x, y}, {x + s, y + s},
                                 group || instance != nullptr ? IM_COL32(255, 255, 255, 235) : IM_COL32_WHITE);
            }
            if (broken) {
                ui::tooltip("This entity has problems; select it to see them in Properties.");
            } else if (instance != nullptr) {
                const auto* entry = app.project()->asset(instance->prefab);
                ui::tooltip(std::format("A copy of the prefab '{}'", entry != nullptr ? entry->name : "?"));
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) clickSelect(e);
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                // Scripts and module scripts open; things in the world are shown in the Scene view.
                const auto* module = scene->tryGet<ModuleScript>(e);
                const auto* scripts = scene->tryGet<Scripts>(e);
                if (module != nullptr) {
                    app.openScript(module->script);
                } else if (scripts != nullptr && !scripts->items.empty() && scene->tryGet<Transform>(e) == nullptr) {
                    app.openScript(scripts->items.front().script);
                } else {
                    app.frameSelection();
                }
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !isSelected(e)) app.select(e);
            if (ImGui::BeginPopupContextItem("context")) {
                drawEntityMenu(app, e);
                ImGui::EndPopup();
            }
            if (editable && ImGui::BeginDragDropSource()) {
                const Guid id = info->id;
                ImGui::SetDragDropPayload(ui::kEntityPayload, &id, sizeof(Guid));
                ImGui::Text("%s", info->name.c_str());
                ImGui::TextDisabled("Drop on an entity to make it a child; hold Shift to put it before that entity.");
                ImGui::EndDragDropSource();
            }
            if (editable && ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kEntityPayload)) {
                    Guid dragged;
                    std::memcpy(&dragged, payload->Data, sizeof(Guid));
                    dropRequest = std::make_pair(dragged, e);
                    dropBefore = ImGui::GetIO().KeyShift;
                }
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kLibraryPayload)) {
                    ui::LibraryPayload item;
                    std::memcpy(&item, payload->Data, sizeof(item));
                    if (item.kind == ui::LibraryPayload::Kind::Behaviour) {
                        app.attachLibraryScript(item.asset, e);
                    } else if (item.kind == ui::LibraryPayload::Kind::Shader) {
                        app.applyLibraryShader(item.asset, e);
                    } else if (item.kind == ui::LibraryPayload::Kind::Effect) {
                        app.addEffectLook(static_cast<std::size_t>(item.object));
                    } else {
                        app.notify("Drop objects and images into the Scene view; behaviours and shaders go onto "
                                   "entities",
                                   true);
                    }
                }
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kAssetPayload)) {
                    assets::AssetId asset;
                    std::memcpy(&asset, payload->Data, sizeof(asset));
                    const auto* entry = app.project()->asset(asset);
                    if (entry != nullptr && assets::isBehaviour(entry->type)) {
                        if (auto attached = app.document()->attachScript(e, asset); !attached) {
                            app.notify(attached.error().message, true);
                        } else {
                            app.select(e);
                            app.notify(std::format("Attached {} to {}", entry->name, info->name));
                        }
                    } else if (entry != nullptr && entry->type == assets::AssetType::Prefab) {
                        placeUnder = std::make_pair(asset, info->id);
                    } else if (entry != nullptr && entry->type == assets::AssetType::Shader) {
                        if (auto set = editor::setSpriteShader(*app.document(), e, asset); !set) {
                            app.notify(set.error().message, true);
                        } else {
                            app.select(e);
                        }
                    } else if (entry != nullptr) {
                        app.notify("Only scripts and shaders can be dropped onto entities here; drop images into the "
                                   "Scene view",
                                   true);
                    }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::PopID();
            if (hasChildren && open) {
                openDepth = depth[i];
                ++i;
            } else {
                // Skip the descendants of a closed node.
                std::size_t j = i + 1;
                while (j < entities.size() && depth[j] > depth[i]) ++j;
                i = j;
            }
        }
        while (openDepth >= 0) {
            ImGui::TreePop();
            --openDepth;
        }
    }
    // The empty space below the tree: click to deselect, drop to move to the top level.
    const ImVec2 rest = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("##empty", {std::max(rest.x, 1.0f), std::max(rest.y, ImGui::GetFontSize() * 2.0f)});
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) app.select(kNullEntity);
    if (editable && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kEntityPayload)) {
            Guid dragged;
            std::memcpy(&dragged, payload->Data, sizeof(Guid));
            dropRequest = std::make_pair(dragged, kNullEntity);
        }
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kAssetPayload)) {
            assets::AssetId asset;
            std::memcpy(&asset, payload->Data, sizeof(asset));
            const auto* entry = app.project()->asset(asset);
            if (entry != nullptr && entry->type == assets::AssetType::Prefab) placeUnder = std::make_pair(asset, Guid{});
        }
        ImGui::EndDragDropTarget();
    }
    if (editable && ImGui::BeginPopupContextItem("empty-context")) {
        for (const auto preset : kPresets) {
            if (ImGui::MenuItem(std::string(editor::presetName(preset)).c_str())) createUnder(app, preset, kNullEntity);
        }
        if (ImGui::MenuItem("Paste")) {
            if (const char* text = ImGui::GetClipboardText()) {
                auto pasted = doc->paste(text, &app.project()->assets());
                if (!pasted) app.notify(pasted.error().message, true);
            }
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();

    if (dropRequest) {
        const Entity dragged = doc->scene().findById(dropRequest->first);
        const Entity target = dropRequest->second;
        Status moved;
        if (dropBefore && !target.isNull()) {
            moved = doc->setParent(dragged, doc->scene().parent(target), target);
        } else {
            moved = doc->setParent(dragged, target);
        }
        if (!moved) app.notify(moved.error().message, true);
    }
    if (placeUnder) {
        const Entity parent = placeUnder->second.isNil() ? kNullEntity : doc->scene().findById(placeUnder->second);
        app.placePrefab(placeUnder->first, std::nullopt, parent);
    }

    // F2: rename the selected entity.
    if (editable && app.entityShortcuts && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
        const Entity e = doc->primarySelection();
        if (!e.isNull()) {
            m_renaming = doc->scene().get<EntityInfo>(e).id;
            m_renameText = doc->scene().get<EntityInfo>(e).name;
            m_focusRename = true;
        }
    }
    if (!m_renaming.isNil() && !ImGui::IsPopupOpen("Rename Entity")) ImGui::OpenPopup("Rename Entity");
    if (ImGui::BeginPopup("Rename Entity")) {
        if (m_focusRename) {
            ImGui::SetKeyboardFocusHere();
            m_focusRename = false;
        }
        const bool done = ImGui::InputText("##rename", &m_renameText, ImGuiInputTextFlags_EnterReturnsTrue);
        if (done) {
            const Entity e = doc->scene().findById(m_renaming);
            if (!e.isNull() && !m_renameText.empty()) doc->rename(e, m_renameText);
            m_renaming = Guid{};
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_renaming = Guid{};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else if (!m_renaming.isNil() && !m_focusRename) {
        m_renaming = Guid{}; // closed by clicking elsewhere
    }
    ImGui::End();
}

} // namespace px::studio
