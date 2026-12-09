#include "px/render/ScreenEffects.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace px::render {

namespace {

void putBytes(std::vector<std::uint8_t>& out, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

template <class T>
void put(std::vector<std::uint8_t>& out, T value) {
    putBytes(out, &value, sizeof(value));
}

// A blur reaching `radius` pixels: a bell curve two "sigmas" wide each side,
// read up to kMaxEffectBlurTaps pixels away. The weights add up to 1.
void blurWeights(float radius, float* params) {
    const int taps = std::clamp(static_cast<int>(std::ceil(radius)), 1, kMaxEffectBlurTaps);
    const double sigma = std::max(0.35, static_cast<double>(radius) * 0.5);
    std::array<double, 2 * kMaxEffectBlurTaps + 1> w{};
    double sum = 0.0;
    for (int i = -taps; i <= taps; ++i) {
        w[static_cast<std::size_t>(i + taps)] = std::exp(-static_cast<double>(i * i) / (2.0 * sigma * sigma));
        sum += w[static_cast<std::size_t>(i + taps)];
    }
    params[0] = static_cast<float>(taps);
    for (int i = 0; i <= 2 * taps; ++i) {
        params[4 * kEffectWeightsStart + i] = static_cast<float>(w[static_cast<std::size_t>(i)] / sum);
    }
}

Vec2i half(Vec2i size) { return {(size.x + 1) / 2, (size.y + 1) / 2}; }

// The fraction of a number of turns, as an angle (radians, 0 to 2 pi): a
// phase that stays exact however long the game runs.
float turnsToAngle(double turns) {
    const double f = turns - std::floor(turns);
    return static_cast<float>(f * 2.0 * std::numbers::pi);
}

class Planner {
public:
    Planner(EffectPlan& plan, Vec2i size) : m_plan(plan) { m_plan.pictures.push_back(size); }

    int picture(Vec2i size) {
        m_plan.pictures.push_back(size);
        return static_cast<int>(m_plan.pictures.size()) - 1;
    }
    Vec2i sizeOf(int picture) const { return m_plan.pictures[static_cast<std::size_t>(picture)]; }
    EffectPass& pass(EffectPassMode mode, int input, Vec2i size) {
        EffectPass p;
        p.mode = mode;
        p.input = input;
        p.output = picture(size);
        m_plan.passes.push_back(std::move(p));
        return m_plan.passes.back();
    }
    // Ratios of an input's size to the output's, for passes that read a smaller picture.
    void ratios(EffectPass& p) const {
        const Vec2i in = sizeOf(p.input);
        const Vec2i out = sizeOf(p.output);
        p.params[0] = static_cast<float>(in.x) / static_cast<float>(out.x);
        p.params[1] = static_cast<float>(in.y) / static_cast<float>(out.y);
    }
    // Halves `from` until a blur of `radius` pixels is at most 8 there (at
    // least `atLeast` times); returns the smallest picture and how many halvings.
    std::pair<int, int> downTo(int from, float radius, int atLeast, const float* brightTable) {
        int current = from;
        int levels = 0;
        float r = radius;
        while (levels < atLeast || (r > 8.0f && levels < 12)) {
            const Vec2i size = sizeOf(current);
            if (levels >= atLeast && (size.x <= 2 || size.y <= 2)) break;
            EffectPass& p = pass(EffectPassMode::Down, current, half(size));
            if (levels == 0 && brightTable != nullptr) {
                p.params[0] = 1.0f;
                std::memcpy(&p.params[4 * kEffectTableStart], brightTable, 256 * sizeof(float));
            }
            current = p.output;
            r *= 0.5f;
            ++levels;
        }
        return {current, levels};
    }
    // Blurs `from` by `radius` pixels, sideways then up and down.
    int blur(int from, float radius) {
        if (radius < 0.5f) return from;
        EffectPass& x = pass(EffectPassMode::BlurX, from, sizeOf(from));
        blurWeights(radius, x.params.data());
        const int across = x.output;
        EffectPass& y = pass(EffectPassMode::BlurY, across, sizeOf(across));
        blurWeights(radius, y.params.data());
        return y.output;
    }

private:
    EffectPlan& m_plan;
};

} // namespace

bool EffectChain::moves() const {
    for (const ScreenEffect& e : effects) {
        switch (e.kind) {
        case EffectKind::Distortion:
            if (e.speed != 0.0f) return true;
            break;
        case EffectKind::Retro:
            if (e.noise > 0.0f || e.flicker > 0.0f) return true;
            break;
        case EffectKind::Shader:
            if (e.program != nullptr && e.program->usesTime) return true;
            break;
        default: break;
        }
    }
    return false;
}

void appendEffectKey(const EffectChain& chain, std::vector<std::uint8_t>& out) {
    put(out, static_cast<std::uint32_t>(chain.effects.size()));
    put(out, chain.moves() ? chain.time : 0.0f);
    put(out, chain.gamePixel);
    for (const ScreenEffect& e : chain.effects) {
        put(out, static_cast<std::uint8_t>(e.kind));
        put(out, static_cast<std::uint8_t>(e.distortion));
        for (const float v : {e.threshold, e.strength, e.radius,   e.brightness, e.contrast, e.saturation, e.hue,
                              e.warmth,    e.amount,   e.size,     e.speed,      e.centre.x, e.centre.y,   e.scanlines,
                              e.lineSize,  e.curve,    e.vignette, e.fringe,     e.grille,   e.noise,      e.flicker}) {
            put(out, v);
        }
        put(out, e.colors);
        put(out, e.tint.r);
        put(out, e.tint.g);
        put(out, e.tint.b);
        put(out, e.tint.a);
        put(out, e.lookup);
        put(out, e.lookupSize);
        put(out, e.program != nullptr ? e.program->hash : std::uint64_t{0});
        if (e.program != nullptr) putBytes(out, e.params.data(), sizeof(e.params));
    }
}

EffectPlan planEffects(const EffectChain& chain, Vec2i size, float pixelsPerUnit) {
    EffectPlan plan;
    Planner planner(plan, size);
    if (size.x <= 0 || size.y <= 0) return plan;
    // Screen pixels per game pixel: the effects' sizes are in game pixels.
    const float s = std::max(pixelsPerUnit * chain.gamePixel, 1e-3f);
    const auto wx = static_cast<float>(size.x);
    const auto wy = static_cast<float>(size.y);
    int current = 0;
    int count = 0;
    for (const ScreenEffect& e : chain.effects) {
        if (++count > kMaxEffectsInChain) break;
        switch (e.kind) {
        case EffectKind::Glow: {
            const float radius = e.radius * s;
            if (e.strength <= 0.0f || radius <= 0.0f) break;
            // How much of a colour glows, by its brightest part (0 to 255):
            // nothing up to the threshold, all of it at full brightness.
            const double t = std::clamp(static_cast<double>(e.threshold), 0.0, 0.99) * 255.0;
            const double k = 255.0 / (255.0 - t);
            std::array<float, 256> table{};
            for (int l = 0; l < 256; ++l) {
                const double v = static_cast<double>(l);
                table[static_cast<std::size_t>(l)] = v > t ? static_cast<float>(k * (v - t) / std::max(v, 1.0)) : 0.0f;
            }
            // At least half the size: a glow is soft.
            const auto [small, levels] = planner.downTo(current, radius * 0.5f, 1, table.data());
            const float r = radius / static_cast<float>(1 << levels);
            const int blurred = planner.blur(small, r);
            EffectPass& add = planner.pass(EffectPassMode::GlowAdd, blurred, size);
            add.second = current;
            planner.ratios(add);
            const float strength = std::min(e.strength, 8.0f);
            add.params[4] = strength * static_cast<float>(e.tint.r) / 255.0f;
            add.params[5] = strength * static_cast<float>(e.tint.g) / 255.0f;
            add.params[6] = strength * static_cast<float>(e.tint.b) / 255.0f;
            current = add.output;
            break;
        }
        case EffectKind::Blur: {
            const float radius = e.radius * s;
            if (radius < 0.5f) break;
            if (radius <= 8.0f) {
                current = planner.blur(current, radius);
                break;
            }
            const auto [small, levels] = planner.downTo(current, radius, 0, nullptr);
            const int blurred = planner.blur(small, radius / static_cast<float>(1 << levels));
            EffectPass& up = planner.pass(EffectPassMode::Up, blurred, size);
            planner.ratios(up);
            current = up.output;
            break;
        }
        case EffectKind::ColorGrade: {
            const double amount = std::clamp(static_cast<double>(e.amount), 0.0, 1.0);
            if (amount <= 0.0) break;
            EffectPass& p = planner.pass(EffectPassMode::Grade, current, size);
            const double k = std::clamp(static_cast<double>(e.contrast), 0.0, 3.0);
            const double b = std::clamp(static_cast<double>(e.brightness), -1.0, 1.0);
            const double sat = std::clamp(static_cast<double>(e.saturation), 0.0, 3.0);
            const double angle = static_cast<double>(e.hue) * std::numbers::pi / 180.0;
            const double c = std::cos(angle);
            const double sn = std::sin(angle);
            // Saturation and hue as the web's colour filters work them out
            // (the Filter Effects spec's saturate and hue-rotate matrices).
            const double hueM[3][3] = {
                {0.213 + c * 0.787 - sn * 0.213, 0.715 - c * 0.715 - sn * 0.715, 0.072 - c * 0.072 + sn * 0.928},
                {0.213 - c * 0.213 + sn * 0.143, 0.715 + c * 0.285 + sn * 0.140, 0.072 - c * 0.072 - sn * 0.283},
                {0.213 - c * 0.213 - sn * 0.787, 0.715 - c * 0.715 + sn * 0.715, 0.072 + c * 0.928 + sn * 0.072}};
            const double satM[3][3] = {{0.213 + 0.787 * sat, 0.715 - 0.715 * sat, 0.072 - 0.072 * sat},
                                       {0.213 - 0.213 * sat, 0.715 + 0.285 * sat, 0.072 - 0.072 * sat},
                                       {0.213 - 0.213 * sat, 0.715 - 0.715 * sat, 0.072 + 0.928 * sat}};
            const double w = std::clamp(static_cast<double>(e.warmth), -1.0, 1.0);
            const double rows[3] = {(1.0 + 0.12 * w) * e.tint.r / 255.0, (1.0 + 0.02 * w) * e.tint.g / 255.0,
                                    (1.0 - 0.12 * w) * e.tint.b / 255.0};
            for (int i = 0; i < 3; ++i) {
                p.params[static_cast<std::size_t>(i)] = static_cast<float>(k);
                p.params[static_cast<std::size_t>(4 + i)] = static_cast<float>(255.0 * (0.5 - 0.5 * k + b));
                for (int j = 0; j < 3; ++j) {
                    double m = 0.0;
                    for (int n = 0; n < 3; ++n)
                        m += hueM[i][n] * satM[n][j];
                    p.params[static_cast<std::size_t>(8 + 4 * i + j)] = static_cast<float>(rows[i] * m);
                }
            }
            p.params[20] = static_cast<float>(amount);
            if (e.lookup != 0 && e.lookupSize >= 2) {
                p.params[21] = static_cast<float>(e.lookupSize);
                p.params[22] = static_cast<float>(e.lookupSize - 1) / 255.0f;
                p.lookup = e.lookup;
                p.lookupImage = e.lookupImage;
            }
            current = p.output;
            break;
        }
        case EffectKind::Distortion: {
            if (e.amount == 0.0f) break;
            EffectPass& p = planner.pass(EffectPassMode::Distort, current, size);
            const float length = std::max(e.size * s, 1.0f);
            const double turns = static_cast<double>(e.speed) * static_cast<double>(chain.time);
            p.params[0] = static_cast<float>(e.distortion);
            p.params[4] = e.centre.x * wx;
            p.params[5] = e.centre.y * wy;
            switch (e.distortion) {
            case DistortionKind::Wave:
            case DistortionKind::Ripple:
                p.params[1] = e.amount * s;
                p.params[2] = static_cast<float>(2.0 * std::numbers::pi / static_cast<double>(length));
                p.params[3] = turnsToAngle(turns);
                break;
            case DistortionKind::Heat:
                p.params[1] = e.amount * s;
                p.params[2] = 1.0f / length;
                // The shimmer rises: the noise moves by `speed` bubbles a second.
                p.params[3] = static_cast<float>(std::fmod(turns, 4096.0));
                break;
            case DistortionKind::Lens:
                p.params[1] = std::clamp(e.amount, -1.0f, 1.0f);
                p.params[6] = 1.0f / (length * length);
                break;
            }
            current = p.output;
            break;
        }
        case EffectKind::Retro: {
            const bool any = e.scanlines > 0.0f || e.curve > 0.0f || e.vignette > 0.0f || e.fringe > 0.0f ||
                             e.grille > 0.0f || e.noise > 0.0f || e.flicker > 0.0f || e.colors >= 2;
            if (!any) break;
            EffectPass& p = planner.pass(EffectPassMode::Retro, current, size);
            p.params[0] = std::clamp(e.curve, 0.0f, 1.0f) * 0.25f;
            p.params[1] = std::clamp(e.fringe, 0.0f, 16.0f) * s;
            p.params[2] = std::clamp(e.scanlines, 0.0f, 1.0f);
            p.params[3] = 1.0f / std::max(e.lineSize * s, 1.0f);
            p.params[4] = std::clamp(e.grille, 0.0f, 1.0f) * 0.5f;
            p.params[5] = std::clamp(e.vignette, 0.0f, 1.0f);
            p.params[6] = std::clamp(e.noise, 0.0f, 1.0f) * 96.0f;
            // The frame's flicker and grain: 30 a second, worked out here
            // so every renderer uses the same numbers.
            const auto frame =
                static_cast<std::uint32_t>(std::fmod(std::floor(static_cast<double>(chain.time) * 30.0), 1048576.0));
            std::uint32_t h = frame * 0x9e3779b9u;
            h ^= h >> 15;
            h *= 0x85ebca6bu;
            h ^= h >> 13;
            const float flick = static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
            p.params[7] = 1.0f - std::clamp(e.flicker, 0.0f, 1.0f) * 0.12f * flick;
            if (e.colors >= 2) {
                const int levels = std::min(e.colors, 64);
                p.params[8] = static_cast<float>(levels - 1) / 255.0f;
                p.params[9] = 255.0f / static_cast<float>(levels - 1);
            }
            p.params[10] = 2.0f / wx;
            p.params[11] = 2.0f / wy;
            p.params[12] = static_cast<float>(frame);
            p.params[13] = wx * 0.5f;
            p.params[14] = wy * 0.5f;
            current = p.output;
            break;
        }
        case EffectKind::Shader: {
            if (e.program == nullptr) break;
            EffectPass& p = planner.pass(EffectPassMode::Shader, current, size);
            p.program = e.program;
            p.settings.frame = {0, 0, size.x, size.y};
            p.settings.smooth = true;
            p.settings.time = chain.time;
            p.settings.params = e.params;
            current = p.output;
            break;
        }
        }
    }
    plan.result = current;
    return plan;
}

std::uint64_t processorShaderSteps(const EffectPlan& plan) {
    std::uint64_t steps = 0;
    for (const EffectPass& p : plan.passes) {
        if (p.mode != EffectPassMode::Shader || p.program == nullptr) continue;
        const Vec2i size = plan.pictures[static_cast<std::size_t>(p.output)];
        steps += shading::bakeCost(*p.program, size.x, size.y);
    }
    return steps;
}

std::uint64_t processorEffectPixels() {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
    return 1u << 19;
#else
    return 1u << 22;
#endif
}

Vec2i processorEffectSize(Vec2i pixels, Vec2 view, std::uint64_t maxPixels) {
    if (pixels.x <= 0 || pixels.y <= 0) return pixels;
    const auto area = [](Vec2i s) { return static_cast<std::uint64_t>(s.x) * static_cast<std::uint64_t>(s.y); };
    if (area(pixels) <= maxPixels) return pixels;
    const long vx = std::lround(view.x);
    const long vy = std::lround(view.y);
    if (vx >= 1 && vy >= 1) {
        // A whole number of screen pixels per game pixel (pixel games): keep it whole.
        const double kx = static_cast<double>(pixels.x) / static_cast<double>(vx);
        const double ky = static_cast<double>(pixels.y) / static_cast<double>(vy);
        if (std::abs(kx - std::round(kx)) < 1e-3 && std::abs(ky - std::round(ky)) < 1e-3 &&
            std::round(kx) == std::round(ky)) {
            const auto k =
                static_cast<long>(std::floor(std::sqrt(static_cast<double>(maxPixels) / static_cast<double>(vx * vy))));
            if (k >= 1) return {static_cast<int>(vx * k), static_cast<int>(vy * k)};
        }
    }
    const double f = std::sqrt(static_cast<double>(maxPixels) / static_cast<double>(area(pixels)));
    return {std::max(1, static_cast<int>(std::floor(pixels.x * f))),
            std::max(1, static_cast<int>(std::floor(pixels.y * f)))};
}

} // namespace px::render
