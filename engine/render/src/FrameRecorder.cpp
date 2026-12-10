#include "px/render/FrameRecorder.hpp"

#include <cstring>
#include <string>

namespace px::render {

namespace {
// Reads back what put() wrote.
class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& bytes) : m_bytes(bytes) {}
    [[nodiscard]] bool done() const { return m_at >= m_bytes.size(); }
    std::uint8_t byte() { return m_bytes[m_at++]; }
    float f() {
        float v = 0.0f;
        std::memcpy(&v, m_bytes.data() + m_at, sizeof v);
        m_at += sizeof v;
        return v;
    }
    std::uint32_t u() {
        std::uint32_t v = 0;
        std::memcpy(&v, m_bytes.data() + m_at, sizeof v);
        m_at += sizeof v;
        return v;
    }
    Color color() {
        Color c;
        c.r = byte();
        c.g = byte();
        c.b = byte();
        c.a = byte();
        return c;
    }
    Rect rect() {
        Rect r;
        r.x = f();
        r.y = f();
        r.w = f();
        r.h = f();
        return r;
    }
    Vec2 vec() {
        const float x = f();
        return {x, f()};
    }
    void skip(std::size_t n) { m_at += n; }
    std::string_view text() {
        const std::uint32_t n = u();
        const std::string_view s(reinterpret_cast<const char*>(m_bytes.data() + m_at), n);
        m_at += n;
        return s;
    }

private:
    const std::vector<std::uint8_t>& m_bytes;
    std::size_t m_at = 0;
};

// Where drawing goes that has no place on the real renderer (a light map or
// light cells it could not make): nowhere.
class Discard final : public IRenderer2D {
public:
    [[nodiscard]] TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override {
        return kNoTexture;
    }
    void destroyTexture(TextureHandle) override {}
    [[nodiscard]] Vec2i textureSize(TextureHandle) const override { return {}; }
    void beginFrame(Color) override {}
    void drawSprite(const SpriteDraw&) override {}
    void fillRect(const Rect&, Color) override {}
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
};
} // namespace

void FrameRecorder::put(float v) {
    std::uint8_t b[sizeof v];
    std::memcpy(b, &v, sizeof v);
    m_current.insert(m_current.end(), b, b + sizeof v);
}

void FrameRecorder::put(std::uint32_t v) {
    std::uint8_t b[sizeof v];
    std::memcpy(b, &v, sizeof v);
    m_current.insert(m_current.end(), b, b + sizeof v);
}

void FrameRecorder::put(Color c) {
    m_current.push_back(c.r);
    m_current.push_back(c.g);
    m_current.push_back(c.b);
    m_current.push_back(c.a);
}

void FrameRecorder::put(const Rect& r) {
    put(r.x);
    put(r.y);
    put(r.w);
    put(r.h);
}

void FrameRecorder::put(std::string_view s) {
    put(static_cast<std::uint32_t>(s.size()));
    m_current.insert(m_current.end(), s.begin(), s.end());
}

void FrameRecorder::destroyTexture(TextureHandle texture) {
    // A handle may be reused for a new texture: what was shown cannot be compared any more.
    m_shown = false;
    m_target.destroyTexture(texture);
}

void FrameRecorder::beginFrame(Color clearColor) {
    m_current.clear();
    m_bakes.clear();
    m_chains.clear();
    op(Op::Begin);
    put(clearColor);
}

void FrameRecorder::drawSprite(const SpriteDraw& d) {
    op(Op::Sprite);
    put(static_cast<std::uint32_t>(d.texture));
    put(d.source);
    put(d.dest);
    put(d.rotation);
    put(d.pivot);
    m_current.push_back(static_cast<std::uint8_t>((d.flipX ? 1 : 0) | (d.flipY ? 2 : 0) | (d.smoothPixels ? 8 : 0) |
                                                  (static_cast<unsigned>(d.blend) << 4)));
    put(d.tint);
}

void FrameRecorder::fillRect(const Rect& rect, Color color) {
    op(Op::Fill);
    put(rect);
    put(color);
}

void FrameRecorder::fillRectAdditive(const Rect& rect, Color color) {
    op(Op::FillAdd);
    put(rect);
    put(color);
}

void FrameRecorder::drawRect(const Rect& rect, Color color) {
    op(Op::Outline);
    put(rect);
    put(color);
}

void FrameRecorder::drawDebugText(Vec2 position, std::string_view text, Color color) {
    op(Op::Text);
    put(position);
    put(color);
    put(text);
}

void FrameRecorder::drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) {
    op(Op::TextScaled);
    put(position);
    put(color);
    put(scale);
    put(text);
}

bool FrameRecorder::beginLights(Vec2 size, Color ambient, float detail) {
    if (!m_target.canLight()) return false;
    op(Op::Lights);
    put(size);
    put(ambient);
    put(detail);
    return true;
}

void FrameRecorder::drawLight(Vec2 centre, float radius, Color color) {
    op(Op::Light);
    put(centre);
    put(radius);
    put(color);
}

void FrameRecorder::endLights() { op(Op::EndLights); }

void FrameRecorder::drawTriangles(TextureHandle texture, std::span<const GeometryVertex> corners, BlendMode blend) {
    if (corners.size() < 3) return;
    op(Op::Triangles);
    put(static_cast<std::uint32_t>(texture));
    m_current.push_back(static_cast<std::uint8_t>(blend));
    put(static_cast<std::uint32_t>(corners.size()));
    for (const GeometryVertex& v : corners) {
        put(v.position);
        put(v.uv);
        put(v.color);
    }
}

bool FrameRecorder::beginLightCells(Vec2 size) {
    if (!m_target.canLight()) return false;
    op(Op::LightCells);
    put(size);
    return true;
}

void FrameRecorder::endLightCells() { op(Op::EndLightCells); }

void FrameRecorder::addLightCell(const Rect& cell, Vec2 at) {
    op(Op::AddLightCell);
    put(cell);
    put(at);
}

bool FrameRecorder::beginNormals() {
    if (!m_target.canShadeNormals()) return false;
    op(Op::Normals);
    return true;
}

void FrameRecorder::endNormals() { op(Op::EndNormals); }

void FrameRecorder::shadeLightCell(const Rect& cell, Vec2 at, const LightShade& shade) {
    op(Op::ShadeCell);
    put(cell);
    put(at);
    m_current.push_back(shade.sun ? 1 : 0);
    put(shade.at);
    put(shade.height);
    for (const float v : shade.towards)
        put(v);
}

void FrameRecorder::keepLights() { op(Op::KeepLights); }

void FrameRecorder::applyLights() { op(Op::ApplyLights); }

bool FrameRecorder::beginLitLayers() {
    if (!m_target.canKeepLights()) return false;
    op(Op::LitLayers);
    return true;
}

void FrameRecorder::endLitLayers() { op(Op::EndLitLayers); }

void FrameRecorder::setClip(std::optional<Rect> area) {
    if (!area) {
        op(Op::NoClip);
        return;
    }
    op(Op::Clip);
    put(*area);
}

void FrameRecorder::bakeMaterial(const MaterialBake& bake) {
    op(Op::Bake);
    put(static_cast<std::uint32_t>(m_bakes.size()));
    put(static_cast<std::uint32_t>(bake.target));
    put(static_cast<std::uint32_t>(bake.source));
    const shading::BakeSettings& s = bake.settings;
    put(static_cast<std::uint32_t>(s.frame.x));
    put(static_cast<std::uint32_t>(s.frame.y));
    put(static_cast<std::uint32_t>(s.frame.w));
    put(static_cast<std::uint32_t>(s.frame.h));
    const std::uint64_t hash = bake.program != nullptr ? bake.program->hash : 0;
    put(static_cast<std::uint32_t>(hash));
    put(static_cast<std::uint32_t>(hash >> 32));
    for (const float p : s.params)
        put(p);
    put(s.time);
    m_current.push_back(static_cast<std::uint8_t>((s.smooth ? 1 : 0) | (s.premultiply ? 2 : 0)));
    m_bakes.push_back(bake);
}

bool FrameRecorder::beginEffects(Color clear) {
    if (!m_target.canDrawEffects()) return false;
    op(Op::Effects);
    put(clear);
    return true;
}

void FrameRecorder::endEffects(const EffectChain& chain) {
    op(Op::EndEffects);
    put(static_cast<std::uint32_t>(m_chains.size()));
    std::vector<std::uint8_t> key;
    appendEffectKey(chain, key);
    put(static_cast<std::uint32_t>(key.size()));
    m_current.insert(m_current.end(), key.begin(), key.end());
    m_chains.push_back(chain);
}

void FrameRecorder::replay(bool withEffects) {
    Reader in(m_current);
    bool lighting = false; // the real renderer took the light map
    bool kept = false;     // ... and kept it (keepLights) to lay over lit layers
    bool cells = false;    // ... and made the light cells' picture
    bool normals = false;  // ... and the normal picture (docs/lighting.md#normal-maps)
    bool shading = false;  // ... and it was drawn this frame
    bool skipping = false; // drawing for a light map (or cells) the real renderer did not make
    Discard discard;
    std::vector<bool> effects; // whether each open beginEffects worked on the real renderer
    std::vector<bool> litLayers; // whether each open beginLitLayers worked on the real renderer
    std::vector<GeometryVertex> corners;
    while (!in.done()) {
        switch (static_cast<Op>(in.byte())) {
            case Op::Begin: m_target.beginFrame(in.color()); break;
            case Op::Sprite: {
                SpriteDraw d;
                d.texture = in.u();
                d.source = in.rect();
                d.dest = in.rect();
                d.rotation = in.f();
                d.pivot = in.vec();
                const std::uint8_t flags = in.byte();
                d.flipX = (flags & 1) != 0;
                d.flipY = (flags & 2) != 0;
                d.smoothPixels = (flags & 8) != 0;
                d.blend = static_cast<BlendMode>((flags >> 4) & 3);
                d.tint = in.color();
                (skipping ? discard : m_target).drawSprite(d);
                break;
            }
            case Op::Fill: {
                const Rect r = in.rect();
                (skipping ? discard : m_target).fillRect(r, in.color());
                break;
            }
            case Op::FillAdd: {
                const Rect r = in.rect();
                (skipping ? discard : m_target).fillRectAdditive(r, in.color());
                break;
            }
            case Op::Outline: {
                const Rect r = in.rect();
                (skipping ? discard : m_target).drawRect(r, in.color());
                break;
            }
            case Op::Text: {
                const Vec2 p = in.vec();
                const Color c = in.color();
                (skipping ? discard : m_target).drawDebugText(p, in.text(), c);
                break;
            }
            case Op::TextScaled: {
                const Vec2 p = in.vec();
                const Color c = in.color();
                const float s = in.f();
                (skipping ? discard : m_target).drawDebugTextScaled(p, in.text(), c, s);
                break;
            }
            case Op::Lights: {
                const Vec2 size = in.vec();
                const Color ambient = in.color();
                lighting = m_target.beginLights(size, ambient, in.f());
                kept = false;
                shading = false;
                skipping = !lighting;
                break;
            }
            case Op::Normals:
                // Picture checks (--effects-on-last-frame) shade lights by
                // their normals on the kept frame only: like screen effects,
                // the shading keeps nothing from one frame to the next.
                normals = withEffects && lighting && !skipping && m_target.beginNormals();
                shading = normals;
                skipping = !normals;
                break;
            case Op::EndNormals:
                if (normals) m_target.endNormals();
                normals = false;
                skipping = !lighting;
                break;
            case Op::ShadeCell: {
                const Rect cell = in.rect();
                const Vec2 at = in.vec();
                LightShade shade;
                shade.sun = in.byte() != 0;
                shade.at = in.vec();
                shade.height = in.f();
                for (float& v : shade.towards)
                    v = in.f();
                if (cells && shading && !skipping) m_target.shadeLightCell(cell, at, shade);
                break;
            }
            case Op::Light: {
                const Vec2 c = in.vec();
                const float r = in.f();
                const Color color = in.color();
                if (lighting && !skipping) m_target.drawLight(c, r, color);
                break;
            }
            case Op::EndLights:
                if (lighting) m_target.endLights();
                lighting = false;
                skipping = false;
                break;
            case Op::KeepLights:
                if (lighting) m_target.keepLights();
                kept = lighting;
                lighting = false;
                skipping = false;
                break;
            case Op::ApplyLights:
                if (kept) m_target.applyLights();
                break;
            case Op::LitLayers: litLayers.push_back(kept && m_target.beginLitLayers()); break;
            case Op::EndLitLayers: {
                const bool began = !litLayers.empty() && litLayers.back();
                if (!litLayers.empty()) litLayers.pop_back();
                if (began) m_target.endLitLayers();
                break;
            }
            case Op::Triangles: {
                const TextureHandle texture = in.u();
                const auto blend = static_cast<BlendMode>(in.byte());
                corners.resize(in.u());
                for (GeometryVertex& v : corners) {
                    v.position = in.vec();
                    v.uv = in.vec();
                    v.color = in.color();
                }
                (skipping ? discard : m_target).drawTriangles(texture, corners, blend);
                break;
            }
            case Op::LightCells: {
                const Vec2 size = in.vec();
                cells = lighting && m_target.beginLightCells(size);
                skipping = !cells;
                break;
            }
            case Op::EndLightCells:
                if (cells) m_target.endLightCells();
                skipping = !lighting;
                break;
            case Op::AddLightCell: {
                const Rect cell = in.rect();
                const Vec2 at = in.vec();
                if (cells && lighting) m_target.addLightCell(cell, at);
                break;
            }
            case Op::Clip: (skipping ? discard : m_target).setClip(in.rect()); break;
            case Op::NoClip: (skipping ? discard : m_target).setClip(std::nullopt); break;
            case Op::Bake: {
                const std::uint32_t index = in.u();
                // target, source, frame (4), hash (2), the params, time
                for (int i = 0; i < 8 + shading::kParamFloats + 1; ++i)
                    (void)in.u();
                (void)in.byte();
                if (index < m_bakes.size()) m_target.bakeMaterial(m_bakes[index]);
                break;
            }
            case Op::Effects: {
                const Color clear = in.color();
                effects.push_back(withEffects && m_target.beginEffects(clear));
                break;
            }
            case Op::EndEffects: {
                const std::uint32_t index = in.u();
                in.skip(in.u()); // the key
                const bool began = !effects.empty() && effects.back();
                if (!effects.empty()) effects.pop_back();
                if (began && index < m_chains.size()) m_target.endEffects(m_chains[index]);
                break;
            }
        }
    }
    m_last = m_current;
    m_shown = true;
}

} // namespace px::render
