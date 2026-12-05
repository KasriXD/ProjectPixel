#include "px/render/ShapeTextures.hpp"

#include <algorithm>
#include <cmath>

namespace px::render {

namespace {
// Coverage of a pixel by the band [inner, outer] of distances from the centre,
// with a one-pixel soft edge (smooth when scaled with linear filtering).
assets::Image band(int size, float inner, float outer) {
    assets::Image image;
    image.width = size;
    image.height = size;
    image.pixels.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4, 255);
    const float c = static_cast<float>(size) * 0.5f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - c;
            const float dy = static_cast<float>(y) + 0.5f - c;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float a = std::clamp(outer - d + 0.5f, 0.0f, 1.0f) *
                            (inner <= 0.0f ? 1.0f : std::clamp(d - inner + 0.5f, 0.0f, 1.0f));
            image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)) * 4 +
                         3] = static_cast<std::uint8_t>(std::lround(a * 255.0f));
        }
    }
    return image;
}
} // namespace

assets::Image makeDiscImage(int size) { return band(size, 0.0f, static_cast<float>(size) * 0.5f - 1.0f); }

assets::Image makeRingImage(int size, float thickness) {
    const float outer = static_cast<float>(size) * 0.5f - 1.0f;
    return band(size, outer * (1.0f - std::clamp(thickness, 0.01f, 1.0f)), outer);
}

ShapeTextures::ShapeTextures(IRenderer2D& renderer) : m_renderer(renderer) {
    m_disc = m_renderer.createTexture(makeDiscImage(128), assets::TextureFilter::Linear);
    m_ring = m_renderer.createTexture(makeRingImage(128, 0.06f), assets::TextureFilter::Linear);
}

ShapeTextures::~ShapeTextures() {
    if (m_disc != kNoTexture) m_renderer.destroyTexture(m_disc);
    if (m_ring != kNoTexture) m_renderer.destroyTexture(m_ring);
}

void ShapeTextures::circle(Vec2 centre, float radius, Color fill, Color outline) const {
    const Rect dest{centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f};
    if (fill.a > 0 && m_disc != kNoTexture) {
        SpriteDraw d;
        d.texture = m_disc;
        d.dest = dest;
        d.tint = fill;
        m_renderer.drawSprite(d);
    }
    if (outline.a > 0 && m_ring != kNoTexture) {
        SpriteDraw d;
        d.texture = m_ring;
        d.dest = dest;
        d.tint = outline;
        m_renderer.drawSprite(d);
    }
}

} // namespace px::render
