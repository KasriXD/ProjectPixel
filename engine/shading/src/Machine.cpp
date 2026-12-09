// The shader machine on the processor (docs/shaders.md). Every step here has
// a twin in the GPU renderer's material shader
// (engine/platform_sdl/shaders/material.frag.glsl): the same arithmetic in the
// same order, so both renderers draw the same picture (a step of colour apart
// at most where a graphics chip's sin or division differs in the last digit).
// This file is compiled without fused multiply-adds (CMakeLists.txt), as the
// GPU shader marks its arithmetic `precise`.
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#if !defined(__EMSCRIPTEN__)
#include <thread>
#endif

namespace px::shading {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvTwoPi = 0.15915494309189533577f;

// Angles brought into 0..2 pi first, the same way on every chip (graphics
// chips' own sin is only exact near 0).
float wrapAngle(float x) {
    const float turns = std::floor(x * kInvTwoPi);
    return x - kTwoPi * turns;
}

std::uint32_t hashBits(std::uint32_t x) {
    // "lowbias32" (Chris Wellons): a well-mixed integer hash, the same on any chip.
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// A whole number of a float, kept where every chip converts it the same way.
std::int32_t wholeOf(float v) { return static_cast<std::int32_t>(std::clamp(std::floor(v), -1e9f, 1e9f)); }

float randomAt(std::int32_t ix, std::int32_t iy) {
    const std::uint32_t h =
        hashBits(static_cast<std::uint32_t>(ix) ^ hashBits(static_cast<std::uint32_t>(iy) + 0x9e3779b9U));
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

float random2(float x, float y) { return randomAt(wholeOf(x), wholeOf(y)); }

float mixf(float a, float b, float t) { return a + (b - a) * t; }

float noise2(float x, float y) {
    const float fx0 = std::floor(x);
    const float fy0 = std::floor(y);
    const float fx = x - fx0;
    const float fy = y - fy0;
    const std::int32_t ix = wholeOf(fx0);
    const std::int32_t iy = wholeOf(fy0);
    const float a = randomAt(ix, iy);
    const float b = randomAt(ix + 1, iy);
    const float c = randomAt(ix, iy + 1);
    const float d = randomAt(ix + 1, iy + 1);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    return mixf(mixf(a, b, ux), mixf(c, d, ux), uy);
}

float smooth(float e0, float e1, float x) {
    if (e0 == e1) return x < e0 ? 0.0f : 1.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float keep(float v) {
    v = std::clamp(v, -kLargest, kLargest);
    return std::fabs(v) < kSmallest ? 0.0f : v;
}

} // namespace

void applyOp(Op op, const float* a, const float* b, const float* c, float* out) {
    switch (op) {
    case Op::Dot2: {
        const float d = a[0] * b[0] + a[1] * b[1];
        out[0] = out[1] = out[2] = out[3] = d;
        return;
    }
    case Op::Dot3: {
        const float d = (a[0] * b[0] + a[1] * b[1]) + a[2] * b[2];
        out[0] = out[1] = out[2] = out[3] = d;
        return;
    }
    case Op::Dot4: {
        const float d = ((a[0] * b[0] + a[1] * b[1]) + a[2] * b[2]) + a[3] * b[3];
        out[0] = out[1] = out[2] = out[3] = d;
        return;
    }
    case Op::Random: {
        const float r = random2(a[0], a[1]);
        out[0] = out[1] = out[2] = out[3] = r;
        return;
    }
    case Op::Noise: {
        const float n = noise2(a[0], a[1]);
        out[0] = out[1] = out[2] = out[3] = n;
        return;
    }
    default: break;
    }
    for (int i = 0; i < 4; ++i) {
        const float x = a[i];
        const float y = b[i];
        const float z = c[i];
        float r = 0.0f;
        switch (op) {
        case Op::Mov: r = x; break;
        case Op::Add: r = x + y; break;
        case Op::Sub: r = x - y; break;
        case Op::Mul: r = x * y; break;
        case Op::Div: r = y == 0.0f ? 0.0f : x / y; break;
        case Op::Mod: r = y == 0.0f ? 0.0f : x - y * std::floor(x / y); break;
        case Op::Pow: r = x > 0.0f ? std::pow(x, y) : 0.0f; break;
        case Op::Min: r = std::min(x, y); break;
        case Op::Max: r = std::max(x, y); break;
        case Op::Atan2: r = (x == 0.0f && y == 0.0f) ? 0.0f : std::atan2(x, y); break;
        case Op::Step: r = y < x ? 0.0f : 1.0f; break;
        case Op::Less: r = x < y ? 1.0f : 0.0f; break;
        case Op::LessEqual: r = x <= y ? 1.0f : 0.0f; break;
        case Op::Equal: r = x == y ? 1.0f : 0.0f; break;
        case Op::NotEqual: r = x != y ? 1.0f : 0.0f; break;
        case Op::And: r = (x != 0.0f && y != 0.0f) ? 1.0f : 0.0f; break;
        case Op::Or: r = (x != 0.0f || y != 0.0f) ? 1.0f : 0.0f; break;
        case Op::Not: r = x == 0.0f ? 1.0f : 0.0f; break;
        case Op::Neg: r = -x; break;
        case Op::Abs: r = std::fabs(x); break;
        case Op::Floor: r = std::floor(x); break;
        case Op::Ceil: r = std::ceil(x); break;
        case Op::Fract: r = x - std::floor(x); break;
        case Op::Round: r = std::floor(x + 0.5f); break;
        case Op::Sign: r = x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f); break;
        case Op::Sqrt: r = x > 0.0f ? std::sqrt(x) : 0.0f; break;
        case Op::Exp: r = std::exp(x); break;
        case Op::Log: r = x > 0.0f ? std::log(x) : 0.0f; break;
        case Op::Sin: r = std::sin(wrapAngle(x)); break;
        case Op::Cos: r = std::cos(wrapAngle(x)); break;
        case Op::Tan: r = std::tan(wrapAngle(x)); break;
        case Op::Asin: r = std::asin(std::clamp(x, -1.0f, 1.0f)); break;
        case Op::Acos: r = std::acos(std::clamp(x, -1.0f, 1.0f)); break;
        case Op::Atan: r = std::atan(x); break;
        case Op::Mix: r = x + (y - x) * z; break;
        case Op::Clamp: r = std::min(std::max(x, y), z); break;
        case Op::Smoothstep: r = smooth(x, y, z); break;
        case Op::Select: r = x != 0.0f ? y : z; break;
        default: break;
        }
        out[i] = r;
    }
}

namespace {

struct Sampler {
    const Picture& picture;
    const Frame& frame;
    bool smooth;

    void texel(int x, int y, float* out) const {
        if (x < frame.x || y < frame.y || x >= frame.x + frame.w || y >= frame.y + frame.h || x < 0 || y < 0 ||
            x >= picture.width || y >= picture.height) {
            out[0] = out[1] = out[2] = out[3] = 0.0f;
            return;
        }
        const std::uint8_t* p =
            picture.rgba +
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x)) * 4;
        for (int i = 0; i < 4; ++i)
            out[i] = static_cast<float>(p[i]) / 255.0f;
    }

    // The picture at `uv` (0..1 across the frame): the pixel there, or for
    // smooth pictures the four nearest mixed by how near each is.
    void sample(float u, float v, float* out) const {
        const float tx = static_cast<float>(frame.x) + u * static_cast<float>(frame.w);
        const float ty = static_cast<float>(frame.y) + v * static_cast<float>(frame.h);
        if (!smooth) {
            texel(wholeOf(tx), wholeOf(ty), out);
            return;
        }
        const float sx = tx - 0.5f;
        const float sy = ty - 0.5f;
        const float x0 = std::floor(sx);
        const float y0 = std::floor(sy);
        const float fx = sx - x0;
        const float fy = sy - y0;
        const int ix = wholeOf(x0);
        const int iy = wholeOf(y0);
        float a[4], b[4], c[4], d[4];
        texel(ix, iy, a);
        texel(ix + 1, iy, b);
        texel(ix, iy + 1, c);
        texel(ix + 1, iy + 1, d);
        for (int i = 0; i < 4; ++i)
            out[i] = mixf(mixf(a[i], b[i], fx), mixf(c[i], d[i], fx), fy);
    }
};

void read(std::uint32_t word, const float (*regs)[4], const Program& program, const float* params, float* out) {
    const std::uint32_t index = word & 0xffu;
    const std::uint32_t swizzle = (word >> 8) & 0xffu;
    const float* src = nullptr;
    if (index < kConstantBase) {
        src = regs[index];
    } else if (index < kParamBase) {
        const std::uint32_t k = index - kConstantBase;
        src = k < program.constants.size() ? program.constants[k].data() : nullptr;
    } else if (index < kParamBase + kParamSlots) {
        src = params + (index - kParamBase) * 4;
    }
    if (src == nullptr) {
        out[0] = out[1] = out[2] = out[3] = 0.0f;
        return;
    }
    for (int i = 0; i < 4; ++i)
        out[i] = src[(swizzle >> (2 * i)) & 3u];
}

} // namespace

std::uint64_t bakeCost(const Program& program, int frameWidth, int frameHeight) {
    const auto w = static_cast<std::uint64_t>(std::max(0, frameWidth + 2 * program.margin));
    const auto h = static_cast<std::uint64_t>(std::max(0, frameHeight + 2 * program.margin));
    return w * h * (program.code.size() + 1);
}

void bake(const Program& program, const Picture& picture, const BakeSettings& settings,
          std::vector<std::uint8_t>& out) {
    const Frame& frame = settings.frame;
    const int m = program.margin;
    const int width = std::max(0, frame.w + 2 * m);
    const int height = std::max(0, frame.h + 2 * m);
    out.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    if (width == 0 || height == 0 || frame.w <= 0 || frame.h <= 0) return;
    const Sampler sampler{picture, frame, settings.smooth};
    const float sizeX = static_cast<float>(frame.w);
    const float sizeY = static_cast<float>(frame.h);
    const float texelX = 1.0f / sizeX;
    const float texelY = 1.0f / sizeY;
    // Rows first to end (each pixel is worked out on its own, so rows can be
    // shared between the processor's cores: the result is the same).
    const auto rows = [&](int first, int end) {
        float regs[kRegisters][4]{};
        float a[4], b[4], c[4], result[4];
        for (int oy = first; oy < end; ++oy) {
            for (int ox = 0; ox < width; ++ox) {
                const float px = static_cast<float>(ox - m) + 0.5f;
                const float py = static_cast<float>(oy - m) + 0.5f;
                const float u = px * texelX;
                const float v = py * texelY;
                regs[1][0] = u;
                regs[1][1] = v;
                regs[1][2] = px;
                regs[1][3] = py;
                regs[2][0] = sizeX;
                regs[2][1] = sizeY;
                regs[2][2] = texelX;
                regs[2][3] = texelY;
                regs[3][0] = settings.time;
                regs[3][1] = regs[3][2] = regs[3][3] = 0.0f;
                for (int r = kFirstFreeRegister; r < kRegisters; ++r)
                    regs[r][0] = regs[r][1] = regs[r][2] = regs[r][3] = 0.0f;
                sampler.sample(u, v, regs[0]);
                for (const Instruction& step : program.code) {
                    const auto op = static_cast<Op>(step[0] & 0xffu);
                    const std::uint32_t dst = (step[0] >> 8) & 0xffu;
                    const std::uint32_t mask = (step[0] >> 16) & 0xfu;
                    read(step[1], regs, program, settings.params.data(), a);
                    if (op == Op::Sample) {
                        sampler.sample(a[0], a[1], result);
                    } else {
                        read(step[2], regs, program, settings.params.data(), b);
                        read(step[3], regs, program, settings.params.data(), c);
                        applyOp(op, a, b, c, result);
                    }
                    if (dst >= kRegisters) continue;
                    for (int i = 0; i < 4; ++i) {
                        if ((mask & (1u << i)) != 0) regs[dst][i] = keep(result[i]);
                    }
                }
                float color[4];
                for (int i = 0; i < 4; ++i)
                    color[i] = std::clamp(regs[0][i], 0.0f, 1.0f);
                if (settings.premultiply) {
                    for (int i = 0; i < 3; ++i)
                        color[i] = color[i] * color[3];
                }
                std::uint8_t* p =
                    out.data() +
                    (static_cast<std::size_t>(oy) * static_cast<std::size_t>(width) + static_cast<std::size_t>(ox)) * 4;
                for (int i = 0; i < 4; ++i)
                    p[i] = static_cast<std::uint8_t>(std::floor(color[i] * 255.0f + 0.5f));
            }
        }
    };
#if !defined(__EMSCRIPTEN__)
    // Large pictures (a whole screen, for screen shaders: docs/screen-effects.md)
    // on up to 8 cores.
    const unsigned cores = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
    const std::uint64_t work = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) *
                               std::max<std::uint64_t>(1, program.code.size());
    if (cores > 1 && work >= (1u << 20) && height >= static_cast<int>(cores)) {
        std::vector<std::thread> threads;
        const int step = (height + static_cast<int>(cores) - 1) / static_cast<int>(cores);
        for (int first = step; first < height; first += step) {
            threads.emplace_back([&rows, first, step, height] { rows(first, std::min(height, first + step)); });
        }
        rows(0, std::min(height, step));
        for (std::thread& th : threads)
            th.join();
        return;
    }
#endif
    rows(0, height);
}

} // namespace px::shading
