// The Layers window (View > Layers, docs/layers.md#in-studio): every layer the
// scene draws on, front first, with an eye to hide it and a lock to stop
// clicks picking it while editing (neither is saved in the game), its name and
// parallax, and how many things are on it. Naming a layer makes its Layer
// item in the Layers service, whose settings Properties shows.
#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/scene/Layers.hpp"
#include "px/scene/Services.hpp"

#include <imgui.h>

#include <algorithm>
#include <format>
#include <map>

namespace px::studio {

using namespace px::scene;

namespace {

bool contains(const std::vector<int>& list, int n) { return std::find(list.begin(), list.end(), n) != list.end(); }

void toggle(std::vector<int>& list, int n) {
    const auto it = std::find(list.begin(), list.end(), n);
    if (it != list.end()) {
        list.erase(it);
    } else {
        list.push_back(n);
    }
}

} // namespace

void LayersPanel::draw(StudioApp& app, bool& open) {
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 30.0f, ImGui::GetFontSize() * 22.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Layers", &open)) {
        ImGui::End();
        return;
    }
    editor::SceneDocument* doc = app.document();
    Scene* shown = app.activeScene();
    if (doc == nullptr || shown == nullptr) {
        ImGui::TextDisabled("No scene is open.");
        ImGui::End();
        return;
    }
    const Scene& scene = *shown;
    const bool editable = !app.playing();
    ImGui::TextWrapped("What the scene draws, front (drawn last) at the top. Name a layer to give it parallax, "
                       "drifting, repeating and a tint.");
    ImGui::Checkbox("Parallax preview", &app.settings().showParallax);
    ui::tooltip("The Scene view shows each layer moved by its parallax as the view moves, as the game does "
                "(clicks still find things where they are drawn). Off, everything is where it is placed.");
    ImGui::SameLine();
    if (ImGui::Button("New Layer") && editable) {
        const Entity made = app.createEntity(editor::EntityPreset::Layer);
        if (!made.isNull()) app.revealInExplorer(made);
    }
    ui::tooltip("A Layer item in the Layers service, for a number no layer has yet. Its settings are in Properties.");
    if (!app.hiddenLayers.empty() || !app.lockedLayers.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Show and unlock all")) {
            app.hiddenLayers.clear();
            app.lockedLayers.clear();
        }
    }

    // How many things are on each layer (in the world).
    std::map<int, int> counts;
    const WorldFilter world(scene);
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        if (const auto number = drawLayerOf(scene, e)) ++counts[*number];
    }
    const auto looks = layerLooks(scene);
    std::vector<int> numbers = layersInUse(scene);
    std::reverse(numbers.begin(), numbers.end()); // front first

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("layers", 7, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Show");
        ImGui::TableSetupColumn("Lock");
        ImGui::TableSetupColumn("Layer");
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Things");
        ImGui::TableSetupColumn("Parallax");
        ImGui::TableSetupColumn("Lit");
        ImGui::TableHeadersRow();
        for (const int number : numbers) {
            ImGui::PushID(number);
            ImGui::TableNextRow();
            const LayerLook* look = findLayer(looks, number);
            ImGui::TableNextColumn();
            bool visible = !contains(app.hiddenLayers, number);
            if (ImGui::Checkbox("##show", &visible)) toggle(app.hiddenLayers, number);
            ui::tooltip("Show or hide this layer in the Scene view (only while editing: the game still draws it; "
                        "to hide it in the game, untick Visible in its settings)");
            ImGui::TableNextColumn();
            bool locked = contains(app.lockedLayers, number);
            if (ImGui::Checkbox("##lock", &locked)) toggle(app.lockedLayers, number);
            ui::tooltip("Locked: clicks in the Scene view do not pick what is on this layer (a background you do "
                        "not want to move by mistake)");
            ImGui::TableNextColumn();
            ImGui::Text("%d", number);
            ImGui::TableNextColumn();
            if (look != nullptr) {
                const std::string name = scene.get<EntityInfo>(look->entity).name;
                const bool selected = doc->isSelected(look->entity);
                if (ImGui::Selectable(name.c_str(), selected)) {
                    app.select(look->entity);
                    app.revealInExplorer(look->entity);
                }
                ui::tooltip("Select this layer: its settings (parallax, drifting, repeating, tint, sorting) are in "
                            "Properties");
                if (!look->layer.visible) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("(hidden in the game)");
                }
            } else {
                ImGui::TextDisabled("no name");
                ImGui::SameLine();
                if (ImGui::SmallButton("Name it") && editable) {
                    const Entity made = doc->nameLayer(number, std::format("Layer {}", number));
                    if (!made.isNull()) app.revealInExplorer(made);
                }
                ui::tooltip(std::format("Makes a Layer item for layer {} in the Layers service, to name it and "
                                        "give it settings",
                                        number));
            }
            ImGui::TableNextColumn();
            const auto count = counts.find(number);
            const int things = count != counts.end() ? count->second : 0;
            if (ImGui::SmallButton(std::format("{}", things).c_str()) && things > 0) {
                std::vector<Entity> on;
                for (const Entity e : scene.entities()) {
                    if (world.inWorld(e) && drawLayerOf(scene, e) == number) on.push_back(e);
                }
                if (editable) doc->setSelection(on);
            }
            ui::tooltip("Select everything on this layer");
            ImGui::TableNextColumn();
            if (look != nullptr && look->layer.parallax != Vec2{1.0f, 1.0f}) {
                const Vec2 p = look->layer.parallax;
                if (p.x == p.y) {
                    ImGui::Text("%.2f", p.x);
                } else {
                    ImGui::Text("%.2f, %.2f", p.x, p.y);
                }
            } else {
                ImGui::TextDisabled("-");
            }
            // Whether the darkness covers it (docs/lighting.md#layers-the-darkness-does-not-cover).
            ImGui::TableNextColumn();
            if (look != nullptr) {
                bool lit = look->layer.lit;
                if (ImGui::Checkbox("##lit", &lit) && editable) {
                    doc->beginEdit(lit ? "Darken Layer" : "Keep Layer Bright");
                    if (auto* layer = doc->sceneForEdit().tryGet<Layer>(look->entity)) layer->lit = lit;
                    doc->markChanged();
                    doc->endEdit();
                }
                ui::tooltip("Lit: the scene's darkness and lights cover this layer. Untick it for a sky, a glowing "
                            "window or a menu that stays bright at night (docs/lighting.md)");
            } else {
                ImGui::TextDisabled("yes");
                ui::tooltip("Name the layer to keep it bright in the dark (untick Lit)");
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (numbers.empty()) ImGui::TextDisabled("Nothing is drawn yet.");
    ImGui::End();
}

} // namespace px::studio
