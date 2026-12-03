#include "Icons.hpp"

#include "StudioFiles.hpp"
#include "Theme.hpp"
#include "UiHelpers.hpp"

#include "px/assets/Image.hpp"
#include "px/core/Log.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <sstream>

namespace px::studio {

bool Icons::load(render::IRenderer2D& renderer) {
    const auto png = embedded::findStudioFile("icons.png");
    const auto names = embedded::findStudioFile("icons.txt");
    if (!png || !names) return false;
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(png->content.data()),
                                              png->content.size());
    auto image = assets::decodeImage(bytes, "icons.png");
    if (!image) {
        log::warn("Studio's icons could not be read: {}", image.error().message);
        return false;
    }
    m_texture = renderer.createTexture(image.value(), assets::TextureFilter::Nearest);
    if (m_texture == render::kNoTexture) return false;
    // Which icons have no colour of their own.
    const assets::Image& img = image.value();
    const int columns = img.width / 16;
    const int count = columns * (img.height / 16);
    m_mono.assign(static_cast<std::size_t>(count), true);
    for (int i = 0; i < count; ++i) {
        const int ox = (i % columns) * 16;
        const int oy = (i / columns) * 16;
        for (int y = 0; y < 16 && m_mono[static_cast<std::size_t>(i)]; ++y) {
            for (int x = 0; x < 16; ++x) {
                const std::uint8_t* p = &img.pixels[static_cast<std::size_t>(((oy + y) * img.width + ox + x) * 4)];
                if (p[3] == 0) continue;
                if (std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]}) > 24) {
                    m_mono[static_cast<std::size_t>(i)] = false;
                    break;
                }
            }
        }
    }
    m_sheetSize = {static_cast<float>(image.value().width), static_cast<float>(image.value().height)};
    m_columns = image.value().width / 16;
    std::istringstream lines{std::string(names->content)};
    std::string line;
    int index = 0;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        m_index.emplace(line, index++);
    }
    return true;
}

void Icons::release(render::IRenderer2D& renderer) {
    if (m_texture != render::kNoTexture) renderer.destroyTexture(m_texture);
    m_texture = render::kNoTexture;
    m_index.clear();
}

bool Icons::has(std::string_view name) const { return m_index.contains(std::string(name)); }

void Icons::draw(ImDrawList* dl, ImTextureID texture, std::string_view name, ImVec2 a, ImVec2 b, ImU32 tint) const {
    const auto it = m_index.find(std::string(name));
    if (it == m_index.end() || m_texture == render::kNoTexture || m_columns <= 0) return;
    const float x = static_cast<float>((it->second % m_columns) * 16);
    const float y = static_cast<float>((it->second / m_columns) * 16);
    // Whole screen pixels per icon pixel, centred in [a, b].
    const float fb = std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.x);
    const float want = std::min(b.x - a.x, b.y - a.y) * fb / 16.0f;
    const float size = (want >= 1.0f ? std::max(1.0f, std::round(want)) : want) * 16.0f / fb;
    const ImVec2 p{(a.x + b.x - size) * 0.5f, (a.y + b.y - size) * 0.5f};
    // White and grey icons would vanish on a light theme: drawn in its text colour there.
    if (ui::currentTheme() == ui::Theme::Light && static_cast<std::size_t>(it->second) < m_mono.size() &&
        m_mono[static_cast<std::size_t>(it->second)]) {
        const ImU32 alpha = tint & IM_COL32_A_MASK;
        tint = (ui::palette().text & ~IM_COL32_A_MASK) | alpha;
    }
    ui::addPixelImage(dl, texture, p, {p.x + size, p.y + size}, {x / m_sheetSize.x, y / m_sheetSize.y},
                      {(x + 16.0f) / m_sheetSize.x, (y + 16.0f) / m_sheetSize.y}, tint);
}

} // namespace px::studio
