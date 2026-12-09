#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/assets/Image.hpp"
#include "px/core/Color.hpp"
#include "px/core/Math.hpp"
#include "px/render/ScreenEffects.hpp"
#include "px/shading/Shader.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace px::render {

using TextureHandle = std::uint32_t;
inline constexpr TextureHandle kNoTexture = 0;

// How a picture is laid over what is already drawn (docs/shaders.md#blend-modes).
// Normal covers it (by the picture's see-through-ness); Add adds its colours
// (glows, fire, light); Multiply darkens by them (shadows, tinted glass).
enum class BlendMode : std::uint8_t { Normal, Add, Multiply };

// One textured quad in screen space (virtual-resolution pixels).
struct SpriteDraw {
    TextureHandle texture = kNoTexture;
    Rect source{};           // texels; empty = whole texture
    Rect dest{};             // screen pixels
    float rotation = 0.0f;   // degrees clockwise around `pivot`
    Vec2 pivot{0.5f, 0.5f};  // normalized point within dest
    bool flipX = false;
    bool flipY = false;
    Color tint = colors::white;
    BlendMode blend = BlendMode::Normal;
    // A pixel-art (nearest) picture with soft edges between its pixels where
    // they fall between the screen's: smooth when it turns, grows or sits
    // between screen pixels, still sharp where it does not
    // (docs/smooth-movement.md#pixel-art). Smooth pictures ignore it.
    bool smoothPixels = false;
};

// A picture worked out by a shader (docs/shaders.md): `program` run over the
// frame of `source`, written into `target` (made by createMaterialTexture,
// frame + 2 * margin pixels). `image` holds `source`'s pixels for renderers
// that run the shader on the processor (none when bakesOnGpu()).
struct MaterialBake {
    TextureHandle target = kNoTexture;
    TextureHandle source = kNoTexture;
    const assets::Image* image = nullptr;
    std::shared_ptr<const shading::Program> program;
    shading::BakeSettings settings;
};

// Minimal 2D renderer interface. Everything above this interface (scene
// extraction, camera math, HUD) is backend-independent; backends only draw
// what they are given. Coordinates are virtual-resolution pixels; the backend
// handles scaling to the real window.
//
class IRenderer2D {
public:
    virtual ~IRenderer2D() = default;

    [[nodiscard]] virtual TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) = 0;
    virtual void destroyTexture(TextureHandle texture) = 0;
    [[nodiscard]] virtual Vec2i textureSize(TextureHandle texture) const = 0;

    virtual void beginFrame(Color clearColor) = 0;
    virtual void drawSprite(const SpriteDraw& draw) = 0;
    virtual void fillRect(const Rect& rect, Color color) = 0;
    // A rectangle whose colour adds to what is there (particles that glow).
    virtual void fillRectAdditive(const Rect& rect, Color color) { fillRect(rect, color); }
    virtual void drawRect(const Rect& rect, Color color) = 0; // 1-pixel outline
    // Fixed 8x8 debug font, ASCII only. Not the final text system.
    virtual void drawDebugText(Vec2 position, std::string_view text, Color color) = 0;
    // The same font `scale` times larger (letters scale * 8 pixels tall), for
    // the player's text on large screens (docs/input-devices.md#text-size).
    // Renderers that cannot scale draw it at its own size.
    virtual void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float /*scale*/) {
        drawDebugText(position, text, color);
    }
    virtual void endFrame() = 0;

    // Lighting (docs/effects.md#lighting): beginLights starts a light map of `size`
    // filled with `ambient`; drawLight adds a soft round light; endLights multiplies
    // the map over what was drawn. Renderers that cannot answer false and skip it.
    virtual bool beginLights(Vec2 /*size*/, Color /*ambient*/) { return false; }
    virtual void drawLight(Vec2 /*centre*/, float /*radius*/, Color /*color*/) {}
    virtual void endLights() {}
    // Whether beginLights would work now (a renderer that records frames to
    // draw them later asks the real one).
    [[nodiscard]] virtual bool canLight() const { return false; }

    // Several cameras (docs/cameras.md): drawing after setClip(area) lands
    // only inside `area` (screen pixels, rounded to whole ones) until
    // setClip(std::nullopt). Lights' darkness too. The clear in beginFrame
    // ignores it. Renderers that cannot clip draw everywhere.
    virtual void setClip(std::optional<Rect> /*area*/) {}

    // Materials (docs/shaders.md): a texture a shader's picture is written
    // into (no smaller copies: kNoTexture where the renderer has none), and
    // the bake itself, in drawing order (drawing before it sees the picture
    // it had, drawing after it the new one). The default runs the shader on
    // the processor and sends the picture with updateTexture.
    [[nodiscard]] virtual TextureHandle createMaterialTexture(Vec2i /*size*/, assets::TextureFilter /*filter*/) {
        return kNoTexture;
    }
    virtual void updateTexture(TextureHandle /*texture*/, const assets::Image& /*image*/) {}
    // Whether bakeMaterial runs on the graphics chip (and needs no `image`).
    [[nodiscard]] virtual bool bakesOnGpu() const { return false; }
    virtual void bakeMaterial(const MaterialBake& bake);

    // Screen effects (docs/screen-effects.md): after beginEffects(clear),
    // drawing goes to a picture of the whole game area (filled with `clear`)
    // instead; endEffects(chain) works the effects out on it and draws the
    // result where the drawing would have gone. They can nest (effects on the
    // world inside effects that also cover the screen items). Renderers that
    // cannot answer false and draw as usual.
    virtual bool beginEffects(Color /*clear*/) { return false; }
    virtual void endEffects(const EffectChain& /*chain*/) {}
    // Whether beginEffects would work now, and whether the effects are worked
    // out on the graphics chip (else on the processor, smaller on large
    // screens: processorEffectSize).
    [[nodiscard]] virtual bool canDrawEffects() const { return false; }
    [[nodiscard]] virtual bool effectsOnGpu() const { return false; }

    static constexpr float kDebugGlyphSize = 8.0f;
};

} // namespace px::render
