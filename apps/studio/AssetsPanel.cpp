#include "Panels.hpp"
#include "StudioApp.hpp"
#include "Utf8.hpp"

#include "px/scene/Components.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cctype>
#include <format>

namespace px::studio {

namespace {

bool matches(const assets::AssetEntry& entry, int typeFilter, const std::string& filter) {
    if (typeFilter == 1 && entry.type != assets::AssetType::Texture) return false;
    if (typeFilter == 2 && !assets::isBehaviour(entry.type)) return false;
    if (typeFilter == 3 && entry.type != assets::AssetType::Scene) return false;
    if (typeFilter == 4 && entry.type != assets::AssetType::Prefab) return false;
    if (typeFilter == 5 && entry.type != assets::AssetType::Animation) return false;
    if (typeFilter == 6 && entry.type != assets::AssetType::Tileset) return false;
    if (typeFilter == 7 && entry.type != assets::AssetType::Shader) return false;
    if (filter.empty()) return true;
    const auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const std::string f = lower(filter);
    return lower(entry.name).find(f) != std::string::npos || lower(entry.path).find(f) != std::string::npos;
}

const char* typeLabel(assets::AssetType type) {
    switch (type) {
        case assets::AssetType::Texture: return "image";
        case assets::AssetType::Script: return "script";
        case assets::AssetType::Scene: return "scene";
        case assets::AssetType::Prefab: return "prefab";
        case assets::AssetType::Animation: return "animation";
        case assets::AssetType::Tileset: return "tileset";
        case assets::AssetType::Graph: return "visual script";
        case assets::AssetType::Sound: return "sound";
        case assets::AssetType::Font: return "font";
        case assets::AssetType::Shader: return "shader";
    }
    return "?";
}

} // namespace

void AssetsPanel::drawAssetMenu(StudioApp& app, const assets::AssetEntry& entry) {
    auto* project = app.project();
    if (entry.type == assets::AssetType::Scene) {
        if (ImGui::MenuItem("Open Scene", nullptr, false, !app.playing())) app.requestOpenScene(entry.id);
        if (ImGui::MenuItem("Make Start Scene", nullptr, false, entry.id != project->manifest().startScene)) {
            if (auto ok = project->setStartScene(entry.id); !ok) app.notify(ok.error().message, true);
        }
    }
    if (entry.type == assets::AssetType::Script) {
        if (ImGui::MenuItem("Edit Script")) app.openScript(entry.id);
    }
    if (entry.type == assets::AssetType::Graph) {
        if (ImGui::MenuItem("Edit Visual Script")) app.openScript(entry.id);
    }
    if (entry.type == assets::AssetType::Animation) {
        if (ImGui::MenuItem("Edit Animation")) app.openAnimation(entry.id);
    }
    if (entry.type == assets::AssetType::Tileset) {
        if (ImGui::MenuItem("Edit Tiles")) app.openTileset(entry.id);
    }
    if (entry.type == assets::AssetType::Shader) {
        if (ImGui::MenuItem("Edit Shader")) app.openShader(entry.id);
    }
    if (entry.type == assets::AssetType::Sound) {
        if (app.previewing(entry.id)) {
            if (ImGui::MenuItem("Stop")) app.stopPreview();
        } else if (ImGui::MenuItem("Play", nullptr, false, app.hasSound() && !app.playing())) {
            app.previewSound(entry.id);
        }
        if (!app.hasSound()) ui::tooltip("No sound device: Studio plays silently.");
    }
    if (entry.type == assets::AssetType::Prefab) {
        if (ImGui::MenuItem("Place In Scene", nullptr, false, !app.playing() && app.document() != nullptr)) {
            app.placePrefab(entry.id, std::nullopt);
        }
        ui::tooltip("Adds a copy at the centre of the Scene view. You can also drag the prefab there.");
        if (ImGui::MenuItem("Select Copies In Scene", nullptr, false, !app.playing() && app.document() != nullptr)) {
            app.selectPrefabInstances(entry.id);
        }
    }
    if (entry.type == assets::AssetType::Texture) {
        // How the picture is drawn (docs/high-resolution.md).
        const bool smooth = entry.filter == assets::TextureFilter::Linear;
        const auto setLook = [&](assets::TextureFilter filter, int detail) {
            if (auto ok = project->setPictureLook(entry.id, filter, detail); !ok) {
                app.notify(ok.error().message, true);
            } else {
                app.assetsChanged();
            }
        };
        if (ImGui::MenuItem("Smooth", nullptr, smooth, !app.playing())) {
            setLook(smooth ? assets::TextureFilter::Nearest : assets::TextureFilter::Linear, entry.detail);
        }
        ui::tooltip("On: smooth filtering for drawn or photographic art, with smaller copies so it shrinks "
                    "cleanly. Off: pixel art, every pixel sharp.");
        if (ImGui::BeginMenu("Detail", !app.playing())) {
            for (int d = 1; d <= assets::kMaxPictureDetail; d = d < 4 ? d + 1 : d * 2) {
                const std::string label = d == 1 ? std::string("1x (one picture pixel a game pixel)")
                                                 : std::format("{}x ({} x {} picture pixels a game pixel)", d, d, d);
                if (ImGui::MenuItem(label.c_str(), nullptr, entry.detail == d)) setLook(entry.filter, d);
            }
            ImGui::EndMenu();
        }
        ui::tooltip("Art drawn larger than the game shows it: 2x is a picture twice as wide as it appears, so it "
                    "stays sharp on screens with more pixels. Tiles, new sprites and fonts follow it.");
        if (ImGui::MenuItem("Make Normal Map...", nullptr, false, !app.playing())) {
            // Given to the selected sprite or tilemap if it shows this picture.
            scene::Entity target{};
            if (auto* doc = app.document(); doc != nullptr) {
                const scene::Entity e = app.primarySelection();
                if (!e.isNull() && doc->scene().isAlive(e)) {
                    const auto* sprite = doc->scene().tryGet<scene::Sprite>(e);
                    const auto* map = doc->scene().tryGet<scene::Tilemap>(e);
                    if ((sprite != nullptr && sprite->texture == entry.id) ||
                        (map != nullptr && map->tileset == entry.id)) {
                        target = e;
                    }
                }
            }
            app.openNormalMap(entry.id, target);
        }
        ui::tooltip("Guesses which way each pixel faces, so lights in dark scenes follow the picture's shape "
                    "(docs/lighting.md#normal-maps).");
        ImGui::Separator();
    }
    if (ImGui::MenuItem("Open In System Editor")) app.openPath(project->absolutePath(entry.id));
    if (ImGui::MenuItem("Show In Folder")) app.openPath(project->absolutePath(entry.id).parent_path());
    ImGui::Separator();
    if (ImGui::MenuItem("Rename")) {
        m_renaming = entry.id;
        m_renameText = entry.name;
    }
    if (ImGui::MenuItem("Find Uses")) m_showUses = entry.id;
    if (ImGui::MenuItem("Copy Id")) ImGui::SetClipboardText(entry.id.toString().c_str());
    ImGui::Separator();
    if (ImGui::MenuItem("Delete...", nullptr, false, !app.playing())) m_deleting = entry.id;
}

void AssetsPanel::draw(StudioApp& app) {
    if (!app.settings().showAssets) return;
    if (!ImGui::Begin(kAssetsWindow, &app.settings().showAssets)) {
        ImGui::End();
        return;
    }
    auto* project = app.project();
    if (project == nullptr) {
        ImGui::End();
        return;
    }

    // Toolbar. Items flow onto the next line when the panel is narrow (it is
    // a tall column in the standard layout, a wide strip in the classic one).
    const ImGuiStyle& style = ImGui::GetStyle();
    const float em = ImGui::GetFontSize();
    const float lineEnd = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool firstItem = true;
    const auto flow = [&](float width) {
        if (!firstItem && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= lineEnd) ImGui::SameLine();
        firstItem = false;
    };
    const auto buttonWidth = [&](const char* label) {
        return ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.0f;
    };
    flow(buttonWidth("Import..."));
    if (ImGui::Button("Import...")) app.dialogs().pickImportFiles(app.window());
    ui::tooltip("Copy images (.png .jpg .bmp .tga), Luau scripts, scenes or prefabs into the project. You can also "
                "drop files onto the Studio window.");
    flow(buttonWidth("+ New"));
    if (ImGui::Button("+ New")) ImGui::OpenPopup("NewAsset");
    ui::tooltip("Create a script, a visual script, a scene, an animation or a shader");
    if (ImGui::BeginPopup("NewAsset")) {
        if (ImGui::MenuItem("Script...")) m_openNewScript = true;
        if (ImGui::MenuItem("Visual Script...")) m_openNewGraph = true;
        if (ImGui::MenuItem("Scene...")) m_openNewScene = true;
        if (ImGui::MenuItem("Animation...")) m_openNewAnimation = true;
        if (ImGui::MenuItem("Shader...")) m_openNewShader = true;
        ImGui::EndPopup();
    }
    const char* types[] = {"All", "Images", "Scripts", "Scenes", "Prefabs", "Animations", "Tilesets", "Shaders"};
    flow(em * 6.0f);
    ImGui::SetNextItemWidth(em * 6.0f);
    ImGui::Combo("##type", &m_typeFilter, types, 8);
    flow(em * 8.0f);
    ImGui::SetNextItemWidth(std::min(em * 12.0f, lineEnd - ImGui::GetCursorScreenPos().x));
    ImGui::InputTextWithHint("##filter", "Search", &m_filter);
    flow(em * 16.0f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##importPath", "or type a file path to import, then Enter", &m_importPath,
                                 ImGuiInputTextFlags_EnterReturnsTrue) &&
        !m_importPath.empty()) {
        app.importFiles({fromUtf8(m_importPath)});
        m_importPath.clear();
    }

    // Grid of assets.
    ImGui::BeginChild("grid", {0, 0}, ImGuiChildFlags_None);
    const float tile = em * 6.0f;
    const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (tile + em * 0.6f)));
    int column = 0;
    std::optional<assets::AssetId> openScene;
    for (const auto& entry : project->assets().entries()) {
        if (!matches(entry, m_typeFilter, m_filter)) continue;
        if (column > 0) ImGui::SameLine();
        ImGui::PushID(entry.id.toString().c_str());
        ImGui::BeginGroup();
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const bool current = app.document() != nullptr && app.document()->assetId() == entry.id;
        if (entry.type == assets::AssetType::Texture) {
            ui::textureImage(app, entry.id, {tile, tile * 0.75f}, {}, "thumb");
        } else {
            ImGui::InvisibleButton("thumb", {tile, tile * 0.75f});
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImU32 bg = IM_COL32(60, 95, 60, 255);
            const char* glyph = "SCENE";
            if (entry.type == assets::AssetType::Script) {
                bg = IM_COL32(48, 70, 110, 255);
                glyph = "SCRIPT";
            } else if (entry.type == assets::AssetType::Prefab) {
                bg = IM_COL32(105, 70, 130, 255);
                glyph = "PREFAB";
            } else if (entry.type == assets::AssetType::Animation) {
                bg = IM_COL32(130, 95, 45, 255);
                glyph = "ANIMATION";
            } else if (entry.type == assets::AssetType::Tileset) {
                bg = IM_COL32(60, 110, 110, 255);
                glyph = "TILESET";
            } else if (entry.type == assets::AssetType::Graph) {
                bg = IM_COL32(40, 95, 130, 255);
                glyph = "VISUAL";
            } else if (entry.type == assets::AssetType::Sound) {
                const bool on = app.previewing(entry.id);
                bg = on ? IM_COL32(170, 110, 40, 255) : IM_COL32(120, 80, 40, 255);
                glyph = on ? "PLAYING" : "SOUND";
            } else if (entry.type == assets::AssetType::Font) {
                bg = IM_COL32(110, 60, 90, 255);
                glyph = "FONT";
            } else if (entry.type == assets::AssetType::Shader) {
                bg = IM_COL32(92, 56, 120, 255);
                glyph = "SHADER";
            }
            dl->AddRectFilled({cursor.x + 6, cursor.y + 4}, {cursor.x + tile - 6, cursor.y + tile * 0.75f - 4}, bg, 6.0f);
            // The kind's icon, and its name small underneath.
            const float icon = std::round(tile * 0.32f);
            const ImVec2 ia{cursor.x + (tile - icon) * 0.5f, cursor.y + tile * 0.12f};
            app.icons().draw(dl, ui::textureId(app, app.icons().texture()), ui::assetIcon(entry.type), ia,
                             {ia.x + icon, ia.y + icon});
            const float small = std::round(ImGui::GetFontSize() * 0.78f);
            const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0.0f, glyph);
            dl->AddText(ImGui::GetFont(), small, {cursor.x + (tile - ts.x) * 0.5f, ia.y + icon + tile * 0.05f},
                        IM_COL32(235, 240, 248, 230), glyph);
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            if (entry.type == assets::AssetType::Scene) openScene = entry.id;
            if (entry.type == assets::AssetType::Prefab && !app.playing()) app.placePrefab(entry.id, std::nullopt);
            if (entry.type == assets::AssetType::Animation) app.openAnimation(entry.id);
            if (entry.type == assets::AssetType::Tileset) app.openTileset(entry.id);
            if (entry.type == assets::AssetType::Shader) app.openShader(entry.id);
            if (assets::isBehaviour(entry.type)) app.openScript(entry.id);
            if (entry.type == assets::AssetType::Sound && !app.playing()) {
                if (app.previewing(entry.id)) {
                    app.stopPreview();
                } else {
                    app.previewSound(entry.id);
                }
            }
        }
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload(ui::kAssetPayload, &entry.id, sizeof(entry.id));
            ImGui::Text("%s (%s)", entry.name.c_str(), typeLabel(entry.type));
            if (entry.type == assets::AssetType::Texture) ImGui::TextDisabled("Drop in the Scene view to create a sprite");
            if (assets::isBehaviour(entry.type)) ImGui::TextDisabled("Drop on an entity to attach it");
            if (entry.type == assets::AssetType::Prefab) ImGui::TextDisabled("Drop in the Scene view to place a copy");
            if (entry.type == assets::AssetType::Animation) ImGui::TextDisabled("Drop on an entity to play it there");
            if (entry.type == assets::AssetType::Sound) {
                ImGui::TextDisabled("Drop in the Scene view to make a sound source; double-click to listen");
            }
            if (entry.type == assets::AssetType::Font) ImGui::TextDisabled("Drop on a Text entity, or in the Scene view");
            if (entry.type == assets::AssetType::Shader) ImGui::TextDisabled("Drop on a sprite to change how it looks");
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginPopupContextItem("menu")) {
            drawAssetMenu(app, entry);
            ImGui::EndPopup();
        }
        // Name, with markers.
        const std::string label = ui::fitText(entry.name, tile);
        const editor::ScriptInfo* script =
            assets::isBehaviour(entry.type) ? project->scriptInfo(entry.id) : nullptr;
        if (script != nullptr && !script->error.empty()) {
            ImGui::TextColored(ui::kErrorColor, "%s", label.c_str());
        } else if (current) {
            ImGui::TextColored(ui::kAccentColor, "%s", label.c_str());
        } else {
            ImGui::TextUnformatted(label.c_str());
        }
        std::string tip = std::format("{}\n{} - {}", entry.name, typeLabel(entry.type), entry.path);
        if (entry.id == project->manifest().startScene) tip += "\nStart scene";
        if (project->scriptBufferDirty(entry.id)) tip += "\nUnsaved changes";
        if (script != nullptr && !script->error.empty()) tip += "\n" + script->error;
        if (hovered && entry.type == assets::AssetType::Sound && app.sounds() != nullptr) {
            if (auto sound = app.sounds()->get(entry.id)) {
                const auto& info = sound->info();
                tip += std::format("\n{}, {} Hz, {}, {:.2f} s{}", audio::soundFormatName(info.format), info.sampleRate,
                                   info.channels == 1 ? "mono" : "stereo", info.seconds(),
                                   sound->decoded() ? "" : " (streamed while it plays)");
            } else {
                tip += "\nCannot be played (see the Console)";
            }
            tip += "\nDouble-click to listen";
        }
        if (hovered && entry.type == assets::AssetType::Texture) {
            tip += entry.filter == assets::TextureFilter::Linear ? "\nSmooth" : "\nPixel art";
            if (entry.detail > 1)
                tip += std::format(", {}x detail (drawn at 1/{} of its size)", entry.detail, entry.detail);
            if (app.textures() != nullptr) {
                const Vec2i size = app.renderer().textureSize(app.textures()->get(entry.id));
                tip += std::format("\n{} x {} picture pixels", size.x, size.y);
            }
            tip += "\nRight-click to change how it is drawn";
        }
        if (hovered && entry.type == assets::AssetType::Font && app.fonts() != nullptr &&
            app.fonts()->outlineFont(entry.id) != nullptr) {
            // Outline fonts (docs/text.md#outline-fonts): shapes, drawn at any size.
            const project::OutlineFont& outline = *app.fonts()->outlineFont(entry.id);
            tip += std::format("\nOutline font ({}): drawn at any size; texts without a size use {} px\n{} letters, "
                               "{} kerning pairs",
                               outline.smooth ? "smooth" : "pixel art", outline.size, outline.glyphs.size(),
                               outline.kerningPairs());
            // Its rules (docs/text.md#right-to-left-and-joined-letters) and the scripts they are for.
            if (outline.ruleCount() > 0) {
                std::vector<std::string> scripts;
                for (const auto* list : {&outline.shaping.substitutionScripts, &outline.shaping.positionScripts}) {
                    for (const project::ScriptFeatures& s : *list) {
                        const std::string name = project::tagName(s.tag);
                        if (name != "DFLT" && std::find(scripts.begin(), scripts.end(), name) == scripts.end()) {
                            scripts.push_back(name);
                        }
                    }
                }
                std::string list;
                for (const std::string& s : scripts)
                    list += (list.empty() ? "" : ", ") + s;
                tip += std::format("\n{} rules (joined letters, ligatures, marks, kerning){}", outline.ruleCount(),
                                   list.empty() ? std::string() : " for " + list);
            }
            if (!outline.source.empty()) tip += "\n" + outline.source;
        } else if (hovered && entry.type == assets::AssetType::Font && app.fonts() != nullptr) {
            const render::LoadedFont font = app.fonts()->get(entry.id);
            const int detail = std::max(font.data->detail, 1);
            tip += std::format("\n{} px, line height {}, {} letters", font.data->size / detail,
                               font.data->lineHeight / detail, font.data->glyphs.size());
            if (detail > 1) tip += std::format(", made with {}x detail", detail);
            if (!font.data->source.empty()) tip += "\n" + font.data->source;
        }
        if (hovered) ui::tooltip(tip);
        ImGui::EndGroup();
        ImGui::PopID();
        column = (column + 1) % columns;
    }
    ImGui::EndChild();
    if (openScene) app.requestOpenScene(*openScene);

    // Rename.
    if (!m_renaming.isNil()) ImGui::OpenPopup("Rename Asset");
    if (ImGui::BeginPopupModal("Rename Asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextDisabled("Changes the name shown in Studio; the file and id stay the same.");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", &m_renameText, ImGuiInputTextFlags_EnterReturnsTrue);
        if (enter || ImGui::Button("Rename")) {
            if (auto ok = project->renameAsset(m_renaming, m_renameText); !ok) app.notify(ok.error().message, true);
            m_renaming = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_renaming = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Find uses.
    if (!m_showUses.isNil()) ImGui::OpenPopup("Uses");
    if (ImGui::BeginPopupModal("Uses", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        std::vector<std::pair<assets::AssetId, const scene::Scene*>> open;
        if (app.document() != nullptr) open.emplace_back(app.document()->assetId(), &app.document()->scene());
        const auto uses = project->findUses(m_showUses, open);
        const auto* entry = project->asset(m_showUses);
        ImGui::Text("'%s' is used by %zu entit%s", entry != nullptr ? entry->name.c_str() : "?", uses.size(),
                    uses.size() == 1 ? "y" : "ies");
        for (const auto& use : uses) {
            if (use.where == assets::AssetType::Animation || use.where == assets::AssetType::Tileset) {
                ImGui::BulletText("%s %s", assets::assetTypeName(use.where).data(), use.sceneName.c_str());
            } else {
                ImGui::BulletText("%s  (%s %s)", use.entityName.c_str(),
                                  use.where == assets::AssetType::Prefab ? "prefab" : "scene", use.sceneName.c_str());
            }
        }
        if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_showUses = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Delete.
    if (!m_deleting.isNil()) ImGui::OpenPopup("Delete Asset");
    if (ImGui::BeginPopupModal("Delete Asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto* entry = project->asset(m_deleting);
        ImGui::Text("Delete '%s' and its file %s?", entry != nullptr ? entry->name.c_str() : "?",
                    entry != nullptr ? entry->path.c_str() : "");
        ImGui::TextDisabled("This cannot be undone. Assets that scenes still use cannot be deleted.");
        if (ImGui::Button("Delete")) {
            std::vector<std::pair<assets::AssetId, const scene::Scene*>> open;
            if (app.document() != nullptr) open.emplace_back(app.document()->assetId(), &app.document()->scene());
            if (auto ok = project->deleteAsset(m_deleting, open); !ok) {
                app.notify(ok.error().message, true);
            } else {
                app.assetsChanged();
            }
            m_deleting = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_deleting = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // New script / scene.
    if (m_openNewScript) {
        ImGui::OpenPopup("New Script");
        m_openNewScript = false;
    }
    if (ImGui::BeginPopupModal("New Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Name of the behaviour, e.g. \"Enemy Patrol\":");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", &m_newScriptName, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::TextDisabled("Creates scripts/%s.luau from a template", editor::toFileStem(m_newScriptName).c_str());
        if (enter || ImGui::Button("Create")) {
            auto id = project->createScript(m_newScriptName);
            if (!id) {
                app.notify(id.error().message, true);
            } else {
                app.assetsChanged();
                app.openScript(id.value());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (m_openNewShader) {
        ImGui::OpenPopup("New Shader");
        m_openNewShader = false;
    }
    if (ImGui::BeginPopupModal("New Shader", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Name of the shader, e.g. \"Glow\" (how sprites look: docs/shaders.md):");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", &m_newShaderName, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::TextDisabled("Creates shaders/%s.shader from a starter shader",
                            editor::toFileStem(m_newShaderName).c_str());
        if (enter || ImGui::Button("Create")) {
            auto id = project->createShader(m_newShaderName);
            if (!id) {
                app.notify(id.error().message, true);
            } else {
                app.assetsChanged();
                app.openShader(id.value());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (m_openNewGraph) {
        ImGui::OpenPopup("New Visual Script");
        m_openNewGraph = false;
    }
    if (ImGui::BeginPopupModal("New Visual Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("A behaviour made of nodes instead of code:");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", &m_newGraphName, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::TextDisabled("Creates graphs/%s.graph.json", editor::toFileStem(m_newGraphName).c_str());
        if (enter || ImGui::Button("Create")) {
            auto id = project->createGraph(m_newGraphName);
            if (!id) {
                app.notify(id.error().message, true);
            } else {
                app.assetsChanged();
                app.openScript(id.value());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (m_openNewAnimation) {
        ImGui::OpenPopup("New Animation");
        m_openNewAnimation = false;
        if (project->asset(m_newAnimationImage) == nullptr) m_newAnimationImage = {};
    }
    if (ImGui::BeginPopupModal("New Animation", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("An animation plays frames from an image (a sprite sheet).");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputText("Name", &m_newAnimationName);
        const auto* image = project->asset(m_newAnimationImage);
        if (ImGui::BeginCombo("Image", image != nullptr ? image->name.c_str() : "(choose)")) {
            for (const auto& a : project->assets().entries()) {
                if (a.type == assets::AssetType::Texture && ImGui::Selectable(a.name.c_str(), a.id == m_newAnimationImage)) {
                    m_newAnimationImage = a.id;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::DragInt2("Frame size", m_newAnimationCell, 0.2f, 1, 1024);
        ImGui::TextDisabled("Starts with the frames of the image's first row; change them in the editor.");
        ImGui::BeginDisabled(image == nullptr);
        if (ImGui::Button("Create")) {
            const Vec2 cell{static_cast<float>(std::max(1, m_newAnimationCell[0])),
                            static_cast<float>(std::max(1, m_newAnimationCell[1]))};
            auto clip = project->clipFromSheet(m_newAnimationImage, cell);
            auto id = clip ? project->createAnimation(m_newAnimationName, clip.value())
                           : Result<assets::AssetId>(clip.error());
            if (!id) {
                app.notify(id.error().message, true);
            } else {
                app.assetsChanged();
                app.openAnimation(id.value());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (m_openNewScene) {
        ImGui::OpenPopup("New Scene");
        m_openNewScene = false;
    }
    if (ImGui::BeginPopupModal("New Scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", &m_newSceneName, ImGuiInputTextFlags_EnterReturnsTrue);
        if (enter || ImGui::Button("Create")) {
            auto id = project->createScene(m_newSceneName);
            if (!id) {
                app.notify(id.error().message, true);
            } else {
                app.requestOpenScene(id.value());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::End();
}

} // namespace px::studio
