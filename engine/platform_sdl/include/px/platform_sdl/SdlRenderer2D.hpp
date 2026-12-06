#pragma once

#include "px/render/Renderer2D.hpp"

#include <cstdint>
#include <vector>

struct SDL_Renderer;
struct SDL_Texture;

namespace px::platform {

// IRenderer2D on top of SDL_Renderer. SDL picks the GPU backend
// (Direct3D, Metal, OpenGL, Vulkan, or software) and batches draws.
class SdlRenderer2D final : public render::IRenderer2D {
public:
    explicit SdlRenderer2D(SDL_Renderer* renderer); // does not take ownership
    ~SdlRenderer2D() override;
    SdlRenderer2D(const SdlRenderer2D&) = delete;
    SdlRenderer2D& operator=(const SdlRenderer2D&) = delete;

    [[nodiscard]] render::TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override;
    void destroyTexture(render::TextureHandle texture) override;
    [[nodiscard]] Vec2i textureSize(render::TextureHandle texture) const override;

    void beginFrame(Color clearColor) override;
    void drawSprite(const render::SpriteDraw& draw) override;
    void fillRect(const Rect& rect, Color color) override;
    void drawRect(const Rect& rect, Color color) override;
    void drawDebugText(Vec2 position, std::string_view text, Color color) override;
    void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) override;
    void endFrame() override;
    void fillRectAdditive(const Rect& rect, Color color) override;
    bool beginLights(Vec2 size, Color ambient) override;
    void drawLight(Vec2 centre, float radius, Color color) override;
    void endLights() override;
    [[nodiscard]] bool canLight() const override { return !m_lightingBroken; }

    [[nodiscard]] SDL_Renderer* sdlRenderer() const { return m_renderer; }

    // Render targets (used by Studio's viewport). createRenderTarget returns a
    // texture that can be drawn into after setRenderTarget(handle) and then
    // drawn like any texture; setRenderTarget(kNoTexture) draws to the window
    // again. kNoTexture on failure.
    [[nodiscard]] render::TextureHandle createRenderTarget(Vec2i size);
    bool setRenderTarget(render::TextureHandle target);
    // The pixels of the current render target (or window) as a PNG; empty on failure.
    [[nodiscard]] std::vector<std::uint8_t> readPixelsPng() const;
    // The SDL texture behind a handle (for UI libraries), or nullptr.
    [[nodiscard]] SDL_Texture* sdlTexture(render::TextureHandle texture) const { return lookup(texture); }

private:
    [[nodiscard]] SDL_Texture* lookup(render::TextureHandle texture) const;
    [[nodiscard]] render::TextureHandle store(SDL_Texture* texture, bool nearest);

    SDL_Renderer* m_renderer;
    std::vector<SDL_Texture*> m_textures; // index = handle - 1; nullptr = free slot
    // Each texture's own filtering, set again before it is drawn: a UI library
    // drawing the same texture (Studio's previews) may have changed it.
    std::vector<bool> m_nearest;
    // Lighting: the light map, a soft round light, and where drawing went before.
    SDL_Texture* m_lightMap = nullptr;
    Vec2i m_lightMapSize{};
    SDL_Texture* m_lightTexture = nullptr;
    SDL_Texture* m_lightPrevious = nullptr;
    Vec2 m_lightSize{};
    bool m_lighting = false;
    bool m_lightingBroken = false;
    // SDL's debug font drawn once into a texture, so it can be drawn larger
    // (letters 32 to 126 side by side, 8 x 8 pixels each).
    [[nodiscard]] bool makeGlyphAtlas();
    SDL_Texture* m_glyphs = nullptr;
    bool m_glyphsBroken = false;
};

} // namespace px::platform
