#pragma once

#include "px/platform_sdl/WindowRenderer.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

struct SDL_GPUCommandBuffer;
struct SDL_GPUDevice;
struct SDL_GPUGraphicsPipeline;
struct SDL_GPUSampler;
struct SDL_GPUShader;
struct SDL_GPUTexture;
struct SDL_GPUBuffer;
struct SDL_GPUTransferBuffer;
struct SDL_Window;

namespace px::platform {

// The GPU renderer (docs/gpu-renderer.md, ADR 0061): IRenderer2D drawn
// through SDL's GPU interface (Vulkan, Direct3D 12 or Metal) with our own
// shaders, so later milestones can add materials, screen effects and lights.
//
// It draws each frame into its own texture the size of the window, in the
// window's pixels, with the scale and game area SdlPlatform set on the SDL
// renderer (so input, presentation and the launcher work as before); at the
// end of the frame the SDL renderer, running on the same GPU device
// (SDL_CreateGPURenderer), shows that texture. Pixel games look exactly as
// with the classic renderer: tests compare the pictures.
class GpuRenderer2D final : public WindowRenderer {
public:
    // A GPU device for this renderer's shaders, or null with the reason in
    // `why` (no Vulkan, Direct3D 12 or Metal here; see docs/gpu-renderer.md).
    [[nodiscard]] static SDL_GPUDevice* createDevice(std::string& why);

    // `renderer` shows the window: one made by SDL_CreateGPURenderer on the same
    // `device`, or, with present = false, any renderer (frames are then drawn
    // off the screen only: tests without a real window read them back). Takes
    // neither. Null with the reason in `why`.
    [[nodiscard]] static std::unique_ptr<GpuRenderer2D> create(SDL_GPUDevice* device, SDL_Renderer* renderer,
                                                               bool present, std::string& why);
    ~GpuRenderer2D() override;
    GpuRenderer2D(const GpuRenderer2D&) = delete;
    GpuRenderer2D& operator=(const GpuRenderer2D&) = delete;

    [[nodiscard]] render::TextureHandle createTexture(const assets::Image& image,
                                                      assets::TextureFilter filter) override;
    void destroyTexture(render::TextureHandle texture) override;
    [[nodiscard]] Vec2i textureSize(render::TextureHandle texture) const override;

    void beginFrame(Color clearColor) override;
    void drawSprite(const render::SpriteDraw& draw) override;
    void fillRect(const Rect& rect, Color color) override;
    void fillRectAdditive(const Rect& rect, Color color) override;
    void drawRect(const Rect& rect, Color color) override;
    void drawDebugText(Vec2 position, std::string_view text, Color color) override;
    void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) override;
    void endFrame() override;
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
    [[nodiscard]] bool bakesOnGpu() const override {
        return m_materialPipeline != nullptr && m_halvePipeline != nullptr;
    }
    void bakeMaterial(const render::MaterialBake& bake) override;
    // Screen effects (docs/screen-effects.md): worked out on the graphics chip
    // with effects.frag.glsl (and the shader machine for creators' shaders).
    bool beginEffects(Color clear) override;
    void endEffects(const render::EffectChain& chain) override;
    [[nodiscard]] bool canDrawEffects() const override { return m_effectsPipeline != nullptr && !m_lighting; }
    [[nodiscard]] bool effectsOnGpu() const override { return m_effectsPipeline != nullptr; }

    [[nodiscard]] SDL_Renderer* sdlRenderer() const override { return m_renderer; }
    [[nodiscard]] render::TextureHandle createRenderTarget(Vec2i size) override;
    bool setRenderTarget(render::TextureHandle target) override;
    [[nodiscard]] SDL_Surface* readPixels() override;
    [[nodiscard]] SDL_Texture* sdlTexture(render::TextureHandle texture) override;
    void flush() override;
    [[nodiscard]] std::string name() const override;
    [[nodiscard]] bool gpu() const override { return true; }

    // The graphics interface in use: "vulkan", "direct3d12" or "metal".
    [[nodiscard]] std::string driver() const;
    // Whether frames show in the window (false: drawn off the screen for tests).
    [[nodiscard]] bool presenting() const { return m_present; }
    // Draw calls sent in the last frame (batches of quads), for tests and logs.
    [[nodiscard]] int lastFrameDrawCalls() const { return m_lastDrawCalls; }

    // How pictures are laid over what is there; one pipeline each. Mod is the
    // light map's (colour times what is there); Mul is SDL_BLENDMODE_MUL (the
    // multiply blend mode, docs/shaders.md#blend-modes).
    // Premultiplied lays pictures whose colours are already multiplied by
    // their see-through-ness (SDL_BLENDMODE_BLEND_PREMULTIPLIED: lit layers).
    enum class Blend : std::uint8_t { Blend, Add, Mod, Mul, None, Premultiplied };
    static constexpr std::size_t kBlends = 6;

private:
    GpuRenderer2D() = default;
    bool init(SDL_GPUDevice* device, SDL_Renderer* renderer, bool present, std::string& why);

    struct PixelRect {
        int x = 0, y = 0, w = 0, h = 0;
        bool operator==(const PixelRect&) const = default;
    };
    struct Texture {
        SDL_GPUTexture* gpu = nullptr;
        Vec2i size{};
        bool nearest = true;
        bool target = false;
        bool material = false;          // a shader's picture (docs/shaders.md)
        SDL_Texture* wrapper = nullptr; // the same texture for Dear ImGui (made when asked)
        // The smaller copies of a smooth picture (docs/high-resolution.md#mipmaps), smallest last.
        std::vector<SDL_GPUTexture*> levels;
        std::vector<Vec2i> levelSizes;
    };
    // Where drawing goes: a texture, its size, and how drawing coordinates
    // become its pixels (the window's frame: the game's scale and area).
    struct Target {
        SDL_GPUTexture* gpu = nullptr;
        Vec2i size{};
        Vec2 scale{1.0f, 1.0f};
        PixelRect area{}; // where drawing coordinates start (the game's area), in pixels
        Vec2 view{};      // the game area's size in drawing coordinates (window only)
        PixelRect clip{}; // pixels drawing is kept inside (the area, inside the texture)
        PixelRect whole{}; // the clip without setClip
        bool window = false;
    };
    struct Vertex {
        float x, y, u, v;
        float r, g, b, a;
    };
    // How a picture's pixels are read: the nearest one, mixed smoothly, or
    // pixel art (sharp squares mixed only where two meet inside one screen
    // pixel: SDL's SDL_SCALEMODE_PIXELART, docs/smooth-movement.md#pixel-art).
    enum class Sampling : std::uint8_t { Nearest, Linear, PixelArt };
    struct Draw {
        SDL_GPUTexture* texture = nullptr;
        Sampling sampling = Sampling::Nearest;
        Vec2i size{}; // the texture's size (pixel art needs it)
        Blend blend = Blend::Blend;
        PixelRect area{};
        PixelRect clip{};
        std::uint32_t firstQuad = 0;
        std::uint32_t quads = 0;
    };
    // A run of drawing into one texture; a new one starts whenever drawing
    // moves to another texture (a light map, a render target).
    struct Pass {
        SDL_GPUTexture* target = nullptr;
        Vec2i size{};
        std::optional<Color> clear; // cleared first (else what is there is kept)
        std::vector<Draw> draws;
        int bake = -1;   // a shader's picture made instead (an index into m_bakes)
        int effect = -1; // a pass of a screen effect instead (an index into m_effectRuns)
    };
    // The material shader's uniforms: material.frag.glsl's two blocks, the
    // steps (4 KiB, the most SDL's GPU interface gives a block) and the rest.
    struct MaterialUniforms {
        std::uint32_t code[256][4];
        // The second block starts here.
        float constants[64][4];
        float params[8][4];
        float frame[4];
        float info[4];
        float extent[4];
    };
    // A shader's picture to make: the material shader drawn over `target`.
    struct Bake {
        SDL_GPUTexture* target = nullptr;
        Vec2i size{};
        SDL_GPUTexture* source = nullptr;
        std::uint32_t firstQuad = 0;
        std::unique_ptr<MaterialUniforms> uniforms;
        // A smooth picture's smaller copies, each made from the one before
        // (halve.frag.glsl), with their sizes; their quads follow firstQuad's.
        std::vector<SDL_GPUTexture*> levels;
        std::vector<Vec2i> levelSizes;
    };

    // A pass of a screen effect (effects.frag.glsl) over the whole of `output`.
    struct EffectUniforms {
        std::int32_t info[4]; // the pass's mode
        float params[4 * render::kEffectParamVectors];
    };
    struct EffectRun {
        SDL_GPUTexture* output = nullptr;
        Vec2i size{};
        SDL_GPUTexture* input = nullptr;
        SDL_GPUTexture* second = nullptr;
        SDL_GPUTexture* lookup = nullptr;
        std::uint32_t firstQuad = 0;
        EffectUniforms uniforms{};
    };
    // Where drawing went before a beginEffects, and the picture it goes to instead.
    struct EffectCapture {
        Target previous;
        SDL_GPUTexture* texture = nullptr;
        Vec2i size{};
    };
    // Pictures for effects, kept from frame to frame (sizes rarely change).
    struct PooledTexture {
        SDL_GPUTexture* gpu = nullptr;
        Vec2i size{};
        bool busy = false; // used by drawing not yet sent
        int idle = 0;      // frames since it was last used
    };

    [[nodiscard]] const Texture* lookup(render::TextureHandle texture) const;
    [[nodiscard]] std::unique_ptr<MaterialUniforms>
    materialUniforms(const shading::Program& program, const shading::BakeSettings& settings, Vec2i sourceSize) const;
    [[nodiscard]] SDL_GPUTexture* effectTexture(Vec2i size);
    void runEffect(SDL_GPUCommandBuffer* commands, const EffectRun& run);
    // A quad over a picture of `size` pixels, its picture coordinates its own pixels; its number.
    std::uint32_t wholeQuad(Vec2i size);
    [[nodiscard]] render::TextureHandle store(const Texture& texture);
    [[nodiscard]] SDL_GPUTexture* makeTexture(Vec2i size, bool target, const char* label);
    bool upload(SDL_GPUTexture* texture, Vec2i size, const std::uint8_t* rgba);
    [[nodiscard]] Target windowTarget();
    void useTarget(const Target& target);
    void clear(Color color);
    // One quad: four corners in drawing coordinates (top left, top right,
    // bottom right, bottom left) with their picture coordinates (0..1).
    void quad(SDL_GPUTexture* texture, Sampling sampling, Blend blend, const std::array<Vec2, 4>& corners,
              const std::array<Vec2, 4>& uvs, Color color, Vec2i size = {});
    // The same with a colour for each corner.
    void quad(SDL_GPUTexture* texture, Sampling sampling, Blend blend, const std::array<Vec2, 4>& corners,
              const std::array<Vec2, 4>& uvs, const std::array<Color, 4>& colors, Vec2i size = {});
    void rect(const Rect& rect, Color color, Blend blend);
    void glyphs(Vec2 position, std::string_view text, Color color, float size, bool latin1);
    [[nodiscard]] bool makeGlyphs();
    [[nodiscard]] bool makeLightTexture();
    [[nodiscard]] SDL_GPUGraphicsPipeline* pipeline(Blend blend, bool pixelArt) const {
        return m_pipelines[static_cast<std::size_t>(blend) + (pixelArt ? kBlends : 0u)];
    }
    void runBake(SDL_GPUCommandBuffer* commands, const Bake& bake);
    void releaseLater(SDL_GPUTexture* texture);

    SDL_GPUDevice* m_device = nullptr;
    SDL_Renderer* m_renderer = nullptr;
    bool m_present = true;
    SDL_GPUShader* m_vertexShader = nullptr;
    SDL_GPUShader* m_fragmentShader = nullptr;
    SDL_GPUShader* m_pixelArtShader = nullptr;
    SDL_GPUShader* m_materialShader = nullptr;
    SDL_GPUShader* m_halveShader = nullptr;
    // One per way of laying pictures over each other (Blend), then the same
    // with the pixel-art shader.
    std::array<SDL_GPUGraphicsPipeline*, kBlends * 2> m_pipelines{};
    // The shader machine (materials); null where it could not be made (then
    // shaders run on the processor, as in the classic renderer).
    SDL_GPUGraphicsPipeline* m_materialPipeline = nullptr;
    SDL_GPUGraphicsPipeline* m_halvePipeline = nullptr; // smaller copies of shaders' pictures
    // Screen effects: null where the pipeline could not be made (then none are worked out).
    SDL_GPUShader* m_effectsShader = nullptr;
    SDL_GPUGraphicsPipeline* m_effectsPipeline = nullptr;
    std::vector<EffectRun> m_effectRuns;
    std::vector<EffectCapture> m_effectStack;
    std::vector<PooledTexture> m_effectPool;
    // Shaders' pictures to make before this frame's drawing (none of the
    // drawing so far used their textures), and every bake's data.
    std::vector<int> m_bakesFirst;
    std::vector<Bake> m_bakes;
    std::unordered_set<SDL_GPUTexture*> m_drawnMaterials; // material textures drawn since the last flush
    SDL_GPUSampler* m_nearest = nullptr;
    SDL_GPUSampler* m_linear = nullptr;

    std::vector<Texture> m_textures; // index = handle - 1; gpu == nullptr = free slot
    std::vector<SDL_GPUTexture*> m_releaseAfterFlush;
    SDL_GPUTexture* m_white = nullptr;

    // The window's frame (the size of the window in its pixels) and the SDL
    // texture that shows it.
    SDL_GPUTexture* m_frame = nullptr;
    Vec2i m_frameSize{};
    SDL_Texture* m_frameWrapper = nullptr;

    Target m_target; // where drawing goes now
    render::TextureHandle m_targetHandle = render::kNoTexture;
    std::vector<Pass> m_passes; // drawing not yet sent to the GPU
    std::vector<Vertex> m_vertices;
    SDL_GPUBuffer* m_vertexBuffer = nullptr;
    std::uint32_t m_vertexCapacity = 0; // in quads
    SDL_GPUBuffer* m_indexBuffer = nullptr;
    std::uint32_t m_indexCapacity = 0; // in quads
    int m_drawCalls = 0;
    int m_lastDrawCalls = 0;

    // SDL's debug font: every letter SDL_RenderDebugText draws (code points
    // 0 to 255, then one for every other), 8 x 8 pixels each, in a row.
    SDL_GPUTexture* m_glyphs = nullptr;
    bool m_glyphsBroken = false;

    // Lighting: the light map, the soft round light, and where drawing went before.
    SDL_GPUTexture* m_lightMap = nullptr;
    Vec2i m_lightMapSize{};
    SDL_GPUTexture* m_lightTexture = nullptr;
    Target m_lightPrevious;
    Target m_lightTarget; // the light map's (light cells go back to it)
    Vec2 m_lightSize{};
    bool m_lighting = false;
    bool m_lightingBroken = false;
    bool m_lightsKept = false; // keepLights: the map waits to be laid over lit layers
    // Lights with shadows, each in a cell of this picture (docs/lighting.md).
    SDL_GPUTexture* m_lightCells = nullptr;
    Vec2i m_lightCellsSize{};
    bool m_inCells = false;
    float m_lightDetail = 1.0f; // light-map pixels a game pixel (docs/lighting.md#detail)
    // The normal picture (docs/lighting.md#normal-maps): the light map's size.
    SDL_GPUTexture* m_normals = nullptr;
    Vec2i m_normalsSize{};
    bool m_inNormals = false;
    // Lit layers over unlit ones: where drawing went before, and their picture.
    std::vector<EffectCapture> m_litStack;
};

} // namespace px::platform
