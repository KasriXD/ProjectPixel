// Screen effects on the processor (docs/screen-effects.md): the classic
// renderer and browsers run each pass of an effect plan here. Every pass
// copies engine/platform_sdl/shaders/effects.frag.glsl's arithmetic in the
// same order, and this file is compiled without fused multiply-adds, so the
// pictures are the same as the GPU renderer's.
#include "px/render/ScreenEffects.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#if !defined(__EMSCRIPTEN__)
#include <thread>
#endif

namespace px::render {

namespace {

struct Picture {
    int w = 0;
    int h = 0;
    std::vector<std::uint8_t> px; // RGBA
};

struct Rgb {
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

Rgb texel(const Picture& p, int x, int y) {
    x = std::clamp(x, 0, p.w - 1);
    y = std::clamp(y, 0, p.h - 1);
    const std::uint8_t* t =
        &p.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x)) * 4];
    return {static_cast<float>(t[0]), static_cast<float>(t[1]), static_cast<float>(t[2])};
}

std::uint8_t toByte(float v) {
    const float r = std::floor(v + 0.5f);
    return static_cast<std::uint8_t>(std::clamp(r, 0.0f, 255.0f));
}

void write(Picture& p, int x, int y, Rgb c) {
    std::uint8_t* t =
        &p.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x)) * 4];
    t[0] = toByte(c.r);
    t[1] = toByte(c.g);
    t[2] = toByte(c.b);
    t[3] = 255;
}

float mixf(float a, float b, float t) { return a + (b - a) * t; }

// The four nearest pixels to a point (in pixels, pixel middles at + 0.5),
// mixed; edges repeat.
Rgb bilinear(const Picture& p, float px, float py) {
    const float sx = px - 0.5f;
    const float sy = py - 0.5f;
    const float x0 = std::floor(sx);
    const float y0 = std::floor(sy);
    const float fx = sx - x0;
    const float fy = sy - y0;
    const int ix = static_cast<int>(std::clamp(x0, -1.0f, 1e8f));
    const int iy = static_cast<int>(std::clamp(y0, -1.0f, 1e8f));
    const Rgb a = texel(p, ix, iy);
    const Rgb b = texel(p, ix + 1, iy);
    const Rgb c = texel(p, ix, iy + 1);
    const Rgb d = texel(p, ix + 1, iy + 1);
    const float tr = mixf(a.r, b.r, fx);
    const float tg = mixf(a.g, b.g, fx);
    const float tb = mixf(a.b, b.b, fx);
    const float br = mixf(c.r, d.r, fx);
    const float bg = mixf(c.g, d.g, fx);
    const float bb = mixf(c.b, d.b, fx);
    return {mixf(tr, br, fy), mixf(tg, bg, fy), mixf(tb, bb, fy)};
}

std::uint32_t mixBits(std::uint32_t h) {
    h ^= h >> 15;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

// A number from 0 to 1 for a whole-numbered spot (the same on every device).
float hash2(int x, int y) {
    const std::uint32_t h =
        mixBits(static_cast<std::uint32_t>(x) * 0x27d4eb2du + static_cast<std::uint32_t>(y) * 0x165667b1u);
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

float hash3(int x, int y, std::uint32_t z) {
    const std::uint32_t h = mixBits((static_cast<std::uint32_t>(x) * 0x27d4eb2du) ^
                                    (static_cast<std::uint32_t>(y) * 0x165667b1u) ^ (z * 0x9e3779b9u));
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

// Smooth noise from 0 to 1 (values on whole numbers, eased between them).
float valueNoise(float x, float y) {
    const float x0 = std::floor(x);
    const float y0 = std::floor(y);
    const float fx = x - x0;
    const float fy = y - y0;
    const int ix = static_cast<int>(std::clamp(x0, -1e8f, 1e8f));
    const int iy = static_cast<int>(std::clamp(y0, -1e8f, 1e8f));
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float top = mixf(hash2(ix, iy), hash2(ix + 1, iy), ux);
    const float bottom = mixf(hash2(ix, iy + 1), hash2(ix + 1, iy + 1), ux);
    return mixf(top, bottom, uy);
}

// Runs `rows(first, end)` over a picture's rows, split between the
// processor's cores on computers and phones (browsers have one).
template <class F>
void forRows(int height, std::size_t pixels, F&& rows) {
#if !defined(__EMSCRIPTEN__)
    const unsigned cores = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
    if (cores > 1 && pixels >= 65536 && height >= static_cast<int>(cores)) {
        std::vector<std::thread> threads;
        const int step = (height + static_cast<int>(cores) - 1) / static_cast<int>(cores);
        for (int first = step; first < height; first += step) {
            threads.emplace_back([&rows, first, step, height] { rows(first, std::min(height, first + step)); });
        }
        rows(0, std::min(height, step));
        for (std::thread& t : threads)
            t.join();
        return;
    }
#endif
    (void)pixels;
    rows(0, height);
}

void down(const Picture& in, Picture& out, const float* p) {
    const bool bright = p[0] > 0.5f;
    const float* table = p + 4 * kEffectTableStart;
    const auto take = [&](int x, int y) {
        Rgb t = texel(in, x, y);
        if (bright) {
            const auto l = static_cast<std::size_t>(std::max(t.r, std::max(t.g, t.b)));
            const float f = table[l];
            t = {t.r * f, t.g * f, t.b * f};
        }
        return t;
    };
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 4, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            for (int x = 0; x < out.w; ++x) {
                const int x0 = 2 * x;
                const int x1 = std::min(x0 + 1, in.w - 1);
                const int y0 = 2 * y;
                const int y1 = std::min(y0 + 1, in.h - 1);
                const Rgb a = take(x0, y0);
                const Rgb b = take(x1, y0);
                const Rgb c = take(x0, y1);
                const Rgb d = take(x1, y1);
                write(out, x, y,
                      {(((a.r + b.r) + c.r) + d.r) * 0.25f, (((a.g + b.g) + c.g) + d.g) * 0.25f,
                       (((a.b + b.b) + c.b) + d.b) * 0.25f});
            }
        }
    });
}

void blur(const Picture& in, Picture& out, const float* p, bool across) {
    const int taps = static_cast<int>(p[0]);
    const float* w = p + 4 * kEffectWeightsStart;
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * static_cast<std::size_t>(taps),
            [&](int first, int end) {
                for (int y = first; y < end; ++y) {
                    for (int x = 0; x < out.w; ++x) {
                        Rgb s;
                        for (int i = -taps; i <= taps; ++i) {
                            const Rgb t = across ? texel(in, x + i, y) : texel(in, x, y + i);
                            const float wi = w[i + taps];
                            s = {s.r + wi * t.r, s.g + wi * t.g, s.b + wi * t.b};
                        }
                        write(out, x, y, s);
                    }
                }
            });
}

// `in` read at this pixel of a picture of out's size (`p[0]`, `p[1]`: in's size / out's).
Rgb larger(const Picture& in, int x, int y, const float* p) {
    const float px = (static_cast<float>(x) + 0.5f) * p[0];
    const float py = (static_cast<float>(y) + 0.5f) * p[1];
    return bilinear(in, px, py);
}

void up(const Picture& in, Picture& out, const float* p) {
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 4, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            for (int x = 0; x < out.w; ++x)
                write(out, x, y, larger(in, x, y, p));
        }
    });
}

void glowAdd(const Picture& in, const Picture& base, Picture& out, const float* p) {
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 4, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            for (int x = 0; x < out.w; ++x) {
                const Rgb g = larger(in, x, y, p);
                const Rgb b = texel(base, x, y);
                write(out, x, y, {b.r + g.r * p[4], b.g + g.g * p[5], b.b + g.b * p[6]});
            }
        }
    });
}

// A look-up picture of n x n x n colours (n*n x n pixels: blue picks the
// square, red goes across it, green down), mixed between its eight nearest.
Rgb lookUp(const assets::Image& table, int n, Rgb c, float scale) {
    const auto at = [&](int r, int g, int b) {
        const std::size_t i = (static_cast<std::size_t>(g) * static_cast<std::size_t>(table.width) +
                               static_cast<std::size_t>(b * n + r)) *
                              4;
        return Rgb{static_cast<float>(table.pixels[i]), static_cast<float>(table.pixels[i + 1]),
                   static_cast<float>(table.pixels[i + 2])};
    };
    const auto split = [&](float v, int& i, float& f) {
        const float s = v * scale;
        const float whole = std::floor(s);
        i = std::min(static_cast<int>(whole), n - 2);
        f = s - static_cast<float>(i);
    };
    int ri = 0, gi = 0, bi = 0;
    float rf = 0.0f, gf = 0.0f, bf = 0.0f;
    split(c.r, ri, rf);
    split(c.g, gi, gf);
    split(c.b, bi, bf);
    const auto mixRgb = [](Rgb a, Rgb b, float t) {
        return Rgb{mixf(a.r, b.r, t), mixf(a.g, b.g, t), mixf(a.b, b.b, t)};
    };
    const Rgb c00 = mixRgb(at(ri, gi, bi), at(ri + 1, gi, bi), rf);
    const Rgb c10 = mixRgb(at(ri, gi + 1, bi), at(ri + 1, gi + 1, bi), rf);
    const Rgb c01 = mixRgb(at(ri, gi, bi + 1), at(ri + 1, gi, bi + 1), rf);
    const Rgb c11 = mixRgb(at(ri, gi + 1, bi + 1), at(ri + 1, gi + 1, bi + 1), rf);
    return mixRgb(mixRgb(c00, c10, gf), mixRgb(c01, c11, gf), bf);
}

void grade(const Picture& in, Picture& out, const EffectPass& pass) {
    const float* p = pass.params.data();
    const int n = static_cast<int>(p[21]);
    const assets::Image* table = pass.lookupImage;
    const bool lookup = n >= 2 && table != nullptr && table->width == n * n && table->height == n &&
                        table->pixels.size() >= static_cast<std::size_t>(n * n * n) * 4;
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 8, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            for (int x = 0; x < out.w; ++x) {
                const Rgb c = texel(in, x, y);
                const float vr = c.r * p[0] + p[4];
                const float vg = c.g * p[1] + p[5];
                const float vb = c.b * p[2] + p[6];
                Rgb o{(p[8] * vr + p[9] * vg) + p[10] * vb, (p[12] * vr + p[13] * vg) + p[14] * vb,
                      (p[16] * vr + p[17] * vg) + p[18] * vb};
                o = {std::clamp(o.r, 0.0f, 255.0f), std::clamp(o.g, 0.0f, 255.0f), std::clamp(o.b, 0.0f, 255.0f)};
                if (lookup) o = lookUp(*table, n, o, p[22]);
                write(out, x, y, {mixf(c.r, o.r, p[20]), mixf(c.g, o.g, p[20]), mixf(c.b, o.b, p[20])});
            }
        }
    });
}

void distort(const Picture& in, Picture& out, const float* p) {
    const int kind = static_cast<int>(p[0]);
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 8, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            for (int x = 0; x < out.w; ++x) {
                const float fx = static_cast<float>(x) + 0.5f;
                const float fy = static_cast<float>(y) + 0.5f;
                float sx = fx;
                float sy = fy;
                if (kind == 0) {
                    sx = fx + p[1] * effectSin(fy * p[2] + p[3]);
                } else if (kind == 1) {
                    const float dx = fx - p[4];
                    const float dy = fy - p[5];
                    const float r = std::sqrt(dx * dx + dy * dy);
                    const float m = p[1] * effectSin(r * p[2] - p[3]) / std::max(r, 1.0f);
                    sx = fx + dx * m;
                    sy = fy + dy * m;
                } else if (kind == 2) {
                    const float nx = fx * p[2];
                    const float ny = fy * p[2] + p[3];
                    const float n1 = valueNoise(nx, ny);
                    const float n2 = valueNoise(nx + 17.0f, ny);
                    sx = fx + p[1] * (n1 * 2.0f - 1.0f);
                    sy = fy + p[1] * (n2 * 2.0f - 1.0f) * 0.5f;
                } else {
                    const float dx = fx - p[4];
                    const float dy = fy - p[5];
                    const float q = (dx * dx + dy * dy) * p[6];
                    if (q < 1.0f) {
                        const float e = 1.0f - q;
                        const float f = 1.0f - p[1] * e * e;
                        sx = p[4] + dx * f;
                        sy = p[5] + dy * f;
                    }
                }
                write(out, x, y, bilinear(in, sx, sy));
            }
        }
    });
}

void retro(const Picture& in, Picture& out, const float* p) {
    const auto frame = static_cast<std::uint32_t>(p[12]);
    forRows(out.h, static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 12, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            for (int x = 0; x < out.w; ++x) {
                const float fx = static_cast<float>(x) + 0.5f;
                const float fy = static_cast<float>(y) + 0.5f;
                const float u = fx * p[10] - 1.0f;
                const float v = fy * p[11] - 1.0f;
                const float r2 = u * u + v * v;
                const float k = 1.0f + p[0] * r2;
                const float cu = u * k;
                const float cv = v * k;
                if (cu < -1.0f || cu > 1.0f || cv < -1.0f || cv > 1.0f) {
                    write(out, x, y, {});
                    continue;
                }
                const float sx = (cu + 1.0f) * p[13];
                const float sy = (cv + 1.0f) * p[14];
                Rgb c;
                if (p[1] > 0.0f) {
                    const float ox = cu * p[1];
                    const float oy = cv * p[1];
                    c.r = bilinear(in, sx + ox, sy + oy).r;
                    c.g = bilinear(in, sx, sy).g;
                    c.b = bilinear(in, sx - ox, sy - oy).b;
                } else {
                    c = bilinear(in, sx, sy);
                }
                if (p[4] > 0.0f) {
                    const int column = x % 3;
                    const float dim = 1.0f - p[4];
                    c = {c.r * (column == 0 ? 1.0f : dim), c.g * (column == 1 ? 1.0f : dim),
                         c.b * (column == 2 ? 1.0f : dim)};
                }
                if (p[2] > 0.0f) {
                    const float t = sy * p[3];
                    const float fr = t - std::floor(t);
                    const float d = std::abs(fr * 2.0f - 1.0f);
                    const float line = 1.0f - p[2] * (d * d);
                    c = {c.r * line, c.g * line, c.b * line};
                }
                if (p[5] > 0.0f) {
                    const float vg = std::min(r2 * 0.5f, 1.0f);
                    const float f = 1.0f - p[5] * (vg * vg);
                    c = {c.r * f, c.g * f, c.b * f};
                }
                c = {c.r * p[7], c.g * p[7], c.b * p[7]};
                if (p[6] > 0.0f) {
                    const float n = (hash3(x, y, frame) - 0.5f) * p[6];
                    c = {c.r + n, c.g + n, c.b + n};
                }
                if (p[8] > 0.0f) {
                    c = {std::clamp(c.r, 0.0f, 255.0f), std::clamp(c.g, 0.0f, 255.0f), std::clamp(c.b, 0.0f, 255.0f)};
                    c = {std::floor(c.r * p[8] + 0.5f) * p[9], std::floor(c.g * p[8] + 0.5f) * p[9],
                         std::floor(c.b * p[8] + 0.5f) * p[9]};
                }
                write(out, x, y, c);
            }
        }
    });
}

} // namespace

float effectSin(float x) {
    // To -pi..pi, then to -pi/2..pi/2 (sin(pi - x) = sin(x)), then the
    // sine's series up to x^11: within 6e-8 there.
    constexpr float kTwoPi = 6.28318530717958647692f;
    constexpr float kInvTwoPi = 0.15915494309189533577f;
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kHalfPi = 1.57079632679489661923f;
    const float turns = std::floor(x * kInvTwoPi + 0.5f);
    float a = x - turns * kTwoPi;
    if (a > kHalfPi) a = kPi - a;
    if (a < -kHalfPi) a = -kPi - a;
    const float a2 = a * a;
    float s = -2.5052108385441718775e-8f;
    s = s * a2 + 2.7557319223985890653e-6f;
    s = s * a2 - 1.9841269841269841270e-4f;
    s = s * a2 + 8.3333333333333333333e-3f;
    s = s * a2 - 1.6666666666666666667e-1f;
    s = s * a2;
    return a + a * s;
}

void runEffectsOnProcessor(const EffectPlan& plan, assets::Image& screen, bool shaders) {
    if (plan.passes.empty() || plan.pictures.empty()) return;
    const Vec2i size = plan.pictures.front();
    if (screen.width != size.x || screen.height != size.y ||
        screen.pixels.size() != static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 4) {
        return;
    }
    std::vector<Picture> pictures(plan.pictures.size());
    pictures[0].w = size.x;
    pictures[0].h = size.y;
    pictures[0].px.swap(screen.pixels);
    for (const EffectPass& pass : plan.passes) {
        const auto o = static_cast<std::size_t>(pass.output);
        const Vec2i outSize = plan.pictures[o];
        Picture& out = pictures[o];
        out.w = outSize.x;
        out.h = outSize.y;
        out.px.assign(static_cast<std::size_t>(outSize.x) * static_cast<std::size_t>(outSize.y) * 4, 0);
        const Picture& in = pictures[static_cast<std::size_t>(pass.input)];
        const float* p = pass.params.data();
        switch (pass.mode) {
        case EffectPassMode::Down: down(in, out, p); break;
        case EffectPassMode::BlurX: blur(in, out, p, true); break;
        case EffectPassMode::BlurY: blur(in, out, p, false); break;
        case EffectPassMode::Up: up(in, out, p); break;
        case EffectPassMode::GlowAdd: glowAdd(in, pictures[static_cast<std::size_t>(pass.second)], out, p); break;
        case EffectPassMode::Grade: grade(in, out, pass); break;
        case EffectPassMode::Distort: distort(in, out, p); break;
        case EffectPassMode::Retro: retro(in, out, p); break;
        case EffectPassMode::Shader:
            if (pass.program != nullptr && shaders) {
                shading::bake(*pass.program, shading::Picture{in.px.data(), in.w, in.h}, pass.settings, out.px);
            } else {
                out.px = in.px;
            }
            break;
        }
    }
    screen.pixels = std::move(pictures[static_cast<std::size_t>(plan.result)].px);
}

} // namespace px::render
