#pragma once

#include "px/platform_sdl/WindowRenderer.hpp"

#include <cstdint>
#include <map>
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
    bool beginLights(Vec2 size, Color ambient, float detail) override;
    void drawLight(Vec2 centre, float radius, Color color) override;
    void endLights() override;
    [[nodiscard]] bool canLight() const override { return !m_lightingBroken; }
    // Shadows, light cells and layers the darkness does not cover (docs/lighting.md).
    void drawTriangles(render::TextureHandle texture, std::span<const render::GeometryVertex> corners,
                       render::BlendMode blend) override;
    bool beginLightCells(Vec2 size) override;
    void endLightCells() override;
    void addLightCell(const Rect& cell, Vec2 at) override;
    // Normal maps (docs/lighting.md#normal-maps).
    [[nodiscard]] bool canShadeNormals() const override { return !m_lightingBroken; }
    bool beginNormals() override;
    void endNormals() override;
    void shadeLightCell(const Rect& cell, Vec2 at, const render::LightShade& shade) override;
    [[nodiscard]] bool canKeepLights() const override { return !m_lightingBroken; }
    void keepLights() override;
    void applyLights() override;
    bool beginLitLayers() override;
    void endLitLayers() override;
    void setClip(std::optional<Rect> area) override;
    [[nodiscard]] render::TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter filter) override;
    void updateTexture(render::TextureHandle texture, const assets::Image& image) override;
    // Screen effects (docs/screen-effects.md): the picture is read back and
    // worked out on the processor (EffectsMachine.cpp), at most
    // render::processorEffectPixels() pixels (larger screens: smaller, then
    // scaled up), then drawn back.
    bool beginEffects(Color clear) override;
    void endEffects(const render::EffectChain& chain) override;
    [[nodiscard]] bool canDrawEffects() const override { return !m_effectsBroken && !m_lighting; }
    [[nodiscard]] bool effectsOnGpu() const override { return false; }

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
    bool m_lightsKept = false; // keepLights: the map waits to be laid over lit layers
    // Lights with shadows, each in a cell of this picture (docs/lighting.md).
    SDL_Texture* m_lightCells = nullptr;
    Vec2i m_lightCellsSize{};
    bool m_inCells = false;
    float m_lightDetail = 1.0f; // light-map pixels a game pixel (docs/lighting.md#detail)
    // The normal picture (docs/lighting.md#normal-maps): the light map's size;
    // read back once a frame, its shading worked out on the processor and sent
    // in a picture of each light cell's size.
    SDL_Texture* m_normals = nullptr;
    Vec2i m_normalsSize{};
    bool m_inNormals = false;
    bool m_normalsRead = false;
    std::vector<std::uint8_t> m_normalPixels;
    std::vector<std::uint8_t> m_shadePixels;
    std::map<std::pair<int, int>, SDL_Texture*> m_shadeTextures;
    // Lit layers over unlit ones: a see-through picture of the game area each.
    struct LitCapture {
        SDL_Texture* previous = nullptr;
        SDL_Texture* texture = nullptr;
        Vec2i size{};
        Vec2 scale{1.0f, 1.0f};
    };
    std::vector<LitCapture> m_litStack;
    std::vector<std::pair<SDL_Texture*, Vec2i>> m_litTextures; // by depth
    // SDL's debug font drawn once into a texture, so it can be drawn larger
    // (letters 32 to 126 side by side, 8 x 8 pixels each).
    [[nodiscard]] bool makeGlyphAtlas();
    SDL_Texture* m_glyphs = nullptr;
    bool m_glyphsBroken = false;
    // Screen effects: the pictures drawing goes to, one per nesting depth,
    // and the textures their results are sent back in.
    struct EffectCapture {
        SDL_Texture* previous = nullptr; // where drawing went before
        Vec2i size{};                    // the picture effects are worked out on
        Vec2 view{};                     // the drawing area's size in drawing units
        Vec2 scale{1.0f, 1.0f};          // screen pixels a drawing unit, before
        bool full = true;                // the picture is the screen pixel for pixel
    };
    struct EffectTextures {
        SDL_Texture* target = nullptr;
        SDL_Texture* result = nullptr;
        Vec2i size{};
    };
    std::vector<EffectCapture> m_effectStack;
    std::vector<EffectTextures> m_effectTextures; // by depth
    bool m_effectsBroken = false;
    bool m_warnedEffectSteps = false;
};

} // namespace px::platform
