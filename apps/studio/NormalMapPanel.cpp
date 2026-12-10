// The Normal Map window (docs/lighting.md#normal-maps): guesses a normal map
// for a picture, shows it and the picture lit by a light that follows the
// mouse, and saves it next to the picture.
#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/assets/AssetRegistry.hpp"
#include "px/core/Log.hpp"
#include "px/editor/EditorProject.hpp"
#include "px/editor/Library.hpp"
#include "px/scene/Components.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace px::studio {

namespace {

// The picture lit from `light` (0 to 1 across it, `height` its sizes above
// it), as the game lights it: the normal map's direction against the way to
// the light, over a dim ambient.
assets::Image litPreview(const assets::Image& picture, const assets::Image& normals, Vec2 light, float height) {
    assets::Image out = picture;
    if (normals.width != picture.width || normals.height != picture.height) return out;
    const float w = static_cast<float>(picture.width);
    const float h = static_cast<float>(picture.height);
    const float lx = light.x * w;
    const float ly = light.y * h;
    const float lz = height * std::max(w, h);
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            const std::size_t i =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x)) *
                4u;
            const auto n = assets::normalOf(normals.pixels[i], normals.pixels[i + 1], normals.pixels[i + 2]);
            const float tx = lx - (static_cast<float>(x) + 0.5f);
            const float ty = ly - (static_cast<float>(y) + 0.5f);
            const float length = std::sqrt(tx * tx + ty * ty + lz * lz);
            const float f = length > 0.0f ? std::max(0.0f, (n[0] * tx + n[1] * ty + n[2] * lz) / length) : 1.0f;
            const float k = 0.2f + 0.8f * f;
            for (int c = 0; c < 3; ++c) {
                out.pixels[i + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(
                    std::clamp(static_cast<float>(picture.pixels[i + static_cast<std::size_t>(c)]) * k, 0.0f, 255.0f));
            }
        }
    }
    return out;
}

} // namespace

void NormalMapPanel::open(StudioApp& app, assets::AssetId picture, scene::Entity target) {
    if (m_open && m_picture != picture) close(app);
    m_open = true;
    m_picture = picture;
    m_target = target;
    m_made = {};
    m_error.clear();
    m_image = {};
    m_stale = true;
    m_settings.tileWidth = 0;
    m_settings.tileHeight = 0;
    // A sprite that has a normal map already: made again into it. A tilemap's
    // tiles each on their own.
    if (auto* doc = app.document(); doc != nullptr && !target.isNull() && doc->scene().isAlive(target)) {
        if (const auto* sprite = doc->scene().tryGet<scene::Sprite>(target)) m_made = sprite->normalMap;
        if (const auto* map = doc->scene().tryGet<scene::Tilemap>(target)) {
            m_made = map->normalMap;
            const int detail = app.project() != nullptr ? app.project()->manifest().assets.detailOf(picture) : 1;
            m_settings.tileWidth = static_cast<int>(std::lround(map->tileSize.x)) * std::max(detail, 1);
            m_settings.tileHeight = static_cast<int>(std::lround(map->tileSize.y)) * std::max(detail, 1);
        }
    }
    ImGui::SetWindowFocus(windowId());
}

void NormalMapPanel::close(StudioApp& app) {
    freeTextures(app);
    m_open = false;
    m_image = {};
    m_normals = {};
}

void NormalMapPanel::freeTextures(StudioApp& app) {
    if (m_mapTexture != 0) app.renderer().destroyTexture(m_mapTexture);
    if (m_litTexture != 0) app.renderer().destroyTexture(m_litTexture);
    m_mapTexture = 0;
    m_litTexture = 0;
}

void NormalMapPanel::refresh(StudioApp& app) {
    auto* project = app.project();
    if (project == nullptr) return;
    if (m_image.pixels.empty()) {
        const auto* entry = project->manifest().assets.find(m_picture);
        if (entry == nullptr || entry->type != assets::AssetType::Texture) {
            m_error = "Choose a picture (right-click it in Assets)";
            return;
        }
        auto bytes = project->files().readBinary(entry->path);
        auto image = bytes ? assets::decodeImage(bytes.value(), entry->name) : Result<assets::Image>(bytes.error());
        if (!image) {
            m_error = image.error().message;
            return;
        }
        m_image = std::move(image.value());
        m_error.clear();
    }
    if (m_stale) {
        m_normals = assets::makeNormalMap(m_image, m_settings);
        if (m_mapTexture != 0) app.renderer().destroyTexture(m_mapTexture);
        m_mapTexture = app.renderer().createTexture(m_normals, assets::TextureFilter::Nearest);
        m_litFor = {-1.0f, -1.0f};
        m_stale = false;
    }
    if (m_litFor.x != m_light.x || m_litFor.y != m_light.y) {
        if (m_litTexture != 0) app.renderer().destroyTexture(m_litTexture);
        m_litTexture = app.renderer().createTexture(litPreview(m_image, m_normals, m_light, m_lightHeight),
                                                    assets::TextureFilter::Nearest);
        m_litFor = m_light;
    }
}

assets::AssetId NormalMapPanel::make(StudioApp& app) {
    auto* project = app.project();
    if (project == nullptr) return {};
    auto made = project->makeNormalMap(m_picture, m_settings, m_made);
    if (!made) {
        app.notify(made.error().message, true);
        return {};
    }
    const bool again = made.value() == m_made;
    m_made = made.value();
    app.assetsChanged();
    std::string said = again ? "Normal map made again" : "Normal map made";
    if (auto* doc = app.document(); doc != nullptr && !m_target.isNull() && doc->scene().isAlive(m_target)) {
        if (auto set = editor::setNormalMap(*doc, m_target, m_made); !set) {
            app.notify(set.error().message, true);
        } else {
            said += std::format(" and given to '{}'", doc->scene().get<scene::EntityInfo>(m_target).name);
        }
    }
    app.notify(said + ". Things with it follow the lights' direction in dark scenes.");
    return m_made;
}

void NormalMapPanel::draw(StudioApp& app) {
    if (!m_open) return;
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 32.0f, ImGui::GetFontSize() * 38.0f}, ImGuiCond_FirstUseEver);
    bool open = true;
    if (!ImGui::Begin(windowId(), &open)) {
        ImGui::End();
        if (!open) close(app);
        return;
    }
    refresh(app);
    auto* project = app.project();
    const auto* entry = project != nullptr ? project->manifest().assets.find(m_picture) : nullptr;
    ImGui::TextWrapped("A normal map says which way each pixel of '%s' faces, so lights in a dark scene light its "
                       "near side and leave the far side dim. Studio guesses one from the picture's outline and "
                       "light and dark parts.",
                       entry != nullptr ? entry->name.c_str() : "?");
    if (!m_error.empty()) {
        ImGui::TextColored({1.0f, 0.45f, 0.4f, 1.0f}, "%s", m_error.c_str());
        ImGui::End();
        if (!open) close(app);
        return;
    }
    bool changed = false;
    changed |= ImGui::SliderFloat("Strength", &m_settings.strength, 0.1f, 10.0f, "%.1f");
    ui::tooltip("How steep the slopes are: higher makes the light's side brighter and the other side darker.");
    changed |= ImGui::SliderFloat("Rounded edges", &m_settings.bevel, 0.0f, 32.0f, "%.0f pixels");
    ui::tooltip("Picture pixels the outline rounds off over (0: flat to the edge).");
    changed |= ImGui::SliderFloat("Bumps", &m_settings.bumps, 0.0f, 1.0f, "%.2f");
    ui::tooltip("How much the picture's light parts stand out from its dark parts.");
    changed |= ImGui::Checkbox("Dark parts stand out", &m_settings.invert);
    changed |= ImGui::SliderInt("Smoothing", &m_settings.smoothing, 0, 4);
    ui::tooltip("Softens the guessed shape (for detailed or noisy pictures).");
    bool tiles = m_settings.tileWidth > 0;
    if (ImGui::Checkbox("Tiles", &tiles)) {
        m_settings.tileWidth = tiles ? 16 : 0;
        m_settings.tileHeight = tiles ? 16 : 0;
        changed = true;
    }
    ui::tooltip("A tileset: each tile on its own, its edges joining the opposite ones so tiles side by side show "
                "no seams.");
    if (tiles) {
        int size[2] = {m_settings.tileWidth, m_settings.tileHeight};
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        if (ImGui::InputInt2("Tile size", size)) {
            m_settings.tileWidth = std::clamp(size[0], 1, 4096);
            m_settings.tileHeight = std::clamp(size[1], 1, 4096);
            changed = true;
        }
        ui::tooltip("In picture pixels.");
    }
    if (changed) {
        m_settings.strength = std::clamp(m_settings.strength, 0.1f, 10.0f);
        m_settings.bevel = std::clamp(m_settings.bevel, 0.0f, 32.0f);
        m_settings.bumps = std::clamp(m_settings.bumps, 0.0f, 1.0f);
        m_settings.smoothing = std::clamp(m_settings.smoothing, 0, 4);
        m_stale = true;
    }
    ImGui::SliderFloat("Light height", &m_lightHeight, 0.05f, 2.0f, "%.2f");
    if (ImGui::IsItemEdited()) m_litFor = {-1.0f, -1.0f};

    const bool hasTarget = app.document() != nullptr && !m_target.isNull() && app.document()->scene().isAlive(m_target);
    const std::string label = m_made.isNil() ? std::string("Make") : std::string("Make Again");
    if (ImGui::Button(label.c_str()) && !app.playing()) (void)make(app);
    ui::tooltip(hasTarget
                    ? "Saves the normal map next to the picture and gives it to the selected thing."
                    : "Saves the normal map next to the picture. Give it to a sprite in Properties (Normal Map).");

    // The map and the lit picture, as large as fits, by whole steps for pixel art.
    if (m_mapTexture != 0 && m_litTexture != 0 && m_image.width > 0 && m_image.height > 0) {
        const float room = std::max(32.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2.0f);
        float scale = std::min(room / static_cast<float>(m_image.width), room / static_cast<float>(m_image.height));
        if (scale >= 1.0f) scale = std::floor(scale);
        const ImVec2 size{static_cast<float>(m_image.width) * scale, static_cast<float>(m_image.height) * scale};
        // Hard pixels (Dear ImGui's own Image smooths a picture it enlarges).
        const auto pixelImage = [&](unsigned int texture) {
            ImGui::Dummy(size);
            ui::addPixelImage(ImGui::GetWindowDrawList(), ui::textureId(app, texture), ImGui::GetItemRectMin(),
                              ImGui::GetItemRectMax());
        };
        pixelImage(m_mapTexture);
        ui::tooltip("The normal map: red faces right, green faces up, blue faces you.");
        ImGui::SameLine();
        pixelImage(m_litTexture);
        if (ImGui::IsItemHovered()) {
            const ImVec2 min = ImGui::GetItemRectMin();
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            m_light = {std::clamp((mouse.x - min.x) / size.x, -0.5f, 1.5f),
                       std::clamp((mouse.y - min.y) / size.y, -0.5f, 1.5f)};
        }
        ui::tooltip("The picture lit by a light: move the mouse over it to move the light.");
    }

    ImGui::End();
    if (!open) close(app);
}

} // namespace px::studio
