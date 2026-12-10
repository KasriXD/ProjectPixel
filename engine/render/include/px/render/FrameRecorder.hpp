#pragma once

#include "px/render/Renderer2D.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

// Records a frame's drawing instead of drawing it, so the player can tell
// whether anything on the screen changed (docs/performance.md#nothing-moves):
// a frame like the last one shown is not drawn again, which saves the
// phone's graphics chip and battery. Textures are made by the real renderer
// straight away; only drawing is recorded.
namespace px::render {

class FrameRecorder final : public IRenderer2D {
public:
    explicit FrameRecorder(IRenderer2D& target) : m_target(target) {}

    [[nodiscard]] IRenderer2D& target() { return m_target; }
    // True when this frame draws exactly what the last replayed one drew.
    [[nodiscard]] bool sameAsShown() const { return m_shown && m_current == m_last; }
    // Draws the recorded frame on the real renderer (from its beginFrame;
    // the caller ends the frame) and remembers it as the one shown. Without
    // `effects`, screen effects are left out (the pictures go straight to
    // the screen): test runs work them out for the frame they keep only.
    void replay(bool effects = true);
    // The next frame counts as changed (the window was uncovered, resized...).
    void forget() { m_shown = false; }
    [[nodiscard]] std::size_t recordedBytes() const { return m_current.size(); }

    [[nodiscard]] TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override {
        return m_target.createTexture(image, filter);
    }
    void destroyTexture(TextureHandle texture) override;
    [[nodiscard]] Vec2i textureSize(TextureHandle texture) const override { return m_target.textureSize(texture); }
    void beginFrame(Color clearColor) override;
    void drawSprite(const SpriteDraw& draw) override;
    void fillRect(const Rect& rect, Color color) override;
    void fillRectAdditive(const Rect& rect, Color color) override;
    void drawRect(const Rect& rect, Color color) override;
    void drawDebugText(Vec2 position, std::string_view text, Color color) override;
    void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) override;
    void endFrame() override {}
    bool beginLights(Vec2 size, Color ambient, float detail) override;
    void drawLight(Vec2 centre, float radius, Color color) override;
    void endLights() override;
    [[nodiscard]] bool canLight() const override { return m_target.canLight(); }
    // Shadows, light cells and layers the darkness does not cover (docs/lighting.md).
    void drawTriangles(TextureHandle texture, std::span<const GeometryVertex> corners, BlendMode blend) override;
    bool beginLightCells(Vec2 size) override;
    void endLightCells() override;
    void addLightCell(const Rect& cell, Vec2 at) override;
    [[nodiscard]] bool canShadeNormals() const override { return m_target.canShadeNormals(); }
    bool beginNormals() override;
    void endNormals() override;
    void shadeLightCell(const Rect& cell, Vec2 at, const LightShade& shade) override;
    [[nodiscard]] bool canKeepLights() const override { return m_target.canKeepLights(); }
    void keepLights() override;
    void applyLights() override;
    bool beginLitLayers() override;
    void endLitLayers() override;
    void setClip(std::optional<Rect> area) override;
    [[nodiscard]] TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter filter) override {
        return m_target.createMaterialTexture(size, filter);
    }
    // A texture changed outside the recorded drawing: the next frame is drawn.
    void updateTexture(TextureHandle texture, const assets::Image& image) override {
        m_shown = false;
        m_target.updateTexture(texture, image);
    }
    [[nodiscard]] bool bakesOnGpu() const override { return m_target.bakesOnGpu(); }
    // Recorded in order with the drawing; compared by what it would make.
    void bakeMaterial(const MaterialBake& bake) override;
    // Recorded in order with the drawing; compared by the effects' settings
    // (and the time, for effects that move).
    bool beginEffects(Color clear) override;
    void endEffects(const EffectChain& chain) override;
    [[nodiscard]] bool canDrawEffects() const override { return m_target.canDrawEffects(); }
    [[nodiscard]] bool effectsOnGpu() const override { return m_target.effectsOnGpu(); }

private:
    enum class Op : std::uint8_t {
        Begin,
        Sprite,
        Fill,
        FillAdd,
        Outline,
        Text,
        TextScaled,
        Lights,
        Light,
        EndLights,
        Clip,
        NoClip,
        Bake,
        Effects,
        EndEffects,
        Triangles,
        LightCells,
        EndLightCells,
        AddLightCell,
        KeepLights,
        ApplyLights,
        LitLayers,
        EndLitLayers,
        Normals,
        EndNormals,
        ShadeCell
    };
    void op(Op o) { m_current.push_back(static_cast<std::uint8_t>(o)); }
    void put(float v);
    void put(std::uint32_t v);
    void put(Color c);
    void put(const Rect& r);
    void put(Vec2 v) {
        put(v.x);
        put(v.y);
    }
    void put(std::string_view s);

    IRenderer2D& m_target;
    std::vector<std::uint8_t> m_current;
    std::vector<std::uint8_t> m_last;
    std::vector<MaterialBake> m_bakes; // this frame's, by their number in the recording
    std::vector<EffectChain> m_chains; // this frame's screen effects, by their number
    bool m_shown = false;
};

} // namespace px::render
