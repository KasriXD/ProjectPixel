#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/core/FileSystem.hpp"
#include "px/render/Renderer2D.hpp"

#include <cstdint>
#include <map>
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
    [[nodiscard]] bool isMissing(TextureHandle handle) const { return handle != kNoTexture && handle == m_missing; }
    // A white square, for coloured rectangles drawn turned (a turned camera's
    // particles and outlines, docs/cameras.md).
    [[nodiscard]] TextureHandle white();
    // A tileset for a tilemap with tiles of `tileSize` game pixels (see TileSheet).
    [[nodiscard]] TileSheet tiles(assets::AssetId id, Vec2 tileSize);

    void clear();
    // The loaded textures' size in memory (4 bytes a pixel), for the
    // performance report and memory budget (docs/performance.md#memory).
    [[nodiscard]] std::uint64_t bytes() const { return m_bytes; }

private:
    IRenderer2D& m_renderer;
    const IFileSystem& m_files;
    const assets::AssetRegistry& m_assets;
    std::unordered_map<assets::AssetId, TextureHandle> m_textures;
    std::unordered_set<assets::AssetId> m_failed;
    // Smooth tilesets with borders, by picture and tile size in picture pixels;
    // those that are drawn from the picture itself instead (too large, or
    // tiles that are not whole pixels) are remembered so they are not read again.
    using SheetKey = std::tuple<assets::AssetId, int, int>;
    std::map<SheetKey, TileSheet> m_sheets;
    std::map<SheetKey, bool> m_plainSheets;
    TextureHandle m_missing = kNoTexture;
    TextureHandle m_white = kNoTexture;
    std::uint64_t m_bytes = 0;
};

} // namespace px::render
