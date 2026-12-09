#pragma once

#include "px/assets/Image.hpp"
#include "px/core/Color.hpp"
#include "px/core/Math.hpp"
#include "px/shading/Shader.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// Screen effects (docs/screen-effects.md, ADR 0069): glow, colour grading,
// blur, distortion, an old screen and creators' own shaders, worked out on
// the whole picture of the game.
//
// Each effect becomes a few passes over pictures (the plan): the GPU
// renderer runs each pass with effects.frag.glsl on the graphics chip; the
// classic renderer and browsers run the same arithmetic on the processor
// (EffectsMachine.cpp, in the same order, without fused multiply-adds), so
// both make the same picture from the same screen.
namespace px::render {

using TextureHandle = std::uint32_t;

enum class EffectKind : std::uint8_t { Glow, ColorGrade, Blur, Distortion, Retro, Shader };
enum class DistortionKind : std::uint8_t { Wave, Ripple, Heat, Lens };

// One effect as the renderers get it: a Glow, ColorGrade, Blur, Distortion,
// RetroScreen or ScreenShader component's settings. Sizes in game pixels.
struct ScreenEffect {
    EffectKind kind = EffectKind::Glow;
    // Glow (and the blur's radius).
    float threshold = 0.6f;
    float strength = 1.0f;
    float radius = 6.0f;
    Color tint = colors::white; // Glow, ColorGrade
    // ColorGrade.
    float brightness = 0.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;
    float hue = 0.0f;
    float warmth = 0.0f;
    float amount = 1.0f;                        // ColorGrade: how much; Distortion: game pixels (lens: strength)
    TextureHandle lookup = 0;                   // a look-up picture (0: none)
    const assets::Image* lookupImage = nullptr; // its pixels, for the processor
    int lookupSize = 0;                         // N: N*N x N pixels
    // Distortion.
    DistortionKind distortion = DistortionKind::Wave;
    float size = 32.0f;
    float speed = 1.0f;
    Vec2 centre{0.5f, 0.5f};
    // RetroScreen.
    float scanlines = 0.0f;
    float lineSize = 1.0f;
    float curve = 0.0f;
    float vignette = 0.0f;
    float fringe = 0.0f;
    float grille = 0.0f;
    float noise = 0.0f;
    float flicker = 0.0f;
    int colors = 0;
    // ScreenShader: the program (with no margin) and its params.
    std::shared_ptr<const shading::Program> program;
    std::array<float, shading::kParamFloats> params{};
};

// The effects one capture is worked out with, in order.
struct EffectChain {
    std::vector<ScreenEffect> effects;
    float time = 0.0f;      // seconds (moving distortions, grain, flicker, shaders' `time`)
    float gamePixel = 1.0f; // drawing units per game pixel (Studio's editing view: its zoom)
    // Whether anything in it changes with the time (a frame that is otherwise
    // the same must still be drawn again).
    [[nodiscard]] bool moves() const;
};

// The bytes that tell two chains apart (the frame recorder compares frames).
void appendEffectKey(const EffectChain& chain, std::vector<std::uint8_t>& out);

// --- The plan: passes over pictures --------------------------------------------------------------

// What a pass does. The numbers are effects.frag.glsl's `mode` (tests compare
// its "case N: // Name" lines with these).
enum class EffectPassMode : std::uint8_t {
    Down = 1,    // half the size: each pixel the average of the 2 x 2 under it (glow: bright parts only)
    BlurX = 2,   // blurred sideways with the pass's weights
    BlurY = 3,   // blurred up and down
    Up = 4,      // back to a larger size, mixing the four nearest pixels
    GlowAdd = 5, // the screen before the glow plus the blurred bright parts, larger
    Grade = 6,   // colour grading (and a look-up picture)
    Distort = 7, // read from somewhere else (waves, ripples, heat, a lens)
    Retro = 8,   // an old screen
    Shader = 9   // a creator's shader (the shader machine, docs/shaders.md)
};
inline constexpr int kEffectParamVectors = 96; // four numbers each: 384
inline constexpr int kEffectTableStart = 32;   // where Down's brightness table starts (256 numbers)
inline constexpr int kEffectWeightsStart = 32; // where the blurs' weights start (up to 33)
inline constexpr int kMaxEffectBlurTaps = 16;  // a blur reads this far either side
inline constexpr int kMaxEffectsInChain = 16;  // more are not worked out

struct EffectPass {
    EffectPassMode mode = EffectPassMode::Down;
    int input = 0;   // the picture it reads (an index into EffectPlan::pictures)
    int second = -1; // GlowAdd: the picture before the glow
    int output = 0;  // the picture it writes
    std::array<float, 4 * kEffectParamVectors> params{};
    // Grade with a look-up picture.
    TextureHandle lookup = 0;
    const assets::Image* lookupImage = nullptr;
    // Shader.
    std::shared_ptr<const shading::Program> program;
    shading::BakeSettings settings;
};

struct EffectPlan {
    std::vector<Vec2i> pictures; // [0]: the screen as drawn; the others made by the passes
    std::vector<EffectPass> passes;
    int result = 0; // the picture shown in the end (the size of the screen)
};

// The passes for `chain` over a screen of `size` pixels, `pixelsPerUnit`
// pixels a drawing unit (the effects' game pixels are chain.gamePixel units).
[[nodiscard]] EffectPlan planEffects(const EffectChain& chain, Vec2i size, float pixelsPerUnit);

// The plan run on the processor (the classic renderer, browsers): `screen`
// (RGBA, plan.pictures[0]'s size) becomes the result. Shader passes use the
// shader machine (shading::bake).
// With `shaders` false, shader passes pass the picture on unchanged (they
// would take too long: processorShaderSteps).
void runEffectsOnProcessor(const EffectPlan& plan, assets::Image& screen, bool shaders = true);
// The work the plan's shader passes would take on the processor, in machine steps.
[[nodiscard]] std::uint64_t processorShaderSteps(const EffectPlan& plan);

// The largest picture the processor works effects out on, in pixels: on
// phones and in browsers 1/2 million (a 960 x 540 screen), on computers 4
// million (a 2560 x 1440 one). Larger screens are worked out smaller and
// scaled up (docs/screen-effects.md#where-effects-run).
[[nodiscard]] std::uint64_t processorEffectPixels();
// And the machine steps creators' shaders may take a frame there.
inline constexpr std::uint64_t kProcessorEffectSteps = 24'000'000;
// The size the processor works out a screen of `pixels` pixels showing
// `view` drawing units at: the whole screen when it is small enough; else
// the view times the largest whole number that fits (pixel games stay
// sharp), else the screen scaled down to fit.
[[nodiscard]] Vec2i processorEffectSize(Vec2i pixels, Vec2 view, std::uint64_t maxPixels);

// The effect machine's sine (a polynomial, so the processor and every
// graphics chip work it out the same).
[[nodiscard]] float effectSin(float x);

} // namespace px::render
