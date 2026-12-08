#include "px/render/TextureCache.hpp"

#include "px/assets/Mipmaps.hpp"
#include "px/core/Log.hpp"

#include <algorithm>
#include <cmath>

namespace px::render {

TextureCache::TextureCache(IRenderer2D& renderer, const IFileSystem& files, const assets::AssetRegistry& assets)
    : m_renderer(renderer), m_files(files), m_assets(assets) {}

TextureCache::~TextureCache() { clear(); }

Rect TileSheet::source(int index, int tilemapColumns) const {
    if (index < 0) return {};
    const int across = std::max(1, tilemapColumns);
    const int col = index % across;
    const int row = index / across;
    if ((columns > 0 && col >= columns) || (rows > 0 && row >= rows)) return {};
    return {inset.x + static_cast<float>(col) * stride.x, inset.y + static_cast<float>(row) * stride.y, cell.x, cell.y};
}

void TextureCache::clear() {
    for (const auto& [id, handle] : m_textures) m_renderer.destroyTexture(handle);
    m_textures.clear();
    for (const auto& [key, sheet] : m_sheets)
        m_renderer.destroyTexture(sheet.texture);
    m_sheets.clear();
    m_plainSheets.clear();
    m_failed.clear();
    m_bytes = 0;
    if (m_missing != kNoTexture) {
        m_renderer.destroyTexture(m_missing);
        m_missing = kNoTexture;
    }
    if (m_white != kNoTexture) {
        m_renderer.destroyTexture(m_white);
        m_white = kNoTexture;
    }
}

TextureHandle TextureCache::missingTexture() {
    if (m_missing == kNoTexture) {
        assets::Image image;
        image.width = 8;
        image.height = 8;
        image.pixels.resize(8 * 8 * 4);
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                const bool magenta = ((x / 4) + (y / 4)) % 2 == 0;
                auto* p = &image.pixels[static_cast<std::size_t>((y * 8 + x) * 4)];
                p[0] = magenta ? 255 : 0;
                p[1] = 0;
                p[2] = magenta ? 255 : 0;
                p[3] = 255;
            }
        }
        m_missing = m_renderer.createTexture(image, assets::TextureFilter::Nearest);
    }
    return m_missing;
}

TextureHandle TextureCache::white() {
    if (m_white == kNoTexture) {
        assets::Image image;
        image.width = 4;
        image.height = 4;
        image.pixels.assign(4 * 4 * 4, 255);
        m_white = m_renderer.createTexture(image, assets::TextureFilter::Nearest);
    }
    return m_white;
}

TextureHandle TextureCache::get(assets::AssetId id) {
    if (const auto it = m_textures.find(id); it != m_textures.end()) return it->second;
    if (m_failed.contains(id)) return missingTexture();

    const auto fail = [&](const std::string& message) {
        log::error("Texture {}: {}", id.toString(), message);
        m_failed.insert(id);
        return missingTexture();
    };

    const auto* entry = m_assets.find(id);
    if (entry == nullptr) return fail("not found in the project's assets");
    if (entry->type != assets::AssetType::Texture) return fail("asset '" + entry->name + "' is not a texture");

    auto bytes = m_files.readBinary(entry->path);
    if (!bytes) return fail(bytes.error().message);
    auto image = assets::decodeImage(bytes.value(), m_files.describe(entry->path));
    if (!image) return fail(image.error().message);

    const TextureHandle handle = m_renderer.createTexture(image.value(), entry->filter);
    if (handle == kNoTexture) return fail("the renderer could not create the texture");
    log::debug("Loaded texture '{}' ({}x{})", entry->name, image->width, image->height);
    m_textures.emplace(id, handle);
    // Smooth pictures also keep their smaller copies (mipmaps): a third more.
    m_bytes += assets::textureBytes({image->width, image->height}, entry->filter == assets::TextureFilter::Linear);
    return handle;
}

TileSheet TextureCache::tiles(assets::AssetId id, Vec2 tileSize) {
    TileSheet plain;
    const auto* entry = m_assets.find(id);
    const float detail = entry != nullptr && entry->type == assets::AssetType::Texture
                             ? static_cast<float>(std::max(entry->detail, 1))
                             : 1.0f;
    plain.cell = {tileSize.x * detail, tileSize.y * detail};
    plain.stride = plain.cell;
    const auto drawnPlain = [&] {
        plain.texture = get(id);
        plain.missing = isMissing(plain.texture);
        return plain;
    };
    // Pixel art, and tiles that are not whole picture pixels: from the picture itself.
    const int cw = static_cast<int>(std::lround(plain.cell.x));
    const int ch = static_cast<int>(std::lround(plain.cell.y));
    if (entry == nullptr || entry->type != assets::AssetType::Texture ||
        entry->filter != assets::TextureFilter::Linear || cw <= 0 || ch <= 0 ||
        static_cast<float>(cw) != plain.cell.x || static_cast<float>(ch) != plain.cell.y || m_failed.contains(id)) {
        return drawnPlain();
    }
    const SheetKey key{id, cw, ch};
    if (const auto it = m_sheets.find(key); it != m_sheets.end()) return it->second;
    if (m_plainSheets.contains(key)) return drawnPlain();

    auto bytes = m_files.readBinary(entry->path);
    if (!bytes) return drawnPlain(); // reports the error
    auto image = assets::decodeImage(bytes.value(), m_files.describe(entry->path));
    if (!image) return drawnPlain();
    const int columns = image->width / cw;
    const int rows = image->height / ch;
    // Each tile in a slot with a border, slots in steps of 8 picture pixels,
    // so tile edges stay on whole pixels of the smaller copies too.
    const auto slot = [](int size) { return (size + 2 * kTileBorder + 7) / 8 * 8; };
    const int slotW = slot(cw);
    const int slotH = slot(ch);
    constexpr int kLargest = 8192;
    if (columns <= 0 || rows <= 0 || static_cast<long long>(columns) * slotW > kLargest ||
        static_cast<long long>(rows) * slotH > kLargest) {
        log::warn("Tileset '{}': tiles of {}x{} picture pixels are drawn without borders ({})", entry->name, cw, ch,
                  columns <= 0 || rows <= 0 ? "the picture is smaller than one tile"
                                            : "with them it would be too large");
        m_plainSheets.emplace(key, true);
        return drawnPlain();
    }
    assets::Image sheetImage;
    sheetImage.width = columns * slotW;
    sheetImage.height = rows * slotH;
    sheetImage.pixels.resize(static_cast<std::size_t>(sheetImage.width) * static_cast<std::size_t>(sheetImage.height) *
                             4);
    for (int y = 0; y < sheetImage.height; ++y) {
        const int row = y / slotH;
        // The tile's own pixel nearest to this one: inside it, itself; in its border, its edge.
        const int sy = row * ch + std::clamp(y % slotH - kTileBorder, 0, ch - 1);
        for (int x = 0; x < sheetImage.width; ++x) {
            const int col = x / slotW;
            const int sx = col * cw + std::clamp(x % slotW - kTileBorder, 0, cw - 1);
            const std::size_t from =
                (static_cast<std::size_t>(sy) * static_cast<std::size_t>(image->width) + static_cast<std::size_t>(sx)) *
                4;
            const std::size_t to = (static_cast<std::size_t>(y) * static_cast<std::size_t>(sheetImage.width) +
                                    static_cast<std::size_t>(x)) *
                                   4;
            std::copy_n(&image->pixels[from], 4, &sheetImage.pixels[to]);
        }
    }
    TileSheet sheet = plain;
    sheet.texture = m_renderer.createTexture(sheetImage, assets::TextureFilter::Linear);
    if (sheet.texture == kNoTexture) {
        m_plainSheets.emplace(key, true);
        return drawnPlain();
    }
    sheet.stride = {static_cast<float>(slotW), static_cast<float>(slotH)};
    sheet.inset = {static_cast<float>(kTileBorder), static_cast<float>(kTileBorder)};
    sheet.columns = columns;
    sheet.rows = rows;
    m_bytes += assets::textureBytes({sheetImage.width, sheetImage.height}, true);
    log::debug("Tileset '{}': {} x {} smooth tiles of {}x{} picture pixels, each with a border ({}x{})", entry->name,
               columns, rows, cw, ch, sheetImage.width, sheetImage.height);
    m_sheets.emplace(key, sheet);
    return sheet;
}

} // namespace px::render
