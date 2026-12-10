#include "px/platform_sdl/SdlRenderer2D.hpp"

#include "px/assets/Mipmaps.hpp"
#include "px/core/Log.hpp"
#include "px/render/NormalLighting.hpp"
#include "px/shading/Shader.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <vector>

namespace px::platform {

SdlRenderer2D::SdlRenderer2D(SDL_Renderer* renderer) : m_renderer(renderer) {}

SdlRenderer2D::~SdlRenderer2D() {
    for (SDL_Texture* t : m_textures) {
        if (t != nullptr) SDL_DestroyTexture(t);
    }
    for (const auto& levels : m_levels) {
        for (SDL_Texture* t : levels)
            SDL_DestroyTexture(t);
    }
    if (m_lightMap != nullptr) SDL_DestroyTexture(m_lightMap);
    if (m_lightTexture != nullptr) SDL_DestroyTexture(m_lightTexture);
    if (m_lightCells != nullptr) SDL_DestroyTexture(m_lightCells);
    if (m_normals != nullptr) SDL_DestroyTexture(m_normals);
    for (const auto& [size, texture] : m_shadeTextures)
        SDL_DestroyTexture(texture);
    for (const auto& lit : m_litTextures) {
        if (lit.first != nullptr) SDL_DestroyTexture(lit.first);
    }
    if (m_glyphs != nullptr) SDL_DestroyTexture(m_glyphs);
    for (const EffectTextures& t : m_effectTextures) {
        if (t.target != nullptr) SDL_DestroyTexture(t.target);
        if (t.result != nullptr) SDL_DestroyTexture(t.result);
    }
}

SDL_Texture* SdlRenderer2D::makeTexture(const assets::Image& image, bool nearest) {
    SDL_Texture* texture =
        SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, image.width, image.height);
    if (texture == nullptr) {
        log::error("SDL_CreateTexture({}x{}) failed: {}", image.width, image.height, SDL_GetError());
        return nullptr;
    }
    if (!SDL_UpdateTexture(texture, nullptr, image.pixels.data(), image.width * 4)) {
        log::error("SDL_UpdateTexture failed: {}", SDL_GetError());
        SDL_DestroyTexture(texture);
        return nullptr;
    }
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    return texture;
}

render::TextureHandle SdlRenderer2D::createTexture(const assets::Image& image, assets::TextureFilter filter) {
    const bool nearest = filter == assets::TextureFilter::Nearest;
    SDL_Texture* texture = makeTexture(image, nearest);
    if (texture == nullptr) return render::kNoTexture;
    // Smooth pictures get their smaller copies (mipmaps), made like the GPU renderer's.
    std::vector<SDL_Texture*> levels;
    if (!nearest) {
        for (const assets::Image& level : assets::makeMipLevels(image)) {
            SDL_Texture* copy = makeTexture(level, false);
            if (copy == nullptr) break; // drawn from the copies made so far
            levels.push_back(copy);
        }
    }
    return store(texture, nearest, std::move(levels));
}

render::TextureHandle SdlRenderer2D::store(SDL_Texture* texture, bool nearest, std::vector<SDL_Texture*> levels) {
    for (std::size_t i = 0; i < m_textures.size(); ++i) {
        if (m_textures[i] == nullptr) {
            m_textures[i] = texture;
            m_nearest[i] = nearest;
            m_levels[i] = std::move(levels);
            return static_cast<render::TextureHandle>(i + 1);
        }
    }
    m_textures.push_back(texture);
    m_nearest.push_back(nearest);
    m_levels.push_back(std::move(levels));
    return static_cast<render::TextureHandle>(m_textures.size());
}

render::TextureHandle SdlRenderer2D::createMaterialTexture(Vec2i size, assets::TextureFilter filter) {
    // A shader's picture (docs/shaders.md): worked out on the processor and
    // sent again whenever it changes. A smooth one has its smaller copies
    // (mipmaps) too, made from it each time, as the GPU renderer makes them.
    const auto make = [&](Vec2i s) {
        SDL_Texture* texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                                 std::max(1, s.x), std::max(1, s.y));
        if (texture == nullptr) {
            log::error("SDL_CreateTexture(material {}x{}) failed: {}", s.x, s.y, SDL_GetError());
            return texture;
        }
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, filter == assets::TextureFilter::Nearest ? SDL_SCALEMODE_NEAREST
                                                                                  : SDL_SCALEMODE_LINEAR);
        return texture;
    };
    SDL_Texture* texture = make(size);
    if (texture == nullptr) return render::kNoTexture;
    const bool nearest = filter == assets::TextureFilter::Nearest;
    std::vector<SDL_Texture*> levels;
    if (!nearest) {
        for (const Vec2i s : assets::mipLevelSizes({std::max(1, size.x), std::max(1, size.y)})) {
            SDL_Texture* copy = make(s);
            if (copy == nullptr) break;
            levels.push_back(copy);
        }
    }
    return store(texture, nearest, std::move(levels));
}

void SdlRenderer2D::updateTexture(render::TextureHandle texture, const assets::Image& image) {
    SDL_Texture* t = lookup(texture);
    if (t == nullptr || image.width <= 0 || image.height <= 0) return;
    float w = 0.0f;
    float h = 0.0f;
    SDL_GetTextureSize(t, &w, &h);
    if (static_cast<int>(w) != image.width || static_cast<int>(h) != image.height) return;
    // SDL draws what was asked before with the old pixels (it sends its batch first).
    if (!SDL_UpdateTexture(t, nullptr, image.pixels.data(), image.width * 4)) {
        log::warn("SDL_UpdateTexture({}x{}) failed: {}", image.width, image.height, SDL_GetError());
    }
    const auto& levels = m_levels[texture - 1];
    if (levels.empty()) return;
    const std::vector<assets::Image> copies = assets::makeMipLevels(image, static_cast<int>(levels.size()) + 1);
    for (std::size_t i = 0; i < levels.size() && i < copies.size(); ++i) {
        SDL_UpdateTexture(levels[i], nullptr, copies[i].pixels.data(), copies[i].width * 4);
    }
}

render::TextureHandle SdlRenderer2D::createRenderTarget(Vec2i size) {
    SDL_Texture* texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                             std::max(1, size.x), std::max(1, size.y));
    if (texture == nullptr) {
        log::error("SDL_CreateTexture(render target {}x{}) failed: {}", size.x, size.y, SDL_GetError());
        return render::kNoTexture;
    }
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    return store(texture, true);
}

bool SdlRenderer2D::setRenderTarget(render::TextureHandle target) {
    SDL_Texture* texture = target == render::kNoTexture ? nullptr : lookup(target);
    if (target != render::kNoTexture && texture == nullptr) return false;
    return SDL_SetRenderTarget(m_renderer, texture);
}

SDL_Surface* SdlRenderer2D::readPixels() {
    SDL_Surface* surface = SDL_RenderReadPixels(m_renderer, nullptr);
    if (surface == nullptr) log::warn("Could not read back the picture: {}", SDL_GetError());
    return surface;
}

std::string SdlRenderer2D::name() const {
    const char* backend = SDL_GetRendererName(m_renderer);
    return std::format("classic ({})", backend != nullptr ? backend : "?");
}

std::vector<std::uint8_t> WindowRenderer::readPixelsPng() {
    std::vector<std::uint8_t> out;
    SDL_Surface* surface = readPixels();
    if (surface == nullptr) return out;
    SDL_IOStream* io = SDL_IOFromDynamicMem();
    if (io != nullptr && SDL_SavePNG_IO(surface, io, false)) {
        const Sint64 size = SDL_TellIO(io);
        const auto* data = static_cast<const std::uint8_t*>(
            SDL_GetPointerProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, nullptr));
        if (data != nullptr && size > 0) out.assign(data, data + size);
    }
    if (io != nullptr) SDL_CloseIO(io);
    SDL_DestroySurface(surface);
    return out;
}

SDL_Texture* SdlRenderer2D::lookup(render::TextureHandle texture) const {
    if (texture == render::kNoTexture || texture > m_textures.size()) return nullptr;
    return m_textures[texture - 1];
}

void SdlRenderer2D::destroyTexture(render::TextureHandle texture) {
    if (SDL_Texture* t = lookup(texture)) {
        SDL_DestroyTexture(t);
        m_textures[texture - 1] = nullptr;
        for (SDL_Texture* level : m_levels[texture - 1])
            SDL_DestroyTexture(level);
        m_levels[texture - 1].clear();
    }
}

Vec2i SdlRenderer2D::textureSize(render::TextureHandle texture) const {
    float w = 0.0f;
    float h = 0.0f;
    if (SDL_Texture* t = lookup(texture)) SDL_GetTextureSize(t, &w, &h);
    return {static_cast<int>(w), static_cast<int>(h)};
}

void SdlRenderer2D::beginFrame(Color c) {
    if (!m_effectStack.empty()) {
        // Effects begun and never ended (a bug elsewhere) do not carry over.
        SDL_SetRenderTarget(m_renderer, m_effectStack.front().previous);
        m_effectStack.clear();
    }
    if (!m_litStack.empty()) {
        SDL_SetRenderTarget(m_renderer, m_litStack.front().previous);
        m_litStack.clear();
    }
    m_lightsKept = false;
    // In a window that shows the game at its own size, the borders around the game are
    // black and only the game's area gets its background colour.
    // (SdlPlatform::applyPresentation sets the viewport to the game's area.)
    SDL_Rect viewport{};
    if (SDL_GetRenderTarget(m_renderer) == nullptr && SDL_RenderViewportSet(m_renderer) &&
        SDL_GetRenderViewport(m_renderer, &viewport) && viewport.w > 0 && viewport.h > 0) {
        SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
        SDL_RenderClear(m_renderer); // the whole window, ignoring the viewport
        SDL_SetRenderDrawColor(m_renderer, c.r, c.g, c.b, c.a);
        const SDL_FRect area{0.0f, 0.0f, static_cast<float>(viewport.w), static_cast<float>(viewport.h)};
        SDL_RenderFillRect(m_renderer, &area);
        return;
    }
    SDL_SetRenderDrawColor(m_renderer, c.r, c.g, c.b, c.a);
    SDL_RenderClear(m_renderer);
}

void SdlRenderer2D::drawSprite(const render::SpriteDraw& draw) {
    SDL_Texture* texture = lookup(draw.texture);
    if (texture == nullptr) return;
    Rect source = draw.source;
    if (const auto& levels = m_levels[draw.texture - 1]; !levels.empty()) {
        // Drawn much smaller than it is: from the copy nearest its size on the screen.
        float sx = 1.0f;
        float sy = 1.0f;
        SDL_GetRenderScale(m_renderer, &sx, &sy);
        float w = 0.0f;
        float h = 0.0f;
        SDL_GetTextureSize(texture, &w, &h);
        const Vec2i size{static_cast<int>(w), static_cast<int>(h)};
        const int level = assets::mipLevelFor(source, size, draw.dest, {sx, sy}, static_cast<int>(levels.size()));
        if (level > 0) {
            texture = levels[static_cast<std::size_t>(level - 1)];
            SDL_GetTextureSize(texture, &w, &h);
            source = assets::mipSource(source, size, {static_cast<int>(w), static_cast<int>(h)});
        }
    }
    // Pixel art with soft edges between its pixels is SDL's own pixel-art
    // filtering (the GPU renderer's shader copies its arithmetic).
    const bool nearest = m_nearest[draw.texture - 1];
    SDL_SetTextureScaleMode(texture, !nearest            ? SDL_SCALEMODE_LINEAR
                                     : draw.smoothPixels ? SDL_SCALEMODE_PIXELART
                                                         : SDL_SCALEMODE_NEAREST);
    SDL_SetTextureColorMod(texture, draw.tint.r, draw.tint.g, draw.tint.b);
    SDL_SetTextureAlphaMod(texture, draw.tint.a);

    const SDL_FRect dst{draw.dest.x, draw.dest.y, draw.dest.w, draw.dest.h};
    const SDL_FRect src{source.x, source.y, source.w, source.h};
    const SDL_FRect* srcPtr = source.empty() ? nullptr : &src;
    int flip = SDL_FLIP_NONE;
    if (draw.flipX) flip |= SDL_FLIP_HORIZONTAL;
    if (draw.flipY) flip |= SDL_FLIP_VERTICAL;
    // Multiply is SDL's own (colour times what is there, by see-through-ness:
    // the picture's colours are multiplied by it first, docs/shaders.md#blend-modes).
    const bool blended = draw.blend != render::BlendMode::Normal;
    if (blended) {
        SDL_SetTextureBlendMode(texture, draw.blend == render::BlendMode::Add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_MUL);
    }
    if (draw.rotation == 0.0f && flip == SDL_FLIP_NONE) {
        SDL_RenderTexture(m_renderer, texture, srcPtr, &dst);
    } else {
        const SDL_FPoint center{draw.dest.w * draw.pivot.x, draw.dest.h * draw.pivot.y};
        SDL_RenderTextureRotated(m_renderer, texture, srcPtr, &dst, draw.rotation, &center,
                                 static_cast<SDL_FlipMode>(flip));
    }
    if (blended) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
}

void SdlRenderer2D::fillRect(const Rect& rect, Color c) {
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(m_renderer, c.r, c.g, c.b, c.a);
    const SDL_FRect r{rect.x, rect.y, rect.w, rect.h};
    SDL_RenderFillRect(m_renderer, &r);
}

void SdlRenderer2D::drawRect(const Rect& rect, Color c) {
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(m_renderer, c.r, c.g, c.b, c.a);
    const SDL_FRect r{rect.x, rect.y, rect.w, rect.h};
    SDL_RenderRect(m_renderer, &r);
}

void SdlRenderer2D::drawDebugText(Vec2 position, std::string_view text, Color c) {
    SDL_SetRenderDrawColor(m_renderer, c.r, c.g, c.b, c.a);
    const std::string copy(text); // SDL needs a NUL-terminated string
    SDL_RenderDebugText(m_renderer, position.x, position.y, copy.c_str());
}

namespace {

// Said once, the first time each is drawn; the phone checks read these lines
// (docs/lighting.md#on-phones).
void sayShadows() {
    static bool said = false;
    if (said) return;
    said = true;
    log::info("Shadows: drawn (lights with shadows in a picture of their own, added to the light map)");
}

void sayLitLayers() {
    static bool said = false;
    if (said) return;
    said = true;
    log::info("Layers the darkness does not cover: drawn (the lit layers in a picture of their own)");
}

void sayNormals() {
    static bool said = false;
    if (said) return;
    said = true;
    log::info("Normal maps: shaded on the processor (the classic renderer reads the normal picture back)");
}

constexpr int kFirstGlyph = 32;
constexpr int kGlyphCount = 95; // ' ' to '~'
} // namespace

bool SdlRenderer2D::makeGlyphAtlas() {
    if (m_glyphs != nullptr) return true;
    if (m_glyphsBroken) return false;
    m_glyphs = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, kGlyphCount * 8, 8);
    SDL_Texture* previous = SDL_GetRenderTarget(m_renderer);
    if (m_glyphs == nullptr || !SDL_SetRenderTarget(m_renderer, m_glyphs)) {
        log::warn("Larger text is drawn small: no glyph texture ({})", SDL_GetError());
        if (m_glyphs != nullptr) SDL_DestroyTexture(m_glyphs);
        m_glyphs = nullptr;
        m_glyphsBroken = true;
        SDL_SetRenderTarget(m_renderer, previous);
        return false;
    }
    SDL_SetTextureBlendMode(m_glyphs, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(m_renderer, 255, 255, 255, 0);
    SDL_RenderClear(m_renderer);
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(m_renderer, 255, 255, 255, 255);
    std::string all;
    for (int i = 0; i < kGlyphCount; ++i) all.push_back(static_cast<char>(kFirstGlyph + i));
    SDL_RenderDebugText(m_renderer, 0.0f, 0.0f, all.c_str());
    SDL_SetRenderTarget(m_renderer, previous);
    SDL_SetTextureBlendMode(m_glyphs, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(m_glyphs, SDL_SCALEMODE_NEAREST);
    return true;
}

void SdlRenderer2D::drawDebugTextScaled(Vec2 position, std::string_view text, Color c, float scale) {
    if (std::fabs(scale - 1.0f) < 0.001f || !(scale > 0.0f) || !makeGlyphAtlas()) {
        drawDebugText(position, text, c);
        return;
    }
    SDL_SetTextureColorMod(m_glyphs, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(m_glyphs, c.a);
    const float size = 8.0f * scale;
    float x = position.x;
    for (const char ch : text) {
        const int code = static_cast<unsigned char>(ch);
        if ((code & 0xC0) == 0x80) continue; // the rest of a UTF-8 letter: one '?' for it
        // Like SDL's own: anything outside plain ASCII shows as '?'.
        const int index = (code >= kFirstGlyph && code < kFirstGlyph + kGlyphCount ? code : '?') - kFirstGlyph;
        if (code != ' ') {
            const SDL_FRect src{static_cast<float>(index * 8), 0.0f, 8.0f, 8.0f};
            const SDL_FRect dst{x, position.y, size, size};
            SDL_RenderTexture(m_renderer, m_glyphs, &src, &dst);
        }
        x += size;
    }
}

void SdlRenderer2D::endFrame() { SDL_RenderPresent(m_renderer); }

void SdlRenderer2D::fillRectAdditive(const Rect& rect, Color c) {
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_ADD);
    SDL_SetRenderDrawColor(m_renderer, c.r, c.g, c.b, c.a);
    const SDL_FRect r{rect.x, rect.y, rect.w, rect.h};
    SDL_RenderFillRect(m_renderer, &r);
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
}

void SdlRenderer2D::setClip(std::optional<Rect> area) {
    if (!area) {
        SDL_SetRenderClipRect(m_renderer, nullptr);
        return;
    }
    const SDL_Rect r{static_cast<int>(std::lround(area->x)), static_cast<int>(std::lround(area->y)),
                     static_cast<int>(std::lround(area->w)), static_cast<int>(std::lround(area->h))};
    SDL_SetRenderClipRect(m_renderer, &r);
}

bool SdlRenderer2D::beginLights(Vec2 size, Color ambient, float detail) {
    if (m_lightingBroken || m_lighting || size.x < 1.0f || size.y < 1.0f) return false;
    detail = std::clamp(detail, 1.0f, 4.0f);
    const Vec2i pixels{static_cast<int>(std::ceil(size.x * detail)), static_cast<int>(std::ceil(size.y * detail))};
    if (m_lightMap == nullptr || pixels != m_lightMapSize) {
        if (m_lightMap != nullptr) SDL_DestroyTexture(m_lightMap);
        m_lightMap = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, pixels.x, pixels.y);
        if (m_lightMap == nullptr) {
            log::warn("Lighting is off: no light map ({})", SDL_GetError());
            m_lightingBroken = true;
            return false;
        }
        SDL_SetTextureBlendMode(m_lightMap, SDL_BLENDMODE_MOD);
        SDL_SetTextureScaleMode(m_lightMap, SDL_SCALEMODE_LINEAR);
        m_lightMapSize = pixels;
    }
    if (m_lightTexture == nullptr) {
        // A soft round light: bright in the middle, fading to nothing at the edge.
        constexpr int kSize = 128;
        std::vector<std::uint8_t> pixelsRgba(static_cast<std::size_t>(kSize * kSize * 4));
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const float dx = (static_cast<float>(x) + 0.5f) / (kSize * 0.5f) - 1.0f;
                const float dy = (static_cast<float>(y) + 0.5f) / (kSize * 0.5f) - 1.0f;
                const float d = std::min(1.0f, std::sqrt(dx * dx + dy * dy));
                const float v = (1.0f - d) * (1.0f - d) * (1.0f + 2.0f * d); // smooth to the edge
                const auto b = static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
                std::uint8_t* p = &pixelsRgba[static_cast<std::size_t>((y * kSize + x) * 4)];
                p[0] = b;
                p[1] = b;
                p[2] = b;
                p[3] = 255;
            }
        }
        m_lightTexture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, kSize, kSize);
        if (m_lightTexture == nullptr || !SDL_UpdateTexture(m_lightTexture, nullptr, pixelsRgba.data(), kSize * 4)) {
            log::warn("Lighting is off: no light texture ({})", SDL_GetError());
            m_lightingBroken = true;
            return false;
        }
        SDL_SetTextureBlendMode(m_lightTexture, SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(m_lightTexture, SDL_SCALEMODE_LINEAR);
    }
    m_lightsKept = false;
    m_lightPrevious = SDL_GetRenderTarget(m_renderer);
    if (!SDL_SetRenderTarget(m_renderer, m_lightMap)) {
        log::warn("Lighting is off: cannot draw the light map ({})", SDL_GetError());
        m_lightingBroken = true;
        return false;
    }
    SDL_SetRenderDrawColor(m_renderer, ambient.r, ambient.g, ambient.b, 255);
    SDL_RenderClear(m_renderer);
    m_lightSize = size;
    m_lightDetail = detail;
    m_normalsRead = false;
    m_lighting = true;
    return true;
}

void SdlRenderer2D::drawLight(Vec2 centre, float radius, Color c) {
    if (!m_lighting || radius <= 0.0f) return;
    SDL_SetTextureColorMod(m_lightTexture, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(m_lightTexture, c.a);
    const SDL_FRect dst{centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f};
    SDL_RenderTexture(m_renderer, m_lightTexture, nullptr, &dst);
}

void SdlRenderer2D::endLights() {
    if (!m_lighting) return;
    keepLights();
    applyLights();
    m_lightsKept = false;
}

void SdlRenderer2D::keepLights() {
    if (!m_lighting) return;
    if (m_inCells) endLightCells();
    m_lighting = false;
    SDL_SetRenderTarget(m_renderer, m_lightPrevious);
    m_lightsKept = true;
}

void SdlRenderer2D::applyLights() {
    if (!m_lightsKept) return;
    // The light map multiplies what was drawn (smoothly scaled up to the screen).
    const SDL_FRect src{0, 0, m_lightSize.x * m_lightDetail, m_lightSize.y * m_lightDetail};
    const SDL_FRect dst{0, 0, m_lightSize.x, m_lightSize.y};
    SDL_RenderTexture(m_renderer, m_lightMap, &src, &dst);
}

void SdlRenderer2D::drawTriangles(render::TextureHandle texture, std::span<const render::GeometryVertex> corners,
                                  render::BlendMode blend) {
    const std::size_t count = corners.size() / 3 * 3;
    if (count == 0) return;
    SDL_Texture* picture = nullptr;
    if (texture != render::kNoTexture) {
        picture = lookup(texture);
        if (picture == nullptr) return;
    }
    const SDL_BlendMode mode = blend == render::BlendMode::Add        ? SDL_BLENDMODE_ADD
                               : blend == render::BlendMode::Multiply ? SDL_BLENDMODE_MUL
                                                                      : SDL_BLENDMODE_BLEND;
    // Colours as c / 255 in floats, as the GPU renderer sends them.
    std::vector<SDL_Vertex> sdlCorners(count);
    for (std::size_t i = 0; i < count; ++i) {
        const render::GeometryVertex& v = corners[i];
        sdlCorners[i].position = {v.position.x, v.position.y};
        sdlCorners[i].color = {static_cast<float>(v.color.r) / 255.0f, static_cast<float>(v.color.g) / 255.0f,
                               static_cast<float>(v.color.b) / 255.0f, static_cast<float>(v.color.a) / 255.0f};
        sdlCorners[i].tex_coord = {v.uv.x, v.uv.y};
    }
    if (picture != nullptr) {
        SDL_SetTextureBlendMode(picture, mode);
        SDL_SetTextureColorMod(picture, 255, 255, 255);
        SDL_SetTextureAlphaMod(picture, 255);
        SDL_SetTextureScaleMode(picture, m_nearest[texture - 1] ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    } else {
        SDL_SetRenderDrawBlendMode(m_renderer, mode);
    }
    SDL_RenderGeometry(m_renderer, picture, sdlCorners.data(), static_cast<int>(count), nullptr, 0);
    if (picture != nullptr) {
        SDL_SetTextureBlendMode(picture, SDL_BLENDMODE_BLEND);
    } else {
        SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
    }
}

bool SdlRenderer2D::beginLightCells(Vec2 size) {
    if (!m_lighting || m_inCells || size.x < 1.0f || size.y < 1.0f) return false;
    const Vec2i pixels{static_cast<int>(std::ceil(size.x)), static_cast<int>(std::ceil(size.y))};
    if (m_lightCells == nullptr || pixels.x > m_lightCellsSize.x || pixels.y > m_lightCellsSize.y) {
        // Only ever grown, as the GPU renderer's (the same sizes in both).
        const Vec2i grown{std::max(pixels.x, m_lightCellsSize.x), std::max(pixels.y, m_lightCellsSize.y)};
        if (m_lightCells != nullptr) SDL_DestroyTexture(m_lightCells);
        m_lightCells =
            SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, grown.x, grown.y);
        m_lightCellsSize = grown;
        if (m_lightCells == nullptr) {
            log::warn("Shadows are off: no picture for lights with shadows ({})", SDL_GetError());
            m_lightCellsSize = {};
            return false;
        }
        SDL_SetTextureBlendMode(m_lightCells, SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(m_lightCells, SDL_SCALEMODE_NEAREST);
    }
    if (!SDL_SetRenderTarget(m_renderer, m_lightCells)) return false;
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
    SDL_RenderClear(m_renderer);
    m_inCells = true;
    sayShadows();
    return true;
}

void SdlRenderer2D::endLightCells() {
    if (!m_inCells) return;
    m_inCells = false;
    SDL_SetRenderClipRect(m_renderer, nullptr);
    SDL_SetRenderTarget(m_renderer, m_lightMap);
}

bool SdlRenderer2D::beginNormals() {
    if (!m_lighting || m_inCells || m_inNormals || render::normalShadeProgram() == nullptr) return false;
    if (m_normals == nullptr || m_normalsSize != m_lightMapSize) {
        if (m_normals != nullptr) SDL_DestroyTexture(m_normals);
        m_normals = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, m_lightMapSize.x,
                                      m_lightMapSize.y);
        m_normalsSize = m_lightMapSize;
        if (m_normals == nullptr) {
            log::warn("Normal maps are off: no normal picture ({})", SDL_GetError());
            m_normalsSize = {};
            return false;
        }
        SDL_SetTextureScaleMode(m_normals, SDL_SCALEMODE_NEAREST);
    }
    if (!SDL_SetRenderTarget(m_renderer, m_normals)) return false;
    // Drawn in game pixels, at the light map's detail.
    SDL_SetRenderScale(m_renderer, m_lightDetail, m_lightDetail);
    SDL_SetRenderClipRect(m_renderer, nullptr);
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
    SDL_RenderClear(m_renderer);
    m_inNormals = true;
    m_normalsRead = false;
    sayNormals();
    return true;
}

void SdlRenderer2D::endNormals() {
    if (!m_inNormals) return;
    m_inNormals = false;
    SDL_SetRenderClipRect(m_renderer, nullptr);
    SDL_SetRenderScale(m_renderer, 1.0f, 1.0f);
    SDL_SetRenderTarget(m_renderer, m_lightMap);
}

void SdlRenderer2D::shadeLightCell(const Rect& cell, Vec2 at, const render::LightShade& shade) {
    const auto& program = render::normalShadeProgram();
    if (!m_inCells || m_normals == nullptr || program == nullptr) return;
    const int w = static_cast<int>(std::lround(cell.w));
    const int h = static_cast<int>(std::lround(cell.h));
    const int x = static_cast<int>(std::lround(at.x));
    const int y = static_cast<int>(std::lround(at.y));
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > m_normalsSize.x || y + h > m_normalsSize.y) return;
    if (!m_normalsRead) {
        // The normal picture's pixels, once a frame.
        m_normalsRead = true;
        m_normalPixels.clear();
        SDL_SetRenderTarget(m_renderer, m_normals);
        SDL_Surface* read = SDL_RenderReadPixels(m_renderer, nullptr);
        SDL_Surface* rgba = read != nullptr ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32) : nullptr;
        if (rgba != nullptr && rgba->w == m_normalsSize.x && rgba->h == m_normalsSize.y) {
            m_normalPixels.resize(static_cast<std::size_t>(rgba->w) * static_cast<std::size_t>(rgba->h) * 4u);
            for (int row = 0; row < rgba->h; ++row) {
                std::memcpy(&m_normalPixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(rgba->w) * 4u],
                            static_cast<const std::uint8_t*>(rgba->pixels) +
                                static_cast<std::size_t>(row) * static_cast<std::size_t>(rgba->pitch),
                            static_cast<std::size_t>(rgba->w) * 4u);
            }
        } else {
            log::warn("Normal maps: the normal picture cannot be read back ({})", SDL_GetError());
        }
        if (rgba != nullptr) SDL_DestroySurface(rgba);
        if (read != nullptr) SDL_DestroySurface(read);
        SDL_SetRenderTarget(m_renderer, m_lightCells);
    }
    if (m_normalPixels.empty()) return;
    // The light's share for each pixel, worked out by the same program the GPU renderer runs.
    const shading::Picture picture{m_normalPixels.data(), m_normalsSize.x, m_normalsSize.y};
    shading::bake(*program, picture, render::shadeSettings(shade, {x, y, w, h}), m_shadePixels);
    if (m_shadePixels.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u) return;
    SDL_Texture*& texture = m_shadeTextures[{w, h}];
    if (texture == nullptr) {
        if (m_shadeTextures.size() > 64) {
            // Many sizes (lights at the screen's edges): start again.
            for (auto& [size, t] : m_shadeTextures) {
                if (t != nullptr) SDL_DestroyTexture(t);
            }
            m_shadeTextures.clear();
            return shadeLightCell(cell, at, shade);
        }
        texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (texture == nullptr) return;
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_MUL);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    }
    SDL_UpdateTexture(texture, nullptr, m_shadePixels.data(), w * 4);
    const SDL_FRect dst{cell.x, cell.y, cell.w, cell.h};
    SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
}

void SdlRenderer2D::addLightCell(const Rect& cell, Vec2 at) {
    if (!m_lighting || m_inCells || m_lightCells == nullptr) return;
    const SDL_FRect src{cell.x, cell.y, cell.w, cell.h};
    const SDL_FRect dst{at.x, at.y, cell.w, cell.h};
    SDL_RenderTexture(m_renderer, m_lightCells, &src, &dst);
}

bool SdlRenderer2D::beginLitLayers() {
    if (!m_lightsKept || m_lighting || m_litStack.size() >= 4) return false;
    // The game's area pixel for pixel, as beginEffects makes it.
    int ow = 0;
    int oh = 0;
    if (!SDL_GetCurrentRenderOutputSize(m_renderer, &ow, &oh) || ow <= 0 || oh <= 0) return false;
    float sx = 1.0f;
    float sy = 1.0f;
    SDL_GetRenderScale(m_renderer, &sx, &sy);
    SDL_Rect viewport{0, 0, static_cast<int>(std::lround(static_cast<float>(ow) / sx)),
                      static_cast<int>(std::lround(static_cast<float>(oh) / sy))};
    Vec2i pixels{ow, oh};
    if (SDL_RenderViewportSet(m_renderer) && SDL_GetRenderViewport(m_renderer, &viewport)) {
        pixels = {static_cast<int>(std::ceil(static_cast<float>(viewport.w) * sx)),
                  static_cast<int>(std::ceil(static_cast<float>(viewport.h) * sy))};
    }
    if (pixels.x <= 0 || pixels.y <= 0) return false;
    const std::size_t depth = m_litStack.size();
    if (m_litTextures.size() <= depth) m_litTextures.resize(depth + 1);
    auto& [texture, size] = m_litTextures[depth];
    if (texture == nullptr || size != pixels) {
        if (texture != nullptr) SDL_DestroyTexture(texture);
        texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, pixels.x, pixels.y);
        size = pixels;
        if (texture == nullptr) {
            log::warn("Layers the darkness does not cover: no picture for the lit layers over them ({})",
                      SDL_GetError());
            size = {};
            return false;
        }
        // Their colours are already multiplied by their see-through-ness.
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    }
    SDL_Rect clip{};
    const bool clipped = SDL_RenderClipEnabled(m_renderer) && SDL_GetRenderClipRect(m_renderer, &clip);
    LitCapture capture;
    capture.previous = SDL_GetRenderTarget(m_renderer);
    capture.texture = texture;
    capture.size = pixels;
    capture.scale = {sx, sy};
    if (!SDL_SetRenderTarget(m_renderer, texture)) return false;
    SDL_SetRenderScale(m_renderer, sx, sy);
    SDL_SetRenderViewport(m_renderer, nullptr);
    SDL_SetRenderClipRect(m_renderer, clipped ? &clip : nullptr);
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 0);
    SDL_RenderClear(m_renderer);
    m_litStack.push_back(capture);
    sayLitLayers();
    return true;
}

void SdlRenderer2D::endLitLayers() {
    if (m_litStack.empty()) return;
    const LitCapture capture = m_litStack.back();
    m_litStack.pop_back();
    // The light map over the lit layers (see-through parts stay see-through),
    // then they over what was drawn before, pixel for pixel.
    applyLights();
    SDL_SetRenderTarget(m_renderer, capture.previous);
    SDL_SetTextureColorMod(capture.texture, 255, 255, 255);
    SDL_SetTextureAlphaMod(capture.texture, 255);
    const SDL_FRect dst{0.0f, 0.0f, static_cast<float>(capture.size.x) / capture.scale.x,
                        static_cast<float>(capture.size.y) / capture.scale.y};
    SDL_RenderTexture(m_renderer, capture.texture, nullptr, &dst);
}

bool SdlRenderer2D::beginEffects(Color clear) {
    if (!canDrawEffects() || m_effectStack.size() >= 4) return false;
    // The drawing area as the GPU renderer works it out (its windowTarget).
    int ow = 0;
    int oh = 0;
    if (!SDL_GetCurrentRenderOutputSize(m_renderer, &ow, &oh) || ow <= 0 || oh <= 0) return false;
    float sx = 1.0f;
    float sy = 1.0f;
    SDL_GetRenderScale(m_renderer, &sx, &sy);
    SDL_Rect viewport{0, 0, static_cast<int>(std::lround(static_cast<float>(ow) / sx)),
                      static_cast<int>(std::lround(static_cast<float>(oh) / sy))};
    Vec2i pixels{ow, oh};
    if (SDL_RenderViewportSet(m_renderer) && SDL_GetRenderViewport(m_renderer, &viewport)) {
        pixels = {static_cast<int>(std::ceil(static_cast<float>(viewport.w) * sx)),
                  static_cast<int>(std::ceil(static_cast<float>(viewport.h) * sy))};
    }
    if (pixels.x <= 0 || pixels.y <= 0 || viewport.w <= 0 || viewport.h <= 0) return false;
    EffectCapture capture;
    capture.previous = SDL_GetRenderTarget(m_renderer);
    capture.view = {static_cast<float>(viewport.w), static_cast<float>(viewport.h)};
    capture.scale = {sx, sy};
    capture.size = render::processorEffectSize(pixels, capture.view, render::processorEffectPixels());
    capture.full = capture.size == pixels;
    const std::size_t depth = m_effectStack.size();
    if (m_effectTextures.size() <= depth) m_effectTextures.resize(depth + 1);
    EffectTextures& textures = m_effectTextures[depth];
    if (textures.target == nullptr || textures.size != capture.size) {
        if (textures.target != nullptr) SDL_DestroyTexture(textures.target);
        if (textures.result != nullptr) SDL_DestroyTexture(textures.result);
        textures.size = capture.size;
        textures.target = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                            capture.size.x, capture.size.y);
        textures.result = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                            capture.size.x, capture.size.y);
        if (textures.target == nullptr || textures.result == nullptr) {
            log::warn("Screen effects are off: no picture for them ({})", SDL_GetError());
            m_effectsBroken = true;
            return false;
        }
        SDL_SetTextureBlendMode(textures.target, SDL_BLENDMODE_NONE);
        SDL_SetTextureBlendMode(textures.result, SDL_BLENDMODE_NONE);
    }
    SDL_Rect clip{};
    const bool clipped = SDL_RenderClipEnabled(m_renderer) && SDL_GetRenderClipRect(m_renderer, &clip);
    if (!SDL_SetRenderTarget(m_renderer, textures.target)) {
        log::warn("Screen effects are off: cannot draw into their picture ({})", SDL_GetError());
        m_effectsBroken = true;
        return false;
    }
    // The same drawing units: at the screen's own scale when the picture is
    // the screen pixel for pixel (then both renderers draw the same pixels).
    if (capture.full) {
        SDL_SetRenderScale(m_renderer, sx, sy);
    } else {
        SDL_SetRenderScale(m_renderer, static_cast<float>(capture.size.x) / capture.view.x,
                           static_cast<float>(capture.size.y) / capture.view.y);
    }
    SDL_SetRenderViewport(m_renderer, nullptr);
    SDL_SetRenderClipRect(m_renderer, clipped ? &clip : nullptr);
    SDL_SetRenderDrawColor(m_renderer, clear.r, clear.g, clear.b, clear.a);
    SDL_RenderClear(m_renderer);
    m_effectStack.push_back(capture);
    return true;
}

void SdlRenderer2D::endEffects(const render::EffectChain& chain) {
    if (m_effectStack.empty()) return;
    const EffectCapture capture = m_effectStack.back();
    m_effectStack.pop_back();
    EffectTextures& textures = m_effectTextures[m_effectStack.size()];
    SDL_Surface* read = SDL_RenderReadPixels(m_renderer, nullptr);
    SDL_Surface* rgba = read != nullptr && read->format != SDL_PIXELFORMAT_RGBA32
                            ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32)
                            : read;
    SDL_Texture* shown = textures.target; // drawn as it is when it cannot be worked out
    if (rgba != nullptr && rgba->w == capture.size.x && rgba->h == capture.size.y) {
        assets::Image image;
        image.width = rgba->w;
        image.height = rgba->h;
        image.pixels.resize(static_cast<std::size_t>(rgba->w) * static_cast<std::size_t>(rgba->h) * 4);
        for (int y = 0; y < rgba->h; ++y) {
            std::memcpy(image.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(rgba->w) * 4,
                        static_cast<const std::uint8_t*>(rgba->pixels) + static_cast<std::size_t>(y) * rgba->pitch,
                        static_cast<std::size_t>(rgba->w) * 4);
        }
        const float perUnit = capture.full ? capture.scale.x : static_cast<float>(capture.size.x) / capture.view.x;
        const render::EffectPlan plan = render::planEffects(chain, capture.size, perUnit);
        const bool shaders = render::processorShaderSteps(plan) <= render::kProcessorEffectSteps;
        if (!shaders && !m_warnedEffectSteps) {
            log::warn("Screen effects: the shaders in them would take too long on the processor, so they are "
                      "skipped here (docs/screen-effects.md#where-effects-run)");
            m_warnedEffectSteps = true;
        }
        render::runEffectsOnProcessor(plan, image, shaders);
        if (SDL_UpdateTexture(textures.result, nullptr, image.pixels.data(), image.width * 4)) shown = textures.result;
    } else {
        log::warn("Screen effects are off: the picture could not be read back ({})", SDL_GetError());
        m_effectsBroken = true;
    }
    if (rgba != nullptr && rgba != read) SDL_DestroySurface(rgba);
    if (read != nullptr) SDL_DestroySurface(read);
    SDL_SetRenderTarget(m_renderer, capture.previous);
    // Pixel for pixel; a smaller picture scaled up smoothly (pixel art: sharp).
    const auto across = static_cast<int>(std::lround(capture.view.x));
    const auto down = static_cast<int>(std::lround(capture.view.y));
    const bool whole =
        across > 0 && down > 0 && capture.size.x % across == 0 && capture.size.y == down * (capture.size.x / across);
    SDL_SetTextureScaleMode(shown, capture.full ? SDL_SCALEMODE_NEAREST
                                   : whole      ? SDL_SCALEMODE_PIXELART
                                                : SDL_SCALEMODE_LINEAR);
    SDL_SetTextureColorMod(shown, 255, 255, 255);
    SDL_SetTextureAlphaMod(shown, 255);
    // Pixel for pixel: the picture is the area's whole pixels, which at a scale
    // between whole numbers is a little more than the view (a 320-unit view at
    // 2.0667 is 662 pixels, not 661.33): drawn into the view it would be
    // squeezed and lose a column.
    const SDL_FRect dst = capture.full ? SDL_FRect{0.0f, 0.0f, static_cast<float>(capture.size.x) / capture.scale.x,
                                                   static_cast<float>(capture.size.y) / capture.scale.y}
                                       : SDL_FRect{0.0f, 0.0f, capture.view.x, capture.view.y};
    SDL_RenderTexture(m_renderer, shown, nullptr, &dst);
}

} // namespace px::platform
