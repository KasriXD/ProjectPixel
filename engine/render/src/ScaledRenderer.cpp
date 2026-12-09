#include "px/render/ScaledRenderer.hpp"

#include <vector>

namespace px::render {

void ScaledRenderer::drawSprite(const SpriteDraw& draw) {
    SpriteDraw scaled = draw;
    scaled.dest = toGame(draw.dest);
    m_target.drawSprite(scaled);
}

void ScaledRenderer::drawRect(const Rect& rect, Color color) {
    if (m_factor == 1.0f) {
        m_target.drawRect(rect, color);
        return;
    }
    // Four bars one UI pixel thick (the target's own outline would be one game pixel).
    const Rect r = toGame(rect);
    const float t = m_factor;
    if (r.w <= 2.0f * t || r.h <= 2.0f * t) {
        m_target.fillRect(r, color);
        return;
    }
    m_target.fillRect({r.x, r.y, r.w, t}, color);
    m_target.fillRect({r.x, r.y + r.h - t, r.w, t}, color);
    m_target.fillRect({r.x, r.y + t, t, r.h - 2.0f * t}, color);
    m_target.fillRect({r.x + r.w - t, r.y + t, t, r.h - 2.0f * t}, color);
}

void ScaledRenderer::drawDebugText(Vec2 position, std::string_view text, Color color) {
    if (m_factor == 1.0f) {
        m_target.drawDebugText(position, text, color);
    } else {
        m_target.drawDebugTextScaled(toGame(position), text, color, m_factor);
    }
}

void ScaledRenderer::drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) {
    m_target.drawDebugTextScaled(toGame(position), text, color, scale * m_factor);
}

void ScaledRenderer::drawTriangles(TextureHandle texture, std::span<const GeometryVertex> corners, BlendMode blend) {
    if (m_factor == 1.0f) {
        m_target.drawTriangles(texture, corners, blend);
        return;
    }
    std::vector<GeometryVertex> scaled(corners.begin(), corners.end());
    for (GeometryVertex& v : scaled)
        v.position = toGame(v.position);
    m_target.drawTriangles(texture, scaled, blend);
}

void ScaledRenderer::endEffects(const EffectChain& chain) {
    if (m_factor == 1.0f) {
        m_target.endEffects(chain);
        return;
    }
    EffectChain scaled = chain;
    scaled.gamePixel = chain.gamePixel * m_factor;
    m_target.endEffects(scaled);
}

} // namespace px::render
