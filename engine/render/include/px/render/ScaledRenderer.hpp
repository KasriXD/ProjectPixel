#pragma once

#include "px/render/Renderer2D.hpp"

// Draws through another renderer with everything `factor` times larger: the
// player's HUD and menus lay themselves out in "UI pixels" and this turns them
// into game pixels (docs/input-devices.md#text-size). Outlines get thicker with
// the factor, so a menu looks the same at every size.
namespace px::render {

class ScaledRenderer final : public IRenderer2D {
public:
    explicit ScaledRenderer(IRenderer2D& target, float factor = 1.0f) : m_target(target), m_factor(factor) {}

    void setFactor(float factor) { m_factor = factor > 0.0f ? factor : 1.0f; }
    [[nodiscard]] float factor() const { return m_factor; }
    [[nodiscard]] IRenderer2D& target() { return m_target; }
    // A UI pixel position or rectangle in game pixels.
    [[nodiscard]] Vec2 toGame(Vec2 p) const { return {p.x * m_factor, p.y * m_factor}; }
    [[nodiscard]] Rect toGame(const Rect& r) const { return {r.x * m_factor, r.y * m_factor, r.w * m_factor, r.h * m_factor}; }
    // A game pixel position in UI pixels (touches, the mouse).
    [[nodiscard]] Vec2 fromGame(Vec2 p) const { return {p.x / m_factor, p.y / m_factor}; }
    [[nodiscard]] Rect fromGame(const Rect& r) const {
        return {r.x / m_factor, r.y / m_factor, r.w / m_factor, r.h / m_factor};
    }

    [[nodiscard]] TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override {
        return m_target.createTexture(image, filter);
    }
    void destroyTexture(TextureHandle texture) override { m_target.destroyTexture(texture); }
    [[nodiscard]] Vec2i textureSize(TextureHandle texture) const override { return m_target.textureSize(texture); }
    void beginFrame(Color clearColor) override { m_target.beginFrame(clearColor); }
    void endFrame() override { m_target.endFrame(); }
    void drawSprite(const SpriteDraw& draw) override;
    void fillRect(const Rect& rect, Color color) override { m_target.fillRect(toGame(rect), color); }
    void fillRectAdditive(const Rect& rect, Color color) override { m_target.fillRectAdditive(toGame(rect), color); }
    void drawRect(const Rect& rect, Color color) override;
    void drawDebugText(Vec2 position, std::string_view text, Color color) override;
    void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) override;
    // Lights, in the target's pixels (Studio draws a game at its screen's pixels this way).
    bool beginLights(Vec2 size, Color ambient, float detail) override {
        return m_target.beginLights(toGame(size), ambient, detail);
    }
    void drawLight(Vec2 centre, float radius, Color color) override {
        m_target.drawLight(toGame(centre), radius * m_factor, color);
    }
    void endLights() override { m_target.endLights(); }
    [[nodiscard]] bool canLight() const override { return m_target.canLight(); }
    // Shadows and light cells (docs/lighting.md), in the target's pixels too.
    void drawTriangles(TextureHandle texture, std::span<const GeometryVertex> corners, BlendMode blend) override;
    bool beginLightCells(Vec2 size) override { return m_target.beginLightCells(toGame(size)); }
    void endLightCells() override { m_target.endLightCells(); }
    void addLightCell(const Rect& cell, Vec2 at) override { m_target.addLightCell(toGame(cell), toGame(at)); }
    [[nodiscard]] bool canShadeNormals() const override { return m_target.canShadeNormals(); }
    bool beginNormals() override { return m_target.beginNormals(); }
    void endNormals() override { m_target.endNormals(); }
    void shadeLightCell(const Rect& cell, Vec2 at, const LightShade& shade) override {
        LightShade scaled = shade;
        scaled.at = toGame(shade.at);
        scaled.height = shade.height * m_factor;
        m_target.shadeLightCell(toGame(cell), toGame(at), scaled);
    }
    [[nodiscard]] bool canKeepLights() const override { return m_target.canKeepLights(); }
    void keepLights() override { m_target.keepLights(); }
    void applyLights() override { m_target.applyLights(); }
    bool beginLitLayers() override { return m_target.beginLitLayers(); }
    void endLitLayers() override { m_target.endLitLayers(); }
    void setClip(std::optional<Rect> area) override {
        m_target.setClip(area ? std::optional<Rect>(toGame(*area)) : std::nullopt);
    }
    [[nodiscard]] TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter filter) override {
        return m_target.createMaterialTexture(size, filter);
    }
    void updateTexture(TextureHandle texture, const assets::Image& image) override {
        m_target.updateTexture(texture, image);
    }
    [[nodiscard]] bool bakesOnGpu() const override { return m_target.bakesOnGpu(); }
    void bakeMaterial(const MaterialBake& bake) override { m_target.bakeMaterial(bake); }
    // Effects' game pixels are `factor` of the target's drawing units.
    bool beginEffects(Color clear) override { return m_target.beginEffects(clear); }
    void endEffects(const EffectChain& chain) override;
    [[nodiscard]] bool canDrawEffects() const override { return m_target.canDrawEffects(); }
    [[nodiscard]] bool effectsOnGpu() const override { return m_target.effectsOnGpu(); }

private:
    IRenderer2D& m_target;
    float m_factor = 1.0f;
};

} // namespace px::render
