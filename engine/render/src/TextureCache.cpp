#include "px/render/TextureCache.hpp"

#include "px/assets/Mipmaps.hpp"
#include "px/core/Log.hpp"
#include "px/render/NormalLighting.hpp"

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
    for (const auto& [key, slot] : m_slots)
        m_renderer.destroyTexture(slot.texture);
    m_slots.clear();
    m_shaders.clear();
    m_failedShaders.clear();
    m_pictures.clear();
    m_warned.clear();
    m_badLookups.clear();
    m_materialBytes = 0;
    if (m_missing != kNoTexture) {
        m_renderer.destroyTexture(m_missing);
        m_missing = kNoTexture;
    }
    if (m_white != kNoTexture) {
        m_renderer.destroyTexture(m_white);
        m_white = kNoTexture;
    }
    for (const auto& [key, handle] : m_lightPictures)
        m_renderer.destroyTexture(handle);
    m_lightPictures.clear();
    if (m_penumbra != kNoTexture) {
        m_renderer.destroyTexture(m_penumbra);
        m_penumbra = kNoTexture;
    }
    if (m_tintedPenumbra != kNoTexture) {
        m_renderer.destroyTexture(m_tintedPenumbra);
        m_tintedPenumbra = kNoTexture;
    }
    for (const auto& [key, slot] : m_normals)
        m_renderer.destroyTexture(slot.texture);
    m_normals.clear();
    m_normalBytes = 0;
    m_pictureOutlines.clear();
    m_keptOutlines.clear();
}

TextureHandle TextureCache::lightPicture(float softness, int steps) {
    const int hundredths = static_cast<int>(std::lround(std::clamp(softness, 0.0f, 1.0f) * 100.0f));
    const int bands = std::clamp(steps, 0, 64);
    const std::pair<int, int> key{hundredths, bands};
    if (const auto it = m_lightPictures.find(key); it != m_lightPictures.end()) return it->second;
    const TextureHandle handle = m_renderer.createTexture(
        render::lightPicture(static_cast<float>(hundredths) / 100.0f, bands), assets::TextureFilter::Linear);
    m_lightPictures.emplace(key, handle);
    return handle;
}

TextureHandle TextureCache::penumbra() {
    if (m_penumbra == kNoTexture)
        m_penumbra = m_renderer.createTexture(penumbraPicture(), assets::TextureFilter::Linear);
    return m_penumbra;
}

TextureHandle TextureCache::tintedPenumbra() {
    if (m_tintedPenumbra == kNoTexture)
        m_tintedPenumbra = m_renderer.createTexture(tintedPenumbraPicture(), assets::TextureFilter::Linear);
    return m_tintedPenumbra;
}

TextureCache::NormalPicture TextureCache::normalPicture(assets::AssetId id, const Rect& frame, int degrees, bool flipX,
                                                        bool flipY) {
    NormalPicture out;
    const int turn = ((degrees % 360) + 360) % 360;
    if (turn == 0 && !flipX && !flipY) {
        out.texture = get(id);
        if (!isMissing(out.texture)) out.source = frame;
        return out;
    }
    const auto sixteenths = [](float v) { return static_cast<int>(std::lround(std::clamp(v, -1e6f, 1e6f) * 16.0f)); };
    const NormalKey key{id,
                        sixteenths(frame.x),
                        sixteenths(frame.y),
                        sixteenths(frame.w),
                        sixteenths(frame.h),
                        turn,
                        (flipX ? 1 : 0) | (flipY ? 2 : 0)};
    if (const auto it = m_normals.find(key); it != m_normals.end()) {
        it->second.lastScene = m_scene;
        return {it->second.texture, it->second.source};
    }
    const auto* entry = m_assets.find(id);
    const assets::Image* picture =
        entry != nullptr && entry->type == assets::AssetType::Texture ? pictureFor(id) : nullptr;
    if (picture == nullptr) {
        out.texture = get(id); // reports the problem once; drawn as it is
        return out;
    }
    const assets::Image turned = turnNormals(*picture, frame, turn, flipX, flipY);
    if (turned.width <= 0 || turned.height <= 0) return out;
    NormalSlot slot;
    slot.texture = m_renderer.createTexture(turned, entry->filter);
    if (slot.texture == kNoTexture) return out;
    slot.source = {0.0f, 0.0f, static_cast<float>(turned.width), static_cast<float>(turned.height)};
    slot.bytes = assets::textureBytes({turned.width, turned.height}, entry->filter == assets::TextureFilter::Linear);
    slot.lastScene = m_scene;
    m_normalBytes += slot.bytes;
    m_normals.emplace(key, slot);
    return {slot.texture, slot.source};
}

void TextureCache::evictNormals() {
    // As for shaded pictures: those not drawn for a few scenes, the longest unused first.
    constexpr std::uint64_t kRecent = 8;
    std::vector<std::map<NormalKey, NormalSlot>::iterator> old;
    for (auto it = m_normals.begin(); it != m_normals.end(); ++it) {
        if (it->second.lastScene + kRecent < m_scene) old.push_back(it);
    }
    std::sort(old.begin(), old.end(),
              [](const auto& a, const auto& b) { return a->second.lastScene < b->second.lastScene; });
    for (const auto& it : old) {
        if (m_normalBytes <= kMaterialBytes / 2 && m_normals.size() <= kMaterialSlots) break;
        m_renderer.destroyTexture(it->second.texture);
        m_normalBytes -= it->second.bytes;
        m_normals.erase(it);
    }
}

const std::vector<Outline>& TextureCache::pictureOutlines(assets::AssetId id, const Rect& frame) {
    const OutlineKey key{id, static_cast<int>(std::lround(frame.x * 16.0f)),
                         static_cast<int>(std::lround(frame.y * 16.0f)), static_cast<int>(std::lround(frame.w * 16.0f)),
                         static_cast<int>(std::lround(frame.h * 16.0f))};
    if (const auto it = m_pictureOutlines.find(key); it != m_pictureOutlines.end()) return it->second;
    // Many frames of many pictures: start again now and then rather than keep them all.
    if (m_pictureOutlines.size() >= 4096) m_pictureOutlines.clear();
    const assets::Image* image = id.isNil() ? nullptr : pictureFor(id);
    std::vector<Outline> outlines = image != nullptr ? render::pictureOutlines(*image, frame) : std::vector<Outline>{};
    return m_pictureOutlines.emplace(key, std::move(outlines)).first->second;
}

const std::vector<Outline>* TextureCache::keptOutlines(std::uint64_t key) const {
    const auto it = m_keptOutlines.find(key);
    return it != m_keptOutlines.end() ? &it->second : nullptr;
}

const std::vector<Outline>& TextureCache::keepOutlines(std::uint64_t key, std::vector<Outline> outlines) {
    if (m_keptOutlines.size() >= 256) m_keptOutlines.clear();
    return m_keptOutlines.insert_or_assign(key, std::move(outlines)).first->second;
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

TileSheet TextureCache::tiles(assets::AssetId id, Vec2 tileSize, int normalTurn) {
    normalTurn = ((normalTurn % 360) + 360) % 360;
    TileSheet plain;
    const auto* entry = m_assets.find(id);
    const float detail = entry != nullptr && entry->type == assets::AssetType::Texture
                             ? static_cast<float>(std::max(entry->detail, 1))
                             : 1.0f;
    plain.cell = {tileSize.x * detail, tileSize.y * detail};
    plain.stride = plain.cell;
    const auto drawnPlain = [&] {
        plain.texture = normalTurn != 0 ? normalPicture(id, {}, normalTurn, false, false).texture : get(id);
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
    const SheetKey key{id, cw, ch, normalTurn};
    if (const auto it = m_sheets.find(key); it != m_sheets.end()) return it->second;
    if (m_plainSheets.contains(key)) return drawnPlain();

    auto bytes = m_files.readBinary(entry->path);
    if (!bytes) return drawnPlain(); // reports the error
    auto image = assets::decodeImage(bytes.value(), m_files.describe(entry->path));
    if (!image) return drawnPlain();
    if (normalTurn != 0) image.value() = turnNormals(image.value(), {}, normalTurn, false, false);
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

std::shared_ptr<const shading::Program> TextureCache::shader(assets::AssetId id) {
    if (id.isNil()) {
        static const auto plain = std::make_shared<const shading::Program>(shading::plainProgram());
        return plain;
    }
    if (const auto it = m_previews.find(id); it != m_previews.end()) return it->second;
    if (const auto it = m_shaders.find(id); it != m_shaders.end()) return it->second;
    if (m_failedShaders.contains(id)) return nullptr;
    const auto fail = [&](const std::string& message) -> std::shared_ptr<const shading::Program> {
        // The sprite is drawn without it: a broken shader never stops a game.
        log::error("Shader {}: {} (the sprites that use it are drawn without it)", id.toString(), message);
        m_failedShaders.emplace(id, true);
        return nullptr;
    };
    const auto* entry = m_assets.find(id);
    if (entry == nullptr) return fail("not found in the project's assets");
    if (entry->type != assets::AssetType::Shader) return fail("asset '" + entry->name + "' is not a shader");
    auto text = m_files.readText(entry->path);
    if (!text) return fail(text.error().message);
    auto compiled = shading::compile(text.value());
    if (!compiled.ok()) return fail("'" + entry->name + "', " + compiled.error.describe());
    auto program = std::make_shared<const shading::Program>(std::move(*compiled.program));
    m_shaders.emplace(id, program);
    return program;
}

void TextureCache::forgetShader(assets::AssetId id) {
    m_shaders.erase(id);
    m_failedShaders.erase(id);
    m_previews.erase(id);
}

shading::CompileResult TextureCache::previewShader(assets::AssetId id, std::string_view source) {
    shading::CompileResult result = shading::compile(source);
    // A shader with a problem keeps showing the last one that worked.
    if (result.ok() && !id.isNil()) {
        m_previews[id] = std::make_shared<const shading::Program>(*result.program);
        m_failedShaders.erase(id);
    }
    return result;
}

const assets::Image* TextureCache::pictureFor(assets::AssetId id) {
    if (const auto it = m_pictures.find(id); it != m_pictures.end()) return &it->second;
    const auto* entry = m_assets.find(id);
    if (entry == nullptr) return nullptr;
    auto bytes = m_files.readBinary(entry->path);
    if (!bytes) return nullptr;
    auto image = assets::decodeImage(bytes.value(), m_files.describe(entry->path));
    if (!image) return nullptr;
    return &m_pictures.emplace(id, std::move(image.value())).first->second;
}

TextureCache::LookupPicture TextureCache::colorLookup(assets::AssetId id) {
    LookupPicture out;
    if (id.isNil() || m_badLookups.contains(id)) return out;
    const assets::Image* image = pictureFor(id);
    const TextureHandle texture = image != nullptr ? get(id) : kNoTexture;
    int n = 0;
    if (image != nullptr) {
        for (int size = 2; size <= 64; ++size) {
            if (image->width == size * size && image->height == size) n = size;
        }
    }
    if (n == 0 || texture == kNoTexture || isMissing(texture)) {
        const auto* entry = m_assets.find(id);
        log::warn("Colour grading: the look-up picture {} is not N*N x N pixels (N from 2 to 64), so it is not used",
                  entry != nullptr ? entry->name : std::string("(missing)"));
        m_badLookups.insert(id);
        return out;
    }
    out.texture = texture;
    out.image = image;
    out.size = n;
    return out;
}

Material TextureCache::material(const MaterialRequest& request, IRenderer2D& drawing) {
    Material out;
    const auto program = shader(request.shader);
    if (program == nullptr) return out;
    const TextureHandle picture = get(request.texture);
    if (isMissing(picture)) return out;
    const auto* entry = m_assets.find(request.texture);
    if (entry == nullptr) return out;

    // The frame in whole picture pixels, inside the picture.
    const Vec2i pictureSize = m_renderer.textureSize(picture);
    int x0 = 0;
    int y0 = 0;
    int x1 = pictureSize.x;
    int y1 = pictureSize.y;
    if (!request.source.empty()) {
        const auto whole = [](float v, int most) {
            return std::clamp(static_cast<int>(std::lround(std::clamp(v, -1e6f, 1e6f))), 0, most);
        };
        x0 = whole(request.source.left(), pictureSize.x);
        y0 = whole(request.source.top(), pictureSize.y);
        x1 = whole(request.source.right(), pictureSize.x);
        y1 = whole(request.source.bottom(), pictureSize.y);
    }
    if (x1 <= x0 || y1 <= y0) return out;
    const shading::Frame frame{x0, y0, x1 - x0, y1 - y0};
    const int margin = program->margin;
    const int width = frame.w + 2 * margin;
    const int height = frame.h + 2 * margin;
    if (width > kMaxMaterialSide || height > kMaxMaterialSide) {
        if (m_warned.emplace(std::pair{request.texture, program->hash}, true).second) {
            log::warn("Picture '{}': with its shader it would be {}x{} pixels, more than {} a side; it is drawn "
                      "without the shader",
                      entry->name, width, height, kMaxMaterialSide);
        }
        return out;
    }

    MaterialKey key{request.texture,
                    frame.x,
                    frame.y,
                    frame.w,
                    frame.h,
                    program->hash,
                    shading::paramValues(*program, request.params),
                    request.premultiply};
    auto [it, made] = m_slots.try_emplace(key);
    MaterialSlot& slot = it->second;
    if (made) {
        slot.texture = m_renderer.createMaterialTexture({width, height}, entry->filter);
        if (slot.texture == kNoTexture) {
            m_slots.erase(it);
            if (m_warned.emplace(std::pair{request.texture, std::uint64_t{0}}, true).second) {
                log::warn("Picture '{}': the renderer cannot make shaded pictures; drawn without its shader",
                          entry->name);
            }
            return out;
        }
        slot.bytes = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) * 4u;
        m_materialBytes += slot.bytes;
    }
    slot.lastScene = m_scene;

    const bool stale = !slot.baked || (program->usesTime && slot.time != request.time);
    if (stale) {
        const bool onGpu = drawing.bakesOnGpu();
        bool bake = true;
        if (!onGpu) {
            // On the processor, a picture that changes with the time and was
            // worked out in the last scene waits a scene when this one has
            // done enough already (counted in steps, so runs stay repeatable).
            const std::uint64_t cost = shading::bakeCost(*program, frame.w, frame.h);
            if (slot.baked && m_sceneWork + cost > kProcessorBakeSteps && slot.bakedScene + 1 >= m_scene) {
                bake = false;
            } else {
                m_sceneWork += cost;
            }
        }
        if (bake) {
            MaterialBake work;
            work.target = slot.texture;
            work.source = picture;
            work.image = onGpu ? nullptr : pictureFor(request.texture);
            if (!onGpu && work.image == nullptr) return out;
            work.program = program;
            work.settings.frame = frame;
            work.settings.smooth = entry->filter == assets::TextureFilter::Linear;
            work.settings.time = static_cast<float>(request.time);
            work.settings.params = key.params;
            work.settings.premultiply = request.premultiply;
            drawing.bakeMaterial(work);
            slot.baked = true;
            slot.time = request.time;
            slot.bakedScene = m_scene;
            ++m_bakes;
        }
    }
    out.texture = slot.texture;
    out.source = {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
    out.margin = margin;
    out.frameSize = {static_cast<float>(frame.w), static_cast<float>(frame.h)};
    return out;
}

void TextureCache::beginScene() {
    ++m_scene;
    m_sceneWork = 0;
    m_bakesLastScene = m_bakes;
    m_bakes = 0;
    if (m_materialBytes > kMaterialBytes || m_slots.size() > kMaterialSlots) evictMaterials();
    if (m_normalBytes > kMaterialBytes / 2 || m_normals.size() > kMaterialSlots) evictNormals();
}

void TextureCache::evictMaterials() {
    // Those not drawn in the last few scenes, the longest unused first. A
    // picture drawn in this frame is never let go (a frame can draw several
    // scenes, and its drawing may still be waiting in a FrameRecorder).
    constexpr std::uint64_t kRecent = 8;
    std::vector<std::map<MaterialKey, MaterialSlot>::iterator> old;
    for (auto it = m_slots.begin(); it != m_slots.end(); ++it) {
        if (it->second.lastScene + kRecent < m_scene) old.push_back(it);
    }
    std::sort(old.begin(), old.end(),
              [](const auto& a, const auto& b) { return a->second.lastScene < b->second.lastScene; });
    for (const auto& it : old) {
        if (m_materialBytes <= kMaterialBytes && m_slots.size() <= kMaterialSlots) break;
        m_renderer.destroyTexture(it->second.texture);
        m_materialBytes -= it->second.bytes;
        m_slots.erase(it);
    }
}

} // namespace px::render
