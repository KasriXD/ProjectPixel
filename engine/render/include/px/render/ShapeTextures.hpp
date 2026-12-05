#pragma once

#include "px/assets/Image.hpp"
#include "px/render/Renderer2D.hpp"

namespace px::render {

// Smooth white shapes for drawing round things with sprites (the touch
// controls, docs/input-devices.md#touch-controls): tinted and scaled when drawn.
[[nodiscard]] assets::Image makeDiscImage(int size);
// A ring `thickness` (0..1 of the radius) wide.
[[nodiscard]] assets::Image makeRingImage(int size, float thickness);

class ShapeTextures {
public:
    explicit ShapeTextures(IRenderer2D& renderer);
    ~ShapeTextures();
    ShapeTextures(const ShapeTextures&) = delete;
    ShapeTextures& operator=(const ShapeTextures&) = delete;

    [[nodiscard]] TextureHandle disc() const { return m_disc; }
    [[nodiscard]] TextureHandle ring() const { return m_ring; }
    // Draws a circle (filled, then outlined) centred at `centre`.
    void circle(Vec2 centre, float radius, Color fill, Color outline) const;

private:
    IRenderer2D& m_renderer;
    TextureHandle m_disc = kNoTexture;
    TextureHandle m_ring = kNoTexture;
};

} // namespace px::render
