#pragma once

#include "px/platform_sdl/WindowRenderer.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct SDL_Renderer;
struct SDL_Texture;

namespace px::platform {

// The classic renderer (docs/gpu-renderer.md): IRenderer2D on top of
// SDL_Renderer. SDL picks the backend (Direct3D, Metal, OpenGL, Vulkan, its
// GPU interface, or software) and batches draws. The fallback where the GPU
// renderer cannot run, and the reference it is compared with.
class SdlRenderer2D final : public WindowRenderer {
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
    void setClip(std::optional<Rect> area) override;
    [[nodiscard]] render::TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter filter) override;
    void updateTexture(render::TextureHandle texture, const assets::Image& image) override;

    [[nodiscard]] SDL_Renderer* sdlRenderer() const override { return m_renderer; }
    [[nodiscard]] render::TextureHandle createRenderTarget(Vec2i size) override;
    bool setRenderTarget(render::TextureHandle target) override;
    [[nodiscard]] SDL_Surface* readPixels() override;
    [[nodiscard]] SDL_Texture* sdlTexture(render::TextureHandle texture) override { return lookup(texture); }
    [[nodiscard]] std::string name() const override;
    [[nodiscard]] bool gpu() const override { return false; }

private:
    [[nodiscard]] SDL_Texture* lookup(render::TextureHandle texture) const;
    [[nodiscard]] render::TextureHandle store(SDL_Texture* texture, bool nearest,
                                              std::vector<SDL_Texture*> levels = {});
    [[nodiscard]] SDL_Texture* makeTexture(const assets::Image& image, bool nearest);

    SDL_Renderer* m_renderer;
    std::vector<SDL_Texture*> m_textures; // index = handle - 1; nullptr = free slot
    // Each texture's own filtering, set again before it is drawn: a UI library
    // drawing the same texture (Studio's previews) may have changed it.
    std::vector<bool> m_nearest;
    // The smaller copies of each smooth picture (docs/high-resolution.md#mipmaps), smallest last.
    std::vector<std::vector<SDL_Texture*>> m_levels;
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
