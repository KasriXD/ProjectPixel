#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/render/SceneRenderer.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Components.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

// The shader editor (docs/shaders.md#in-studio): the code in a CodeEditorView
// (Luau colours suit the shader language, which looks like it), the shader's
// problem on its line, and a preview drawn by the engine itself: a scene with
// the picture twice, as it is and with the shader, rendered into a target by
// whichever renderer Studio uses (so it shows what players see).
namespace px::studio {

namespace {

constexpr Color kPreviewBackground{46, 52, 62, 255};

bool containsNoCase(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != haystack.end();
}

} // namespace

std::array<float, 4> shaderParamValue(const shading::Param& param, const std::vector<std::string>& settings) {
    if (const auto text = shading::findSetting(settings, param.name)) {
        if (const auto parsed = shading::parseValue(*text, param.width)) return *parsed;
    }
    return param.value;
}

bool shaderParamWidget(const shading::Param& param, std::array<float, 4>& values) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    switch (param.width) {
    case 1:
        if (param.ranged) {
            const float step = (param.to - param.from) / 200.0f;
            return ui::finite(ImGui::SliderFloat("##param", values.data(), param.from, param.to,
                                                 std::abs(step) < 0.01f ? "%.3f" : "%.2f"),
                              values);
        }
        return ui::finite(ImGui::DragFloat("##param", values.data(), 0.01f, 0.0f, 0.0f, "%.3g"), values);
    case 2: return ui::finite(ImGui::DragFloat2("##param", values.data(), 0.01f, 0.0f, 0.0f, "%.3g"), values);
    case 3: return ui::finite(ImGui::DragFloat3("##param", values.data(), 0.01f, 0.0f, 0.0f, "%.3g"), values);
    default:
        return ImGui::ColorEdit4("##param", values.data(),
                                 ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_AlphaBar);
    }
}

void ShaderEditorPanel::open(StudioApp& app, assets::AssetId shader) {
    auto* project = app.project();
    if (project == nullptr || project->asset(shader) == nullptr) return;
    if (m_open && m_id == shader) {
        m_focus = true;
        return;
    }
    if (m_open) close(app);
    auto text = project->scriptText(shader);
    if (!text) {
        app.notify(text.error().message, true);
        return;
    }
    m_id = shader;
    m_text = std::move(text.value());
    m_view = std::make_unique<CodeEditorView>();
    m_view->setShader(true);
    m_view->setText(m_text);
    m_view->focus();
    m_open = true;
    m_focus = true;
    m_settings.clear();
    m_time = 0.0;
    m_picture = {};
    pickPicture(app);
    // Unsaved text from before is what the scene shows.
    if (project->scriptBufferDirty(shader) && app.textures() != nullptr) {
        m_compiled = app.textures()->previewShader(shader, m_text);
    } else {
        m_compiled = shading::compile(m_text);
    }
}

void ShaderEditorPanel::close(StudioApp& app, bool quiet) {
    if (!m_open) return;
    auto* project = app.project();
    if (quiet) {
        // The project is closing: nothing to keep.
    } else if (project != nullptr && project->scriptBufferDirty(m_id)) {
        // The unsaved text stays (and stays in the scene) until File > Save All or Revert.
        app.notify("The shader has unsaved changes; File > Save All saves them");
    } else if (app.textures() != nullptr) {
        app.textures()->forgetShader(m_id);
    }
    if (m_target != render::kNoTexture) app.renderer().destroyTexture(m_target);
    m_target = render::kNoTexture;
    m_targetSize = {};
    m_open = false;
    m_id = {};
    m_view.reset();
}

void ShaderEditorPanel::pickPicture(StudioApp& app) {
    auto* project = app.project();
    if (project == nullptr) return;
    const auto usable = [&](const assets::AssetId& id) {
        const auto* entry = project->asset(id);
        return entry != nullptr && entry->type == assets::AssetType::Texture;
    };
    // The selected sprite, else a sprite in the scene that uses this shader, else the first picture.
    if (scene::Scene* scene = app.activeScene()) {
        std::vector<scene::Entity> candidates;
        const scene::Entity selected = app.primarySelection();
        if (!selected.isNull() && scene->isAlive(selected)) candidates.push_back(selected);
        for (const scene::Entity e : scene->entities()) {
            const auto* sprite = scene->tryGet<scene::Sprite>(e);
            if (sprite != nullptr && sprite->shader == m_id) candidates.push_back(e);
        }
        for (const scene::Entity e : candidates) {
            const auto* sprite = scene->tryGet<scene::Sprite>(e);
            if (sprite == nullptr || !usable(sprite->texture)) continue;
            m_picture = sprite->texture;
            m_frameRect = sprite->source;
            if (sprite->shader == m_id) m_settings = sprite->shaderParams;
            return;
        }
    }
    for (const auto& entry : project->assets().entries()) {
        if (entry.type == assets::AssetType::Texture) {
            m_picture = entry.id;
            m_frameRect = {};
            return;
        }
    }
}

void ShaderEditorPanel::textChanged(StudioApp& app) {
    m_text = m_view->text().text();
    app.project()->setScriptBuffer(m_id, m_text);
    m_compiled = app.textures() != nullptr ? app.textures()->previewShader(m_id, m_text) : shading::compile(m_text);
}

void ShaderEditorPanel::setPreviewSetting(std::string_view name, std::span<const float> values) {
    shading::setSetting(m_settings, name, values);
}

void ShaderEditorPanel::draw(StudioApp& app) {
    auto* project = app.project();
    if (!m_open) return;
    const auto* entry = project != nullptr ? project->asset(m_id) : nullptr;
    if (entry == nullptr || m_view == nullptr) {
        if (project == nullptr) {
            m_open = false;
            m_view.reset();
        } else {
            close(app);
        }
        return;
    }
    ++m_frame;
    const bool dirty = project->scriptBufferDirty(m_id);
    // Edits made by other programs, while there are no unsaved changes here.
    if (!dirty && m_frame % 60 == 0) {
        if (auto disk = project->scriptText(m_id); disk && disk.value() != m_text) {
            m_text = disk.value();
            m_view->reload(m_text);
            if (app.textures() != nullptr) app.textures()->forgetShader(m_id);
            m_compiled = shading::compile(m_text);
        }
    }
    if (m_focus) {
        ImGui::SetNextWindowFocus();
        m_focus = false;
    }
    if (ImGuiWindow* sceneWindow = ImGui::FindWindowByName(kSceneWindow);
        sceneWindow != nullptr && sceneWindow->DockId != 0) {
        ImGui::SetNextWindowDockID(sceneWindow->DockId, ImGuiCond_FirstUseEver);
    }
    bool open = true;
    const std::string title = std::format("{} (shader){}{}", entry->name, dirty ? " *" : "", windowId());
    if (ImGui::Begin(title.c_str(), &open)) {
        const float em = ImGui::GetFontSize();
        if (ImGui::Button("Save")) {
            if (auto ok = project->saveScript(m_id); !ok) app.notify(ok.error().message, true);
        }
        ui::explain("Save", "Writes this shader to disk. The Scene view and Play use unsaved changes too.",
                    "Ctrl+S saves everything");
        ImGui::SameLine();
        ImGui::BeginDisabled(!dirty);
        if (ImGui::Button("Revert")) {
            project->discardScriptBuffer(m_id);
            if (app.textures() != nullptr) app.textures()->forgetShader(m_id);
            if (auto disk = project->scriptText(m_id)) {
                m_text = disk.value();
                m_view->reload(m_text);
                m_compiled = shading::compile(m_text);
            }
        }
        ImGui::EndDisabled();
        ui::explain("Revert", "Puts the shader back as it is on disk.");
        ImGui::SameLine();
        if (ImGui::Button("Find")) m_view->openFind(false);
        ui::explain("Find and Replace", "Finds (and replaces) text in this shader.", "Ctrl+F, Ctrl+H");
        ImGui::SameLine();
        if (ImGui::Button(m_showLanguage ? "Hide Words" : "Words")) m_showLanguage = !m_showLanguage;
        ui::explain("Words", "The shader language's functions and values, beside the preview: double-click one to put "
                             "it in.");
        ImGui::SameLine();
        if (ImGui::Button("Guide")) app.openGuide("shaders");
        ui::explain("Guide", "Opens the guide to shaders (docs/shaders.md).");
        ImGui::SameLine();
        ImGui::TextDisabled("%s   Ln %d, Col %d", entry->path.c_str(), m_view->cursorLine(), m_view->cursorColumn());

        std::vector<CodeEditorView::Marker> markers;
        if (!m_compiled.ok() && m_compiled.error.line > 0) {
            markers.push_back({m_compiled.error.line, m_compiled.error.message, false});
        }
        m_view->setMarkers(std::move(markers));

        const float statusHeight = ImGui::GetFrameHeightWithSpacing() * 2.0f;
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float height = std::max(avail.y - statusHeight, ImGui::GetFrameHeight() * 4.0f);
        const float side = avail.x > em * 30.0f ? std::clamp(avail.x * 0.4f, em * 16.0f, em * 30.0f) : 0.0f;
        m_view->draw(app.monoFont(),
                     {side > 0.0f ? avail.x - side - ImGui::GetStyle().ItemSpacing.x : avail.x, height});
        if (m_view->takeChanged()) textChanged(app);
        if (side > 0.0f) {
            ImGui::SameLine();
            ImGui::BeginChild("side", {side, height}, ImGuiChildFlags_None);
            drawPreview(app);
            if (m_showLanguage) drawLanguage(app, std::max(ImGui::GetContentRegionAvail().y, em * 6.0f));
            ImGui::EndChild();
        }

        // What compiling found.
        ImGui::PushTextWrapPos(0.0f);
        if (!m_compiled.ok()) {
            ImGui::TextColored(ui::kErrorColor, "%s", m_compiled.error.describe().c_str());
            if (m_compiled.error.line > 0) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Go to line")) m_view->gotoLine(m_compiled.error.line);
            }
            ImGui::TextColored(ui::kDimColor, "Until it is fixed, sprites keep the last version that worked.");
        } else {
            const shading::Program& program = *m_compiled.program;
            std::string summary = std::format("Works: {} of {} steps", program.code.size(), shading::kMaxSteps);
            if (!program.params.empty()) {
                summary += ", params:";
                for (const auto& p : program.params)
                    summary += " " + p.name;
            }
            if (program.margin > 0) {
                summary += std::format(", {} pixel{} of margin", program.margin, program.margin == 1 ? "" : "s");
            }
            if (program.usesTime) summary += ", moves with time (worked out again every frame)";
            ImGui::TextColored(ui::kDimColor, "%s.", summary.c_str());
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    // Text changed by other paths (the smoke test) while the tab is not in front.
    if (m_view != nullptr && m_view->takeChanged()) textChanged(app);
    if (!open) close(app);
}

void ShaderEditorPanel::drawPreview(StudioApp& app) {
    auto* project = app.project();
    render::TextureCache* textures = app.textures();
    if (textures == nullptr) return;
    const float em = ImGui::GetFontSize();
    const float width = ImGui::GetContentRegionAvail().x; // inside the scroll bar

    // The picture to try the shader on.
    const auto* pictureEntry = project->asset(m_picture);
    ImGui::SetNextItemWidth(width - em * 5.5f);
    if (ImGui::BeginCombo("##picture", pictureEntry != nullptr ? pictureEntry->name.c_str() : "(no picture)")) {
        for (const auto& a : project->assets().entries()) {
            if (a.type != assets::AssetType::Texture) continue;
            if (ImGui::Selectable(a.name.c_str(), a.id == m_picture) && a.id != m_picture) {
                m_picture = a.id;
                m_frameRect = {};
            }
        }
        ImGui::EndCombo();
    }
    ui::tooltip("The picture the preview shows the shader on");
    ImGui::SameLine();
    if (ImGui::Button("Selected")) {
        const scene::Entity selected = app.primarySelection();
        const scene::Scene* scene = app.activeScene();
        const auto* sprite = scene != nullptr && !selected.isNull() && scene->isAlive(selected)
                                 ? scene->tryGet<scene::Sprite>(selected)
                                 : nullptr;
        if (sprite == nullptr || project->asset(sprite->texture) == nullptr) {
            app.notify("Select a sprite to see the shader on its picture", true);
        } else {
            m_picture = sprite->texture;
            m_frameRect = sprite->source;
            if (sprite->shader == m_id) m_settings = sprite->shaderParams;
        }
    }
    ui::tooltip("Show the selected sprite's picture (and its settings, if it uses this shader)");

    // Before and after, drawn by the engine.
    const Vec2i pictureSize = pictureEntry != nullptr ? app.renderer().textureSize(textures->get(m_picture)) : Vec2i{};
    const float previewHeight = std::clamp(width * 0.5f, em * 6.0f, em * 14.0f);
    const ImVec2 origin = ui::snapToPixel(ImGui::GetCursorScreenPos());
    ImGui::Dummy({width, previewHeight});
    if (pictureSize.x > 0 && pictureSize.y > 0) {
        const float dpi = std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.x);
        const Vec2i pixels{std::max(1, static_cast<int>(width * dpi)),
                           std::max(1, static_cast<int>(previewHeight * dpi))};
        if (m_target == render::kNoTexture || m_targetSize != pixels) {
            if (m_target != render::kNoTexture) app.renderer().destroyTexture(m_target);
            m_target = app.renderer().createRenderTarget(pixels);
            m_targetSize = pixels;
        }
        Rect frame = m_frameRect;
        if (frame.empty()) frame = {0, 0, static_cast<float>(pictureSize.x), static_cast<float>(pictureSize.y)};
        const float margin = m_compiled.ok() ? static_cast<float>(m_compiled.program->margin) : 0.0f;
        const float cellW = frame.w + 2.0f * margin;
        const float cellH = frame.h + 2.0f * margin;
        const float gap = std::max(4.0f, cellW * 0.25f);
        // Whole screen pixels per picture pixel when it fits, so pixel art stays even.
        float zoom = std::min(static_cast<float>(pixels.x) / (2.0f * cellW + 3.0f * gap),
                              static_cast<float>(pixels.y) / (cellH + 2.0f * gap));
        if (zoom >= 1.0f) zoom = std::floor(zoom);
        scene::Scene preview;
        const auto add = [&](const char* name, Vec2 at, bool shaded) {
            const scene::Entity e = preview.createEntity(name);
            preview.set(e, scene::Transform{at});
            scene::Sprite sprite;
            sprite.texture = m_picture;
            sprite.source = m_frameRect;
            sprite.size = {frame.w, frame.h};
            if (shaded) {
                sprite.shader = m_id;
                sprite.shaderParams = m_settings;
            }
            preview.set(e, sprite);
        };
        const Vec2 view{static_cast<float>(pixels.x) / zoom, static_cast<float>(pixels.y) / zoom};
        add("Before", {view.x * 0.5f - gap * 0.5f - cellW * 0.5f, view.y * 0.5f}, false);
        add("After", {view.x * 0.5f + gap * 0.5f + cellW * 0.5f, view.y * 0.5f}, true);
        render::Camera2D camera;
        camera.viewport = {static_cast<float>(pixels.x), static_cast<float>(pixels.y)};
        camera.zoom = zoom;
        camera.center = view * 0.5f;
        if (m_timeRuns) m_time += ImGui::GetIO().DeltaTime;
        render::SceneRenderOptions options;
        options.time = m_time;
        auto& renderer = app.renderer();
        renderer.setRenderTarget(m_target);
        renderer.beginFrame(kPreviewBackground);
        render::renderScene(preview, camera, renderer, *textures, options);
        renderer.setRenderTarget(render::kNoTexture);
        ui::addPixelImage(
            ImGui::GetWindowDrawList(), ui::textureId(app, m_target), origin,
            {origin.x + static_cast<float>(pixels.x) / dpi, origin.y + static_cast<float>(pixels.y) / dpi});
        ImGui::GetWindowDrawList()->AddText({origin.x + em * 0.4f, origin.y + em * 0.2f}, IM_COL32(200, 205, 215, 200),
                                            "as it is");
        const char* after = "with the shader";
        ImGui::GetWindowDrawList()->AddText(
            {origin.x + width - ImGui::CalcTextSize(after).x - em * 0.4f, origin.y + em * 0.2f},
            IM_COL32(200, 205, 215, 200), after);
    } else {
        ImGui::GetWindowDrawList()->AddText({origin.x + em * 0.4f, origin.y + em * 0.4f}, IM_COL32(200, 205, 215, 200),
                                            "Add a picture to the project to see the shader on it.");
    }

    // Time, for shaders that move.
    if (m_compiled.ok() && m_compiled.program->usesTime) {
        ImGui::Checkbox("Time runs", &m_timeRuns);
        ImGui::SameLine();
        float t = static_cast<float>(m_time);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::DragFloat("##time", &t, 0.02f, 0.0f, 1000.0f, "time %.2f s")) {
            m_time = t;
            m_timeRuns = false;
        }
    }

    // The params, for the preview only: a sprite's own settings are in Properties.
    if (m_compiled.ok() && !m_compiled.program->params.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Params, for the preview (each sprite sets its own in Properties):");
        ImGui::PopTextWrapPos();
        if (ImGui::BeginTable("params", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.35f);
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.65f);
            for (const shading::Param& param : m_compiled.program->params) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(param.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::PushID(param.name.c_str());
                auto values = shaderParamValue(param, m_settings);
                if (shaderParamWidget(param, values)) {
                    shading::setSetting(m_settings, param.name,
                                        std::span<const float>(values.data(), static_cast<std::size_t>(param.width)));
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (!m_settings.empty() && ImGui::SmallButton("Starting values")) m_settings.clear();
        ui::tooltip("Puts every param back to the value the shader gives it");
    }
}

void ShaderEditorPanel::drawLanguage(StudioApp& app, float height) {
    (void)app;
    ImGui::SeparatorText("Words of the language");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", "Search", &m_languageFilter);
    ImGui::BeginChild("words", {0, std::max(height - ImGui::GetFrameHeightWithSpacing() * 2.0f, 60.0f)},
                      ImGuiChildFlags_Borders);
    const auto list = [&](std::span<const shading::NameInfo> names, bool functions) {
        for (const shading::NameInfo& n : names) {
            if (!containsNoCase(n.name, m_languageFilter) && !containsNoCase(n.description, m_languageFilter)) continue;
            ImGui::PushID(n.name.data(), n.name.data() + n.name.size());
            ImGui::Selectable(std::string(n.signature).c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                editor::code::Completion snippet;
                snippet.label = std::string(n.name);
                snippet.insert = functions ? std::string(n.name) + "()" : std::string(n.name);
                snippet.cursorBack = functions ? 1 : 0;
                m_view->insertSnippet(snippet, false);
                m_view->focus();
            }
            ui::tooltip(std::string(n.description));
            ImGui::PopID();
        }
    };
    ImGui::TextDisabled("Values");
    list(shading::builtInValues(), false);
    ImGui::TextDisabled("Functions");
    list(shading::builtInFunctions(), true);
    ImGui::EndChild();
}

std::vector<std::uint8_t> ShaderEditorPanel::previewPixels(StudioApp& app, Vec2i& size) {
    size = {};
    std::vector<std::uint8_t> out;
    if (m_target == render::kNoTexture) return out;
    auto& renderer = app.renderer();
    renderer.setRenderTarget(m_target);
    SDL_Surface* surface = renderer.readPixels();
    renderer.setRenderTarget(render::kNoTexture);
    if (surface == nullptr) return out;
    SDL_Surface* rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(surface);
    if (rgba == nullptr) return out;
    size = {rgba->w, rgba->h};
    out.resize(static_cast<std::size_t>(rgba->w) * static_cast<std::size_t>(rgba->h) * 4);
    for (int y = 0; y < rgba->h; ++y) {
        const auto* row = static_cast<const std::uint8_t*>(rgba->pixels) + static_cast<std::ptrdiff_t>(y) * rgba->pitch;
        std::copy_n(row, static_cast<std::size_t>(rgba->w) * 4, out.data() + static_cast<std::size_t>(y * rgba->w) * 4);
    }
    SDL_DestroySurface(rgba);
    return out;
}

} // namespace px::studio
