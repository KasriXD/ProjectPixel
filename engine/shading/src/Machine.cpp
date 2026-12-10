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

// Every operation that works on each of the four numbers on its own: its
// arithmetic, written once for the one-pixel and the many-pixel machine.
#define PX_LANE_OPS(X)                                                                                                 \
    X(Mov, x)                                                                                                          \
    X(Add, x + y)                                                                                                      \
    X(Sub, x - y)                                                                                                      \
    X(Mul, x* y)                                                                                                       \
    X(Div, y == 0.0f ? 0.0f : x / y)                                                                                   \
    X(Mod, y == 0.0f ? 0.0f : x - y * std::floor(x / y))                                                               \
    X(Pow, x > 0.0f ? std::pow(x, y) : 0.0f)                                                                           \
    X(Min, std::min(x, y))                                                                                             \
    X(Max, std::max(x, y))                                                                                             \
    X(Atan2, (x == 0.0f && y == 0.0f) ? 0.0f : std::atan2(x, y))                                                       \
    X(Step, y < x ? 0.0f : 1.0f)                                                                                       \
    X(Less, x < y ? 1.0f : 0.0f)                                                                                       \
    X(LessEqual, x <= y ? 1.0f : 0.0f)                                                                                 \
    X(Equal, x == y ? 1.0f : 0.0f)                                                                                     \
    X(NotEqual, x != y ? 1.0f : 0.0f)                                                                                  \
    X(And, (x != 0.0f && y != 0.0f) ? 1.0f : 0.0f)                                                                     \
    X(Or, (x != 0.0f || y != 0.0f) ? 1.0f : 0.0f)                                                                      \
    X(Not, x == 0.0f ? 1.0f : 0.0f)                                                                                    \
    X(Neg, -x)                                                                                                         \
    X(Abs, std::fabs(x))                                                                                               \
    X(Floor, std::floor(x))                                                                                            \
    X(Ceil, std::ceil(x))                                                                                              \
    X(Fract, x - std::floor(x))                                                                                        \
    X(Round, std::floor(x + 0.5f))                                                                                     \
    X(Sign, x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f))                                                               \
    X(Sqrt, x > 0.0f ? std::sqrt(x) : 0.0f)                                                                            \
    X(Exp, std::exp(x))                                                                                                \
    X(Log, x > 0.0f ? std::log(x) : 0.0f)                                                                              \
    X(Sin, std::sin(wrapAngle(x)))                                                                                     \
    X(Cos, std::cos(wrapAngle(x)))                                                                                     \
    X(Tan, std::tan(wrapAngle(x)))                                                                                     \
    X(Asin, std::asin(std::clamp(x, -1.0f, 1.0f)))                                                                     \
    X(Acos, std::acos(std::clamp(x, -1.0f, 1.0f)))                                                                     \
    X(Atan, std::atan(x))                                                                                              \
    X(Mix, x + (y - x) * z)                                                                                            \
    X(Clamp, std::min(std::max(x, y), z))                                                                              \
    X(Smoothstep, smooth(x, y, z))                                                                                     \
    X(Select, x != 0.0f ? y : z)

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
    // The operation chosen once, then its arithmetic for each of the four numbers.
#define PX_LANES(name, expr)                                                                                           \
    case Op::name:                                                                                                     \
        for (int i = 0; i < 4; ++i) {                                                                                  \
            const float x = a[i];                                                                                      \
            const float y = b[i];                                                                                      \
            const float z = c[i];                                                                                      \
            (void)x;                                                                                                   \
            (void)y;                                                                                                   \
            (void)z;                                                                                                   \
            out[i] = (expr);                                                                                           \
        }                                                                                                              \
        return;
    switch (op) {
        PX_LANE_OPS(PX_LANES)
    default: break;
    }
#undef PX_LANES
    out[0] = out[1] = out[2] = out[3] = 0.0f;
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

} // namespace

namespace {

// The many-pixel machine: each value is four rows of up to kWide pixels.
constexpr int kWide = 64;
struct Wide {
    float v[4][kWide];
};

// One step for n pixels: the same arithmetic as applyOp, pixel by pixel.
void applyWide(Op op, const float* const* a, const float* const* b, const float* const* c, Wide& out, int n) {
    switch (op) {
    case Op::Dot2:
        for (int p = 0; p < n; ++p) {
            const float d = a[0][p] * b[0][p] + a[1][p] * b[1][p];
            out.v[0][p] = out.v[1][p] = out.v[2][p] = out.v[3][p] = d;
        }
        return;
    case Op::Dot3:
        for (int p = 0; p < n; ++p) {
            const float d = (a[0][p] * b[0][p] + a[1][p] * b[1][p]) + a[2][p] * b[2][p];
            out.v[0][p] = out.v[1][p] = out.v[2][p] = out.v[3][p] = d;
        }
        return;
    case Op::Dot4:
        for (int p = 0; p < n; ++p) {
            const float d = ((a[0][p] * b[0][p] + a[1][p] * b[1][p]) + a[2][p] * b[2][p]) + a[3][p] * b[3][p];
            out.v[0][p] = out.v[1][p] = out.v[2][p] = out.v[3][p] = d;
        }
        return;
    case Op::Random:
        for (int p = 0; p < n; ++p) {
            const float r = random2(a[0][p], a[1][p]);
            out.v[0][p] = out.v[1][p] = out.v[2][p] = out.v[3][p] = r;
        }
        return;
    case Op::Noise:
        for (int p = 0; p < n; ++p) {
            const float r = noise2(a[0][p], a[1][p]);
            out.v[0][p] = out.v[1][p] = out.v[2][p] = out.v[3][p] = r;
        }
        return;
    default: break;
    }
#define PX_WIDE(name, expr)                                                                                            \
    case Op::name:                                                                                                     \
        for (int i = 0; i < 4; ++i) {                                                                                  \
            const float* xs = a[i];                                                                                    \
            const float* ys = b[i];                                                                                    \
            const float* zs = c[i];                                                                                    \
            float* rs = out.v[i];                                                                                      \
            for (int p = 0; p < n; ++p) {                                                                              \
                const float x = xs[p];                                                                                 \
                const float y = ys[p];                                                                                 \
                const float z = zs[p];                                                                                 \
                (void)x;                                                                                               \
                (void)y;                                                                                               \
                (void)z;                                                                                               \
                rs[p] = (expr);                                                                                        \
            }                                                                                                          \
        }                                                                                                              \
        return;
    switch (op) {
        PX_LANE_OPS(PX_WIDE)
    default: break;
    }
#undef PX_WIDE
    for (int i = 0; i < 4; ++i)
        std::fill(out.v[i], out.v[i] + n, 0.0f);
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
    // Each step's operands found once a bake (not once a pixel): where the
    // four numbers come from and in which order. The arithmetic is unchanged.
    static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    struct Operand {
        int reg = -1;               // a register, or
        const float* fixed = kZero; // a constant or a param
        std::uint8_t order[4] = {0, 1, 2, 3};
        bool inOrder = true;
    };
    struct Step {
        Op op = Op::Mov;
        std::uint32_t dst = 0;
        std::uint32_t mask = 0;
        Operand in[3];
    };
    std::vector<Step> steps;
    steps.reserve(program.code.size());
    int usedRegisters = kFirstFreeRegister; // 0-3 are always set
    for (const Instruction& code : program.code) {
        Step step;
        step.op = static_cast<Op>(code[0] & 0xffu);
        step.dst = (code[0] >> 8) & 0xffu;
        step.mask = (code[0] >> 16) & 0xfu;
        if (step.dst < kRegisters) usedRegisters = std::max(usedRegisters, static_cast<int>(step.dst) + 1);
        for (int k = 0; k < 3; ++k) {
            const std::uint32_t word = code[static_cast<std::size_t>(k) + 1];
            const std::uint32_t index = word & 0xffu;
            const std::uint32_t swizzle = (word >> 8) & 0xffu;
            Operand& in = step.in[k];
            if (index < kConstantBase) {
                in.reg = static_cast<int>(index);
                usedRegisters = std::max(usedRegisters, static_cast<int>(index) + 1);
            } else if (index < kParamBase) {
                const std::uint32_t c = index - kConstantBase;
                in.fixed = c < program.constants.size() ? program.constants[c].data() : kZero;
            } else if (index < kParamBase + kParamSlots) {
                in.fixed = settings.params.data() + (index - kParamBase) * 4;
            }
            for (int i = 0; i < 4; ++i) {
                in.order[i] = static_cast<std::uint8_t>((swizzle >> (2 * i)) & 3u);
                if (in.order[i] != i) in.inOrder = false;
            }
        }
        steps.push_back(step);
    }
    const float sizeX = static_cast<float>(frame.w);
    const float sizeY = static_cast<float>(frame.h);
    const float texelX = 1.0f / sizeX;
    const float texelY = 1.0f / sizeY;
    // Rows first to end (each pixel is worked out on its own, so rows can be
    // shared between the processor's cores: the result is the same). Each
    // step is done for up to kWide pixels of a row before the next step: the
    // same arithmetic for every pixel, without choosing the step each time.
    const auto rows = [&](int first, int end) {
        std::vector<Wide> regs(static_cast<std::size_t>(usedRegisters));
        Wide result;
        // The fixed operands (constants, params) spread across the pixels once.
        std::vector<Wide> fixed;
        std::vector<int> fixedAt(steps.size() * 3, -1);
        for (std::size_t s = 0; s < steps.size(); ++s) {
            for (int k = 0; k < 3; ++k) {
                const Operand& in = steps[s].in[k];
                if (in.reg >= 0) continue;
                fixedAt[s * 3 + static_cast<std::size_t>(k)] = static_cast<int>(fixed.size());
                Wide& w = fixed.emplace_back();
                for (int i = 0; i < 4; ++i)
                    std::fill(std::begin(w.v[i]), std::end(w.v[i]), in.fixed[in.order[i]]);
            }
        }
        const float* operand[3][4];
        float texel[4];
        for (int oy = first; oy < end; ++oy) {
            for (int ox0 = 0; ox0 < width; ox0 += kWide) {
                const int n = std::min(kWide, width - ox0);
                for (int p = 0; p < n; ++p) {
                    const float px = static_cast<float>(ox0 + p - m) + 0.5f;
                    const float py = static_cast<float>(oy - m) + 0.5f;
                    regs[1].v[0][p] = px * texelX;
                    regs[1].v[1][p] = py * texelY;
                    regs[1].v[2][p] = px;
                    regs[1].v[3][p] = py;
                    regs[2].v[0][p] = sizeX;
                    regs[2].v[1][p] = sizeY;
                    regs[2].v[2][p] = texelX;
                    regs[2].v[3][p] = texelY;
                    regs[3].v[0][p] = settings.time;
                    regs[3].v[1][p] = regs[3].v[2][p] = regs[3].v[3][p] = 0.0f;
                    sampler.sample(regs[1].v[0][p], regs[1].v[1][p], texel);
                    for (int i = 0; i < 4; ++i)
                        regs[0].v[i][p] = texel[i];
                }
                for (int r = kFirstFreeRegister; r < usedRegisters; ++r) {
                    for (int i = 0; i < 4; ++i)
                        std::fill(regs[static_cast<std::size_t>(r)].v[i], regs[static_cast<std::size_t>(r)].v[i] + n,
                                  0.0f);
                }
                for (std::size_t s = 0; s < steps.size(); ++s) {
                    const Step& step = steps[s];
                    for (int k = 0; k < 3; ++k) {
                        const Operand& in = step.in[k];
                        const Wide& from =
                            in.reg >= 0 ? regs[static_cast<std::size_t>(in.reg)]
                                        : fixed[static_cast<std::size_t>(fixedAt[s * 3 + static_cast<std::size_t>(k)])];
                        for (int i = 0; i < 4; ++i)
                            operand[k][i] = in.reg >= 0 ? from.v[in.order[i]] : from.v[i];
                    }
                    if (step.op == Op::Sample) {
                        for (int p = 0; p < n; ++p) {
                            sampler.sample(operand[0][0][p], operand[0][1][p], texel);
                            for (int i = 0; i < 4; ++i)
                                result.v[i][p] = texel[i];
                        }
                    } else {
                        applyWide(step.op, operand[0], operand[1], operand[2], result, n);
                    }
                    if (step.dst >= static_cast<std::uint32_t>(usedRegisters)) continue;
                    Wide& to = regs[step.dst];
                    for (int i = 0; i < 4; ++i) {
                        if ((step.mask & (1u << i)) == 0) continue;
                        for (int p = 0; p < n; ++p)
                            to.v[i][p] = keep(result.v[i][p]);
                    }
                }
                std::uint8_t* row = out.data() + (static_cast<std::size_t>(oy) * static_cast<std::size_t>(width) +
                                                  static_cast<std::size_t>(ox0)) *
                                                     4;
                for (int p = 0; p < n; ++p) {
                    float color[4];
                    for (int i = 0; i < 4; ++i)
                        color[i] = std::clamp(regs[0].v[i][p], 0.0f, 1.0f);
                    if (settings.premultiply) {
                        for (int i = 0; i < 3; ++i)
                            color[i] = color[i] * color[3];
                    }
                    for (int i = 0; i < 4; ++i)
                        row[p * 4 + i] = static_cast<std::uint8_t>(std::floor(color[i] * 255.0f + 0.5f));
                }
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
