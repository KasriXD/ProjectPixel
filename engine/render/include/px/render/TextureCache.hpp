#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/core/FileSystem.hpp"
#include "px/render/Renderer2D.hpp"
#include "px/render/Shadows.hpp"
#include "px/shading/Shader.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace px::render {

// A tileset as a tilemap draws it (docs/high-resolution.md#clean-tile-edges).
// A smooth tileset is laid out again with a border around every tile that
// repeats the tile's own edge pixels, so smooth filtering and the smaller
// copies (mipmaps) never pick up a thin line from the next tile. Pixel-art
// tilesets are drawn from the picture itself, exactly as before.
struct TileSheet {
    TextureHandle texture = kNoTexture;
    Vec2 cell{};          // picture pixels of one tile (the tile size times the picture's detail)
    Vec2 stride{};        // from one tile to the next in `texture`
    Vec2 inset{};         // from a tile's slot to its pixels
    int columns = 0;      // tiles across in `texture`'s layout (0: as the tilemap says)
    int rows = 0;         // tiles down (0: any)
    bool missing = false; // the checkerboard of a picture that could not be loaded
    // Where tile number `index` is in `texture` (`tilemapColumns`: the
    // tilemap's tiles across the picture). Empty when the picture has no such tile.
    [[nodiscard]] Rect source(int index, int tilemapColumns) const;
};

// A sprite's picture through a shader (docs/shaders.md).
struct MaterialRequest {
    assets::AssetId texture;
    Rect source;                         // the frame, in picture pixels (empty: the whole picture)
    assets::AssetId shader;              // nil: the plain shader (a sprite with only the multiply blend mode)
    std::span<const std::string> params; // the sprite's settings ("name=value")
    bool premultiply = false;            // for the multiply blend mode
    double time = 0.0;                   // seconds, for shaders that use `time`
};

// Where to draw that picture from: `texture` (kNoTexture: draw the sprite as
// it is), `source` in it, and the frame grown by `margin` picture pixels on
// every side (outlines and glows reach past the frame's edge).
struct Material {
    TextureHandle texture = kNoTexture;
    Rect source{};
    int margin = 0;
    Vec2 frameSize{}; // picture pixels of the frame
};

// How much memory shaded pictures may use before those not drawn for a while
// are let go, and how many machine steps the processor spends a scene on
// pictures that change with the time (docs/shaders.md#how-fast).
inline constexpr std::uint64_t kMaterialBytes = 64ull * 1024 * 1024;
inline constexpr std::size_t kMaterialSlots = 2048;
inline constexpr std::uint64_t kProcessorBakeSteps = 8'000'000;
// The largest shaded picture (frame plus margins), in picture pixels a side.
inline constexpr int kMaxMaterialSide = 4096;

// The border around each tile of a smooth tileset, in picture pixels: enough
// for the smaller copies down to an eighth (docs/high-resolution.md).
inline constexpr int kTileBorder = 8;

// Loads texture assets on first use and owns the GPU textures.
// A texture that cannot be loaded is replaced by a visible magenta/black
// checkerboard and the error is logged once, so a broken asset never stops
// a game from running.
class TextureCache {
public:
    TextureCache(IRenderer2D& renderer, const IFileSystem& files, const assets::AssetRegistry& assets);
    ~TextureCache();
    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;

    [[nodiscard]] TextureHandle get(assets::AssetId id);
    [[nodiscard]] TextureHandle missingTexture();
    // A texture's size in its pixels.
    [[nodiscard]] Vec2i textureSize(TextureHandle handle) const { return m_renderer.textureSize(handle); }
    [[nodiscard]] bool isMissing(TextureHandle handle) const { return handle != kNoTexture && handle == m_missing; }
    // A white square, for coloured rectangles drawn turned (a turned camera's
    // particles and outlines, docs/cameras.md).
    [[nodiscard]] TextureHandle white();
    // A tileset for a tilemap with tiles of `tileSize` game pixels (see TileSheet).
    // For a normal map drawn turned (a turned camera), `normalTurn` degrees:
    // its colours turned that way (normalPicture).
    [[nodiscard]] TileSheet tiles(assets::AssetId id, Vec2 tileSize, int normalTurn = 0);
    // Normal maps (docs/lighting.md#normal-maps): the frame of a normal map
    // with its colours turned as its sprite is drawn (mirrored, then turned
    // `degrees`: render::turnNormals), made on the processor once and kept, so
    // both renderers draw the same picture. Not turned: the normal map itself.
    struct NormalPicture {
        TextureHandle texture = kNoTexture;
        Rect source{};
    };
    [[nodiscard]] NormalPicture normalPicture(assets::AssetId id, const Rect& frame, int degrees, bool flipX,
                                              bool flipY);
    [[nodiscard]] std::size_t normalPictureCount() const { return m_normals.size(); }

    // The picture a sprite's shader makes (docs/shaders.md). Worked out once
    // and kept: again only when the time changes and the shader uses it. The
    // work goes through `drawing` (the renderer the sprite is drawn with), so
    // it happens in order with the drawing; textures are made by this cache's
    // renderer. Shaders that cannot be read or compiled are logged once and
    // the sprite is drawn without them.
    [[nodiscard]] Material material(const MaterialRequest& request, IRenderer2D& drawing);
    // A shader asset compiled (nullptr: it has a problem, logged once). The
    // nil id is the plain shader.
    [[nodiscard]] std::shared_ptr<const shading::Program> shader(assets::AssetId id);
    // A colour look-up picture for colour grading (docs/screen-effects.md#look-up-pictures):
    // N*N x N pixels (blue picks the square, red goes across it, green down),
    // N from 2 to 64. Its texture and pixels; size 0 when it cannot be read
    // or is not that shape (logged once).
    struct LookupPicture {
        TextureHandle texture = kNoTexture;
        const assets::Image* image = nullptr;
        int size = 0;
    };
    [[nodiscard]] LookupPicture colorLookup(assets::AssetId id);
    // Lights (docs/lighting.md): the picture of a round light by its softness
    // and bands (lightPicture), and the soft edge of shadows (penumbraPicture).
    [[nodiscard]] TextureHandle lightPicture(float softness, int steps);
    [[nodiscard]] TextureHandle penumbra();
    // The penumbra with its colours multiplied by its see-through-ness (coloured shadows).
    [[nodiscard]] TextureHandle tintedPenumbra();
    // The outlines of the solid parts of a picture's frame, 0 to 1 across it
    // (pictureOutlines), worked out once; none when it cannot be read.
    [[nodiscard]] const std::vector<Outline>& pictureOutlines(assets::AssetId id, const Rect& frame);
    // Outlines kept under a key the caller works out from what they are made
    // of (a tilemap's tiles): nullptr when none are kept under it.
    [[nodiscard]] const std::vector<Outline>* keptOutlines(std::uint64_t key) const;
    const std::vector<Outline>& keepOutlines(std::uint64_t key, std::vector<Outline> outlines);
    // Studio: the shader's text changed, compile it again on next use.
    void forgetShader(assets::AssetId id);
    // Studio's shader editor: use this text for the shader instead of its
    // file, until forgetShader (clear() keeps it). Returns what compiling it
    // found; text with a problem keeps the last version that worked.
    shading::CompileResult previewShader(assets::AssetId id, std::string_view source);
    // Called at the start of every scene drawn: lets go of shaded pictures not
    // drawn for a while when over the budget, and starts the scene's work budget.
    void beginScene();
    // Shaded pictures kept, and how many were worked out in the last scene.
    [[nodiscard]] std::size_t materialCount() const { return m_slots.size(); }
    [[nodiscard]] int bakesLastScene() const { return m_bakesLastScene; }

    void clear();
    // The loaded textures' size in memory (4 bytes a pixel), for the
    // performance report and memory budget (docs/performance.md#memory).
    [[nodiscard]] std::uint64_t bytes() const { return m_bytes + m_materialBytes; }

private:
    IRenderer2D& m_renderer;
    const IFileSystem& m_files;
    const assets::AssetRegistry& m_assets;
    std::unordered_map<assets::AssetId, TextureHandle> m_textures;
    std::unordered_set<assets::AssetId> m_failed;
    // Smooth tilesets with borders, by picture and tile size in picture pixels;
    // those that are drawn from the picture itself instead (too large, or
    // tiles that are not whole pixels) are remembered so they are not read again.
    using SheetKey = std::tuple<assets::AssetId, int, int, int>; // picture, tile size, normal turn
    std::map<SheetKey, TileSheet> m_sheets;
    std::map<SheetKey, bool> m_plainSheets;
    TextureHandle m_missing = kNoTexture;
    TextureHandle m_white = kNoTexture;
    std::map<std::pair<int, int>, TextureHandle> m_lightPictures; // by softness in hundredths and bands
    TextureHandle m_penumbra = kNoTexture;
    TextureHandle m_tintedPenumbra = kNoTexture;
    // Turned normal maps: by picture, frame (sixteenths), degrees and mirroring.
    using NormalKey = std::tuple<assets::AssetId, int, int, int, int, int, int>;
    struct NormalSlot {
        TextureHandle texture = kNoTexture;
        Rect source{};
        std::uint64_t bytes = 0;
        std::uint64_t lastScene = 0;
    };
    std::map<NormalKey, NormalSlot> m_normals;
    std::uint64_t m_normalBytes = 0;
    void evictNormals();
    using OutlineKey = std::tuple<assets::AssetId, int, int, int, int>;
    std::map<OutlineKey, std::vector<Outline>> m_pictureOutlines;
    std::unordered_map<std::uint64_t, std::vector<Outline>> m_keptOutlines;
    std::uint64_t m_bytes = 0;

    // Shaded pictures: one per picture, frame, shader, settings and blend.
    struct MaterialKey {
        assets::AssetId texture;
        int x = 0, y = 0, w = 0, h = 0;
        std::uint64_t program = 0;
        std::array<float, shading::kParamFloats> params{};
        bool premultiply = false;
        auto operator<=>(const MaterialKey&) const = default;
    };
    struct MaterialSlot {
        TextureHandle texture = kNoTexture;
        std::uint64_t bytes = 0;
        bool baked = false;
        double time = 0.0;           // when it was worked out (shaders that use the time)
        std::uint64_t lastScene = 0; // the last scene it was drawn in
        std::uint64_t bakedScene = 0;
    };
    [[nodiscard]] const assets::Image* pictureFor(assets::AssetId id);
    void evictMaterials();

    std::map<MaterialKey, MaterialSlot> m_slots;
    std::map<assets::AssetId, std::shared_ptr<const shading::Program>> m_shaders;
    std::map<assets::AssetId, bool> m_failedShaders;
    // Studio's unsaved shader text (the last version that compiled); kept by clear().
    std::map<assets::AssetId, std::shared_ptr<const shading::Program>> m_previews;
    // Decoded pictures for shaders run on the processor (the classic renderer, browsers).
    std::map<assets::AssetId, assets::Image> m_pictures;
    std::uint64_t m_materialBytes = 0;
    std::uint64_t m_scene = 0;
    std::uint64_t m_sceneWork = 0;
    int m_bakes = 0;
    int m_bakesLastScene = 0;
    std::map<std::pair<assets::AssetId, std::uint64_t>, bool> m_warned; // too-large pictures, logged once
    std::set<assets::AssetId> m_badLookups; // look-up pictures of the wrong shape, logged once
};

} // namespace px::render
