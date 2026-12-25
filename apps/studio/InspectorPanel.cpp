#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/core/Utf8.hpp"
#include "px/editor/ColliderFit.hpp"
#include "px/editor/Markdown.hpp"
#include "px/editor/Picking.hpp"
#include "px/editor/Prefabs.hpp"
#include "px/editor/RichTextEditing.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Layers.hpp"
#include "px/text/RichText.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cstring>
#include <format>

// The inspector is generated from the component descriptors
// (px/scene/ComponentInfo.hpp): every field kind has one widget here, so a
// field added to a descriptor appears in Studio without UI code.
namespace px::studio {

using namespace px::scene;

namespace {

// Two-column layout: label (with the descriptor's description as tooltip), widget.
bool beginFields(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.40f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.60f);
    return true;
}

// Settings > "Explain Every Property": each field's description under its name.
bool g_fieldDescriptions = false;

void fieldLabel(const std::string& label, std::string_view description, bool overridden = false) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    if (overridden) {
        ImGui::TextColored(ui::kAccentColor, "%s", label.c_str());
    } else {
        ImGui::TextUnformatted(label.c_str());
    }
    ui::explain(label, description);
    if (g_fieldDescriptions && !description.empty()) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.85f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ui::kDimColor, "%.*s", static_cast<int>(description.size()), description.data());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-FLT_MIN);
}

// Dear ImGui reads "no limits" from 0 and 0. A number with one limit has two here (NumberRange::least and most):
// with a least that is not below the most, it would not keep even the one.
float rangeLow(const NumberRange& r, float step) { return r.bounded() ? r.least(step) : 0.0f; }
float rangeHigh(const NumberRange& r) { return r.bounded() ? r.most() : 0.0f; }

ImGuiSliderFlags clampFlags(const NumberRange& r) {
    return r.bounded() ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
}

const char* valueTypeName(const ScriptValue& v) {
    switch (v.index()) {
        case 0: return "number";
        case 1: return "boolean";
        case 2: return "text";
        case 3: return "vector";
    }
    return "?";
}

// Widget for a script property value; returns true when `value` changed.
bool scriptValueWidget(ScriptValue& value) {
    switch (value.index()) {
        case 0: {
            double v = std::get<double>(value);
            if (ImGui::DragScalar("##v", ImGuiDataType_Double, &v, 0.1f, nullptr, nullptr, "%.4g") &&
                std::isfinite(v)) {
                value = v;
                return true;
            }
            return false;
        }
        case 1: {
            bool v = std::get<bool>(value);
            if (ImGui::Checkbox("##v", &v)) {
                value = v;
                return true;
            }
            return false;
        }
        case 2: {
            std::string v = std::get<std::string>(value);
            if (ImGui::InputText("##v", &v)) {
                value = std::string(utf8::truncate(v, kMaxScriptStringLength));
                return true;
            }
            return false;
        }
        case 3: {
            Vec2 v = std::get<Vec2>(value);
            float xy[2] = {v.x, v.y};
            if (ui::finite(ImGui::DragFloat2("##v", xy, 0.5f), xy)) {
                value = Vec2{xy[0], xy[1]};
                return true;
            }
            return false;
        }
    }
    return false;
}

} // namespace

void InspectorPanel::draw(StudioApp& app) {
    if (!app.settings().showProperties) return;
    if (!ImGui::Begin(kPropertiesWindow, &app.settings().showProperties)) {
        ImGui::End();
        return;
    }
    Scene* scene = app.activeScene();
    m_edit.setDocument(app.playing() ? nullptr : app.document());
    g_fieldDescriptions = app.settings().fieldDescriptions;
    if (scene == nullptr) {
        ImGui::TextDisabled("Nothing to inspect.");
        ImGui::End();
        return;
    }
    const auto selected = app.selection();
    if (selected.empty()) {
        drawSceneSettings(app, *scene);
    } else if (selected.size() > 1) {
        ImGui::Text("%zu entities selected", selected.size());
        ImGui::TextDisabled("Select a single entity to edit its components.");
        ImGui::BeginDisabled(app.playing());
        if (ImGui::Button("Duplicate")) app.document()->duplicateSelection();
        ImGui::SameLine();
        if (ImGui::Button("Delete")) app.document()->deleteSelection();
        ImGui::EndDisabled();
        ImGui::Separator();
        // (read again: the buttons change what is selected, and what was may be gone)
        for (const Entity e : app.selection())
            ImGui::BulletText("%s", scene->get<EntityInfo>(e).name.c_str());
    } else {
        drawEntity(app, *scene, selected.front());
    }
    m_edit.endFrame();
    ImGui::End();
}

void InspectorPanel::drawSceneSettings(StudioApp& app, Scene& scene) {
    auto* project = app.project();
    auto* doc = app.document();
    ImGui::TextColored(ui::kAccentColor, "Scene");
    ImGui::SameLine();
    ImGui::TextDisabled("(nothing selected)");
    if (beginFields("scene")) {
        fieldLabel("Name", "The scene's display name.");
        std::string name = scene.name();
        m_edit.commit(ImGui::InputText("##name", &name), "Rename Scene", [&] { scene.setName(name); });

        ImGui::EndTable();
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("The background and the darkness are in Atmosphere, the kill plane in World and the music in "
                        "Audio: click them in the Explorer.");
    ImGui::PopTextWrapPos();
    if (project != nullptr && doc != nullptr) {
        ImGui::Spacing();
        if (doc->assetId() == project->manifest().startScene) {
            ImGui::TextColored(ui::kDimColor, "This is the start scene: px-player opens it first.");
        } else if (ImGui::Button("Make This The Start Scene")) {
            if (auto ok = project->setStartScene(doc->assetId()); !ok) app.notify(ok.error().message, true);
        }
        ImGui::Text("%zu entities", scene.entityCount());
        if (!app.playing()) {
            const auto problems = doc->problems(&project->assets());
            if (!problems.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(ui::kErrorColor, "%zu problem%s must be fixed before saving:", problems.size(),
                                   problems.size() == 1 ? "" : "s");
                for (const auto& [entity, problem] : problems) {
                    const auto* info = scene.tryGet<EntityInfo>(entity);
                    const std::string text = std::format("{}: {}{}{} {}", info != nullptr ? info->name : "?",
                                                         problem.component, problem.field.empty() ? "" : ".",
                                                         problem.field, problem.message);
                    if (ImGui::Selectable(text.c_str())) app.select(entity);
                }
            }
        }
    }
    if (app.playing()) {
        const auto& session = app.play()->session();
        const auto& state = session.state();
        ImGui::SeparatorText("Running game");
        ImGui::Text("Time %.2f s   tick %llu", session.elapsedSeconds(), static_cast<unsigned long long>(session.tickCount()));
        ImGui::Text("Score %d   respawns %d", state.score, state.respawns);
        ImGui::Text("Objective: %s", state.objective.empty() ? "-" : state.objective.c_str());
        if (state.levelComplete) ImGui::TextColored(ui::kAccentColor, "Level complete: %s", state.completionMessage.c_str());
        const auto stats = app.play()->session().scripts().stats();
        ImGui::Text("Scripts: %zu instances, %zu with Tick, %zu disabled", stats.instances, stats.tickHandlers,
                    stats.disabledInstances);
        ImGui::Text("Luau memory: %zu KiB", stats.memoryBytes / 1024);
        if (state.scriptErrors > 0) {
            ImGui::TextColored(ui::kErrorColor, "%d script error%s (see Output)", state.scriptErrors,
                               state.scriptErrors == 1 ? "" : "s");
        }
    }
}

void InspectorPanel::drawService(StudioApp& app, Scene& scene, Entity entity, ServiceKind kind) {
    const ServiceInfo& info = serviceInfo(kind);
    if (app.boldFont() != nullptr) ImGui::PushFont(app.boldFont(), 0.0f);
    ImGui::TextColored(ui::headingColor(), "%.*s", static_cast<int>(info.label.size()), info.label.data());
    if (app.boldFont() != nullptr) ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%.*s", static_cast<int>(info.description.size()), info.description.data());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const auto note = [](const char* text) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
    };
    std::size_t held = 0;
    for (const Entity child : scene.children(entity)) held += scene.subtree(child).size();
    const auto count = [](std::size_t n) { ImGui::TextDisabled("%zu %s", n, n == 1 ? "entity" : "entities"); };
    const auto newButtons = [&](bool scripts) {
        ImGui::BeginDisabled(app.playing());
        if (scripts) {
            const bool client = isClientService(kind);
            if (ImGui::Button(client ? "New Client Script..." : "New Script...")) app.askNewScript(entity, false);
            ui::tooltip(client ? "A script here runs on each player's own computer"
                               : "A script here runs on the server when the game starts");
            ImGui::SameLine();
        }
        if (ImGui::Button("New Module Script...")) app.askNewScript(entity, true);
        ui::tooltip("Code scripts share: they get what it returns with require(\"Name\")");
        ImGui::EndDisabled();
    };
    switch (kind) {
        case ServiceKind::World: {
            std::size_t inWorld = 0;
            for (const Entity top : scene.children(kNullEntity)) {
                if (!isService(scene, top)) inWorld += scene.subtree(top).size();
            }
            if (beginFields("world")) {
                fieldLabel("Kill Plane", "Players falling below this height (Y, pointing down) respawn at their start.");
                bool enabled = scene.settings().killPlaneY.has_value();
                m_edit.commit(ImGui::Checkbox("##killOn", &enabled), "Kill Plane", [&] {
                    scene.settings().killPlaneY = enabled ? std::optional<float>(400.0f) : std::nullopt;
                });
                if (scene.settings().killPlaneY) {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    float y = *scene.settings().killPlaneY;
                    m_edit.commit(ui::finite(ImGui::DragFloat("##killY", &y, 1.0f), {&y, 1}), "Kill Plane",
                                  [&] { scene.settings().killPlaneY = y; });
                }
                ImGui::EndTable();
            }
            ImGui::TextDisabled("%zu %s in the level", inWorld, inWorld == 1 ? "entity" : "entities");
            break;
        }
        case ServiceKind::Atmosphere: {
            if (beginFields("atmosphere")) {
                fieldLabel("Background", "Colour behind everything.");
                ImVec4 color = ui::toImVec4(scene.settings().backgroundColor);
                m_edit.commit(ImGui::ColorEdit4("##bg", &color.x,
                                                ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_NoInputs),
                              "Background Colour", [&] { scene.settings().backgroundColor = ui::fromImVec4(color); });
                fieldLabel("Darkness", "Makes the level dark except where Lights shine (the screen stays lit).");
                bool dark = scene.tryGet<Lighting>(entity) != nullptr;
                if (ImGui::Checkbox("##dark", &dark) && !app.playing()) {
                    const auto* lighting = findComponentType("Lighting");
                    const auto done = dark ? app.document()->addComponent(entity, *lighting)
                                           : app.document()->removeComponent(entity, *lighting);
                    if (!done) app.notify(done.error().message, true);
                }
                ImGui::EndTable();
            }
            if (const auto* lighting = findComponentType("Lighting"); lighting != nullptr && lighting->has(scene, entity)) {
                drawComponent(app, scene, entity, *lighting);
            }
            break;
        }
        case ServiceKind::Audio: {
            if (beginFields("audio")) {
                fieldLabel("Music", "Plays from the start, for everyone, looping. Scripts can change it with "
                                    "Sound.playMusic.");
                const auto* current = app.project() != nullptr ? app.project()->asset(scene.settings().music) : nullptr;
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##music", current != nullptr ? current->name.c_str() : "None")) {
                    if (ImGui::Selectable("None", current == nullptr)) {
                        m_edit.commit(true, "Music", [&] { scene.settings().music = {}; });
                    }
                    if (app.project() != nullptr) {
                        for (const auto& entry : app.project()->assets().entries()) {
                            if (entry.type != assets::AssetType::Sound) continue;
                            if (ImGui::Selectable(entry.name.c_str(), current == &entry)) {
                                const assets::AssetId id = entry.id;
                                m_edit.commit(true, "Music", [&scene, id] { scene.settings().music = id; });
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
                if (!scene.settings().music.isNil()) {
                    fieldLabel("Volume", "How loud the music is, from 0 to 1.");
                    float volume = scene.settings().musicVolume;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    m_edit.commit(
                        ImGui::SliderFloat("##musicVolume", &volume, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp),
                        "Music Volume", [&] { scene.settings().musicVolume = volume; });
                }
                ImGui::EndTable();
            }
            break;
        }
        case ServiceKind::Shared:
            note("Objects here are not in the level while the game runs: a script puts a copy in with "
                 "World.spawn(\"Name\", position). Module scripts here can be required by every script.");
            count(held);
            newButtons(false);
            break;
        case ServiceKind::ServerScripts:
            note("Scripts here run on the server when the game starts (playing alone, on this computer). They are "
                 "never sent to players while they play. Module scripts here are for the server's scripts.");
            count(held);
            newButtons(true);
            break;
        case ServiceKind::ServerVault:
            note("Objects and module scripts only the server has: not in the level, never sent to players while they "
                 "play. Server scripts put copies in the level with World.spawn(\"Name\", position).");
            count(held);
            newButtons(false);
            break;
        case ServiceKind::LoadsFirst:
            note("The loading screen: texts, panels and bars here are shown while the game loads on a player's "
                 "computer, and hidden once it has. Client scripts here run first, before any other client script.");
            count(held);
            newButtons(true);
            break;
        case ServiceKind::PlayerScreen:
            note("Each player's own screen: every player gets a copy of the texts, panels, bars and buttons here. "
                 "Client scripts here run on that player's computer and can change only these items and Player "
                 "Setup's. Server scripts cannot see them: send them a message with Events.toPlayer.");
            count(held);
            newButtons(true);
            break;
        case ServiceKind::PlayerSetup:
            note("Client scripts here run on each player's computer when they join: Players.localPlayer() is their "
                 "character. They see the world but cannot change it; they talk to the server with "
                 "Events.toServer.");
            count(held);
            newButtons(true);
            break;
        case ServiceKind::Layers: {
            const auto looks = scene::layerLooks(scene);
            if (looks.empty()) {
                note("No named layers: everything is drawn by its layer number, lowest first. Add a layer to "
                     "give a number a name and settings: parallax for backgrounds, repeating and drifting, "
                     "hiding, a tint, sorting by height. View > Layers shows every layer.");
            } else {
                note("Each layer gives a layer number a name and settings; the sprites, tilemaps and texts with "
                     "that number are on it. View > Layers shows them all, and hides or locks them while you edit.");
                for (const auto& l : looks) {
                    const auto& named = scene.get<scene::EntityInfo>(l.entity);
                    ImGui::BulletText("%d  %s%s", l.layer.number, named.name.c_str(),
                                      l.layer.parallax != Vec2{1.0f, 1.0f} ? "  (parallax)" : "");
                }
            }
            ImGui::BeginDisabled(app.playing());
            if (ImGui::Button("New Layer") && app.document() != nullptr) {
                (void)app.document()->createEntity(editor::EntityPreset::Layer);
            }
            ImGui::EndDisabled();
            break;
        }
        case ServiceKind::ScreenEffects: {
            const auto children = scene.children(entity);
            std::size_t effects = 0;
            for (const Entity child : children)
                effects += scene::effectOf(scene, child).empty() ? 0 : 1;
            if (effects == 0) {
                note("No effects: the game is drawn as it is. Add one to make bright things glow, change the "
                     "colours, blur, bend the picture, or look like an old TV. Several are worked out in order, "
                     "top first.");
            } else {
                note("Worked out on the whole picture in this order, top first (drag them to change it). Each "
                     "one's settings are in its Properties; Cover Screen puts the player's screen items under it "
                     "too. The Scene view shows them with View > Effects.");
                int n = 0;
                for (const Entity child : children) {
                    const std::string_view effect = scene::effectOf(scene, child);
                    if (effect.empty()) continue;
                    const auto& named = scene.get<EntityInfo>(child);
                    const bool on = scene::effectEnabled(scene, child);
                    ImGui::BulletText("%d  %s (%.*s)%s", ++n, named.name.c_str(), static_cast<int>(effect.size()),
                                      effect.data(), on ? "" : "  - off");
                }
            }
            ImGui::BeginDisabled(app.playing());
            if (ImGui::Button("Add Effect")) ImGui::OpenPopup("addEffect");
            if (ImGui::BeginPopup("addEffect")) {
                HierarchyPanel::drawEffectItems(app);
                ImGui::EndPopup();
            }
            ImGui::EndDisabled();
            break;
        }
        case ServiceKind::Teams: {
            const auto list = scene::teams(scene);
            if (list.empty()) {
                note("No teams: everyone plays on their own. Add a team and players who join are put on the "
                     "auto-assign team with the fewest players.");
            } else {
                note("Players who join go to the auto-assign team with the fewest players. A Player entity whose "
                     "team is set is where that team's players spawn.");
                for (const auto& t : list) {
                    ImGui::ColorButton(("##team" + t.name).c_str(), ui::toImVec4(t.color),
                                       ImGuiColorEditFlags_NoTooltip, ImVec2(12, 12));
                    ImGui::SameLine();
                    ImGui::Text("%s%s", t.name.c_str(), t.autoAssign ? "" : "  (not auto-assign)");
                }
            }
            ImGui::BeginDisabled(app.playing());
            if (ImGui::Button("New Team") && app.document() != nullptr) {
                (void)app.document()->createEntity(editor::EntityPreset::Team);
            }
            ImGui::EndDisabled();
            break;
        }
        case ServiceKind::Chat: drawChatSettings(app); break;
    }
    ImGui::Spacing();
    const bool clientGuide = isClientService(kind) || kind == ServiceKind::Teams;
    const char* guide = kind == ServiceKind::Chat            ? "chat"
                        : kind == ServiceKind::Layers        ? "layers"
                        : kind == ServiceKind::ScreenEffects ? "screen-effects"
                        : clientGuide                        ? "client-scripts"
                                                             : "game-structure";
    if (ImGui::SmallButton("Open the guide")) app.openGuide(guide);
    ui::tooltip(kind == ServiceKind::Chat ? "Chat in games, its settings and safety, explained (docs/chat.md)"
                : kind == ServiceKind::Layers
                    ? "Layers, parallax and what is drawn in front, explained (docs/layers.md)"
                : kind == ServiceKind::ScreenEffects
                    ? "Glow, colour grading, blur, distortion and old screens, explained (docs/screen-effects.md)"
                : clientGuide ? "Client scripts, the player's screen and teams, explained (docs/client-scripts.md)"
                              : "The services, module scripts and require, explained (docs/game-structure.md)");
}

void InspectorPanel::drawEntity(StudioApp& app, Scene& scene, Entity entity) {
    auto* info = scene.tryGet<EntityInfo>(entity);
    if (info == nullptr) return;
    if (const auto kind = serviceKindOf(scene, entity)) {
        drawService(app, scene, entity, *kind);
        return;
    }
    const bool playing = app.playing();
    if (playing) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ui::kPlayColor, "Playing: changes here are discarded when you stop.");
        ImGui::PopTextWrapPos();
    }

    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string name = info->name;
    m_edit.commit(ImGui::InputText("##entityName", &name), "Rename", [&] { info->name = name; });
    const Entity parent = scene.parent(entity);
    if (!parent.isNull()) {
        ImGui::TextDisabled("Child of");
        ImGui::SameLine();
        if (ImGui::SmallButton(scene.get<EntityInfo>(parent).name.c_str())) app.select(parent);
    }
    ImGui::TextDisabled("id %s", info->id.toString().c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(info->id.toString().c_str());
    ui::tooltip("Copy the entity id (scripts can find it with World.findById)");
    // Where it is in the game tree, when not in the level.
    if (const ServiceKind where = serviceOf(scene, entity); where != ServiceKind::World) {
        const ServiceInfo& service = serviceInfo(where);
        ImGui::TextColored(ui::headingColor(), "In %.*s", static_cast<int>(service.label.size()), service.label.data());
        ui::tooltip(std::string(service.description));
    }
    if (const auto* module = scene.tryGet<ModuleScript>(entity)) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ui::codeColor(), "local %s = require(\"%s\")", info->name.c_str(), info->name.c_str());
        ImGui::PopTextWrapPos();
        ui::tooltip("How scripts get what this module script returns (renaming it changes the name they use)");
        if (ImGui::SmallButton("Open Script")) app.openScript(module->script);
    }

    // Prefab copies: which prefab, and applying or throwing away this copy's changes.
    if (!playing && app.project() != nullptr) {
        const Entity instance = editor::instanceRootOf(scene, entity);
        if (!instance.isNull()) {
            const auto* entry = app.project()->asset(scene.get<PrefabInstance>(instance).prefab);
            const char* prefabName = entry != nullptr ? entry->name.c_str() : "?";
            ImGui::PushTextWrapPos(0.0f);
            if (instance == entity) {
                ImGui::TextColored(ui::kPrefabColor, "Copy of the prefab '%s'", prefabName);
            } else {
                ImGui::TextColored(ui::kPrefabColor, "Part of '%s', a copy of the prefab '%s'",
                                   scene.get<EntityInfo>(instance).name.c_str(), prefabName);
            }
            ImGui::PopTextWrapPos();
            if (ImGui::SmallButton("Apply To Prefab")) app.applyToPrefab(instance);
            ui::tooltip("Saves this copy as the prefab and updates every other copy, in all scenes. Their own "
                        "changes are kept.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Revert")) app.revertToPrefab(instance);
            ui::tooltip("Throws away this copy's changes; only its position and name stay.");
            if (instance != entity) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Select Copy")) app.select(instance);
            }
        }
    }

    if (!playing && app.project() != nullptr) {
        for (const auto& problem : validateEntity(scene, entity, &app.project()->assets())) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ui::kErrorColor, "%s%s%s: %s", problem.component.c_str(), problem.field.empty() ? "" : ".",
                               problem.field.c_str(), problem.message.c_str());
            ImGui::PopTextWrapPos();
        }
    }

    const ComponentInfo* toRemove = nullptr;
    for (const ComponentInfo& c : componentTypes()) {
        if (!c.has(scene, entity)) continue;
        ImGui::PushID(c.name.data());
        bool keep = true;
        const ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap;
        const bool open = ui::coloredHeader(std::string(c.name).c_str(), c.category, playing ? nullptr : &keep, flags);
        ui::explain(c.name, c.description);
        {
            // A "?" before the header's close button: what the component does.
            const ImVec2 headerMin = ImGui::GetItemRectMin();
            const ImVec2 headerMax = ImGui::GetItemRectMax();
            const float d = ImGui::GetFrameHeight() * 0.8f;
            const ImVec2 back = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({headerMax.x - (playing ? 0.2f : 1.25f) * ImGui::GetFrameHeight() - d,
                                       headerMin.y + (headerMax.y - headerMin.y - d) * 0.5f});
            if (ui::helpButton("##what", d)) ImGui::OpenPopup("what");
            ImGui::SetCursorScreenPos(back);
            if (ui::helpCard("what", c.name, c.description, "More in the component reference")) {
                app.openGuide("components#" + editor::markdown::slug(c.name));
            }
        }
        if (!keep) toRemove = &c;
        if (open && g_fieldDescriptions && !c.description.empty()) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ui::kDimColor, "%.*s", static_cast<int>(c.description.size()), c.description.data());
            ImGui::PopTextWrapPos();
        }
        if (open) drawComponent(app, scene, entity, c);
        ImGui::PopID();
    }
    if (toRemove != nullptr) {
        if (auto removed = app.document()->removeComponent(entity, *toRemove); !removed) {
            app.notify(removed.error().message, true);
        }
    }
    ImGui::Spacing();
    if (!playing && scene.tryGet<ModuleScript>(entity) == nullptr) drawAddComponent(app, entity);
}

void InspectorPanel::drawAddComponent(StudioApp& app, Entity entity) {
    const float width = ImGui::GetContentRegionAvail().x;
    if (ImGui::Button("Add Component", {width * 0.5f - 4.0f, 0})) ImGui::OpenPopup("AddComponent");
    ImGui::SameLine();
    if (ImGui::Button("Add Script", {-FLT_MIN, 0})) ImGui::OpenPopup("AddScript");
    ui::tooltip("Attach a behaviour. You can also drop a script from Assets here or onto the entity.");
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kLibraryPayload)) {
            ui::LibraryPayload item;
            std::memcpy(&item, payload->Data, sizeof(item));
            if (item.kind == ui::LibraryPayload::Kind::Behaviour) app.attachLibraryScript(item.asset, entity);
            if (item.kind == ui::LibraryPayload::Kind::Shader) app.applyLibraryShader(item.asset, entity);
        }
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kAssetPayload)) {
            assets::AssetId asset;
            std::memcpy(&asset, payload->Data, sizeof(asset));
            const auto* entry = app.project()->asset(asset);
            if (entry != nullptr && assets::isBehaviour(entry->type)) {
                if (auto added = app.document()->attachScript(entity, asset); !added) {
                    app.notify(added.error().message, true);
                }
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::BeginPopup("AddComponent")) {
        const Scene& scene = app.document()->scene();
        std::vector<std::string_view> categories;
        for (const ComponentInfo& c : componentTypes()) {
            if (std::find(categories.begin(), categories.end(), c.category) == categories.end()) {
                categories.push_back(c.category);
            }
        }
        for (const std::string_view category : categories) {
            bool header = false;
            for (const ComponentInfo& c : componentTypes()) {
                if (c.category != category || c.name == "Scripts" || c.has(scene, entity)) continue;
                if (!app.document()->canAddComponent(entity, c)) continue; // services, module scripts, Server Scripts
                if (!header) {
                    ImGui::SeparatorText(std::string(category).c_str());
                    header = true;
                }
                if (ImGui::MenuItem(std::string(c.name).c_str())) app.addComponent(entity, c);
                ui::tooltip(c.description);
            }
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("AddScript")) {
        bool any = false;
        for (const auto& entry : app.project()->assets().entries()) {
            if (!assets::isBehaviour(entry.type)) continue;
            any = true;
            const std::string label = entry.type == assets::AssetType::Graph ? entry.name + " (nodes)" : entry.name;
            if (ImGui::MenuItem(label.c_str())) {
                if (auto added = app.document()->attachScript(entity, entry.id); !added) {
                    app.notify(added.error().message, true);
                }
            }
            ui::tooltip(entry.path);
        }
        if (!any) ImGui::TextDisabled("The project has no scripts yet.");
        if (const editor::Library* library = app.library()) {
            ImGui::SeparatorText("From the Toolbox");
            for (const auto& asset : library->manifest().assets) {
                if (asset.entry.type != assets::AssetType::Script) continue;
                if (app.project()->asset(asset.entry.id) != nullptr) continue; // already listed above
                if (ImGui::MenuItem(asset.entry.name.c_str())) app.attachLibraryScript(asset.entry.id, entity);
                ui::tooltip(asset.description);
            }
        }
        ImGui::Separator();
        ImGui::TextUnformatted("New script:");
        static std::string newName = "New Behaviour";
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        ImGui::InputText("##newScript", &newName);
        ImGui::SameLine();
        if (ImGui::Button("Create")) {
            auto created = app.project()->createScript(newName);
            if (!created) {
                app.notify(created.error().message, true);
            } else {
                app.assetsChanged();
                (void)app.document()->attachScript(entity, created.value());
                app.openScript(created.value());
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
}

// Shows the Animator's clip in the Scene view: the Sprite takes the first
// frame of the clip it would start with.
void InspectorPanel::previewAnimator(StudioApp& app, Scene& scene, Entity entity) {
    auto* animator = scene.tryGet<Animator>(entity);
    auto* sprite = scene.tryGet<Sprite>(entity);
    if (animator == nullptr || sprite == nullptr || app.project() == nullptr || app.playing()) return;
    for (const assets::AssetId& id : {animator->clip, animator->idle, animator->run}) {
        if (id.isNil()) continue;
        auto clip = app.project()->loadAnimation(id);
        if (!clip || clip.value().frames.empty()) return;
        sprite->texture = clip.value().texture;
        sprite->source = clip.value().frames.front();
        return;
    }
}

void InspectorPanel::drawComponent(StudioApp& app, Scene& scene, Entity entity, const ComponentInfo& info) {
    void* data = info.get(scene, entity);
    if (data == nullptr) return;
    m_entity = entity;
    const bool playing = app.playing();
    if (info.name == "Scripts") {
        drawScripts(app, scene, entity);
        return;
    }
    if (info.name == "PrefabInstance") {
        const auto* entry = app.project() != nullptr ? app.project()->asset(static_cast<PrefabInstance*>(data)->prefab)
                                                     : nullptr;
        ImGui::Text("Prefab: %s", entry != nullptr ? entry->name.c_str() : "(missing)");
        ImGui::TextDisabled("Remove this component to unlink the copy from its prefab.");
        return;
    }
    if (beginFields("fields")) {
        for (const FieldInfo& f : info.fields) {
            if (f.kind == FieldKind::TileGrid || f.kind == FieldKind::ScriptList) continue;
            if (f.isRuntime() && !playing) continue;
            ImGui::PushID(f.name.data());
            if (info.name == "Sprite" && f.name == "shaderParams") {
                auto& sprite = *static_cast<Sprite*>(data);
                drawShaderParams(app, f, sprite.shader, sprite.shaderParams, "Sprite");
            } else if (info.name == "ScreenShader" && f.name == "shaderParams") {
                auto& effect = *static_cast<ScreenShader*>(data);
                drawShaderParams(app, f, effect.shader, effect.shaderParams, "Effect");
            } else {
                drawField(app, scene, info, f, data, f.isRuntime());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    // Normal maps (docs/lighting.md#normal-maps): guessed from the picture.
    if ((info.name == "Sprite" || info.name == "Tilemap") && !playing) {
        const assets::AssetId picture =
            info.name == "Sprite" ? static_cast<Sprite*>(data)->texture : static_cast<Tilemap*>(data)->tileset;
        const assets::AssetId normals =
            info.name == "Sprite" ? static_cast<Sprite*>(data)->normalMap : static_cast<Tilemap*>(data)->normalMap;
        if (!picture.isNil()) {
            if (ImGui::SmallButton(normals.isNil() ? "Make Normal Map..." : "Make Normal Map Again...")) {
                app.openNormalMap(picture, entity);
            }
            ui::tooltip("Guesses which way each pixel of the picture faces, so lights in dark scenes light its near "
                        "side (the Normal Map window).");
        }
    }
    if (editor::canFitCollider(info.name) && !playing) {
        // docs/physics.md#fitting-a-shape-to-its-picture
        const auto* sprite = scene.tryGet<Sprite>(entity);
        ImGui::BeginDisabled(sprite == nullptr);
        if (ImGui::SmallButton("Fit to Picture")) app.fitCollider(entity, info.name);
        ImGui::EndDisabled();
        ui::tooltip(info.name == "PolygonCollider"
                        ? "Gives it the outline of the sprite's picture"
                        : "Gives it the size and place of what is drawn in the sprite's picture");
    }
    if (info.name == "Tilemap") drawTilemapTools(app, scene, entity);
    if (info.name == "Text") drawRichTextTools(app, scene, entity, *static_cast<Text*>(data));
    if (info.name == "Animator" && !playing) {
        // A button per clip, flowing onto the next line when the panel is narrow.
        const auto* a = static_cast<const Animator*>(data);
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        bool first = true;
        for (const assets::AssetId& id : {a->clip, a->idle, a->run, a->jump, a->fall}) {
            const auto* entry = id.isNil() || app.project() == nullptr ? nullptr : app.project()->asset(id);
            if (entry == nullptr) continue;
            const std::string label = std::format("Edit {}", entry->name);
            const float width = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
            if (!first && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
            first = false;
            ImGui::PushID(entry->id.toString().c_str());
            if (ImGui::SmallButton(label.c_str())) app.openAnimation(entry->id);
            ui::tooltip("Open the clip in the animation editor");
            ImGui::PopID();
        }
    }
}

bool InspectorPanel::drawField(StudioApp& app, Scene& scene, const ComponentInfo& info, const FieldInfo& f,
                               void* data, bool readOnly) {
    const std::string label = f.displayLabel();
    fieldLabel(label, f.description);
    const std::string undoLabel = std::format("Edit {} {}", info.name, label);
    ImGui::BeginDisabled(readOnly);
    bool changed = false;
    switch (f.kind) {
        case FieldKind::Float: {
            float v = f.ref<float>(data);
            const bool edited = ImGui::DragFloat("##v", &v, f.step, rangeLow(f.range, f.step), rangeHigh(f.range),
                                                 "%.4g", clampFlags(f.range));
            changed = m_edit.commit(ui::finite(edited, {&v, 1}), undoLabel, [&] { f.ref<float>(data) = v; });
            break;
        }
        case FieldKind::Int: {
            int v = f.ref<int>(data);
            const int lo = f.range.bounded() ? f.range.leastInt() : 0;
            const int hi = f.range.bounded() ? f.range.mostInt() : 0;
            if (f.name == "layer" && info.name != "Button") {
                // A drawing layer: its number with its name, and the named layers to pick from (docs/layers.md).
                const auto looks = scene::layerLooks(scene);
                const scene::LayerLook* named = scene::findLayer(looks, v);
                std::string format = "%d";
                if (named != nullptr) {
                    std::string name = scene.get<EntityInfo>(named->entity).name;
                    std::string escaped;
                    for (const char c : name)
                        escaped += c == '%' ? std::string("%%") : std::string(1, c);
                    format += "  " + escaped;
                }
                const float button = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
                ImGui::SetNextItemWidth(std::max(40.0f, ImGui::CalcItemWidth() - button));
                bool edited = ImGui::DragInt("##v", &v, 0.2f, lo, hi, format.c_str(), clampFlags(f.range));
                ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
                if (ImGui::BeginCombo("##layers", nullptr,
                                      ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft)) {
                    for (const scene::LayerLook& look : looks) {
                        const std::string choice =
                            std::format("{}  {}", look.layer.number, scene.get<EntityInfo>(look.entity).name);
                        if (ImGui::Selectable(choice.c_str(), look.layer.number == v) && look.layer.number != v) {
                            v = look.layer.number;
                            edited = true;
                        }
                    }
                    if (looks.empty()) ImGui::TextDisabled("No named layers yet (View > Layers)");
                    ImGui::EndCombo();
                }
                ui::tooltip("The named layers (View > Layers): higher numbers are drawn over lower ones");
                changed = m_edit.commit(edited, undoLabel, [&] { f.ref<int>(data) = v; });
                break;
            }
            changed = m_edit.commit(ImGui::DragInt("##v", &v, 0.2f, lo, hi, "%d", clampFlags(f.range)), undoLabel,
                                    [&] { f.ref<int>(data) = v; });
            break;
        }
        case FieldKind::Bool: {
            bool v = f.ref<bool>(data);
            changed = m_edit.commit(ImGui::Checkbox("##v", &v), undoLabel, [&] { f.ref<bool>(data) = v; });
            break;
        }
        case FieldKind::String: {
            std::string v = f.ref<std::string>(data);
            if (info.name == "Player" && f.name == "team") {
                // One of the teams in Teams (docs/teams.md).
                bool picked = false;
                if (ImGui::BeginCombo("##v", v.empty() ? "None" : v.c_str())) {
                    if (ImGui::Selectable("None", v.empty()) && !v.empty()) {
                        v.clear();
                        picked = true;
                    }
                    for (const auto& team : scene::teams(scene)) {
                        const bool selected = team.name == v;
                        ImGui::PushStyleColor(ImGuiCol_Text, ui::toImVec4(team.color));
                        ImGui::Bullet();
                        ImGui::PopStyleColor();
                        ImGui::SameLine();
                        if (ImGui::Selectable(team.name.c_str(), selected) && !selected) {
                            v = team.name;
                            picked = true;
                        }
                    }
                    ImGui::EndCombo();
                }
                changed = m_edit.commit(picked, undoLabel, [&] { f.ref<std::string>(data) = v; });
            } else if (!f.choices.empty()) {
                // One of a few words (an anchor, an alignment): a list to pick from.
                bool picked = false;
                if (ImGui::BeginCombo("##v", v.c_str())) {
                    for (const std::string_view choice : f.choices) {
                        const bool selected = choice == v;
                        if (ImGui::Selectable(std::string(choice).c_str(), selected) && !selected) {
                            v = std::string(choice);
                            picked = true;
                        }
                        if (selected) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
                changed = m_edit.commit(picked, undoLabel, [&] { f.ref<std::string>(data) = v; });
            } else if ((f.flags & scene::kFieldMultiline) != 0) {
                const float lines = std::clamp(static_cast<float>(std::count(v.begin(), v.end(), '\n') + 2), 3.0f, 8.0f);
                // A Text's words: what is selected is remembered for the rich text buttons.
                const bool textWords = info.name == "Text" && f.name == "text";
                if (textWords) {
                    if (const auto* entity = scene.tryGet<EntityInfo>(m_entity);
                        entity != nullptr && entity->id != m_textSelectionFor) {
                        m_textSelectionFor = entity->id;
                        m_textSelectionStart = m_textSelectionEnd = v.size();
                    }
                }
                const auto remember = [](ImGuiInputTextCallbackData* d) {
                    auto* self = static_cast<InspectorPanel*>(d->UserData);
                    // With nothing selected, the selection's ends may be old: the cursor counts.
                    const bool none = d->SelectionStart == d->SelectionEnd;
                    self->m_textSelectionStart = static_cast<std::size_t>(none ? d->CursorPos : d->SelectionStart);
                    self->m_textSelectionEnd = static_cast<std::size_t>(none ? d->CursorPos : d->SelectionEnd);
                    return 0;
                };
                const bool edited = ImGui::InputTextMultiline(
                    "##v", &v, {-1.0f, ImGui::GetTextLineHeight() * lines + ImGui::GetStyle().FramePadding.y * 2.0f},
                    textWords ? ImGuiInputTextFlags_CallbackAlways : ImGuiInputTextFlags_None,
                    textWords ? static_cast<ImGuiInputTextCallback>(remember) : nullptr, this);
                if (v.size() > f.maxLength) v.resize(utf8::truncate(v, f.maxLength).size());
                changed = m_edit.commit(edited, undoLabel, [&] { f.ref<std::string>(data) = v; });
            } else {
                changed = m_edit.commit(ImGui::InputText("##v", &v), undoLabel, [&] { f.ref<std::string>(data) = v; });
            }
            break;
        }
        case FieldKind::Vec2: {
            const Vec2 current = f.ref<Vec2>(data);
            float xy[2] = {current.x, current.y};
            const bool edited = ImGui::DragFloat2("##v", xy, f.step, rangeLow(f.range, f.step), rangeHigh(f.range),
                                                  "%.4g", clampFlags(f.range));
            changed = m_edit.commit(ui::finite(edited, xy), undoLabel, [&] { f.ref<Vec2>(data) = {xy[0], xy[1]}; });
            break;
        }
        case FieldKind::Rect: {
            const Rect current = f.ref<Rect>(data);
            float r[4] = {current.x, current.y, current.w, current.h};
            changed = m_edit.commit(ui::finite(ImGui::DragFloat4("##v", r, 0.5f, 0.0f, 0.0f, "%g"), r), undoLabel, [&] {
                f.ref<Rect>(data) = {r[0], r[1], std::max(0.0f, r[2]), std::max(0.0f, r[3])};
            });
            break;
        }
        case FieldKind::Color: {
            ImVec4 c = ui::toImVec4(f.ref<Color>(data));
            changed = m_edit.commit(ImGui::ColorEdit4("##v", &c.x,
                                                      ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_NoInputs |
                                                          ImGuiColorEditFlags_AlphaBar),
                                    undoLabel,
                                    [&] { f.ref<Color>(data) = ui::fromImVec4(c); });
            break;
        }
        case FieldKind::Asset: {
            auto* project = app.project();
            assets::AssetId v = f.ref<assets::AssetId>(data);
            const auto* entry = project != nullptr ? project->asset(v) : nullptr;
            const std::string preview = v.isNil() ? std::string("(none)") : (entry != nullptr ? entry->name : "(missing)");
            bool picked = false;
            if (ImGui::BeginCombo("##v", preview.c_str())) {
                if (!f.isRequired() && ImGui::Selectable("(none)", v.isNil())) {
                    v = {};
                    picked = true;
                }
                if (project != nullptr) {
                    for (const auto& a : project->assets().entries()) {
                        if (a.type != f.assetType) continue;
                        if (ImGui::Selectable(a.name.c_str(), a.id == v)) {
                            v = a.id;
                            picked = true;
                        }
                    }
                }
                ImGui::EndCombo();
            }
            // A sprite's shader settings belong to its shader: another one starts without them.
            const bool shaderField = (info.name == "Sprite" || info.name == "ScreenShader") && f.name == "shader";
            const auto clearParams = [&] {
                if (info.name == "Sprite")
                    static_cast<Sprite*>(data)->shaderParams.clear();
                else
                    static_cast<ScreenShader*>(data)->shaderParams.clear();
            };
            changed = m_edit.commit(picked, undoLabel, [&] {
                if (shaderField && f.ref<assets::AssetId>(data) != v) clearParams();
                f.ref<assets::AssetId>(data) = v;
                if (info.name == "Animator" && !readOnly) previewAnimator(app, scene, m_entity);
            });
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kAssetPayload)) {
                    assets::AssetId dropped;
                    std::memcpy(&dropped, payload->Data, sizeof(dropped));
                    const auto* d = project != nullptr ? project->asset(dropped) : nullptr;
                    if (d != nullptr && d->type == f.assetType) {
                        changed = m_edit.commit(true, undoLabel, [&] {
                            if (shaderField && f.ref<assets::AssetId>(data) != dropped) clearParams();
                            f.ref<assets::AssetId>(data) = dropped;
                        });
                    } else {
                        app.notify(std::format("{} needs a {} asset", label, assets::assetTypeName(f.assetType)), true);
                    }
                }
                ImGui::EndDragDropTarget();
            }
            if (shaderField && !f.ref<assets::AssetId>(data).isNil() && entry != nullptr) {
                if (ImGui::SmallButton("Edit Shader")) app.openShader(f.ref<assets::AssetId>(data));
                ui::tooltip("Open the shader in the shader editor, with a preview");
            }
            if (f.assetType == assets::AssetType::Texture && !f.ref<assets::AssetId>(data).isNil()) {
                const float h = ImGui::GetFontSize() * 3.0f;
                Rect source;
                if (info.name == "Sprite") source = static_cast<const Sprite*>(data)->source;
                ui::textureImage(app, f.ref<assets::AssetId>(data), {h * 2.0f, h}, source);
            }
            break;
        }
        case FieldKind::EntityRef: {
            Guid v = f.ref<Guid>(data);
            const Entity target = scene.findById(v);
            const std::string preview =
                v.isNil() ? std::string("(none)") : (target.isNull() ? "(missing)" : scene.get<EntityInfo>(target).name);
            bool picked = false;
            if (ImGui::BeginCombo("##v", preview.c_str(), ImGuiComboFlags_HeightLarge)) {
                if (ImGui::Selectable("(none)", v.isNil())) {
                    v = Guid{};
                    picked = true;
                }
                for (const Entity e : scene.entities()) {
                    const auto* ei = scene.tryGet<EntityInfo>(e);
                    ImGui::PushID(static_cast<int>(e.index));
                    if (ImGui::Selectable(ei->name.c_str(), ei->id == v)) {
                        v = ei->id;
                        picked = true;
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            changed = m_edit.commit(picked, undoLabel, [&] { f.ref<Guid>(data) = v; });
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kEntityPayload)) {
                    Guid dropped;
                    std::memcpy(&dropped, payload->Data, sizeof(Guid));
                    changed = m_edit.commit(true, undoLabel, [&] { f.ref<Guid>(data) = dropped; });
                }
                ImGui::EndDragDropTarget();
            }
            break;
        }
        case FieldKind::StringList: {
            auto& list = f.ref<std::vector<std::string>>(data);
            int removeIndex = -1;
            for (std::size_t i = 0; i < list.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton((list[i] + "  x").c_str())) removeIndex = static_cast<int>(i);
                ui::tooltip("Remove");
                ImGui::SameLine();
                ImGui::PopID();
            }
            if (removeIndex >= 0) {
                changed = m_edit.commit(true, undoLabel, [&] {
                    list.erase(list.begin() + removeIndex);
                });
            }
            ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 6.0f));
            if (ImGui::InputTextWithHint("##add", "add, then Enter", &m_newTag, ImGuiInputTextFlags_EnterReturnsTrue)) {
                const std::string tag = m_newTag;
                if (!tag.empty() && tag.size() <= f.maxLength && list.size() < f.maxCount &&
                    std::find(list.begin(), list.end(), tag) == list.end()) {
                    changed = m_edit.commit(true, undoLabel, [&] { list.push_back(tag); });
                }
                m_newTag.clear();
                ImGui::SetKeyboardFocusHere(-1);
            }
            break;
        }
        case FieldKind::RectList: {
            auto& list = f.ref<std::vector<Rect>>(data);
            int removeIndex = -1;
            for (std::size_t i = 0; i < list.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                float r[4] = {list[i].x, list[i].y, list[i].w, list[i].h};
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 1.8f);
                const bool edited = ImGui::DragFloat4("##frame", r, 0.5f, 0.0f, 0.0f, "%g");
                changed |= m_edit.commit(ui::finite(edited, r), undoLabel,
                                         [&] { list[i] = {r[0], r[1], std::max(0.0f, r[2]), std::max(0.0f, r[3])}; });
                ImGui::SameLine();
                if (ImGui::SmallButton("x")) removeIndex = static_cast<int>(i);
                ImGui::PopID();
            }
            if (removeIndex >= 0 && list.size() > 1) {
                changed = m_edit.commit(true, undoLabel, [&] { list.erase(list.begin() + removeIndex); });
            }
            if (list.size() < f.maxCount && ImGui::SmallButton("+ frame")) {
                changed = m_edit.commit(true, undoLabel, [&] {
                    Rect next = list.empty() ? Rect{0, 0, 16, 16} : list.back();
                    if (!list.empty()) next.x += next.w;
                    list.push_back(next);
                });
            }
            ui::tooltip("Adds the next frame to the right of the last one");
            break;
        }
        case FieldKind::PointList: {
            auto& list = f.ref<std::vector<Vec2>>(data);
            // Only what still makes a shape is taken: a point pulled through another side waits
            // at the last place where it could be.
            const auto put = [&](std::vector<Vec2> next) {
                if (scene::pointsProblem(f, next).empty()) list = std::move(next);
            };
            int removeIndex = -1;
            for (std::size_t i = 0; i < list.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                float xy[2] = {list[i].x, list[i].y};
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 1.8f);
                const bool edited = ImGui::DragFloat2("##point", xy, f.step, rangeLow(f.range, f.step),
                                                      rangeHigh(f.range), "%.4g", clampFlags(f.range));
                changed |= m_edit.commit(ui::finite(edited, xy), undoLabel, [&] {
                    std::vector<Vec2> next = list;
                    next[i] = {xy[0], xy[1]};
                    put(std::move(next));
                });
                ImGui::SameLine();
                ImGui::BeginDisabled(list.size() <= f.minCount);
                if (ImGui::SmallButton("x")) removeIndex = static_cast<int>(i);
                ui::tooltip("Remove this corner");
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            if (removeIndex >= 0) {
                changed = m_edit.commit(true, undoLabel, [&] {
                    std::vector<Vec2> next = list;
                    next.erase(next.begin() + removeIndex);
                    put(std::move(next));
                });
            }
            ImGui::BeginDisabled(list.size() >= f.maxCount || list.empty());
            if (ImGui::SmallButton("+ corner")) {
                changed = m_edit.commit(true, undoLabel, [&] {
                    // In the middle of the longest side, where it changes nothing until it is moved.
                    std::size_t at = 0;
                    float longest = -1.0f;
                    for (std::size_t i = 0; i < list.size(); ++i) {
                        const Vec2 side = list[(i + 1) % list.size()] - list[i];
                        if (dot(side, side) > longest) {
                            longest = dot(side, side);
                            at = i;
                        }
                    }
                    std::vector<Vec2> next = list;
                    next.insert(next.begin() + static_cast<std::ptrdiff_t>(at) + 1,
                                (list[at] + list[(at + 1) % list.size()]) * 0.5f);
                    put(std::move(next));
                });
            }
            ImGui::EndDisabled();
            ui::tooltip("Adds a corner in the middle of the longest side");
            break;
        }
        case FieldKind::TileGrid:
        case FieldKind::ScriptList: break;
    }
    ImGui::EndDisabled();
    return changed;
}

// The sprite's shader settings, a row per param of its shader (docs/shaders.md#params):
// sliders, colour pickers or numbers; right-click one to go back to the shader's value.
void InspectorPanel::drawShaderParams(StudioApp& app, const FieldInfo& f, assets::AssetId shader,
                                      std::vector<std::string>& params, const char* what) {
    const auto showProblem = [&](const char* text) {
        fieldLabel("Shader Params", f.description);
        ImGui::TableSetColumnIndex(1);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ui::kDimColor, "%s", text);
        ImGui::PopTextWrapPos();
    };
    if (shader.isNil()) {
        if (params.empty()) return;
        showProblem(what == std::string_view("Sprite") ? "Settings for a shader, but the sprite has none."
                                                       : "Settings for a shader, but the effect has none.");
        if (ImGui::SmallButton("Remove them")) {
            m_edit.commit(true, std::format("Edit {} Shader Params", what), [&] { params.clear(); });
        }
        return;
    }
    const auto program = app.textures() != nullptr ? app.textures()->shader(shader) : nullptr;
    if (program == nullptr) {
        showProblem(what == std::string_view("Sprite")
                        ? "The shader has a problem, so the sprite is drawn without it. Edit Shader shows where."
                        : "The shader has a problem, so the effect is skipped. Edit Shader shows where.");
        return;
    }
    for (const shading::Param& param : program->params) {
        const bool set = shading::findSetting(params, param.name).has_value();
        std::string about = std::format("A param of the shader (line {}).", param.line);
        if (param.ranged) about += std::format(" From {:g} to {:g}.", param.from, param.to);
        about += set ? " Right-click to go back to the shader's value." : " This uses the shader's value.";
        fieldLabel(param.name, about, set);
        ImGui::TableSetColumnIndex(1);
        ImGui::PushID(param.name.c_str());
        auto values = shaderParamValue(param, params);
        const bool edited = shaderParamWidget(param, values);
        m_edit.commit(edited, std::format("Edit {} {}", what, param.name), [&] {
            shading::setSetting(params, param.name,
                                std::span<const float>(values.data(), static_cast<std::size_t>(param.width)));
        });
        if (set && ImGui::BeginPopupContextItem("reset")) {
            if (ImGui::MenuItem("Back to the Shader's Value")) {
                m_edit.commit(true, std::format("Reset {} {}", what, param.name), [&] {
                    std::erase_if(params, [&](const std::string& s) {
                        const auto split = shading::splitSetting(s);
                        return split && split->name == param.name;
                    });
                });
                m_edit.close();
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    // Settings that name no param of the shader (it was changed since).
    for (std::size_t i = 0; i < params.size(); ++i) {
        const auto split = shading::splitSetting(params[i]);
        if (split && program->findParam(split->name) != nullptr) continue;
        fieldLabel("(not used)", "A setting for a param the shader does not have (any more).");
        ImGui::TableSetColumnIndex(1);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::SmallButton(std::format("{}  x", params[i]).c_str())) {
            m_edit.commit(true, std::format("Edit {} Shader Params", what),
                          [&] { params.erase(params.begin() + static_cast<std::ptrdiff_t>(i)); });
            m_edit.close();
            ImGui::PopID();
            break;
        }
        ui::tooltip("Remove it");
        ImGui::PopID();
    }
}

void InspectorPanel::drawRichTextTools(StudioApp& app, Scene& scene, Entity entity, Text& text) {
    const auto* project = app.project();
    // Typing out (docs/text.md#typing-out): seen in the Scene view while editing only when asked.
    if (text.typingSpeed > 0.0f && !app.playing()) {
        if (ImGui::SmallButton(app.typingPreviewStart ? "Type Again" : "Preview Typing")) {
            app.typingPreviewStart = ImGui::GetTime();
        }
        ui::tooltip("Types the text out in the Scene view as the game will, letter by letter (every text that "
                    "types out does). While editing, texts are otherwise shown whole.");
        if (app.typingPreviewStart) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Show Whole")) app.typingPreviewStart.reset();
        }
    }
    if (!text.richText) {
        // Tags typed into a plain text are shown as written: offer to read them.
        if (editor::hasRichTags(text.text)) {
            ImGui::TextDisabled("These words have tags such as [b] in them.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Read the Tags")) {
                m_edit.commit(true, "Turn On Rich Text", [&] { text.richText = true; });
            }
            ui::tooltip("Turns on Rich text, so [b]bold[/b], [color=gold]colours[/color] and [icon=coin] pictures "
                        "are drawn instead of shown as written (docs/text.md#rich-text)");
        }
        return;
    }
    // The selection the text box had last (the box is not active while a button is pressed).
    const auto* info = scene.tryGet<EntityInfo>(entity);
    editor::TextSelection selection{text.text.size(), text.text.size()};
    if (info != nullptr && info->id == m_textSelectionFor) selection = {m_textSelectionStart, m_textSelectionEnd};
    const auto apply = [&](const editor::EditedText& edited, std::string_view label) {
        if (edited.text.size() > scene::kMaxTextLength) return; // too long for a Text: nothing changes
        m_edit.commit(true, label, [&] { text.text = edited.text; });
        m_textSelectionStart = edited.selection.start;
        m_textSelectionEnd = edited.selection.end;
    };
    // The row flows onto the next line when the panel is narrow (a cut-off button cannot be clicked).
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;
    const auto next = [&](const char* label, bool button) {
        const float padding = button ? ImGui::GetStyle().FramePadding.x * 2.0f : 0.0f;
        const float width = ImGui::CalcTextSize(label).x + padding;
        if (!first && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
        first = false;
    };
    const auto wrap = [&](const char* label, const char* open, const char* close, const char* undo, const char* tip) {
        next(label, true);
        if (ImGui::SmallButton(label)) apply(editor::wrapInTags(text.text, selection, open, close), undo);
        ui::tooltip(tip);
    };
    ImGui::PushID("rich");
    wrap(" B ", "[b]", "[/b]", "Make Words Bold", "Bold: puts [b] and [/b] around the selected words");
    wrap(" I ", "[i]", "[/i]", "Make Words Slanted", "Slanted (italic): puts [i] and [/i] around the selected words");
    wrap(" U ", "[u]", "[/u]", "Underline Words", "A line under the selected words: [u] and [/u]");
    wrap(" S ", "[s]", "[/s]", "Strike Words Through", "A line through the selected words: [s] and [/s]");
    wrap("Wave", "[wave]", "[/wave]", "Make Words Wave",
         "The selected words wave up and down: [wave] and [/wave]. [wave=4 speed=2] waves 4 pixels high, twice "
         "as fast.");
    wrap("Shake", "[shake]", "[/shake]", "Make Words Shake",
         "The selected words shake: [shake] and [/shake]. [shake=2 speed=0.5] shakes 2 pixels, half as often.");
    next("Pause", true);
    if (ImGui::SmallButton("Pause")) {
        apply(editor::insertTag(text.text, selection, "[pause=0.5]"), "Pause the Typing");
    }
    ui::tooltip("While the text types out, waits half a second here: [pause=0.5] (a number of seconds, at most "
                "10). Set the Text's typing speed to type it out.");
    wrap("Slow", "[speed=0.5]", "[/speed]", "Type Words Slowly",
         "The selected words type out at half the speed: [speed=0.5] and [/speed] (from 0.05 to 20 times).");
    next("Colour", true);
    if (ImGui::SmallButton("Colour")) ImGui::OpenPopup("colours");
    ui::tooltip("Puts [color=...] and [/color] around the selected words");
    next("Picture", true);
    if (ImGui::SmallButton("Picture")) ImGui::OpenPopup("pictures");
    ui::tooltip("Puts a picture or a tileset's tile at the cursor: [icon=NAME]. It sits in the line like a letter.");
    next("(?)", false);
    ImGui::TextDisabled("(?)");
    ui::tooltip("Rich text tags (docs/text.md#rich-text):\n"
                "[b]bold[/b]  [i]slanted[/i]  [u]underlined[/u]  [s]struck through[/s]\n"
                "[color=gold]words[/color], also #rgb, #rrggbb and #rrggbbaa\n"
                "[icon=coin]  [icon=Items tile=3]  [icon=coin size=16]  [icon=Sheet rect=0,0,8,8]\n"
                "[wave]words[/wave]  [wave=4 speed=2]  [shake]words[/shake]  [shake=2 speed=0.5]\n"
                "Typing out (the Text's typing speed): [pause=1] waits a second, [speed=2]fast[/speed]\n"
                "[[ shows a [. Tags may go inside each other; one left open lasts to the end.");
    if (ImGui::BeginPopup("colours")) {
        int n = 0;
        for (const text::NamedColor& named : text::namedTextColors()) {
            if (n++ % 6 != 0) ImGui::SameLine();
            const std::string id = std::format("##{}", named.name);
            if (ImGui::ColorButton(id.c_str(), ui::toImVec4(named.color), ImGuiColorEditFlags_NoTooltip)) {
                apply(editor::wrapInTags(text.text, selection, std::format("[color={}]", named.name), "[/color]"),
                      "Colour Words");
                ImGui::CloseCurrentPopup();
            }
            ui::tooltip(std::string(named.name));
        }
        ImGui::ColorEdit4("##other", &m_richColor.x,
                          ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar |
                              ImGuiColorEditFlags_AlphaPreviewHalf);
        ImGui::SameLine();
        if (ImGui::SmallButton("Use This Colour")) {
            const Color c = ui::fromImVec4(m_richColor);
            std::string tag = std::format("[color=#{:02x}{:02x}{:02x}", c.r, c.g, c.b);
            if (c.a != 255) tag += std::format("{:02x}", c.a);
            tag += ']';
            apply(editor::wrapInTags(text.text, selection, tag, "[/color]"), "Colour Words");
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("pictures")) {
        bool any = false;
        if (project != nullptr) {
            for (const assets::AssetEntry& asset : project->assets().entries()) {
                if (asset.type != assets::AssetType::Texture) continue;
                any = true;
                if (ImGui::Selectable(asset.name.c_str())) {
                    apply(editor::insertTag(text.text, selection, editor::iconTag(asset)), "Put a Picture in Words");
                }
            }
            bool tilesets = false;
            for (const assets::AssetEntry& asset : project->assets().entries()) {
                if (asset.type != assets::AssetType::Tileset) continue;
                if (!tilesets) {
                    ImGui::SeparatorText("Tiles");
                    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
                    ImGui::InputInt("tile", &m_richTile);
                    m_richTile = std::clamp(m_richTile, 0, 65535);
                    tilesets = true;
                }
                any = true;
                const std::string label = std::format("{} (tile {})", asset.name, m_richTile);
                if (ImGui::Selectable(label.c_str())) {
                    apply(editor::insertTag(text.text, selection, editor::iconTag(asset, m_richTile)),
                          "Put a Tile in Words");
                }
            }
        }
        if (!any) ImGui::TextDisabled("The game has no pictures yet (Assets > Import).");
        ImGui::EndPopup();
    }
    ImGui::PopID();
    // Pictures the game does not have are drawn as checkerboards.
    if (project != nullptr) {
        for (const std::string& name : editor::missingIcons(project->assets(), text.text)) {
            ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                               "No picture or tileset named '%s': a checkerboard is "
                               "drawn in its place.",
                               name.c_str());
        }
    }
}

void InspectorPanel::drawTilemapTools(StudioApp& app, Scene& scene, Entity entity) {
    auto* map = scene.tryGet<Tilemap>(entity);
    if (map == nullptr) return;
    const bool playing = app.playing();
    const Guid id = scene.get<EntityInfo>(entity).id;
    if (m_resizeFor != id) {
        m_resizeFor = id;
        m_resizeWidth = map->width;
        m_resizeHeight = map->height;
    }
    ImGui::BeginDisabled(playing);
    ImGui::TextUnformatted("Size");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
    int size[2] = {m_resizeWidth, m_resizeHeight};
    if (ImGui::InputInt2("##size", size)) {
        m_resizeWidth = std::clamp(size[0], 1, kMaxTilemapDimension);
        m_resizeHeight = std::clamp(size[1], 1, kMaxTilemapDimension);
    }
    ImGui::SameLine();
    const bool sizeChanged = m_resizeWidth != map->width || m_resizeHeight != map->height;
    ImGui::BeginDisabled(!sizeChanged);
    if (ImGui::Button("Resize")) app.document()->resizeTilemap(entity, m_resizeWidth, m_resizeHeight);
    ImGui::EndDisabled();
    ui::tooltip("Width and height in tiles. Tiles are kept at the top-left; new ones are empty.");
    if (!sizeChanged && (m_resizeWidth != map->width || m_resizeHeight != map->height)) {
        m_resizeWidth = map->width;
        m_resizeHeight = map->height;
    }

    // Palette: click a tile, then paint in the Scene view.
    render::TextureCache* cache = app.textures();
    if (cache != nullptr && !map->tileset.isNil() && map->tileSize.x > 0 && map->tileSize.y > 0) {
        const render::TextureHandle handle = cache->get(map->tileset);
        const Vec2i tex = app.renderer().textureSize(handle);
        // A tile's picture pixels: its size times the picture's detail.
        const float detail =
            app.project() != nullptr ? static_cast<float>(app.project()->assets().detailOf(map->tileset)) : 1.0f;
        const Vec2 cellPixels{map->tileSize.x * detail, map->tileSize.y * detail};
        const int columns = std::max(1, map->tilesetColumns);
        const int rows = std::max(1, static_cast<int>(static_cast<float>(tex.y) / cellPixels.y));
        const int expectedColumns = static_cast<int>(static_cast<float>(tex.x) / cellPixels.x);
        if (expectedColumns >= 1 && expectedColumns != columns) {
            ImGui::TextColored(ui::kWarningColor, "The tileset is %d tiles wide, not %d.", expectedColumns, columns);
            ImGui::SameLine();
            if (ImGui::SmallButton("Fix")) {
                m_edit.commit(true, "Edit Tilemap Columns", [&] { map->tilesetColumns = expectedColumns; });
            }
        }
        ImGui::SeparatorText("Paint tiles");
        if (ImGui::RadioButton("Paint (B)", app.tool == Tool::Paint)) app.tool = Tool::Paint;
        ImGui::SameLine();
        if (ImGui::RadioButton("Rect (U)", app.tool == Tool::Rectangle)) app.tool = Tool::Rectangle;
        ImGui::SameLine();
        if (ImGui::RadioButton("Fill (G)", app.tool == Tool::Fill)) app.tool = Tool::Fill;
        if (ImGui::RadioButton("Erase (E)", app.tool == Tool::Erase)) app.tool = Tool::Erase;
        ImGui::SameLine();
        if (ImGui::RadioButton("Select (Q)", app.tool == Tool::Select)) app.tool = Tool::Select;
        ImGui::TextDisabled("Left button paints, right button erases, Alt+click picks a tile.");
        const project::Tileset* tileset = app.tilesetFor(map->tileset, map->tileSize);
        if (ImGui::SmallButton(tileset != nullptr ? "Edit Tile Properties" : "Set Up Tile Properties")) {
            app.editTileProperties(map->tileset, map->tileSize);
            tileset = app.tilesetFor(map->tileset, map->tileSize); // (the one from before is gone)
        }
        ui::tooltip("Say which tiles are solid, one-way floors, slopes or not blocking, and give them tags. They "
                    "apply to every tilemap painted with this image.");
        if (!map->solid && tileset != nullptr) {
            ImGui::SameLine();
            ImGui::TextDisabled("(Solid is off: no tile blocks)");
        }

        const float cell = std::clamp(ImGui::GetContentRegionAvail().x / static_cast<float>(columns), 16.0f,
                                      ImGui::GetFontSize() * 3.0f);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 area{cell * static_cast<float>(columns), cell * static_cast<float>(rows)};
        ImGui::InvisibleButton("palette", area);
        const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(origin, {origin.x + area.x, origin.y + area.y}, IM_COL32(40, 40, 48, 255));
        const ImTextureID texRef = ui::textureId(app, handle);
        const float tw = static_cast<float>(std::max(1, tex.x));
        const float th = static_cast<float>(std::max(1, tex.y));
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < columns; ++c) {
                const ImVec2 p0{origin.x + static_cast<float>(c) * cell, origin.y + static_cast<float>(r) * cell};
                const ImVec2 p1{p0.x + cell, p0.y + cell};
                const ImVec2 uv0{static_cast<float>(c) * cellPixels.x / tw, static_cast<float>(r) * cellPixels.y / th};
                const ImVec2 uv1{(static_cast<float>(c) + 1.0f) * cellPixels.x / tw,
                                 (static_cast<float>(r) + 1.0f) * cellPixels.y / th};
                ui::addPixelImage(dl, texRef, p0, p1, uv0, uv1);
                const int index = r * columns + c;
                if (tileset != nullptr) ui::drawTileMarker(dl, p0, p1, tileset->info(index));
                if (index == app.paintTile) dl->AddRect(p0, p1, IM_COL32(255, 220, 60, 255), 0.0f, 2.0f);
            }
        }
        if (clicked) {
            const ImVec2 m = ImGui::GetMousePos();
            const int c = std::clamp(static_cast<int>((m.x - origin.x) / cell), 0, columns - 1);
            const int r = std::clamp(static_cast<int>((m.y - origin.y) / cell), 0, rows - 1);
            app.paintTile = r * columns + c;
            if (!isTileTool(app.tool) || app.tool == Tool::Erase) app.tool = Tool::Paint;
        }
        ImGui::Text("Tile %d", app.paintTile);
    } else {
        ImGui::TextDisabled("Choose a tileset image to paint tiles.");
    }
    ImGui::EndDisabled();
}

void InspectorPanel::drawScripts(StudioApp& app, Scene& scene, Entity entity) {
    auto* scripts = scene.tryGet<Scripts>(entity);
    auto* project = app.project();
    if (scripts == nullptr || project == nullptr) return;
    const bool playing = app.playing();
    if (scripts->items.empty()) ImGui::TextDisabled("No scripts. Use Add Script below.");
    int removeIndex = -1;
    for (std::size_t i = 0; i < scripts->items.size(); ++i) {
        AttachedScript& attached = scripts->items[i];
        ImGui::PushID(static_cast<int>(i));
        const auto* entry = project->asset(attached.script);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ui::kAccentColor, "%s", entry != nullptr ? entry->name.c_str() : "(missing script)");
        ImGui::SameLine();
        if (entry != nullptr && ImGui::SmallButton("Edit")) app.openScript(attached.script);
        ImGui::SameLine();
        ImGui::BeginDisabled(playing);
        if (ImGui::SmallButton("Remove")) removeIndex = static_cast<int>(i);
        ImGui::EndDisabled();
        const editor::ScriptInfo* script = entry != nullptr ? project->scriptInfo(attached.script) : nullptr;
        if (script == nullptr) {
            ImGui::TextColored(ui::kErrorColor, "This script is not part of the project.");
        } else if (!script->error.empty()) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ui::kErrorColor, "%s", script->error.c_str());
            ImGui::PopTextWrapPos();
        } else {
            if (playing) ImGui::TextDisabled("Property values apply when the game starts.");
            ImGui::BeginDisabled(playing);
            if (beginFields("props")) {
                for (const auto& [propName, defaultValue] : script->behaviour.properties) {
                    ImGui::PushID(propName.c_str());
                    const ScriptProperty* set = attached.findProperty(propName);
                    const bool overridden = set != nullptr;
                    ScriptValue value = overridden ? set->value : defaultValue;
                    fieldLabel(propName, overridden ? "Set on this entity (click Reset to use the script's default)"
                                                    : "The script's default value",
                               overridden);
                    if (overridden && value.index() != defaultValue.index()) {
                        ImGui::TextColored(ui::kErrorColor, "is a %s, must be a %s", valueTypeName(value),
                                           valueTypeName(defaultValue));
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Reset")) app.document()->resetScriptProperty(entity, i, propName);
                        ImGui::PopID();
                        continue;
                    }
                    if (overridden) ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 3.2f);
                    const bool edited = scriptValueWidget(value);
                    m_edit.commit(edited, "Set Script Property", [&] {
                        auto& props = attached.properties;
                        const auto it = std::find_if(props.begin(), props.end(),
                                                     [&](const ScriptProperty& p) { return p.name == propName; });
                        if (it != props.end()) {
                            it->value = value;
                        } else {
                            props.push_back({propName, value});
                        }
                    });
                    if (overridden) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Reset")) app.document()->resetScriptProperty(entity, i, propName);
                    }
                    ImGui::PopID();
                }
                // Values for properties the script does not declare (would fail to load).
                std::string undeclaredToRemove;
                for (const ScriptProperty& p : attached.properties) {
                    const bool declared = std::any_of(script->behaviour.properties.begin(),
                                                      script->behaviour.properties.end(),
                                                      [&](const auto& d) { return d.first == p.name; });
                    if (declared) continue;
                    ImGui::PushID(p.name.c_str());
                    fieldLabel(p.name, "Not declared by the script");
                    ImGui::TextColored(ui::kErrorColor, "not in the script");
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Remove")) undeclaredToRemove = p.name;
                    ImGui::PopID();
                }
                ImGui::EndTable();
                if (!undeclaredToRemove.empty()) app.document()->resetScriptProperty(entity, i, undeclaredToRemove);
            }
            ImGui::EndDisabled();
            if (!script->behaviour.events.empty()) {
                std::string events;
                for (const auto& e : script->behaviour.events) events += (events.empty() ? "" : ", ") + e;
                ImGui::TextDisabled("Handles %s", events.c_str());
            }
        }
        ImGui::Separator();
        ImGui::PopID();
        // removing invalidates `attached`; done after the loop
    }
    if (removeIndex >= 0) app.document()->detachScript(entity, static_cast<std::size_t>(removeIndex));
}

// The creator's chat settings (docs/chat.md), kept in project.json.
void InspectorPanel::drawChatSettings(StudioApp& app) {
    editor::EditorProject* project = app.project();
    if (project == nullptr) return;
    project::ChatSettings chat = project->manifest().settings.chat;
    bool changed = false;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted("Players chat while they play online: Enter opens the chat box, Tab the quick phrases. "
                           "Words on the word list, links, email addresses and phone numbers are hidden with #, "
                           "players can mute and report each other, and server scripts hear messages with "
                           "Chat.onMessage.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::BeginDisabled(app.playing());
    ImGui::TextUnformatted("What players may say");
    const struct {
        project::ChatMode mode;
        const char* label;
        const char* help;
    } modes[] = {
        {project::ChatMode::Free, "Anything", "Anything they type (with the word list), and the quick phrases"},
        {project::ChatMode::Phrases, "Quick phrases only",
         "Only the phrases below: the safest choice for a game for young players"},
        {project::ChatMode::Off, "Nothing (chat off)", "No chat box; lines from the game's scripts still show"},
    };
    for (const auto& m : modes) {
        if (ImGui::RadioButton(m.label, chat.mode == m.mode) && chat.mode != m.mode) {
            chat.mode = m.mode;
            changed = true;
        }
        ui::tooltip(m.help);
    }
    ImGui::Spacing();
    ImGui::BeginDisabled(chat.mode == project::ChatMode::Off);
    ImGui::TextUnformatted("Quick phrases");
    if (chat.phrases.empty()) {
        ImGui::TextDisabled("The default ones:");
        for (const auto& phrase : project::defaultChatPhrases()) ImGui::BulletText("%s", phrase.c_str());
        if (ImGui::Button("Write your own")) {
            chat.phrases = project::defaultChatPhrases();
            changed = true;
        }
        ui::tooltip("Start from the default phrases and change them");
    } else {
        int remove = -1;
        for (std::size_t i = 0; i < chat.phrases.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            std::string text = chat.phrases[i];
            ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() * 1.6f);
            ImGui::InputText("##phrase", &text);
            if (text.size() > project::kMaxChatPhraseLength) text.resize(project::kMaxChatPhraseLength);
            if (ImGui::IsItemDeactivatedAfterEdit() && !text.empty() && text != chat.phrases[i]) {
                chat.phrases[i] = text;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) remove = static_cast<int>(i);
            ui::tooltip("Remove this phrase");
            ImGui::PopID();
        }
        if (remove >= 0) {
            chat.phrases.erase(chat.phrases.begin() + remove);
            changed = true;
        }
        ImGui::BeginDisabled(chat.phrases.size() >= project::kMaxChatPhrases);
        if (ImGui::Button("Add Phrase")) {
            chat.phrases.push_back("New phrase!");
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Use the Defaults")) {
            chat.phrases.clear();
            changed = true;
        }
        ImGui::TextDisabled("Up to %zu phrases of up to %zu letters", project::kMaxChatPhrases,
                            project::kMaxChatPhraseLength);
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (changed) {
        project->manifestForEdit().settings.chat = chat;
        project->markManifestDirty();
        if (const Status saved = project->saveManifest(); !saved) {
            app.notify(saved.error().message, true);
        } else {
            log::info("Chat settings saved: {}", project::chatModeName(chat.mode));
        }
    }
}

} // namespace px::studio
